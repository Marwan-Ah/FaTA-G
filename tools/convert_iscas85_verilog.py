#!/usr/bin/env python3
"""Convert the supplied primitive-gate ISCAS'85 Verilog to BENCH format."""

from __future__ import annotations

import argparse
import re
from pathlib import Path

GATE_NAMES = {
    "and": "AND",
    "or": "OR",
    "not": "NOT",
    "nand": "NAND",
    "nor": "NOR",
    "xor": "XOR",
    "xnor": "XNOR",
    "buf": "BUFF",
}


def names(declaration: str) -> list[str]:
    declaration = re.sub(r"\b(?:wire|reg|logic)\b", "", declaration, flags=re.I)
    result = [item.strip() for item in declaration.split(",") if item.strip()]
    if any(not re.fullmatch(r"[A-Za-z_$][\w$]*", item) for item in result):
        raise ValueError(f"unsupported port declaration: {declaration!r}")
    return result


def convert(source: Path, destination: Path) -> tuple[int, int, int]:
    text = source.read_text(encoding="utf-8")
    text = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
    text = re.sub(r"//[^\n]*", "", text)

    module = re.search(r"\bmodule\s+([A-Za-z_$][\w$]*)\s*\((.*?)\)\s*;", text, re.S)
    if not module:
        raise ValueError(f"{source}: no ANSI-style module header found")

    inputs = [n for decl in re.findall(r"\binput\s+(.*?);", text, re.S | re.I) for n in names(decl)]
    outputs = [n for decl in re.findall(r"\boutput\s+(.*?);", text, re.S | re.I) for n in names(decl)]
    if not inputs or not outputs:
        raise ValueError(f"{source}: missing input or output declarations")
    if len(set(inputs)) != len(inputs) or len(set(outputs)) != len(outputs):
        raise ValueError(f"{source}: duplicate port declaration")
    if set(inputs) & set(outputs):
        raise ValueError(f"{source}: a port is declared as both input and output")

    gate_re = re.compile(
        r"\b(and|or|not|nand|nor|xor|xnor|buf)\s+"
        r"[A-Za-z_$][\w$]*\s*\(([^()]*)\)\s*;",
        re.I | re.S,
    )
    gates: list[str] = []
    for match in gate_re.finditer(text):
        gate = GATE_NAMES[match.group(1).lower()]
        pins = [pin.strip() for pin in match.group(2).split(",")]
        if len(pins) < 2 or any(not pin for pin in pins):
            raise ValueError(f"{source}: malformed {gate} primitive instance")
        target, *fanins = pins
        if any(not re.fullmatch(r"[A-Za-z_$][\w$]*", pin) for pin in pins):
            raise ValueError(f"{source}: unsupported expression in {gate} instance")
        if gate in {"NOT", "BUFF"} and len(fanins) != 1:
            raise ValueError(f"{source}: {gate} must have one input")
        gates.append(f"{target} = {gate}({', '.join(fanins)})")

    residue = gate_re.sub("", text)
    residue = re.sub(r"\bmodule\s+[A-Za-z_$][\w$]*\s*\(.*?\)\s*;", "", residue, count=1, flags=re.S)
    residue = re.sub(r"\b(?:input|output|wire|reg|logic)\b.*?;", "", residue, flags=re.S | re.I)
    residue = re.sub(r"\bendmodule\b", "", residue, flags=re.I)
    if residue.strip():
        raise ValueError(f"{source}: unsupported Verilog remains after primitive conversion: {residue.strip()[:100]!r}")

    lines = [f"# Converted from {source.name}; primitive Boolean gates only."]
    lines.extend(f"INPUT({net})" for net in inputs)
    lines.extend(f"OUTPUT({net})" for net in outputs)
    lines.extend(gates)
    destination.parent.mkdir(parents=True, exist_ok=True)
    destination.write_text("\n".join(lines) + "\n", encoding="ascii")
    return len(inputs), len(outputs), len(gates)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source_root", type=Path, help="directory containing <name>/rtl/<name>.v")
    parser.add_argument("output_root", type=Path, help="directory for converted <name>.bench files")
    parser.add_argument("circuits", nargs="+", help="circuit names, for example c432 c499 c880")
    args = parser.parse_args()

    for name in args.circuits:
        src = args.source_root / name / "rtl" / f"{name}.v"
        dst = args.output_root / f"{name}.bench"
        inputs, outputs, gates = convert(src, dst)
        print(f"{name}: inputs={inputs} outputs={outputs} gates={gates} -> {dst}")


if __name__ == "__main__":
    main()
