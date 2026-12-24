#!/usr/bin/env python3
"""Local, dependency-free web GUI for the FaTA-G command-line engine."""

from __future__ import annotations

import argparse
import json
import mimetypes
import os
import re
import shutil
import subprocess
import sys
import tempfile
import threading
import time
import uuid
import webbrowser
from datetime import datetime
from functools import lru_cache
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from typing import Any
from urllib.parse import parse_qs, quote, unquote, urlsplit


ROOT = Path(__file__).resolve().parents[1]
GUI_ROOT = ROOT / "gui"
BENCH_ROOT = ROOT / "benchmarks" / "iscas85"
USER_BENCH_ROOT = ROOT / "benchmarks" / "user-circuits"
REPORT_ROOT = ROOT / "reports"
GUI_REPORT_ROOT = REPORT_ROOT / "gui-runs"
BIN_ROOT = ROOT / "build" / "bin"
CLI_EXE = BIN_ROOT / "fata-g.exe"
PARSER_EXE = BIN_ROOT / "fata-g-parse.exe"
MAX_REQUEST = 10 * 1024 * 1024

CLI_SOURCES = [
    "src/main/main.cpp", "src/report/report.cpp", "src/atpg/atpg.cpp",
    "src/faultsim/faultsim.cpp", "src/sim/sim.cpp", "src/faults/faults.cpp",
    "src/parser/parser.cpp", "src/circuit/circuit.cpp",
]
INCLUDES = [
    "-Isrc/parser", "-Isrc/circuit", "-Isrc/sim", "-Isrc/faults",
    "-Isrc/faultsim", "-Isrc/atpg", "-Isrc/report", "-Isrc/main",
]

JOBS: dict[str, dict[str, Any]] = {}
JOBS_LOCK = threading.RLock()
BUILD_LOCK = threading.RLock()
REPORT_LOCK = threading.RLock()


class ApiError(Exception):
    def __init__(self, status: int, message: str):
        super().__init__(message)
        self.status = status


def relative(path: Path) -> str:
    return path.resolve().relative_to(ROOT.resolve()).as_posix()


def known_benchmarks() -> dict[str, Path]:
    files = sorted(BENCH_ROOT.glob("*.bench"))
    if USER_BENCH_ROOT.exists():
        files.extend(sorted(USER_BENCH_ROOT.glob("*.bench")))
    return {relative(path): path for path in files if path.is_file()}


def safe_benchmark(source_id: str) -> Path:
    path = known_benchmarks().get(source_id)
    if path is None:
        raise ApiError(404, "Circuit file was not found. Refresh the circuit list and try again.")
    return path


def json_load(path: Path) -> dict[str, Any] | None:
    try:
        with path.open("r", encoding="utf-8") as handle:
            data = json.load(handle)
        return data if isinstance(data, dict) else None
    except (OSError, UnicodeError, json.JSONDecodeError):
        return None


REPORT_SCHEMA = "FaTA-G-report-v2"
LEGACY_SCHEMA = "FaTA-G-report-v1"


def report_summary(data: dict[str, Any]) -> dict[str, Any]:
    """Circuit and run settings, flattened for the dashboard."""
    if data["schema"] == LEGACY_SCHEMA:
        return data["summary"]
    circuit = data.get("circuit", {})
    atpg = data.get("atpg", {})
    method = data.get("faults", {}).get("collapsing_method")
    summary = {key: circuit.get(key) for key in (
        "primary_inputs", "primary_outputs", "gates", "nets", "lines")}
    summary.update({
        "circuit": circuit.get("source", circuit.get("netlist", "")),
        "collapse": "structural" if method == "equivalence" else (method or "unknown"),
        "seed": atpg.get("seed"),
        "backtrack_limit": atpg.get("backtrack_limit"),
        "random_pattern_count": atpg.get("random_pattern_budget"),
        "random_patterns_used": atpg.get("random_patterns_used"),
    })
    return summary


def report_metrics(data: dict[str, Any]) -> dict[str, Any]:
    """Fault counts and FC/TC/AE for both saved formats."""
    if data["schema"] == LEGACY_SCHEMA:
        return data["faults"]
    atpg = data.get("atpg", {})
    coverage = data.get("coverage", {})
    return {"total": data.get("faults", {}).get("evaluated_total"),
            "detected": atpg.get("detected"), "undetectable": atpg.get("undetectable"),
            "aborted": atpg.get("aborted"), "FC": coverage.get("FC"),
            "TC": coverage.get("TC"), "AE": coverage.get("AE")}


def report_error(data: dict[str, Any] | None) -> str | None:
    if not data:
        return "Missing or unreadable JSON report."
    schema = data.get("schema")
    if schema not in (REPORT_SCHEMA, LEGACY_SCHEMA):
        return f"Unsupported report format {schema!r}. Rebuild the engine."
    legacy = schema == LEGACY_SCHEMA
    sections = ("summary", "faults") if legacy else ("circuit", "faults", "atpg", "coverage")
    if any(not isinstance(data.get(key), dict) for key in sections):
        return "Missing report sections."
    source = report_summary(data).get("circuit")
    rows = data.get("fault_results" if legacy else "detection_table")
    vectors = data.get("patterns_after_compaction" if legacy else "vectors")
    if not isinstance(source, str) or not source or not isinstance(rows, list) or not isinstance(vectors, list):
        return "Missing circuit, detection table or vectors."
    metrics = report_metrics(data)
    counts = [metrics.get(k) for k in ("detected", "undetectable", "aborted")]
    if (any(type(n) is not int or n < 0 for n in counts)
            or sum(counts) != metrics.get("total") or len(rows) != sum(counts)):
        return "Inconsistent fault totals in the report."
    return None


@lru_cache(maxsize=512)
def report_record(path: Path, modified_ns: int, size: int) -> dict[str, Any] | None:
    # Cache only the header. Fetch vectors and individual faults when opened.
    data = json_load(path)
    if report_error(data):
        return None
    summary = report_summary(data)
    source = summary["circuit"].replace("\\", "/")
    return {
        "id": relative(path), "schema": data["schema"], "source": source,
        "circuit": Path(source).stem, "collapse": summary.get("collapse", "unknown"),
        "seed": summary.get("seed"), "metrics": report_metrics(data),
        "summary": {key: summary.get(key) for key in (
            "primary_inputs", "primary_outputs", "gates", "nets", "lines")},
        "modified": datetime.fromtimestamp(modified_ns / 1e9).astimezone().isoformat(),
        "bytes": size,
    }


def report_records() -> list[dict[str, Any]]:
    entries = []
    with REPORT_LOCK:
        for path in REPORT_ROOT.rglob("*.json"):
            stat = path.stat()
            record = report_record(path, stat.st_mtime_ns, stat.st_size)
            if record:
                entries.append((stat.st_mtime_ns, {**record, "text_available": path.with_suffix(".txt").is_file()}))
    entries.sort(key=lambda pair: pair[0], reverse=True)
    latest = {}
    for _, record in entries:
        latest.setdefault(record["source"], record)
    return list(latest.values())


def benchmark_list(records: list[dict[str, Any]] | None = None) -> list[dict[str, Any]]:
    if records is None:
        records = report_records()
    latest = {r["source"]: r for r in records}
    items = []
    for source_id, path in known_benchmarks().items():
        items.append({
            "id": source_id,
            "name": path.stem,
            "filename": path.name,
            "kind": "Custom circuit" if USER_BENCH_ROOT in path.parents else "ISCAS85 benchmark",
            "bytes": path.stat().st_size,
            "report": latest.get(source_id),
        })
    return sorted(items, key=lambda item: (item["kind"] != "ISCAS85 benchmark", item["name"].casefold()))


def compiler_path() -> str | None:
    return shutil.which("g++") or shutil.which("g++.exe")


def compile_target(source_files: list[str], target: Path, compiler: str) -> tuple[bool, str]:
    target.parent.mkdir(parents=True, exist_ok=True)
    temporary = target.with_name(target.stem + ".gui-build" + target.suffix)
    command = [compiler, "-std=c++17", "-O2", "-Wall", "-Wextra", "-Wpedantic", *INCLUDES,
               *source_files, "-o", str(temporary)]
    try:
        result = subprocess.run(command, cwd=ROOT, capture_output=True, text=True,
                                encoding="utf-8", errors="replace", timeout=300, check=False)
        output = (result.stdout + result.stderr).strip()
        if result.returncode != 0:
            temporary.unlink(missing_ok=True)
            return False, output or f"Compiler exited with status {result.returncode}."
        os.replace(temporary, target)
        return True, output or "Build completed without compiler warnings."
    except subprocess.TimeoutExpired:
        temporary.unlink(missing_ok=True)
        return False, "Build exceeded the five-minute limit."
    except OSError as error:
        temporary.unlink(missing_ok=True)
        return False, str(error)


def build_project() -> dict[str, Any]:
    with BUILD_LOCK:
        return compile_project()


def compile_project() -> dict[str, Any]:
    compiler = compiler_path()
    if not compiler:
        raise ApiError(503, "g++ was not found. Install a C++17 compiler, then retry Build engine.")
    cli_ok, cli_log = compile_target(CLI_SOURCES, CLI_EXE, compiler)
    if not cli_ok:
        raise ApiError(500, "FaTA-G engine build failed:\n" + cli_log[-8000:])
    parser_ok, parser_log = compile_target(
        ["tools/parser_only_main.cpp", "src/parser/parser.cpp", "src/circuit/circuit.cpp"],
        PARSER_EXE, compiler,
    )
    if not parser_ok:
        raise ApiError(500, "Parser inspector build failed:\n" + parser_log[-8000:])
    return {"engine": True, "parser": True, "compiler": compiler,
            "message": "FaTA-G engine and circuit inspector compiled successfully.",
            "compiler_output": (cli_log + "\n" + parser_log).strip()[-8000:]}


def ensure_binaries() -> None:
    # A pull can change the report schema while leaving an old executable in build/.
    with BUILD_LOCK:
        if CLI_EXE.is_file() and PARSER_EXE.is_file():
            built = CLI_EXE.stat().st_mtime_ns
            sources = [ROOT / path for path in CLI_SOURCES]
            sources.extend((ROOT / "src").rglob("*.hpp"))
            if all(path.stat().st_mtime_ns <= built for path in sources):
                return
        compile_project()


def parse_options(raw: Any) -> dict[str, Any]:
    if not isinstance(raw, dict):
        raw = {}

    def number(key: str, default: int, minimum: int, maximum: int) -> int:
        value = raw.get(key, default)
        if isinstance(value, bool):
            raise ApiError(400, f"{key} must be an integer.")
        try:
            parsed = int(value)
        except (TypeError, ValueError):
            raise ApiError(400, f"{key} must be an integer.")
        if str(value).strip() != str(parsed) or not minimum <= parsed <= maximum:
            raise ApiError(400, f"{key} must be between {minimum} and {maximum}.")
        return parsed

    collapse = raw.get("collapse", "structural")
    x_fill = raw.get("x_fill", "random")
    if collapse not in {"structural", "none"}:
        raise ApiError(400, "collapse must be structural or none.")
    if x_fill not in {"random", "zero"}:
        raise ApiError(400, "x_fill must be random or zero.")
    no_drop = raw.get("no_drop", False)
    if not isinstance(no_drop, bool):
        raise ApiError(400, "no_drop must be true or false.")
    return {
        "seed": number("seed", 1, 0, 4294967295),
        "collapse": collapse,
        "random_patterns": number("random_patterns", 256, 0, 1_000_000),
        "backtrack_limit": number("backtrack_limit", 1000, 0, 10_000_000),
        "time_limit": number("time_limit", 60, 0, 86400),
        "x_fill": x_fill,
        "no_drop": no_drop,
    }


def parse_circuit_summary(output: str) -> dict[str, Any]:
    labels = {
        "Primary inputs": "primary_inputs", "Primary outputs": "primary_outputs",
        "Gates": "gates", "Nets": "nets", "Lines": "lines",
        "Levels (max depth)": "levels",
    }
    result: dict[str, Any] = {}
    for line in output.splitlines():
        if " : " not in line:
            continue
        label, value = line.split(" : ", 1)
        if label in labels:
            try:
                result[labels[label]] = int(value)
            except ValueError:
                pass
        elif label == "Gate types":
            types = {}
            for entry in value.split():
                if ":" in entry:
                    gate, count = entry.split(":", 1)
                    try:
                        types[gate] = int(count)
                    except ValueError:
                        continue
            result["gate_types"] = types
    return result


def validate_circuit(source_id: str) -> dict[str, Any]:
    source = safe_benchmark(source_id)
    if not PARSER_EXE.is_file():
        ensure_binaries()
    try:
        result = subprocess.run([str(PARSER_EXE), str(source.relative_to(ROOT)), "--all-errors"],
                                cwd=ROOT, capture_output=True, text=True,
                                encoding="utf-8", errors="replace", timeout=30, check=False)
    except (OSError, subprocess.TimeoutExpired) as error:
        raise ApiError(500, f"Could not validate the circuit: {error}")
    message = (result.stderr.strip() or result.stdout.strip())
    return {"valid": result.returncode == 0, "exit_code": result.returncode,
            "circuit_id": source_id, "summary": parse_circuit_summary(result.stdout) if result.returncode == 0 else {},
            "diagnostics": message.splitlines()[:100]}


def append_log(job: dict[str, Any], line: str) -> None:
    with JOBS_LOCK:
        job["log"] = (job.get("log", "") + line)[-12000:]


def active_job() -> dict[str, Any] | None:
    with JOBS_LOCK:
        return next((job for job in JOBS.values() if job["status"] in {"queued", "running"}), None)


def publish_report(pending: Path, target: Path) -> None:
    """Publish JSON last and roll back the text if JSON replacement fails."""
    text = target.with_suffix(".txt")
    previous = pending.parent / "previous.txt"
    with REPORT_LOCK:
        if text.exists():
            shutil.copyfile(text, previous)
        pending.with_suffix(".txt").replace(text)
        try:
            pending.replace(target)
        except OSError:
            if previous.exists():
                previous.replace(text)
            else:
                text.unlink(missing_ok=True)
            raise
        report_record.cache_clear()


def run_one(job: dict[str, Any], source_id: str, index: int, total: int) -> dict[str, Any]:
    source = safe_benchmark(source_id)
    # Separate libraries so a user upload named c17.bench cannot replace ISCAS85 c17.
    output_dir = REPORT_ROOT / "benchmarks" / "iscas85" if source.parent == BENCH_ROOT else GUI_REPORT_ROOT
    output_dir.mkdir(parents=True, exist_ok=True)
    target = output_dir / f"{source.stem}.json"
    try:
        with tempfile.TemporaryDirectory(dir=output_dir, prefix=".pending-") as scratch:
            return run_staged(job, source, index, total, Path(scratch) / "result.pending", target)
    except OSError as error:
        return {"circuit": source.stem, "status": "failed", "error": str(error)}


def run_staged(job: dict[str, Any], source: Path, index: int, total: int,
               pending_path: Path, json_path: Path) -> dict[str, Any]:
    stem = source.stem
    text_path = pending_path.with_suffix(".txt")
    options = job["options"]
    command = [str(CLI_EXE), "--input", source.relative_to(ROOT).as_posix(),
               "--seed", str(options["seed"]), "--collapse", options["collapse"],
               "--random-patterns", str(options["random_patterns"]),
               "--backtrack-limit", str(options["backtrack_limit"]),
               "--time-limit", str(options["time_limit"]), "--x-fill", options["x_fill"],
               "--text", str(text_path), "--json", str(pending_path)]
    if options["no_drop"]:
        command.append("--no-drop")
    with JOBS_LOCK:
        job["current_circuit"] = source.stem
        job["progress"] = {"completed": index - 1, "total": total, "current": source.stem}
        job["status"] = "running"
        job["started_at"] = job.get("started_at") or datetime.now().astimezone().isoformat(timespec="seconds")
    append_log(job, f"\n[{index}/{total}] Running {source.stem} · {options['collapse']} collapse\n")
    append_log(job, "$ " + subprocess.list2cmdline(command) + "\n")
    try:
        process = subprocess.Popen(command, cwd=ROOT, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                   text=True, encoding="utf-8", errors="replace", bufsize=1)
    except OSError as error:
        return {"circuit": source.stem, "status": "failed", "error": str(error)}
    with JOBS_LOCK:
        job["process"] = process

    def consume_output() -> None:
        assert process.stdout is not None
        for line in process.stdout:
            append_log(job, line)

    reader = threading.Thread(target=consume_output, daemon=True)
    reader.start()
    deadline = time.monotonic() + max(60, options["time_limit"] + 180)
    external_timeout = False
    while process.poll() is None:
        if job["cancel_event"].is_set():
            process.terminate()
            try:
                process.wait(timeout=3)
            except subprocess.TimeoutExpired:
                process.kill()
            break
        if time.monotonic() > deadline:
            external_timeout = True
            process.kill()
            break
        time.sleep(0.1)
    return_code = process.wait()
    reader.join(timeout=2)
    with JOBS_LOCK:
        job["process"] = None
    if job["cancel_event"].is_set():
        return {"circuit": source.stem, "status": "cancelled"}
    if external_timeout:
        return {"circuit": source.stem, "status": "failed", "error": "The GUI safety timeout expired."}
    if return_code != 0:
        return {"circuit": source.stem, "status": "failed", "error": f"FaTA-G exited with code {return_code}."}
    data = json_load(pending_path)
    error = report_error(data)
    if not error and report_summary(data)["circuit"].replace("\\", "/") != relative(source):
        error = "The report belongs to a different circuit."
    if not error and (not text_path.is_file() or not text_path.stat().st_size):
        error = "The engine did not write the text report."
    if error:
        append_log(job, f"{stem}: {error}\n")
        return {"circuit": stem, "status": "failed", "error": error}
    # The catalog sees the new run only after both files are complete.
    with JOBS_LOCK:
        if job["cancel_event"].is_set():
            return {"circuit": stem, "status": "cancelled"}
        publish_report(pending_path, json_path)
    return {"circuit": source.stem, "status": "completed",
            "report_id": relative(json_path), "text_id": relative(json_path.with_suffix(".txt")),
            "metrics": report_metrics(data), "summary": report_summary(data)}


def run_job(job: dict[str, Any]) -> None:
    try:
        ensure_binaries()
        results = []
        for index, source_id in enumerate(job["circuit_ids"], 1):
            if job["cancel_event"].is_set():
                break
            result = run_one(job, source_id, index, len(job["circuit_ids"]))
            results.append(result)
            with JOBS_LOCK:
                job["results"] = results[:]
                job["progress"] = {"completed": index, "total": len(job["circuit_ids"]), "current": None}
        with JOBS_LOCK:
            if job["cancel_event"].is_set():
                job["status"] = "cancelled"
            elif any(item["status"] == "failed" for item in results):
                job["status"] = "completed_with_errors"
            else:
                job["status"] = "completed"
            job["finished_at"] = datetime.now().astimezone().isoformat(timespec="seconds")
            job["process"] = None
    except Exception as error:  # surfaced in the job console for local troubleshooting
        with JOBS_LOCK:
            job["status"] = "failed"
            job["error"] = str(error)
            job["finished_at"] = datetime.now().astimezone().isoformat(timespec="seconds")
            job["process"] = None
        append_log(job, f"\nERROR: {error}\n")


def public_job(job: dict[str, Any]) -> dict[str, Any]:
    with JOBS_LOCK:
        return {key: value for key, value in job.items() if key not in {"thread", "process", "cancel_event"}}


class Handler(BaseHTTPRequestHandler):
    server_version = "FaTA-G-GUI/1.0"

    def log_message(self, fmt: str, *args: Any) -> None:
        print(f"[gui] {self.address_string()} - {fmt % args}")

    def send_json(self, value: Any, status: int = 200) -> None:
        body = json.dumps(value, ensure_ascii=False).encode("utf-8")
        self.send_response(status)
        self.send_header("Content-Type", "application/json; charset=utf-8")
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Cache-Control", "no-store")
        self.send_header("X-Content-Type-Options", "nosniff")
        self.end_headers()
        self.wfile.write(body)

    def read_json(self) -> dict[str, Any]:
        try:
            size = int(self.headers.get("Content-Length", "0"))
        except ValueError:
            raise ApiError(400, "Invalid Content-Length header.")
        if size <= 0 or size > MAX_REQUEST:
            raise ApiError(413 if size > MAX_REQUEST else 400, "Request body is empty or exceeds 10 MB.")
        try:
            value = json.loads(self.rfile.read(size).decode("utf-8"))
        except (UnicodeError, json.JSONDecodeError):
            raise ApiError(400, "Request body must be valid UTF-8 JSON.")
        if not isinstance(value, dict):
            raise ApiError(400, "Request body must be a JSON object.")
        return value

    def do_GET(self) -> None:  # noqa: N802
        try:
            parsed = urlsplit(self.path)
            path = unquote(parsed.path)
            query = parse_qs(parsed.query)
            if path == "/api/health":
                self.send_json({"ok": True, "version": "1.0.0", "engine": CLI_EXE.is_file(),
                                "parser": PARSER_EXE.is_file(), "compiler": compiler_path() is not None,
                                "active_job": public_job(active_job()) if active_job() else None})
            elif path == "/api/overview":
                records = report_records()
                benchmarks = benchmark_list(records)
                totals = {"benchmarks": len([item for item in benchmarks if item["kind"] == "ISCAS85 benchmark"]),
                          "reports": len(records), "gates": 0, "detected": 0, "faults": 0,
                          "coverage_average": 0.0}
                coverage = []
                for item in benchmarks:
                    report = item["report"]
                    if not report:
                        continue
                    metrics = report["metrics"]
                    totals["gates"] += int(report["summary"].get("gates") or 0)
                    totals["detected"] += int(metrics.get("detected") or 0)
                    totals["faults"] += int(metrics.get("total") or 0)
                    try:
                        coverage.append(float(metrics.get("TC", "0%").rstrip("%")))
                    except (ValueError, AttributeError):
                        pass
                totals["coverage_average"] = round(sum(coverage) / len(coverage), 2) if coverage else 0
                self.send_json({"totals": totals, "benchmarks": benchmarks, "recent_reports": records[:8]})
            elif path == "/api/benchmarks":
                self.send_json({"benchmarks": benchmark_list()})
            elif path == "/api/reports":
                self.send_json({"reports": report_records()})
            elif path == "/api/report":
                report_id = query.get("id", [""])[0]
                target = (ROOT / report_id).resolve()
                if not target.is_relative_to(REPORT_ROOT.resolve()) or target.suffix.casefold() != ".json" or not target.is_file():
                    raise ApiError(404, "Report was not found.")
                with REPORT_LOCK:
                    data = json_load(target)
                    error = report_error(data)
                    if error:
                        raise ApiError(422, error)
                    text_path = target.with_suffix(".txt")
                    text = text_path.read_text(encoding="utf-8", errors="replace") if text_path.is_file() else ""
                self.send_json({"id": relative(target), "text_id": relative(text_path) if text_path.is_file() else None,
                                "name": target.stem, "data": data, "text": text})
            elif path == "/api/download":
                report_id = query.get("id", [""])[0]
                fmt = query.get("format", ["json"])[0]
                if fmt not in {"json", "text"}:
                    raise ApiError(400, "format must be json or text.")
                target = (ROOT / report_id).resolve()
                if not target.is_relative_to(REPORT_ROOT.resolve()) or target.suffix.casefold() != ".json":
                    raise ApiError(404, "Report was not found.")
                target = target if fmt == "json" else target.with_suffix(".txt")
                if not target.is_file():
                    raise ApiError(404, "Requested report file is unavailable.")
                with REPORT_LOCK:
                    body = target.read_bytes()
                self.send_response(200)
                self.send_header("Cache-Control", "no-store")
                self.send_header("Content-Type", "application/json; charset=utf-8" if fmt == "json" else "text/plain; charset=utf-8")
                self.send_header("Content-Disposition", f'attachment; filename="{target.name}"')
                self.send_header("Content-Length", str(len(body)))
                self.send_header("X-Content-Type-Options", "nosniff")
                self.end_headers()
                self.wfile.write(body)
            elif path == "/api/jobs":
                with JOBS_LOCK:
                    items = sorted(JOBS.values(), key=lambda job: job["created_at"], reverse=True)[:30]
                    self.send_json({"jobs": [public_job(job) for job in items]})
            elif path.startswith("/api/jobs/"):
                job_id = path.rsplit("/", 1)[-1]
                with JOBS_LOCK:
                    job = JOBS.get(job_id)
                    if not job:
                        raise ApiError(404, "Analysis job was not found.")
                    self.send_json(public_job(job))
            elif path == "/" or path in {"/index.html", "/styles.css", "/app.js"}:
                target = GUI_ROOT / ("index.html" if path == "/" else path.lstrip("/"))
                if not target.is_file():
                    raise ApiError(404, "GUI asset was not found.")
                body = target.read_bytes()
                self.send_response(200)
                self.send_header("Content-Type", mimetypes.guess_type(target.name)[0] + ("; charset=utf-8" if target.suffix in {".html", ".css", ".js"} else ""))
                self.send_header("Content-Length", str(len(body)))
                self.send_header("Cache-Control", "no-cache")
                self.send_header("X-Content-Type-Options", "nosniff")
                self.end_headers()
                self.wfile.write(body)
            else:
                raise ApiError(404, "Endpoint was not found.")
        except ApiError as error:
            self.send_json({"error": str(error)}, error.status)
        except (OSError, ValueError) as error:
            self.send_json({"error": str(error)}, 500)

    def do_POST(self) -> None:  # noqa: N802
        try:
            path = unquote(urlsplit(self.path).path)
            if path == "/api/build":
                running = active_job()
                if running:
                    raise ApiError(409, "Wait for the active analysis to finish before rebuilding the engine.")
                self.send_json(build_project())
            elif path == "/api/validate":
                body = self.read_json()
                self.send_json(validate_circuit(str(body.get("circuit_id", ""))))
            elif path == "/api/upload":
                body = self.read_json()
                name = Path(str(body.get("filename", ""))).name
                content = body.get("content")
                if not name.lower().endswith(".bench") or not re.fullmatch(r"[A-Za-z0-9_. -]{1,120}\.bench", name, re.IGNORECASE):
                    raise ApiError(400, "Choose a .bench file with a simple filename (letters, numbers, spaces, dots, underscores, or hyphens).")
                if not isinstance(content, str) or not content.strip():
                    raise ApiError(400, "The uploaded BENCH file is empty.")
                USER_BENCH_ROOT.mkdir(parents=True, exist_ok=True)
                target = USER_BENCH_ROOT / name
                if target.exists():
                    target = USER_BENCH_ROOT / f"{Path(name).stem}-{uuid.uuid4().hex[:6]}.bench"
                try:
                    target.write_text(content, encoding="utf-8", newline="\n")
                except OSError as error:
                    raise ApiError(500, f"Could not save uploaded circuit: {error}")
                self.send_json({"circuit_id": relative(target), "name": target.stem,
                                "message": "Circuit added to the local library. Validate it before analysis."}, 201)
            elif path == "/api/run":
                body = self.read_json()
                source_ids = body.get("circuit_ids")
                if source_ids is None:
                    source_ids = [body.get("circuit_id", "")]
                if not isinstance(source_ids, list) or not source_ids or len(source_ids) > 30:
                    raise ApiError(400, "Choose between 1 and 30 circuits to analyze.")
                if len(set(map(str, source_ids))) != len(source_ids):
                    raise ApiError(400, "The circuit list contains duplicates.")
                source_ids = [str(value) for value in source_ids]
                for source_id in source_ids:
                    safe_benchmark(source_id)
                if active_job():
                    raise ApiError(409, "Another analysis is already running. Wait for it to finish or cancel it.")
                options = parse_options(body.get("options", {}))
                job_id = datetime.now().strftime("%Y%m%d-%H%M%S") + "-" + uuid.uuid4().hex[:8]
                job = {"id": job_id, "status": "queued", "kind": "batch" if len(source_ids) > 1 else "single",
                       "circuit_ids": source_ids, "options": options, "created_at": datetime.now().astimezone().isoformat(timespec="seconds"),
                       "started_at": None, "finished_at": None, "current_circuit": None,
                       "progress": {"completed": 0, "total": len(source_ids), "current": None},
                       "results": [], "log": "", "process": None, "cancel_event": threading.Event(), "thread": None}
                thread = threading.Thread(target=run_job, args=(job,), daemon=True, name=f"fata-g-{job_id}")
                job["thread"] = thread
                with JOBS_LOCK:
                    JOBS[job_id] = job
                thread.start()
                self.send_json({"job_id": job_id, "status": "queued"}, 202)
            elif path.startswith("/api/jobs/") and path.endswith("/cancel"):
                job_id = path.split("/")[-2]
                with JOBS_LOCK:
                    job = JOBS.get(job_id)
                    if not job:
                        raise ApiError(404, "Analysis job was not found.")
                    if job["status"] not in {"queued", "running"}:
                        raise ApiError(409, "This analysis is already finished.")
                    job["cancel_event"].set()
                    process = job.get("process")
                    if process and process.poll() is None:
                        process.terminate()
                self.send_json({"cancelled": True, "job_id": job_id})
            else:
                raise ApiError(404, "Endpoint was not found.")
        except ApiError as error:
            self.send_json({"error": str(error)}, error.status)
        except (OSError, ValueError, TypeError) as error:
            self.send_json({"error": str(error)}, 500)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--host", default="127.0.0.1", help="Local bind address (default: 127.0.0.1)")
    parser.add_argument("--port", type=int, default=8765, help="HTTP port (default: 8765; use 0 for an available port)")
    parser.add_argument("--no-browser", action="store_true", help="Do not open a browser automatically")
    args = parser.parse_args()
    if sys.version_info < (3, 10):
        parser.error("Python 3.10 or newer is required.")
    if args.host not in {"127.0.0.1", "localhost", "::1"}:
        parser.error("The GUI is designed to bind only to this computer. Use 127.0.0.1 or localhost.")
    server = ThreadingHTTPServer((args.host, args.port), Handler)
    server.daemon_threads = True
    address = f"http://127.0.0.1:{server.server_address[1]}"
    print(f"FaTA-G GUI is ready: {address}")
    print("Keep this terminal open while using the GUI. Press Ctrl+C to stop the local server.")
    if not args.no_browser:
        threading.Timer(0.8, lambda: webbrowser.open(address)).start()
    try:
        server.serve_forever(poll_interval=0.25)
    except KeyboardInterrupt:
        print("\nStopping FaTA-G GUI…")
    finally:
        for job in list(JOBS.values()):
            event = job.get("cancel_event")
            if event and job.get("status") in {"queued", "running"}:
                event.set()
                process = job.get("process")
                if process and process.poll() is None:
                    process.terminate()
        server.server_close()


if __name__ == "__main__":
    main()
