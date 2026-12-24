# FaTA-G

FaTA-G (Fault Analysis and Test Pattern Generation) is a C++17 command-line tool for analyzing combinational gate-level circuits in ISCAS BENCH format. It parses and validates a netlist, builds a circuit graph, simulates logic, models and simulates single stuck-at faults, generates test patterns, compacts them, and writes text and JSON reports.

## Project at a glance

- **Course:** CSE324 (UG2023), Algorithms for Electronic Design Automation
- **Language:** C++17
- **Supported gate primitives:** AND, OR, NOT, NAND, NOR, XOR, XNOR, and BUFF
- **Fault model:** single stuck-at-0 and stuck-at-1 faults on modeled stems, branches, and primary-output branches
- **Included circuits:** c17, c432, c499, c880, c1908, c2670, c6288, and c7552
- **Regression status:** seven C++ test suites pass 2,355 assertions; CLI integration checks pass

FaTA-G targets combinational circuits. Sequential elements such as DFFs are rejected by the parser.

## Repository layout

| Path | Contents |
|---|---|
| `src/parser/` | BENCH syntax and semantic validation |
| `src/circuit/` | Circuit graph, topology, connectivity, and structural metrics |
| `src/sim/` | Packed two-, three-, and five-valued logic simulation |
| `src/faults/` | Stem/branch fault enumeration and structural collapsing |
| `src/faultsim/` | Fault injection, output comparison, and fault dropping |
| `src/atpg/` | Seeded random patterns, guided PI search, validation, and compaction |
| `src/report/` | Consistent text and JSON reports |
| `src/main/` | Integrated CLI and pipeline orchestration |
| `tests/` | Module regression tests and CLI integration script |
| `benchmarks/iscas85/` | BENCH inputs, preserved upstream Verilog, and conversion notes |
| `reports/benchmarks/iscas85/` | Per-circuit TXT/JSON results and coverage summary |
| `docs/project-report/` | English course report source, PDF, and figures |
| `tools/` | Verilog-to-BENCH converter, GUI launcher, and optional module-report generator |
| `gui/` | Local browser dashboard and Python standard-library API server |

## Prerequisites

- A C++17 compiler. The commands below use `g++` (MinGW-w64 on Windows).
- PowerShell for the documented Windows commands and CLI integration script.
- Python 3.10 or newer for the local GUI server and optional converter/PDF utility.

## Web GUI

**Reports** keeps one TXT and JSON pair per circuit. Each successful analysis replaces both files and refreshes the dashboard as soon as the circuit finishes. Failed or cancelled runs preserve the last successful result. Download a copy before rerunning if you need to compare settings.

After updating the repository, restart the Python GUI server once to load any server changes. At the next analysis it checks the C++ sources and headers and rebuilds an outdated engine. If an executable was copied in with a newer timestamp, use **Build engine** to force a rebuild.

The project includes a local dashboard for circuit inspection, input validation, single or batch analysis, and interactive TXT/JSON report review. The GUI uses only Python's standard library and runs on `127.0.0.1`; no cloud service or JavaScript package installation is required.

Start it from PowerShell:

```powershell
.\tools\run_gui.ps1
```

The script opens `http://127.0.0.1:8765` in your browser. Keep the PowerShell window open while using the dashboard and press **Ctrl+C** there to stop it. The dashboard can build or refresh both C++ executables with the **Build engine** button. It can validate and analyze the eight included ISCAS85 benchmarks, accept custom `.bench` files, run a configurable batch, monitor/cancel a run, inspect fault statuses and compacted patterns, and download text and JSON reports. Built-in circuits update their tracked files in `reports/benchmarks/iscas85/`. Uploaded circuits use `benchmarks/user-circuits/` and save reports in `reports/gui-runs/`. Git ignores these two local directories.

For troubleshooting and API details, see [`gui/README.md`](gui/README.md).

## Build

Run from the repository root in PowerShell:

```powershell
New-Item -ItemType Directory -Force build/bin | Out-Null
$sources = @(
  'src/main/main.cpp',
  'src/report/report.cpp',
  'src/atpg/atpg.cpp',
  'src/faultsim/faultsim.cpp',
  'src/sim/sim.cpp',
  'src/faults/faults.cpp',
  'src/parser/parser.cpp',
  'src/circuit/circuit.cpp'
)
$includes = @(
  '-Isrc/parser', '-Isrc/circuit', '-Isrc/sim', '-Isrc/faults',
  '-Isrc/faultsim', '-Isrc/atpg', '-Isrc/report', '-Isrc/main'
)
g++ -std=c++17 -O2 -Wall -Wextra -Wpedantic @includes @sources -o build/bin/fata-g.exe
if ($LASTEXITCODE -ne 0) { throw 'FaTA-G build failed.' }
```

Confirm available options:

```powershell
.\build\bin\fata-g.exe --help
```

## Run the analysis

Run a deterministic, no-collapse c17 analysis and save both report formats:

```powershell
New-Item -ItemType Directory -Force tmp | Out-Null
.\build\bin\fata-g.exe `
  --input benchmarks/iscas85/c17.bench `
  --seed 7 --collapse none --random-patterns 0 `
  --backtrack-limit 5000 --x-fill zero `
  --text tmp/c17.txt --json tmp/c17.json
```

The integrated pipeline is:

1. Parse the BENCH file and report syntax or semantic errors.
2. Construct the circuit graph, topological order, levels, and fanout indexes.
3. Simulate logic and build the selected stuck-at fault set.
4. Generate patterns, fault-simulate and validate them, then compact the set.
5. Check report accounting and write text and JSON output.

Text and JSON reports default to `<input>.report.txt` and `<input>.report.json`. Set `--text` and `--json` to choose other paths. Syntax errors return exit code 2, semantic errors return 3, and usage or input/output errors return 1.

## CLI options

| Option | Default | Description |
|---|---:|---|
| `--input PATH` | Required | Input BENCH netlist |
| `--seed N` | `1` | Seed for repeatable random pattern generation |
| `--collapse MODE` | `structural` | Use `structural` equivalence collapsing or `none` |
| `--random-patterns N` | `256` | Random phase pattern budget |
| `--backtrack-limit N` | `1000` | Per-fault guided-search limit |
| `--time-limit N` | `60` seconds | ATPG wall-clock limit; accepted range is 0 through 86400 |
| `--x-fill MODE` | `random` | Complete unspecified PI values with `random` or `zero` |
| `--no-drop` | Off | Keep simulating faults already detected by a pattern |
| `--text PATH` | Beside input | Text report destination |
| `--json PATH` | Beside input | JSON report destination |
| `--all-errors` | Off | Print every parser diagnostic |
| `--help` | Off | Print usage information |

If guided search exhausts a positive backtrack budget, the engine tries flipping one primary input at a time in up to 256 previously generated random patterns. This deterministic step uses at most 256 packed simulation words per unresolved fault and skips circuits too wide for one complete sweep. Only verified detections enter the test set. A failed sweep leaves the fault aborted.

The time budget covers random ATPG, guided search, one-bit trials, vector verification, and compaction; parsing and final report serialization are outside the budget. If the limit expires, unresolved faults remain `ABORTED`. An `ABORTED` fault is not considered detected or proven undetectable. When a search exhausts the supported search space, the fault may be classified `UNDETECTABLE`.

Coverage metrics are computed as `FC = D/T`, `TC = D/(T-U)`, and `AE = (D+U)/T`, where D is detected, U is undetectable, and T is the evaluated fault count. The text report includes the local run date; the JSON report (`schema` `FaTA-G-report-v2`) mirrors the text report under the keys `circuit`, `faults`, `atpg`, `coverage`, `detection_table` and `vectors`, as required by section 8.4 of the specification.

## Build and run the tests

The seven C++ module suites cover 2,355 assertions. Build commands, test scope, and expected results are documented in [`tests/README.md`](tests/README.md). After building the integrated CLI, run its end-to-end checks with:

```powershell
.\tests\main_cli_tests.ps1
```

## ISCAS85 benchmarks

The larger primitive-gate circuits were obtained from [LogikBench's ISCAS85 directory](https://github.com/zeroasiccorp/logikbench/tree/main/logikbench/benchmarks/iscas85). Their source Verilog is preserved under `benchmarks/iscas85/source/`, and the conversion process is documented in [`benchmarks/iscas85/README.md`](benchmarks/iscas85/README.md).

Test coverage measured on 2026-12-24 using the GUI defaults

| Circuit | Selected fault mode | D/U/A | TC |
|---|---|---:|---:|
| c17 | Structural | 22/0/0 of 22 | 100.00% |
| c432 | Structural | 520/0/4 of 524 | 99.24% |
| c499 | Structural | 750/8/0 of 758 | 100.00% |
| c880 | Structural | 942/0/0 of 942 | 100.00% |
| c1908 | Structural | 1,870/4/5 of 1,879 | 99.73% |
| c2670 | Structural | 2,615/8/124 of 2,747 | 95.47% |
| c6288 | Structural | 7,710/31/3 of 7,744 | 99.96% |
| c7552 | Structural | 7,217/2/331 of 7,550 | 95.61% |

c499 reached 100% test coverage in both modes. Eight unobservable SA1 branches account for the difference between test coverage and fault coverage (98.94% structural, 99.20% uncollapsed). c2670, c6288, and c7552 still have unresolved faults under the tested budgets. The full configuration, FC/TC/AE metrics, statuses, and reproduction command are in [`reports/benchmarks/iscas85/README.md`](reports/benchmarks/iscas85/README.md).

## Known limitations

- The supported netlist language is a combinational BENCH subset; sequential circuits are out of scope.
- ATPG uses seeded random patterns and PODEM-style guided PI search. More advanced observability and search heuristics remain future work.
- Larger circuits can reach a per-fault backtrack cap or the wall-clock limit. Their unresolved faults remain `ABORTED` and should not be reported as covered.
- c2670's redundancy classification still requires comparison against a trusted project reference.
- The JSON report records CPU time in `atpg.cpu_time_s`. Like the text report's date and CPU time, it is the only value that differs between runs with the same seed.
