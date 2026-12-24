"""End-to-end integration tests for the local FaTA-G GUI API (stdlib only)."""

from __future__ import annotations

import json
import shutil
import socket
import subprocess
import sys
import tempfile
import time
import unittest
import urllib.error
import urllib.parse
import urllib.request
import uuid
from html.parser import HTMLParser
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]


class GuiApiTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        with socket.socket() as sock:
            sock.bind(("127.0.0.1", 0))
            cls.port = sock.getsockname()[1]
        cls.base = f"http://127.0.0.1:{cls.port}"
        # Runs replace existing report pairs. Never run tests against the user's copies.
        (ROOT / "tmp").mkdir(exist_ok=True)
        scratch = tempfile.TemporaryDirectory(dir=ROOT / "tmp", prefix="gui-tests-")
        cls.addClassCleanup(scratch.cleanup)
        cls.workspace = Path(scratch.name)
        for folder in ("gui", "src"):
            shutil.copytree(ROOT / folder, cls.workspace / folder, ignore=shutil.ignore_patterns("__pycache__"))
        (cls.workspace / "tools").mkdir()
        shutil.copy2(ROOT / "tools/parser_only_main.cpp", cls.workspace / "tools")
        library = cls.workspace / "benchmarks/iscas85"
        library.mkdir(parents=True)
        saved = cls.workspace / "reports/benchmarks/iscas85"
        saved.mkdir(parents=True)
        for circuit in (ROOT / "benchmarks/iscas85").glob("*.bench"):
            shutil.copy2(circuit, library)
            for ext in (".json", ".txt"):
                shutil.copy2(ROOT / "reports/benchmarks/iscas85" / circuit.with_suffix(ext).name, saved)
        cls.server = subprocess.Popen(
            [sys.executable, str(cls.workspace / "gui/server.py"), "--host", "127.0.0.1", "--port", str(cls.port), "--no-browser"],
            cwd=cls.workspace, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
        )
        for _ in range(100):
            if cls.server.poll() is not None:
                raise RuntimeError(f"GUI server exited with status {cls.server.returncode}")
            try:
                cls.request("/api/health")
                break
            except (urllib.error.URLError, TimeoutError):
                time.sleep(0.1)
        else:
            cls.server.terminate()
            raise RuntimeError("GUI server did not start within 10 seconds")

        result = cls.request("/api/build", method="POST", data={})
        if not result.get("engine") or not result.get("parser"):
            raise RuntimeError("GUI build API did not create both executables")

    @classmethod
    def tearDownClass(cls) -> None:
        if cls.server.poll() is None:
            cls.server.terminate()
            try:
                cls.server.wait(timeout=5)
            except subprocess.TimeoutExpired:
                cls.server.kill()
                cls.server.wait(timeout=5)

    @classmethod
    def request(cls, path: str, method: str = "GET", data: dict | None = None):
        body = None if data is None else json.dumps(data).encode("utf-8")
        request = urllib.request.Request(
            cls.base + path, data=body, method=method,
            headers={"Content-Type": "application/json"} if body is not None else {},
        )
        try:
            with urllib.request.urlopen(request, timeout=30) as response:
                payload = response.read()
                content_type = response.headers.get("Content-Type", "")
                return json.loads(payload) if "application/json" in content_type else payload
        except urllib.error.HTTPError as error:
            try:
                detail = json.loads(error.read())
            except json.JSONDecodeError:
                detail = {}
            finally:
                error.close()
            return {"http_error": error.code, **detail}

    @classmethod
    def upload(cls, name: str, content: str) -> str:
        result = cls.request("/api/upload", "POST", {"filename": name, "content": content})
        if "http_error" in result:
            raise AssertionError(f"Upload failed: {result}")
        return result["circuit_id"]

    def test_dashboard_assets_and_loopback_health(self) -> None:
        health = self.request("/api/health")
        self.assertTrue(health["ok"])
        self.assertTrue(health["engine"])
        self.assertTrue(health["parser"])
        for asset, expected in (("/", b"Project overview"), ("/styles.css", b"--navy"), ("/app.js", b"renderReportDetail")):
            request = urllib.request.urlopen(self.base + asset, timeout=10)
            with request as response:
                self.assertEqual(response.status, 200)
                payload = response.read()
                self.assertIn(expected, payload)
                if asset == "/":
                    self.assertNotIn(b"Project documents", payload)
        self.assertEqual(self.request("/api/documents")["http_error"], 404)
        self.assertEqual(self.request("/api/document?id=docs/project-report/report.pdf")["http_error"], 404)

    def test_build_and_benchmark_inventory(self) -> None:
        build = self.request("/api/build", "POST", {})
        self.assertTrue(build["engine"] and build["parser"])
        data = self.request("/api/benchmarks")
        builtins = [item for item in data["benchmarks"] if item["kind"] == "ISCAS85 benchmark"]
        self.assertEqual({item["name"] for item in builtins}, {"c17", "c432", "c499", "c880", "c1908", "c2670", "c6288", "c7552"})
        c499 = next(item for item in builtins if item["name"] == "c499")
        latest = next(item for item in self.request("/api/reports")["reports"]
                      if item["source"] == c499["id"])
        self.assertEqual(c499["report"]["id"], latest["id"])
        self.assertEqual(c499["report"]["summary"]["gates"], 202)

    def test_overview_and_saved_report_catalog(self) -> None:
        overview = self.request("/api/overview")
        self.assertEqual(overview["totals"]["benchmarks"], 8)
        self.assertGreaterEqual(overview["totals"]["reports"], 8)
        self.assertGreater(overview["totals"]["faults"], 10_000)
        reports = self.request("/api/reports")["reports"]
        self.assertEqual(len(reports), len({r["source"] for r in reports}))
        self.assertTrue(any(item["id"].endswith("c7552.json") for item in reports))

    def test_parser_validation_for_valid_and_invalid_files(self) -> None:
        c17 = "benchmarks/iscas85/c17.bench"
        result = self.request("/api/validate", "POST", {"circuit_id": c17})
        self.assertTrue(result["valid"])
        self.assertEqual(result["summary"]["primary_inputs"], 5)
        self.assertEqual(result["summary"]["primary_outputs"], 2)
        self.assertEqual(result["summary"]["gates"], 6)
        self.assertEqual(result["summary"]["levels"], 3)
        self.assertEqual(sum(result["summary"]["gate_types"].values()), 6)

        name = f"gui-invalid-{uuid.uuid4().hex[:8]}.bench"
        invalid_id = self.upload(name, "THIS IS NOT BENCH\n")
        invalid = self.request("/api/validate", "POST", {"circuit_id": invalid_id})
        self.assertFalse(invalid["valid"])
        self.assertNotEqual(invalid["exit_code"], 0)
        self.assertTrue(invalid["diagnostics"])

        bad_upload = self.request("/api/upload", "POST", {"filename": "notes.txt", "content": "abc"})
        self.assertEqual(bad_upload["http_error"], 400)

    def test_report_details_downloads_and_path_guard(self) -> None:
        result = self.request("/api/run", "POST", {
            "circuit_id": "benchmarks/iscas85/c17.bench", "options": {"collapse": "none"}})
        job = self.wait_for_job(result["job_id"], 30)
        report_id = "reports/benchmarks/iscas85/c17.json"
        self.assertEqual(job["results"][0]["report_id"], report_id)
        report = self.request("/api/report?id=" + urllib.parse.quote(report_id, safe=""))
        self.assertEqual(report["data"]["faults"]["evaluated_total"], 34)
        self.assertEqual(report["data"]["atpg"]["detected"], 34)
        self.assertEqual(len(report["data"]["detection_table"]), 34)
        self.assertIn("FaTA-G Fault Analysis Report", report["text"])
        json_file = self.request("/api/download?id=" + urllib.parse.quote(report_id, safe="") + "&format=json")
        self.assertEqual(json_file["schema"], "FaTA-G-report-v2")
        text_file = self.request("/api/download?id=" + urllib.parse.quote(report_id, safe="") + "&format=text")
        self.assertIn(b"Fault coverage", text_file)
        blocked = self.request("/api/report?id=" + urllib.parse.quote("../../README.md", safe=""))
        self.assertEqual(blocked["http_error"], 404)

    def test_invalid_run_options_are_rejected_before_launch(self) -> None:
        result = self.request("/api/run", "POST", {
            "circuit_id": "benchmarks/iscas85/c17.bench",
            "options": {"random_patterns": 1_000_001},
        })
        self.assertEqual(result["http_error"], 400)
        self.assertIn("random_patterns", result["error"])
        wrong_boolean = self.request("/api/run", "POST", {
            "circuit_id": "benchmarks/iscas85/c17.bench", "options": {"no_drop": "false"},
        })
        self.assertEqual(wrong_boolean["http_error"], 400)

    def test_batch_run_and_generated_text_json_reports(self) -> None:
        c17 = ROOT / "benchmarks" / "iscas85" / "c17.bench"
        custom_id = self.upload(f"gui-batch-{uuid.uuid4().hex[:8]}.bench", c17.read_text(encoding="utf-8"))
        result = self.request("/api/run", "POST", {
            "circuit_ids": ["benchmarks/iscas85/c17.bench", custom_id],
            "options": {"collapse":"none", "random_patterns":0, "backtrack_limit":5000,
                        "time_limit":30, "seed":7, "x_fill":"zero", "no_drop":False},
        })
        self.assertEqual(result["status"], "queued")
        job_id = result["job_id"]
        job = self.wait_for_job(job_id, 45)
        self.assertEqual(job["status"], "completed", job.get("log", ""))
        self.assertEqual(job["progress"]["completed"], 2)
        self.assertEqual(len(job["results"]), 2)
        for item in job["results"]:
            self.assertEqual(item["status"], "completed", item)
            self.assertEqual(item["metrics"]["total"], 34)
            self.assertEqual(item["metrics"]["detected"], 34)
            detail = self.request("/api/report?id=" + urllib.parse.quote(item["report_id"], safe=""))
            self.assertEqual(len(detail["data"]["vectors"]), 7)
            self.assertTrue(detail["text_id"].endswith(".txt"))

    def test_all_eight_benchmarks_complete_a_gui_batch_smoke_run(self) -> None:
        circuit_ids = [item["id"] for item in self.request("/api/benchmarks")["benchmarks"]
                       if item["kind"] == "ISCAS85 benchmark"]
        result = self.request("/api/run", "POST", {
            "circuit_ids": circuit_ids,
            "options": {"collapse":"structural", "random_patterns":0,
                        "backtrack_limit":0, "time_limit":0, "seed":42,
                        "x_fill":"zero", "no_drop":False},
        })
        self.assertEqual(result["status"], "queued")
        job = self.wait_for_job(result["job_id"], 60)
        self.assertEqual(job["status"], "completed", job.get("log", ""))
        self.assertEqual(job["progress"]["completed"], 8)
        self.assertEqual({item["circuit"] for item in job["results"]},
                         {"c17", "c432", "c499", "c880", "c1908", "c2670", "c6288", "c7552"})
        for item in job["results"]:
            self.assertEqual(item["status"], "completed", item)
            self.assertEqual(item["metrics"]["detected"] + item["metrics"]["undetectable"] + item["metrics"]["aborted"], item["metrics"]["total"])

    def test_structural_test_coverage_and_atpg_effectiveness(self) -> None:
        totals = {"c432": 524, "c499": 758, "c880": 942}
        fields = {}

        class SettingsParser(HTMLParser):
            def handle_starttag(self, tag, attrs):
                attributes = dict(attrs)
                if tag == "input" and attributes.get("type") == "number":
                    fields[attributes["id"]] = int(attributes["value"])

        SettingsParser().feed(self.request("/").decode("utf-8"))
        options = {"seed": fields["opt-seed"], "random_patterns": fields["opt-random"],
                   "backtrack_limit": fields["opt-backtrack"], "time_limit": fields["opt-time"]}
        self.assertEqual(options, {"seed": 1, "random_patterns": 4096,
                                   "backtrack_limit": 1000, "time_limit": 60})
        result = self.request("/api/run", "POST", {
            "circuit_ids": [f"benchmarks/iscas85/{name}.bench" for name in totals],
            "options": options,
        })
        self.assertEqual(result["status"], "queued")
        job = self.wait_for_job(result["job_id"], 150)
        self.assertEqual(job["status"], "completed", job.get("log", ""))
        results = {item["circuit"]: item for item in job["results"]}
        self.assertEqual(results.keys(), totals.keys())
        for name, total in totals.items():
            with self.subTest(circuit=name):
                item = results[name]
                self.assertEqual(item["status"], "completed")
                report = self.request("/api/report?id=" + urllib.parse.quote(item["report_id"], safe=""))
                self.assertEqual(report["data"]["atpg"]["seed"], 1)
                self.assertEqual(report["data"]["atpg"]["backtrack_limit"], 1000)
                self.assertRegex(report["text"], r"Time limit \(s\)\s*:\s*60\b")
                rows = report["data"]["detection_table"]
                self.assertEqual(len(rows), total)
                metrics = item["metrics"]
                data = report["data"]
                self.assertEqual(metrics, {
                    "total": data["faults"]["evaluated_total"], "detected": data["atpg"]["detected"],
                    "undetectable": data["atpg"]["undetectable"], "aborted": data["atpg"]["aborted"],
                    "FC": data["coverage"]["FC"], "TC": data["coverage"]["TC"], "AE": data["coverage"]["AE"]})
                self.assertEqual(metrics["total"], total)
                for status in ("detected", "undetectable", "aborted"):
                    self.assertEqual(metrics[status], sum(r["status"] == status.upper() for r in rows))
                d, u = metrics["detected"], metrics["undetectable"]
                self.assertEqual(d + u + metrics["aborted"], total)
                self.assertGreater(total - u, 0)
                # Check both 99% targets before rounding the displayed percentages.
                self.assertGreaterEqual(100 * d, 99 * (total - u), "Test coverage")
                self.assertGreaterEqual(100 * (d + u), 99 * total, "ATPG effectiveness")
                self.assertEqual(metrics["TC"], f"{100 * d / (total - u):.2f}%")
                self.assertEqual(metrics["AE"], f"{100 * (d + u) / total:.2f}%")
        self.assertEqual(results["c499"]["metrics"], {
            "total": 758, "detected": 750, "undetectable": 8, "aborted": 0,
            "FC": "98.94%", "TC": "100.00%", "AE": "100.00%",
        })

    def test_replace_only_after_success(self) -> None:
        source = self.upload("c17.bench", "INPUT(a)\nOUTPUT(a)\n")
        builtin = self.workspace / "reports/benchmarks/iscas85/c17.json"
        unchanged = builtin.read_bytes()
        folder = self.workspace / "reports/gui-runs"
        folder.mkdir(parents=True, exist_ok=True)
        legacy = {
            "schema": "FaTA-G-report-v1", "summary": {"circuit": source, "collapse": "none", "seed": 8},
            "faults": {"total": 2, "detected": 2, "undetectable": 0, "aborted": 0,
                       "FC": "100.00%", "TC": "100.00%", "AE": "100.00%"},
            "patterns_after_compaction": ["1", "0"],
            "fault_results": [{"line_id": 0, "stuck_at": f"SA{i}", "status": "DETECTED",
                               "backtracks": 0, "first_detecting_vector": i + 1} for i in range(2)],
        }
        path = folder / "c17.json"
        path.write_text(json.dumps(legacy), encoding="utf-8")
        old_id = path.relative_to(self.workspace).as_posix()

        def check_latest(expected):
            records = [r for r in self.request("/api/reports")["reports"] if r["source"] == source]
            self.assertEqual([r["id"] for r in records], [expected])
            overview = self.request("/api/overview")
            circuit = next(c for c in overview["benchmarks"] if c["id"] == source)
            self.assertEqual(circuit["report"]["id"], expected)
            self.assertIn(old_id, [r["id"] for r in records])

        check_latest(old_id)
        self.assertEqual(self.request("/api/report?id=" + old_id)["data"], legacy)
        for seed in (11, 12):
            result = self.request("/api/run", "POST", {"circuit_id": source, "options": {"seed": seed}})
            job = self.wait_for_job(result["job_id"], 30)
            self.assertEqual(job["status"], "completed", job.get("log"))
            latest = job["results"][0]["report_id"]
            check_latest(latest)
            self.assertEqual(latest, old_id)
            self.assertEqual(json.loads(path.read_bytes())["atpg"]["seed"], seed)
            self.assertRegex(path.with_suffix(".txt").read_text(), rf"Seed\s+: {seed}\b")
            self.assertEqual(builtin.read_bytes(), unchanged)
            self.assertEqual(list(folder.rglob("c17.json")), [path])
            self.assertFalse(list(folder.glob(".pending-*")))
            self.assertEqual(self.request("/api/report?id=" + latest)["data"]["atpg"]["seed"], seed)

        (folder / "partial.json.pending").write_text(json.dumps(legacy), encoding="utf-8")
        (folder / "bad.json").write_text('{"schema":"FaTA-G-report-v2"}', encoding="utf-8")
        check_latest(latest)
        previous = {f: f.read_bytes() for f in (path, path.with_suffix(".txt"))}
        (self.workspace / source).write_text("invalid circuit", encoding="utf-8")
        failure = self.request("/api/run", "POST", {"circuit_id": source})
        job = self.wait_for_job(failure["job_id"], 30)
        self.assertEqual(job["status"], "completed_with_errors")
        for f, content in previous.items():
            self.assertEqual(f.read_bytes(), content)
        self.assertFalse(list(folder.glob(".pending-*")))

    def test_job_cancellation(self) -> None:
        path = self.workspace / "reports/benchmarks/iscas85/c7552.json"
        previous = {f: f.read_bytes() for f in (path, path.with_suffix(".txt"))}
        result = self.request("/api/run", "POST", {
            "circuit_id": "benchmarks/iscas85/c7552.bench",
            "options": {"collapse":"structural", "random_patterns":1_000_000,
                        "backtrack_limit":10_000_000, "time_limit":86400, "seed":1,
                        "x_fill":"random", "no_drop":False},
        })
        self.assertEqual(result["status"], "queued")
        response = self.request(f"/api/jobs/{result['job_id']}/cancel", "POST", {})
        self.assertTrue(response["cancelled"])
        job = self.wait_for_job(result["job_id"], 10)
        self.assertEqual(job["status"], "cancelled")
        for f, content in previous.items():
            self.assertEqual(f.read_bytes(), content)

    @classmethod
    def wait_for_job(cls, job_id: str, timeout: int) -> dict:
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            job = cls.request(f"/api/jobs/{job_id}")
            if job.get("status") not in {"queued", "running"}:
                return job
            time.sleep(0.1)
        raise AssertionError(f"GUI job {job_id} exceeded {timeout} seconds")


if __name__ == "__main__":
    unittest.main(verbosity=2)
