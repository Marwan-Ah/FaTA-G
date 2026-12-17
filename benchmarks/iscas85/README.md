# ISCAS'85 benchmarks

The seven project-target circuits below were obtained from the ISCAS'85 directory in the user-supplied LogikBench repository:

https://github.com/zeroasiccorp/logikbench/tree/main/logikbench/benchmarks/iscas85

Upstream revision: `58539b81d9c622a6b55a4cabde5d6b1288b9fe1e`.

The upstream primitive-gate Verilog files are preserved unchanged in `source/`. Matching `.bench` files were derived with `tools/convert_iscas85_verilog.py`; the converter only translates module input/output declarations and primitive gate instances into BENCH declarations and gate expressions. It rejects other Verilog constructs instead of silently dropping them.

| Circuit | Inputs | Outputs | Primitive gates |
|---|---:|---:|---:|
| c432 | 36 | 7 | 160 |
| c499 | 41 | 32 | 202 |
| c880 | 60 | 26 | 383 |
| c1908 | 33 | 25 | 880 |
| c2670 | 233 | 140 | 1,269 |
| c6288 | 32 | 32 | 2,416 |
| c7552 | 207 | 108 | 3,513 |

Counts above come from the upstream Verilog headers and were checked against the converter's gate-instance counts. These circuits are considerably larger than c17. ATPG results and elapsed times must be reported separately; a time-limited run may leave faults `ABORTED` and does not establish the coverage target.
