# FaTA-G End-to-End ISCAS85 Results

- **Initial run:** 2026-12-17. **Regenerated with the JSON v2 schema:** 2026-12-24
- **Benchmark source:** [LogikBench ISCAS85](https://github.com/zeroasiccorp/logikbench/tree/main/logikbench/benchmarks/iscas85)
- **Upstream revision:** `58539b81d9c622a6b55a4cabde5d6b1288b9fe1e`

The seven requested ISCAS85 Verilog circuits are preserved unchanged under `benchmarks/iscas85/source/` and converted into BENCH format by `tools/convert_iscas85_verilog.py`. Parser and fault-model creation succeeded for all seven. The integrated FaTA-G executable then ran through parsing, circuit construction, fault modeling, simulation, ATPG, and report generation on all eight included circuits (including c17).

## Results on 2026-12-24

The table records the GUI defaults used on this date. Each new successful GUI run replaces the corresponding TXT and JSON files, so their current values may differ from this snapshot.

`D/U/A` means detected / classified undetectable / aborted. Every generated JSON report passed the accounting check `D + U + A = total`.

The table reports FC, TC, and AE as computed by the report module: `FC = D/T`, `TC = D/(T-U)`, and `AE = (D+U)/T`. A high percentage does not imply that every evaluated fault was detected; check the D/U/A columns as well.

| Circuit | Collapse | PI/PO | Gates | D/U/A (total) | FC | TC | AE |
|---|---|---:|---:|---:|---:|---:|---:|
| c17 | structural | 5/2 | 6 | 22/0/0 (22) | 100.00% | 100.00% | 100.00% |
| c432 | structural | 36/7 | 160 | 520/0/4 (524) | 99.24% | 99.24% | 99.24% |
| c499 | structural | 41/32 | 202 | 750/8/0 (758) | 98.94% | 100.00% | 100.00% |
| c880 | structural | 60/26 | 383 | 942/0/0 (942) | 100.00% | 100.00% | 100.00% |
| c1908 | structural | 33/25 | 880 | 1870/4/5 (1879) | 99.52% | 99.73% | 99.73% |
| c2670 | structural | 233/140 | 1269 | 2615/8/124 (2747) | 95.19% | 95.47% | 95.49% |
| c6288 | structural | 32/32 | 2416 | 7710/31/3 (7744) | 99.56% | 99.96% | 99.96% |
| c7552 | structural | 207/108 | 3513 | 7217/2/331 (7550) | 95.59% | 95.61% | 95.62% |

## c499 Coverage Improvement

With seed 12, 4,096 random patterns, 10,000 backtracks per fault and 120 seconds, the original structural run detected 750 faults and aborted eight. The updated search proves those eight SA1 branches unobservable. The 53 compacted vectors detect all 750 testable representatives. FC is 750/758 (98.94%), TC is 750/(758−8) (100%), and AE is (750+8)/758 (100%).

For example, detecting SA1 on N354 → N597 pin 1 requires N354=0 and the three other AND inputs to be 1. The inverters imply N367=N380=N393=0. Every path from N597 through N602 to a correction output then passes through an AND with one of those four zero inputs. The same masking applies to the other seven branches. The proof in ATPG checks the netlist topology and necessary gate values for each branch.

Run `py -3 tests/check_c499.py` to verify the latest c499 vectors against all 998 physical faults. The replay checked each first detecting vector and compared all 32 correction signals for all 256 assignments of the eight syndrome inputs, separately for each of the eight redundant branches. The output XOR gates receive the same primary data in both simulations. The structural runs with seeds 1, 7 and 12 all produced 750/8/0. With the random phase disabled and seed 12, the guided search also reached 750/8/0 with 57 compacted vectors.

## Verification

- Seven C++ module suites passed: **2,355 assertions** across parser, circuit, simulation, fault model, fault simulation, ATPG, and report.
- CLI integration passed: help, syntax/semantic/I/O exit codes, no partial outputs after parse errors, and c17 text/JSON generation.
- The c17 structural run detected all 22 evaluated faults and compacted 32 candidate vectors to six.
- Unresolved faults remain classified as `ABORTED`. The search may reach either the per-fault cap or the overall time limit.

## Report files

The GUI stores the latest successful result in `<circuit>.txt` and `<circuit>.json`. Both files change when you rerun that circuit, even if you select another collapse mode. Each v2 JSON report includes `circuit`, `faults`, `atpg`, `coverage`, `detection_table` and `vectors`.

## Reproduction

From the repository root, the selected c499 run can be reproduced with:

```powershell
.\build\bin\fata-g.exe --input benchmarks/iscas85/c499.bench --collapse structural --random-patterns 4096 --backtrack-limit 1000 --time-limit 60 --seed 1 --x-fill random --text reports/benchmarks/iscas85/c499.txt --json reports/benchmarks/iscas85/c499.json
```

The seven module-test build commands and suite descriptions are in `tests/README.md`. The executable was built using C++17 with `-O2 -Wall -Wextra -Wpedantic`.
