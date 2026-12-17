# Module tests

Run from the repository root in PowerShell. Create the executable folder once:

```powershell
New-Item -ItemType Directory -Force build/bin | Out-Null
```

From the repository root, build and run the parser checks with a C++17 compiler:

```powershell
g++ -std=c++17 -Wall -Wextra -Wpedantic -Isrc/parser -Isrc/circuit `
  tests/parser_tests.cpp src/parser/parser.cpp src/circuit/circuit.cpp `
  -o build/bin/parser_tests.exe
.\build\bin\parser_tests.exe
```

The suite covers all E01-E10 diagnostics, representative valid netlists,
forward references, name and gate aliases, error APIs, and the c17 counts and
logic depth. A successful run prints `Parser checks passed: ...`.

The Circuit model has separate direct checks for fanin/fanout pin mappings,
primary-output taps, repeated input pins, topological ordering, levels, branch
counts, gate-type counts, and summary formatting:

```powershell
g++ -std=c++17 -Wall -Wextra -Wpedantic -Isrc/parser -Isrc/circuit `
  tests/circuit_tests.cpp src/parser/parser.cpp src/circuit/circuit.cpp `
  -o build/bin/circuit_tests.exe
.\build\bin\circuit_tests.exe
```

A successful run prints `Circuit checks passed: ...`.

The simulator tests cover packed 0/1 truth tables for all gate kinds, all 32
c17 input combinations, 0/1/X propagation, all 125 combinations of three
five-valued inputs over every gate kind, 64-bit word boundaries, and input
validation. Five-state results are also cross-checked against 2-state c17,
including a multi-level D/DBar propagation case:

```powershell
g++ -std=c++17 -Wall -Wextra -Wpedantic -Isrc/parser -Isrc/circuit -Isrc/sim `
  tests/sim_tests.cpp src/sim/sim.cpp src/parser/parser.cpp src/circuit/circuit.cpp `
  -o build/bin/sim_tests.exe
.\build\bin\sim_tests.exe
```

A successful run prints `Simulation checks passed: 1809`.

The fault-model suite covers stem and branch line enumeration, PO taps,
repeated source pins, two stuck-at faults per line, supported structural
equivalence rules for each gate kind, collapse representatives, and the c17
reference totals (17 lines, 34 uncollapsed faults, 22 collapsed faults):

```powershell
g++ -std=c++17 -Wall -Wextra -Wpedantic -Isrc/parser -Isrc/circuit -Isrc/faults `
  tests/faults_tests.cpp src/faults/faults.cpp src/parser/parser.cpp src/circuit/circuit.cpp `
  -o build/bin/faults_tests.exe
.\build\bin\faults_tests.exe
```

A successful run prints `Fault model checks passed: ...`.

The fault-simulation suite covers stuck-at injection on stems, gate branches,
and PO branches; all gate kinds; c17's 34-fault detection table against an
independent scalar oracle; 64-pattern batches; fault dropping versus no-drop;
and invalid inputs/model entries:

```powershell
g++ -std=c++17 -Wall -Wextra -Wpedantic -Isrc/parser -Isrc/circuit -Isrc/sim -Isrc/faults -Isrc/faultsim `
  tests/faultsim_tests.cpp src/faultsim/faultsim.cpp src/sim/sim.cpp src/faults/faults.cpp `
  src/parser/parser.cpp src/circuit/circuit.cpp `
  -o build/bin/faultsim_tests.exe
.\build\bin\faultsim_tests.exe
```

A successful run prints the c17 table summary and
`Fault simulation checks passed: 158`.

The ATPG suite checks random/PODEM generation on small circuits, redundant
fault proof versus an exhausted search, ABORTED behavior at the backtrack
limit, deterministic c17 generation, X-fill validation, collateral fault
detection, compaction coverage, and final-vector verification through
fault simulation:

```powershell
g++ -std=c++17 -Wall -Wextra -Wpedantic -Isrc/parser -Isrc/circuit -Isrc/sim -Isrc/faults -Isrc/faultsim -Isrc/atpg `
  tests/atpg_tests.cpp src/atpg/atpg.cpp src/faultsim/faultsim.cpp src/sim/sim.cpp `
  src/faults/faults.cpp src/parser/parser.cpp src/circuit/circuit.cpp `
  -o build/bin/atpg_tests.exe
.\build\bin\atpg_tests.exe
```

A successful run prints `ATPG checks passed: ...`.

The report tests check metric formatting, JSON escaping, compacted pattern
serialization, driver-type/level coverage grouping, and rejection of
inconsistent report data:

```powershell
g++ -std=c++17 -Wall -Wextra -Wpedantic -Isrc/parser -Isrc/circuit -Isrc/sim -Isrc/faults -Isrc/faultsim -Isrc/atpg -Isrc/report `
  tests/report_tests.cpp src/report/report.cpp src/atpg/atpg.cpp `
  src/faultsim/faultsim.cpp src/sim/sim.cpp src/faults/faults.cpp `
  src/parser/parser.cpp src/circuit/circuit.cpp `
  -o build/bin/report_tests.exe
.\build\bin\report_tests.exe
```

A successful run prints `Report checks passed: 9`. Build and run the full CLI
using the command documented in the root README; a successful c17 run writes
both a `.report.txt` file and a `.report.json` file.

The CLI integration checks (run after building `build/bin/fata-g.exe`) are:

```powershell
.\tests\main_cli_tests.ps1
```

They check `--help`, syntax/semantic/I/O exit codes, that parse failures do not leave reports, and the c17 text/JSON totals.
The script creates `tmp/cli-tests` before writing its scratch inputs and reports. The latest verified run passed all checks.
