"""Check the latest c499 report with a separate bit-parallel evaluator of its BENCH gates."""
from collections import defaultdict
from pathlib import Path
import json
import re

inputs, outputs, gates = [], [], {}
edges = defaultdict(list)
for line in Path("benchmarks/iscas85/c499.bench").read_text().splitlines():
    if line.startswith("INPUT("):
        inputs.append(line[6:-1])
    elif line.startswith("OUTPUT("):
        outputs.append(line[7:-1])
    elif "=" in line:
        net, op, *sources = re.findall(r"\w+", line)
        gates[net] = op, sources
        for pin, source in enumerate(sources):
            edges[source].append((net, pin))

# c499 defines all its gates in topological order, with no internal PO taps.
nets = inputs + list(gates)
sites = [(n, None, None) for n in nets]
sites.extend((n, gate, pin) for n in nets if len(edges[n]) > 1 for gate, pin in edges[n])
assert len(sites) == 499 and all(not edges[n] for n in outputs)


def simulate(initial, mask, fault=None):
    values = initial.copy()
    source, sink, pin, stuck = fault or (None, None, None, None)
    if source in values and sink is None:
        values[source] = stuck
    for net, (op, args) in gates.items():
        if net in initial or not all(x in values for x in args):
            continue
        bits = [values[x] for x in args]
        if net == sink:
            assert args[pin] == source
            bits[pin] = stuck
        if op == "NOT":
            result = mask ^ bits[0]
        else:
            result = bits[0]
            for value in bits[1:]:
                if op == "AND":
                    result &= value
                elif op == "OR":
                    result |= value
                elif op == "XOR":
                    result ^= value
                else:
                    raise ValueError(op)
        values[net] = stuck if net == source and sink is None else result
    return values


# Each output XORs one PI with a correction bit. The eight syndrome lines
# determine all correction bits. Checking all 256 assignments covers even
# syndrome combinations unreachable from the primary inputs.
syndrome = "N354 N367 N380 N393 N406 N419 N432 N445".split()
cut = {net: sum(((v >> i) & 1) << v for v in range(256)) for i, net in enumerate(syndrome)}
corrections = []
for po in outputs:
    op, (pi, bit) = gates[po]
    assert op == "XOR" and pi in inputs
    corrections.append(bit)
cut_mask = (1 << 256) - 1
good_cut = simulate(cut, cut_mask)

filename = Path("reports/benchmarks/iscas85/c499.json")
data = json.loads(filename.read_bytes())
total = {"none": 998, "equivalence": 758}[data["faults"]["collapsing_method"]]
patterns = [v["bits"] for v in data["vectors"]]
table = data["detection_table"]
assert len(table) == total == data["faults"]["evaluated_total"]
rows = {(r["line_id"], r["type"]): r for r in table}
assert len(rows) == total
assert all(len(p) == len(inputs) and set(p) <= {"0", "1"} for p in patterns)
mask = (1 << len(patterns)) - 1
packed = {pi: sum(int(p[i]) << j for j, p in enumerate(patterns)) for i, pi in enumerate(inputs)}
good = simulate(packed, mask)
proven = 0
# Replay the saved vectors against every physical fault, including any
# equivalent faults omitted from a structural report.
for line_id, (source, sink, pin) in enumerate(sites):
    for kind in ("SA0", "SA1"):
        row = rows.pop((line_id, kind), None)
        high = kind == "SA1"
        faulty = simulate(packed, mask, (source, sink, pin, mask if high else 0))
        hits = 0
        for po in outputs:
            hits |= good[po] ^ faulty[po]
        assert hits.bit_length() <= len(patterns)
        if hits:
            if row is not None:
                first = (hits & -hits).bit_length()
                assert row["status"] == "DETECTED" and row["detecting_vector"] == "v%03d" % first, row
        else:
            assert row and row["status"] == "UNDETECTABLE" and row["detecting_vector"] is None, row
            assert source in syndrome and sink in good_cut and high
            bad_cut = simulate(cut, cut_mask, (source, sink, pin, cut_mask))
            assert all(good_cut[n] == bad_cut[n] for n in corrections)
            proven += 1
assert not rows
assert proven == data["atpg"]["undetectable"] == 8
assert data["atpg"]["detected"] == total - proven
assert data["atpg"]["aborted"] == 0
assert data["coverage"]["TC"] == data["coverage"]["AE"] == "100.00%"
print(filename, 'checked', total, 'reported faults, 998 physical faults and 256 syndromes per redundant branch')
