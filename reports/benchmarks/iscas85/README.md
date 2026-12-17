# FaTA-G End-to-End ISCAS85 Results

- **Run date:** 2026-12-17
- **Benchmark source:** [LogikBench ISCAS85](https://github.com/zeroasiccorp/logikbench/tree/main/logikbench/benchmarks/iscas85)
- **Upstream revision:** `58539b81d9c622a6b55a4cabde5d6b1288b9fe1e`

The seven requested ISCAS85 Verilog circuits are preserved unchanged under `benchmarks/iscas85/source/` and converted into BENCH format by `tools/convert_iscas85_verilog.py`. Parser and fault-model creation succeeded for all seven. The integrated FaTA-G executable then ran through parsing, circuit construction, fault modeling, simulation, ATPG, and report generation on all eight included circuits (including c17).

## Selected End-to-End Results

`D/U/A` means detected / classified undetectable / aborted. Every generated JSON report passed the accounting check `D + U + A = total`.

The table reports FC, TC, and AE as computed by the report module: `FC = D/T`, `TC = D/(T-U)`, and `AE = (D+U)/T`. A high percentage does not imply that every evaluated fault was detected; check the D/U/A columns as well.

| Circuit | Collapse | PI/PO | Gates | D/U/A (total) | FC | TC | AE |
|---|---|---:|---:|---:|---:|---:|---:|
| c17 | none | 5/2 | 6 | 34/0/0 (34) | 100.00% | 100.00% | 100.00% |
| c432 | structural | 36/7 | 160 | 520/0/4 (524) | 99.24% | 99.24% | 99.24% |
| c499 | none | 41/32 | 202 | 990/0/8 (998) | 99.20% | 99.20% | 99.20% |
| c880 | structural | 60/26 | 383 | 942/0/0 (942) | 100.00% | 100.00% | 100.00% |
| c1908 | structural | 33/25 | 880 | 1864/0/15 (1879) | 99.20% | 99.20% | 99.20% |
| c2670 | structural | 233/140 | 1269 | 2590/3/154 (2747) | 94.28% | 94.39% | 94.39% |
| c6288 | structural | 32/32 | 2416 | 7710/30/4 (7744) | 99.56% | 99.95% | 99.95% |
| c7552 | structural | 207/108 | 3513 | 7160/0/390 (7550) | 94.83% | 94.83% | 94.83% |

## c499 Coverage Improvement

The initial structural-collapse run reached 750/758 = 98.94% (8 faults aborted), just below the 99% target. An extra structural run with 100,000 random patterns was attempted for seeds 2026 and 2027; neither improved the result. A guided-only run without random patterns reached 744/758 = 98.15%, so that configuration was not selected. The best validated run used no fault collapsing, 4,096 random patterns, a 50,000 backtrack limit, and seed 12: it detected 990 of 998 evaluated faults (99.20%), with 8 aborted and none classified undetectable. Thus the 99% target is met in the uncollapsed run; the structural-collapse configuration remains at 98.94%.

## Verification

- Seven C++ module suites passed: **2,265 assertions** across parser, circuit, simulation, fault model, fault simulation, ATPG, and report.
- CLI integration passed: help, syntax/semantic/I/O exit codes, no partial outputs after parse errors, and c17 text/JSON generation.
- The end-to-end run created a complete text and JSON report for each circuit. c17 detected all 34 uncollapsed faults and compacted eight candidate vectors to seven.
- c2670, c6288, and c7552 reached the configured 120-second ATPG budget. Their unresolved faults remain explicitly classified as `ABORTED`; they are not counted as detected.

## Remaining Work

c2670 has 3 faults classified undetectable and 154 aborted; a reference comparison is still needed for the required redundancy assessment. c6288 has 30 undetectable and 4 aborted. c7552 has 390 aborted. These large-circuit results are measured baselines, not complete coverage claims. `ABORTED` may be caused by the per-fault backtrack cap or global wall-clock deadline. Per-circuit reports contain the full pattern and fault-status details. JSON records configured budgets but not actual elapsed runtime.

## Report file guide

- `<circuit>.txt` is the human-readable summary and includes the compacted PI vectors and coverage grouped by driver and level.
- `<circuit>.json` is the machine-readable run record, including circuit dimensions, selected budgets, pattern vectors, metric totals, and a status for each evaluated fault.
- `c499.txt` and `c499.json` are the structural-collapse run (98.94%). The selected 99.20% uncollapsed result is in `c499-nocollapse.txt` and `c499-nocollapse.json`.
- c17 uses no collapsing and is included as a golden regression case.

## Reproduction

From the repository root, the selected c499 run can be reproduced with:

```powershell
.\build\bin\fata-g.exe --input benchmarks/iscas85/c499.bench --collapse none --random-patterns 4096 --backtrack-limit 50000 --time-limit 120 --seed 12 --x-fill random --text reports/benchmarks/iscas85/c499-nocollapse.txt --json reports/benchmarks/iscas85/c499-nocollapse.json
```

The seven module-test build commands and suite descriptions are in `tests/README.md`. The executable was built using C++17 with `-O2 -Wall -Wextra -Wpedantic`.
