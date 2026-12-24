# FaTA-G End-to-End ISCAS85 Results

- **Initial run:** 2026-12-17. **Regenerated with the JSON v2 schema:** 2026-12-24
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
| c499 | structural | 41/32 | 202 | 750/8/0 (758) | 98.94% | 100.00% | 100.00% |
| c880 | structural | 60/26 | 383 | 942/0/0 (942) | 100.00% | 100.00% | 100.00% |
| c1908 | structural | 33/25 | 880 | 1869/4/6 (1879) | 99.47% | 99.68% | 99.68% |
| c2670 | structural | 233/140 | 1269 | 2590/3/154 (2747) | 94.28% | 94.39% | 94.39% |
| c6288 | structural | 32/32 | 2416 | 7710/31/3 (7744) | 99.56% | 99.96% | 99.96% |
| c7552 | structural | 207/108 | 3513 | 7187/2/361 (7550) | 95.19% | 95.22% | 95.22% |

## c499 Coverage Improvement

With seed 12, 4,096 random patterns, 10,000 backtracks per fault and 120 seconds, the original structural run detected 750 faults and aborted eight. The updated search proves those eight SA1 branches unobservable. The 53 compacted vectors detect all 750 testable representatives. FC is 750/758 (98.94%), TC is 750/(758−8) (100%), and AE is (750+8)/758 (100%).

For example, detecting SA1 on N354 → N597 pin 1 requires N354=0 and the three other AND inputs to be 1. The inverters imply N367=N380=N393=0. Every path from N597 through N602 to a correction output then passes through an AND with one of those four zero inputs. The same masking applies to the other seven branches. The proof in ATPG checks the netlist topology and necessary gate values for each branch.

Run `py -3 tests/check_c499.py` to independently verify both saved c499 reports. The replay checked each first detecting vector and compared all 32 correction signals for all 256 assignments of the eight syndrome inputs, separately for each of the eight redundant branches. The output XOR gates receive the same primary data in both simulations. The structural runs with seeds 1, 7 and 12 all produced 750/8/0. With the random phase disabled and seed 12, the guided search also reached 750/8/0 with 57 compacted vectors.

## Verification

- Seven C++ module suites passed: **2,355 assertions** across parser, circuit, simulation, fault model, fault simulation, ATPG, and report.
- CLI integration passed: help, syntax/semantic/I/O exit codes, no partial outputs after parse errors, and c17 text/JSON generation.
- The end-to-end run created a complete text and JSON report for each circuit. c17 detected all 34 uncollapsed faults and compacted eight candidate vectors to seven.
- c2670 and c7552 reached the configured 120-second ATPG budget; c6288 finished in 77 s with its remaining faults at the per-fault backtrack cap. Their unresolved faults remain explicitly classified as `ABORTED`; they are not counted as detected.

## Remaining Work

c2670 has 3 faults classified undetectable and 154 aborted; a reference comparison is still needed for the required redundancy assessment. c6288 has 31 undetectable and 3 aborted. c7552 has 2 undetectable and 361 aborted. These large-circuit results are measured baselines, not complete coverage claims. `ABORTED` may be caused by the per-fault backtrack cap or global wall-clock deadline. Per-circuit reports contain the full pattern and fault-status details. The JSON records the configured budgets and the CPU time of the run (`atpg.cpu_time_s`).

## Report file guide

- `<circuit>.txt` is the human-readable summary and includes the compacted PI vectors and coverage grouped by driver and level.
- `<circuit>.json` is the machine-readable companion (schema `FaTA-G-report-v2`). Its top-level keys `circuit`, `faults`, `atpg`, `coverage`, `detection_table` and `vectors` mirror sections 1 to 5 and Appendix A of the text report, as required by section 8.4 of the specification.
- `c499.txt` and `c499.json` contain the structural run. The uncollapsed result (990 detected, eight undetectable, zero aborted, 99.20% FC and 100% TC) is in `c499-nocollapse.txt` and `c499-nocollapse.json`.
- c17 uses no collapsing and is included as a golden regression case.

## Reproduction

From the repository root, the selected c499 run can be reproduced with:

```powershell
.\build\bin\fata-g.exe --input benchmarks/iscas85/c499.bench --collapse structural --random-patterns 4096 --backtrack-limit 10000 --time-limit 120 --seed 12 --x-fill random --text reports/benchmarks/iscas85/c499.txt --json reports/benchmarks/iscas85/c499.json
```

The seven module-test build commands and suite descriptions are in `tests/README.md`. The executable was built using C++17 with `-O2 -Wall -Wextra -Wpedantic`.
