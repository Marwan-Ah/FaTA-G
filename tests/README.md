# FaTA-G Test Guide

This document describes how to compile and run each C++ module suite and the integrated CLI checks. Run every command from the repository root in PowerShell.

## Requirements

- C++17 compiler (`g++` in the examples)
- PowerShell for `main_cli_tests.ps1`
- The integrated CLI build instructions in the root [`README.md`](../README.md)

Create the output directory once:

```powershell
New-Item -ItemType Directory -Force build/bin | Out-Null
```

## Suite summary

| Suite | Assertions | Main coverage |
|---|---:|---|
| Parser | 39 | E01-E10 diagnostics, valid files, aliases, forward references, c17 |
| Circuit | 39 | Fanin/fanout pins, PO taps, repeated pins, topology, levels, counts |
| Simulation | 1,809 | Gate truth tables, 2/3/5-valued logic, c17 vectors, packed boundaries |
| Fault model | 49 | Stem/branch sites, stuck-at pairs, structural equivalence, c17 counts |
| Fault simulation | 158 | Fault injection, dropping, packed patterns, independent scalar oracle |
| ATPG | 228 | Detection, redundancy/abort distinction, determinism, X-fill, compaction |
| Report | 33 | Text values, JSON keys required by spec 8.4, escaping, coverage groups, accounting checks |
| **C++ total** | **2,355** | Seven independently compiled executables |
| CLI integration | Script checks | Help, exit codes, no partial reports, c17 report, default TC and AE targets |

The CLI integration checks are separate from the 2,355 C++ assertions.

## Build and run individual suites

Each command below compiles one test executable, then runs it. A nonzero compiler or test exit code indicates failure.

### Parser

Checks all E01-E10 diagnostics, valid netlists, aliases, forward references, parser error APIs, and c17 structure.

```powershell
g++ -std=c++17 -O2 -Wall -Wextra -Wpedantic -Isrc/parser -Isrc/circuit `
  tests/parser_tests.cpp src/parser/parser.cpp src/circuit/circuit.cpp `
  -o build/bin/parser_tests.exe
if ($LASTEXITCODE -ne 0) { throw 'Parser test build failed.' }
.\build\bin\parser_tests.exe
```

Expected summary: `Parser checks passed: 39`.

### Circuit

Checks pin-indexed fanin/fanout, primary-output taps, repeated pins, topological order, levels, branch counts, gate counts, and summary formatting.

```powershell
g++ -std=c++17 -O2 -Wall -Wextra -Wpedantic -Isrc/parser -Isrc/circuit `
  tests/circuit_tests.cpp src/parser/parser.cpp src/circuit/circuit.cpp `
  -o build/bin/circuit_tests.exe
if ($LASTEXITCODE -ne 0) { throw 'Circuit test build failed.' }
.\build\bin/circuit_tests.exe
```

Expected summary: `Circuit checks passed: 39`.

### Simulation

Checks packed binary gate truth tables, all 32 c17 input assignments, unknown-value propagation, all 125 combinations of three five-valued inputs for each applicable gate, D/DBar behavior, 64-bit boundaries, and input validation.

```powershell
g++ -std=c++17 -O2 -Wall -Wextra -Wpedantic -Isrc/parser -Isrc/circuit -Isrc/sim `
  tests/sim_tests.cpp src/sim/sim.cpp src/parser/parser.cpp src/circuit/circuit.cpp `
  -o build/bin/sim_tests.exe
if ($LASTEXITCODE -ne 0) { throw 'Simulation test build failed.' }
.\build\bin/sim_tests.exe
```

Expected summary: `Simulation checks passed: 1809`.

### Fault model

Checks stem and branch enumeration, PO taps, repeated sources, SA0/SA1 pairs, supported structural-equivalence rules, representatives, and c17 reference totals: 17 lines, 34 uncollapsed faults, and 22 collapsed faults.

```powershell
g++ -std=c++17 -O2 -Wall -Wextra -Wpedantic -Isrc/parser -Isrc/circuit -Isrc/faults `
  tests/faults_tests.cpp src/faults/faults.cpp src/parser/parser.cpp src/circuit/circuit.cpp `
  -o build/bin/faults_tests.exe
if ($LASTEXITCODE -ne 0) { throw 'Fault model test build failed.' }
.\build\bin/faults_tests.exe
```

Expected summary: `Fault model checks passed: 49`.

### Fault simulation

Checks stem, gate-branch, and PO-branch injection; gate kinds; the c17 34-fault detection table against an independent scalar oracle; 64-pattern batches; dropping/no-drop agreement; and invalid model inputs.

```powershell
g++ -std=c++17 -O2 -Wall -Wextra -Wpedantic -Isrc/parser -Isrc/circuit -Isrc/sim -Isrc/faults -Isrc/faultsim `
  tests/faultsim_tests.cpp src/faultsim/faultsim.cpp src/sim/sim.cpp src/faults/faults.cpp `
  src/parser/parser.cpp src/circuit/circuit.cpp `
  -o build/bin/faultsim_tests.exe
if ($LASTEXITCODE -ne 0) { throw 'Fault simulation test build failed.' }
.\build\bin/faultsim_tests.exe
```

Expected output includes `c17 detection table: detected=34, undetected=0` and `Fault simulation checks passed: 158`.

### ATPG

Checks one-bit recovery with a partial 64-bit word, a detectable AND circuit, redundant-fault proof versus an aborted search, c17 generation, seeded repeatability, X-fill validation, collateral detections, compaction, and final-vector verification through fault simulation.

```powershell
g++ -std=c++17 -O2 -Wall -Wextra -Wpedantic -Isrc/parser -Isrc/circuit -Isrc/sim -Isrc/faults -Isrc/faultsim -Isrc/atpg `
  tests/atpg_tests.cpp src/atpg/atpg.cpp src/faultsim/faultsim.cpp src/sim/sim.cpp `
  src/faults/faults.cpp src/parser/parser.cpp src/circuit/circuit.cpp `
  -o build/bin/atpg_tests.exe
if ($LASTEXITCODE -ne 0) { throw 'ATPG test build failed.' }
.\build\bin\atpg_tests.exe
```

Expected summary: `ATPG checks passed: 228`.

### Report

Checks metric formatting, the six spec 8.4 JSON keys (`circuit`, `faults`, `atpg`, `coverage`, `detection_table`, `vectors`) and their values, absence of the old v1 keys, JSON escaping, compacted-vector serialization, coverage grouped by driver and level, and rejection of inconsistent totals.

```powershell
g++ -std=c++17 -O2 -Wall -Wextra -Wpedantic -Isrc/parser -Isrc/circuit -Isrc/sim -Isrc/faults -Isrc/faultsim -Isrc/atpg -Isrc/report `
  tests/report_tests.cpp src/report/report.cpp src/atpg/atpg.cpp `
  src/faultsim/faultsim.cpp src/sim/sim.cpp src/faults/faults.cpp `
  src/parser/parser.cpp src/circuit/circuit.cpp `
  -o build/bin/report_tests.exe
if ($LASTEXITCODE -ne 0) { throw 'Report test build failed.' }
.\build\bin/report_tests.exe
```

Expected summary: `Report checks passed: 33`.

## CLI integration checks

Build `build/bin/fata-g.exe` using the root README, then run:

```powershell
.\tests\main_cli_tests.ps1
```

The script creates its own scratch directory under `tmp/cli-tests`. It checks:

1. `--help` succeeds.
2. Syntax, semantic, and missing-file errors return exit codes 2, 3, and 1.
3. A parse failure does not leave partial text or JSON reports.
4. c17 analysis returns all 34 uncollapsed faults as detected and writes both report formats; the compacted set has seven patterns.
5. With the CLI defaults, c432, c499, and c880 each reach at least 99% test coverage and 99% ATPG effectiveness before rounding.

## GUI and benchmark checks

Run `py -3 tests/gui_api_tests.py` to build the local engine and test the dashboard API. The benchmark test counts the individual fault statuses and checks both 99% targets using the GUI defaults (structural collapse, seed 1, 4,096 random patterns, 1,000 backtracks per fault, 60 seconds). Run `py -3 tests/check_c499.py` for independent replay of the current c499 vectors against all 998 physical faults. GUI tests use an isolated workspace and check repeat runs, cancellation and failed replacements.

## Latest verified result

All seven module suites passed, totaling 2,355 assertions. CLI integration passed. The integrated executable was also run across c17 and the seven included ISCAS85 circuits; detailed coverage and per-fault statuses are documented in [`reports/benchmarks/iscas85/README.md`](../reports/benchmarks/iscas85/README.md).
