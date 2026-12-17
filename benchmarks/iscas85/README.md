# ISCAS85 Benchmarks

This directory contains the c17 regression circuit and seven larger ISCAS85 benchmarks used to exercise the complete FaTA-G pipeline.

## Source and conversion provenance

The seven large circuits originate from the [LogikBench ISCAS85 benchmark directory](https://github.com/zeroasiccorp/logikbench/tree/main/logikbench/benchmarks/iscas85), at upstream revision `58539b81d9c622a6b55a4cabde5d6b1288b9fe1e`.

- The original primitive-gate Verilog copies are preserved unchanged in [`source/`](source/).
- The converted BENCH netlists are stored beside this file.
- [`tools/convert_iscas85_verilog.py`](../../tools/convert_iscas85_verilog.py) converts module ports and primitive gate instances to BENCH declarations and assignments.
- The converter rejects unsupported Verilog constructs or expressions instead of silently omitting them.

The converter expects an upstream-style source directory containing `<circuit>/rtl/<circuit>.v`. To regenerate files from a local LogikBench checkout, run from the project root:

```powershell
py tools/convert_iscas85_verilog.py `
  path/to/logikbench/logikbench/benchmarks/iscas85 `
  benchmarks/iscas85 `
  c432 c499 c880 c1908 c2670 c6288 c7552
```

For example, if the repository is cloned into `tmp/logikbench`, use `tmp/logikbench/logikbench/benchmarks/iscas85` as the first argument.

## Circuit inventory

| Circuit | Primary inputs | Primary outputs | Primitive gates |
|---|---:|---:|---:|
| c17 | 5 | 2 | 6 |
| c432 | 36 | 7 | 160 |
| c499 | 41 | 32 | 202 |
| c880 | 60 | 26 | 383 |
| c1908 | 33 | 25 | 880 |
| c2670 | 233 | 140 | 1,269 |
| c6288 | 32 | 32 | 2,416 |
| c7552 | 207 | 108 | 3,513 |

The large-circuit counts were checked against the upstream Verilog declarations and primitive instance counts. All seven converted netlists were accepted by the FaTA-G parser and fault-model builder.

## Run a benchmark

Build the integrated executable using the instructions in the root [`README.md`](../../README.md), then run a circuit and save both report formats:

```powershell
New-Item -ItemType Directory -Force tmp | Out-Null
.\build\bin\fata-g.exe `
  --input benchmarks/iscas85/c432.bench `
  --collapse structural --random-patterns 4096 `
  --backtrack-limit 10000 --time-limit 120 --seed 11 `
  --text tmp/c432.txt --json tmp/c432.json
```

Coverage, run settings, and full per-circuit reports are maintained in [`reports/benchmarks/iscas85/README.md`](../../reports/benchmarks/iscas85/README.md). A time-limited run may contain `ABORTED` faults; these are unresolved and are not counted as detected.
