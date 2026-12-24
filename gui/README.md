# FaTA-G Local GUI

The workbench is a browser interface backed by a small Python standard-library server. It runs only on `127.0.0.1` and controls the existing C++17 FaTA-G engine; it does not replace or modify the analysis algorithms.

## Start

From the repository root in PowerShell:

```powershell
.\tools\run_gui.ps1
```

Python 3.10 or newer is required. The default URL is `http://127.0.0.1:8765`. Keep the terminal open while using the GUI and press **Ctrl+C** in that terminal to stop the server. To use a different port or prevent automatic browser launch:

```powershell
.\tools\run_gui.ps1 -Port 8787
.\tools\run_gui.ps1 -NoBrowser
```

The interface checks for `g++`, `build/bin/fata-g.exe`, and `build/bin/fata-g-parse.exe`. Use **Build engine** in the sidebar to compile or refresh both executables. No Node packages, Python packages, or network connection are needed.

## Features

- Overview dashboard with the eight ISCAS85 benchmark baselines, coverage, fault totals, and recent reports.
- Circuit library with circuit dimensions, search, validation, and quick analysis actions.
- Upload of custom `.bench` netlists (10 MB limit) into the ignored local directory `benchmarks/user-circuits/`.
- Parser-only validation with syntax/semantic diagnostics and structural summary before ATPG.
- Single-circuit and sequential all-benchmark runs with configurable fault collapse, random pattern budget, backtrack cap, time budget, seed, X-fill, and fault dropping.
- Live job status, progress, captured engine output, sequential batch summaries, and cancellation.
- Report explorer with TXT/JSON downloads, FC/TC/AE counts, circuit dimensions, coverage by gate and level, compacted patterns, and paginated/filterable per-fault results.
- Each successful GUI run replaces one TXT/JSON pair for that circuit. ISCAS85 results update the tracked files in `reports/benchmarks/iscas85/`. Uploaded circuits use the Git-ignored `reports/gui-runs/` folder. A failed or cancelled analysis leaves the previous pair intact.

## Run the GUI integration tests

From the repository root:

```powershell
py -3 tests/gui_api_tests.py
```

The test runner copies the engine, benchmarks and reports into a temporary workspace so the tests preserve your results. It starts an isolated local server on an available port, compiles both C++ executables, exercises the dashboard and report API, validates valid and invalid netlists, executes a small batch, verifies the generated report pair, and checks cancellation and invalid settings.

## Local API

The HTML application uses these same-origin endpoints:

| Endpoint | Purpose |
|---|---|
| `GET /api/health` | Compiler, executable, and active-job status |
| `GET /api/overview` | Dashboard totals, benchmark baselines, recent results |
| `GET /api/benchmarks` | Included and locally uploaded BENCH files |
| `GET /api/reports` | Indexed JSON reports and matching TXT availability |
| `GET /api/report?id=...` | Full report data and human-readable text |
| `GET /api/download?id=...&format=text\|json` | Download a report file |
| `POST /api/build` | Compile analysis engine and parser inspector |
| `POST /api/validate` | Parse and structurally validate one known circuit |
| `POST /api/upload` | Save a local `.bench` circuit |
| `POST /api/run` | Start one or more sequential analysis runs |
| `GET /api/jobs` and `GET /api/jobs/<id>` | Inspect run and batch status |
| `POST /api/jobs/<id>/cancel` | Cancel an active run |

The server accepts only loopback bind addresses. Uploaded files and their reports stay in local directories ignored by Git.
