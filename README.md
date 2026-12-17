# FaTA-G

Fault Analysis and Test Pattern Generation (FaTA-G) is a C++ tool for parsing combinational ISCAS bench netlists, simulating circuits, modeling and simulating stuck-at faults, generating test patterns, and writing text and JSON reports.

## Repository layout

- `src/`: implementation, grouped by module (`parser`, `circuit`, `sim`, `faults`, `faultsim`, `atpg`, `report`, `main`).
- `tests/`: module unit tests and CLI integration checks.
- `benchmarks/iscas85/`: c17 plus c432, c499, c880, c1908, c2670, c6288 and c7552 in BENCH format; original Verilog and conversion provenance are retained alongside them.
- `build/bin/`: compiled executables.
- `docs/project-report/`: the English course report source, PDF, and assets.
- `tools/`: optional parser-only command-line entry point.

## Build the integrated CLI

From the repository root in PowerShell:

```powershell
New-Item -ItemType Directory -Force build/bin | Out-Null
g++ -std=c++17 -Wall -Wextra -Wpedantic -Isrc/parser -Isrc/circuit -Isrc/sim -Isrc/faults -Isrc/faultsim -Isrc/atpg -Isrc/report -Isrc/main `
  src/main/main.cpp src/report/report.cpp src/atpg/atpg.cpp `
  src/faultsim/faultsim.cpp src/sim/sim.cpp src/faults/faults.cpp `
  src/parser/parser.cpp src/circuit/circuit.cpp `
  -o build/bin/fata-g.exe
```

Run deterministic c17 analysis:

```powershell
.\build\bin\fata-g.exe --input benchmarks/iscas85/c17.bench --seed 7 --collapse none `
  --random-patterns 0 --backtrack-limit 5000 --x-fill zero
```

ATPG uses a 60-second wall-clock budget by default. Set `--time-limit N` to
change the budget in seconds (0 requests immediate expiry; maximum 86400).
The budget covers the ATPG random phase, guided search, vector verification,
and compaction; parsing and final report serialization are outside the budget.
If it expires, unresolved faults remain `ABORTED`; they are never reported as
proven `UNDETECTABLE`. The CLI prints a warning and `AtpgResult` exposes
`time_limit_reached`. The text report includes a local `Date : YYYY-MM-DD`
line. Other report fields are deterministic for fixed inputs and seed when the
time limit is not reached.

By default, text and JSON reports are written next to the input. Use `--text` and `--json` to set explicit output paths. Run `--help` for options. Parser syntax errors return 2, semantic errors return 3, and usage or file errors return 1.

The CLI integrates all eight modules. The c17 and seven larger ISCAS85 benchmarks are included under `benchmarks/iscas85/`; their latest end-to-end coverage, fault status, run settings, and per-circuit reports are summarized in `reports/benchmarks/iscas85/README.md`. All seven module test suites (2,265 assertions) and the CLI integration checks have passed. Larger circuits can hit the per-fault backtrack limit or configured wall-clock budget; unresolved faults remain `ABORTED`.
