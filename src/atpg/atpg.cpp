#include "atpg.hpp"

#include <algorithm>
#include <functional>
#include <random>
#include <stdexcept>

namespace fatag {
namespace {

using Tri = Logic3;

Tri tri_not(Tri a) {
    if (a == Tri::X) return Tri::X;
    return a == Tri::Zero ? Tri::One : Tri::Zero;
}

Tri eval_gate(GateType type, const std::vector<Tri>& in) {
    switch (type) {
        case GateType::And:
        case GateType::Nand: {
            Tri v = Tri::One;
            for (Tri x : in) {
                if (x == Tri::Zero) { v = Tri::Zero; break; }
                if (x == Tri::X) v = Tri::X;
            }
            return type == GateType::Nand ? tri_not(v) : v;
        }
        case GateType::Or:
        case GateType::Nor: {
            Tri v = Tri::Zero;
            for (Tri x : in) {
                if (x == Tri::One) { v = Tri::One; break; }
                if (x == Tri::X) v = Tri::X;
            }
            return type == GateType::Nor ? tri_not(v) : v;
        }
        case GateType::Not: return tri_not(in.at(0));
        case GateType::Buff: return in.at(0);
        case GateType::Xor:
        case GateType::Xnor: {
            bool parity = false;
            for (Tri x : in) {
                if (x == Tri::X) return Tri::X;
                parity = parity != (x == Tri::One);
            }
            if (type == GateType::Xnor) parity = !parity;
            return parity ? Tri::One : Tri::Zero;
        }
        case GateType::Input: break;
    }
    throw std::logic_error("invalid gate type during ATPG implication");
}

struct Rails { std::vector<Tri> good, faulty; };

Rails imply(const Circuit& c, const FaultModel& model, const StuckAtFault& f,
            const std::vector<Tri>& assignment) {
    Rails r{std::vector<Tri>(static_cast<std::size_t>(c.num_nets()), Tri::X),
            std::vector<Tri>(static_cast<std::size_t>(c.num_nets()), Tri::X)};
    const FaultLine& line = model.lines.at(f.line_id);
    const Tri stuck = f.stuck == StuckValue::SA1 ? Tri::One : Tri::Zero;
    for (std::size_t pi = 0; pi < c.pis.size(); ++pi) {
        const int net = c.pis[pi];
        const Tri value = assignment[pi];
        r.good[static_cast<std::size_t>(net)] = value;
        r.faulty[static_cast<std::size_t>(net)] =
            line.kind == FaultLineKind::Stem && line.net_id == net ? stuck : value;
    }
    for (int net : c.topo) {
        if (c.gtype[static_cast<std::size_t>(net)] == GateType::Input) continue;
        std::vector<Tri> gi, fi;
        const auto& fanin = c.fanin[static_cast<std::size_t>(net)];
        gi.reserve(fanin.size()); fi.reserve(fanin.size());
        for (std::size_t pin = 0; pin < fanin.size(); ++pin) {
            const int source = fanin[pin];
            gi.push_back(r.good[static_cast<std::size_t>(source)]);
            fi.push_back(line.kind == FaultLineKind::GateBranch && line.sink_gate == net &&
                         line.input_pin == static_cast<int>(pin)
                         ? stuck : r.faulty[static_cast<std::size_t>(source)]);
        }
        Tri gv = eval_gate(c.gtype[static_cast<std::size_t>(net)], gi);
        Tri fv = eval_gate(c.gtype[static_cast<std::size_t>(net)], fi);
        if (line.kind == FaultLineKind::Stem && line.net_id == net) fv = stuck;
        r.good[static_cast<std::size_t>(net)] = gv;
        r.faulty[static_cast<std::size_t>(net)] = fv;
    }
    return r;
}

bool differs(Tri a, Tri b) {
    return a != Tri::X && b != Tri::X && a != b;
}

bool detected(const Circuit& c, const FaultLine& line, const Rails& r, StuckValue stuck) {
    for (int po : c.pos) {
        Tri fv = r.faulty[static_cast<std::size_t>(po)];
        if (line.kind == FaultLineKind::PrimaryOutputBranch && line.net_id == po)
            fv = stuck == StuckValue::SA1 ? Tri::One : Tri::Zero;
        if (differs(r.good[static_cast<std::size_t>(po)], fv)) return true;
    }
    return false;
}

bool gate_input_can_propagate(const Circuit& c, const Rails& r, int gate,
                              int effect_pin) {
    const GateType type = c.gtype[static_cast<std::size_t>(gate)];
    const auto& fanin = c.fanin[static_cast<std::size_t>(gate)];
    switch (type) {
        case GateType::And:
        case GateType::Nand:
            for (std::size_t pin = 0; pin < fanin.size(); ++pin)
                if (static_cast<int>(pin) != effect_pin &&
                    r.good[fanin[pin]] == Tri::Zero && r.faulty[fanin[pin]] == Tri::Zero)
                    return false;
            return true;
        case GateType::Or:
        case GateType::Nor:
            for (std::size_t pin = 0; pin < fanin.size(); ++pin)
                if (static_cast<int>(pin) != effect_pin &&
                    r.good[fanin[pin]] == Tri::One && r.faulty[fanin[pin]] == Tri::One)
                    return false;
            return true;
        case GateType::Not:
        case GateType::Buff:
        case GateType::Xor:
        case GateType::Xnor:
            return true;
        case GateType::Input:
            return false;
    }
    return false;
}

bool fault_effect_has_output_path(const Circuit& c, const FaultLine& line,
                                  const Rails& r) {
    if (line.kind == FaultLineKind::PrimaryOutputBranch) return true;

    std::vector<int> work;
    std::vector<char> seen(static_cast<std::size_t>(c.num_nets()), 0);
    if (line.kind == FaultLineKind::GateBranch) {
        const int sink = line.sink_gate;
        if (!gate_input_can_propagate(c, r, sink, line.input_pin)) return false;
        if (c.is_po[static_cast<std::size_t>(sink)]) return true;
        work.push_back(sink);
    } else {
        work.push_back(line.net_id);
    }

    for (std::size_t i = 0; i < work.size(); ++i) {
        const int net = work[i];
        if (c.is_po[static_cast<std::size_t>(net)]) return true;
        if (seen[static_cast<std::size_t>(net)]) continue;
        seen[static_cast<std::size_t>(net)] = 1;
        for (const auto& edge : c.fanout[static_cast<std::size_t>(net)]) {
            const int sink = edge.first;
            if (!gate_input_can_propagate(c, r, sink, edge.second)) continue;
            if (c.is_po[static_cast<std::size_t>(sink)]) return true;
            work.push_back(sink);
        }
    }
    return false;
}

// A branch can affect its receiving gate only if the source is activated
// and all other pins have non-controlling values. These upstream nets
// are unchanged by a fault confined to one pin in a combinational DAG.
bool branch_proven_masked(const Circuit& c, const FaultLine& line, StuckValue stuck) {
    if (line.kind != FaultLineKind::GateBranch) return false;
    const int sink = line.sink_gate;
    Tri side;
    switch (c.gtype[sink]) {
        case GateType::And:
        case GateType::Nand: side = Tri::One; break;
        case GateType::Or:
        case GateType::Nor: side = Tri::Zero; break;
        default: return false;
    }

    std::vector<Tri> required(c.names.size(), Tri::X);
    const auto& inputs = c.fanin[sink];
    for (std::size_t pin = 0; pin < inputs.size(); ++pin) {
        int net = inputs[pin];
        Tri value = side;
        if (static_cast<int>(pin) == line.input_pin)
            value = stuck == StuckValue::SA0 ? Tri::One : Tri::Zero;
        // Trace only exact unary implications. Conflicting requirements
        // mean the branch cannot even change the receiving gate's output.
        while (true) {
            if (required[net] != Tri::X) {
                if (required[net] != value) return true;
                break;
            }
            required[net] = value;
            const GateType type = c.gtype[net];
            if (type != GateType::Not && type != GateType::Buff) break;
            if (type == GateType::Not) value = tri_not(value);
            net = c.fanin[net].front();
        }
    }
    // Unknown side inputs always leave a potential path open.
    return !fault_effect_has_output_path(c, line, Rails{required, required});
}

bool impossible(const Circuit& c, const FaultLine& line, const Rails& r, StuckValue stuck) {
    bool output_unknown = false;
    for (int po : c.pos) {
        Tri fv = r.faulty[static_cast<std::size_t>(po)];
        if (line.kind == FaultLineKind::PrimaryOutputBranch && line.net_id == po)
            fv = stuck == StuckValue::SA1 ? Tri::One : Tri::Zero;
        const Tri gv = r.good[static_cast<std::size_t>(po)];
        if (gv != Tri::X && fv != Tri::X && gv != fv) return false;
        if (gv == Tri::X || fv == Tri::X) output_unknown = true;
    }
    if (!output_unknown) return true;
    return !fault_effect_has_output_path(c, line, r);
}

std::vector<SimWord> pack(const Circuit& c, const std::vector<AtpgVector>& patterns,
                          std::size_t count) {
    const std::size_t words = count / 64 + (count % 64 != 0 ? 1 : 0);
    std::vector<SimWord> packed(c.pis.size() * words, 0);
    for (std::size_t p = 0; p < count; ++p)
        for (std::size_t pi = 0; pi < c.pis.size(); ++pi)
            if (patterns[p].pi_values[pi]) packed[pi * words + p / 64] |= SimWord{1} << (p % 64);
    return packed;
}

std::vector<SimWord> pack(const Circuit& c, const std::vector<AtpgVector>& patterns) {
    return pack(c, patterns, patterns.size());
}

struct SearchResult {
    bool found = false;
    bool aborted = false;
    bool timed_out = false;
    std::vector<Tri> cube;
    std::size_t backtracks = 0;
};

SearchResult podem(const Circuit& c, const FaultModel& model, const StuckAtFault& f,
                   std::size_t limit, std::chrono::steady_clock::time_point deadline) {
    SearchResult result;
    const FaultLine& line = model.lines.at(f.line_id);
    if (branch_proven_masked(c, line, f.stuck)) return result;
    std::vector<Tri> a(c.pis.size(), Tri::X);
    bool stopped = false;
    std::function<bool()> dfs = [&]() -> bool {
        if (std::chrono::steady_clock::now() >= deadline) {
            stopped = true;
            result.timed_out = true;
            return false;
        }
        const Rails r = imply(c, model, f, a);
        if (std::chrono::steady_clock::now() >= deadline) {
            stopped = true;
            result.timed_out = true;
            return false;
        }
        if (detected(c, line, r, f.stuck)) { result.cube = a; return true; }
        if (impossible(c, line, r, f.stuck)) return false;
        std::size_t pi = a.size();
        // PODEM-style objective: first activate the target site by selecting an
        // unassigned PI in its transitive fanin cone; then choose an unassigned
        // PI that can affect a primary output. Exhaustive fallback preserves
        // correctness when a heuristic cannot identify a useful PI.
        auto ancestor_of = [&](int target, int source) {
            std::vector<char> seen(static_cast<std::size_t>(c.num_nets()), 0);
            std::function<bool(int)> visit = [&](int n) {
                if (n == source) return true;
                if (seen[static_cast<std::size_t>(n)]) return false;
                seen[static_cast<std::size_t>(n)] = 1;
                for (int x : c.fanin[static_cast<std::size_t>(n)]) if (visit(x)) return true;
                return false;
            };
            return visit(target);
        };
        const int site = line.net_id;
        const Tri site_value = r.good[static_cast<std::size_t>(site)];
        const bool activated = site_value != Tri::X &&
                    ((f.stuck == StuckValue::SA0 && site_value == Tri::One) ||
                     (f.stuck == StuckValue::SA1 && site_value == Tri::Zero));
        for (std::size_t i = 0; i < a.size(); ++i) {
            if (a[i] != Tri::X) continue;
            if (!activated && ancestor_of(site, c.pis[i])) { pi = i; break; }
            if (pi == a.size()) pi = i;
        }
        if (pi == a.size()) return false;
        // For a parity cone, a single asserted input can activate an XOR
        // without cancellation. Try this once at the root and verify the
        // output difference before accepting it as a candidate.
        if (f.stuck == StuckValue::SA0 && c.gtype[site] == GateType::Xor &&
            std::all_of(a.begin(), a.end(), [](Tri bit) { return bit == Tri::X; })) {
            std::vector<Tri> probe(a.size(), Tri::Zero);
            probe[pi] = Tri::One;
            if (detected(c, line, imply(c, model, f, probe), f.stuck)) {
                result.cube = std::move(probe);
                return true;
            }
        }
        const Tri preferred = !activated
            ? (f.stuck == StuckValue::SA0 ? Tri::One : Tri::Zero) : Tri::Zero;
        for (int attempt = 0; attempt < 2; ++attempt) {
            a[pi] = attempt == 0 ? preferred : (preferred == Tri::One ? Tri::Zero : Tri::One);
            if (dfs()) { a[pi] = Tri::X; return true; }
            a[pi] = Tri::X;
            if (stopped) break;
            ++result.backtracks;
            if (result.backtracks > limit) { stopped = true; break; }
        }
        return false;
    };
    result.found = dfs();
    result.aborted = stopped;
    return result;
}

// When PI backtracking stalls, a seed may be just one input away from
// sensitizing the target. Flip one PI across a packed batch at a time.
// A miss here is never evidence of redundancy.
bool find_neighbor(const Circuit& c, const FaultModel& model, const StuckAtFault& fault,
                   const std::vector<AtpgVector>& seeds, std::vector<Tri>& cube,
                   std::chrono::steady_clock::time_point deadline) {
    // Bound the extra work per unresolved fault, even for very wide designs.
    constexpr std::size_t max_words = 256;
    if (seeds.empty() || c.pis.empty()) return false;
    const auto words_per_input = std::min<std::size_t>(4, max_words / c.pis.size());
    const auto count = std::min(seeds.size(), 64 * words_per_input);
    if (!count) return false;
    const auto words = (count + 63) / 64;
    const SimWord last_mask = ~SimWord{0} >> (words * 64 - count);
    auto packed = pack(c, seeds, count);
    for (std::size_t pi = 0; pi < c.pis.size(); ++pi) {
        auto flip = [&]() {
            for (std::size_t w = 0; w < words; ++w)
                packed[pi * words + w] ^= (w + 1 == words ? last_mask : ~SimWord{0});
        };
        flip();
        const auto sim = simulate_faults(c, model, {fault}, count, packed, true, deadline);
        if (!sim.faults.front().detected) {
            flip();
            continue;
        }
        const auto hit = sim.faults.front().first_detecting_pattern;
        cube.resize(c.pis.size());
        for (std::size_t i = 0; i < cube.size(); ++i)
            cube[i] = (packed[i * words + hit / 64] >> (hit % 64)) & 1U ? Tri::One : Tri::Zero;
        return true;
    }
    return false;
}

AtpgVector fill_cube(const std::vector<Tri>& cube, XFillMode mode, std::mt19937& rng) {
    AtpgVector out;
    out.pi_values.reserve(cube.size());
    for (Tri v : cube) {
        if (v == Tri::Zero) out.pi_values.push_back(0);
        else if (v == Tri::One) out.pi_values.push_back(1);
        else out.pi_values.push_back(mode == XFillMode::Zero ? 0 : static_cast<unsigned char>(rng() & 1U));
    }
    return out;
}

std::vector<std::vector<char>> detection_matrix(const Circuit& c, const FaultModel& m,
        const std::vector<StuckAtFault>& faults, const std::vector<AtpgVector>& patterns,
        std::chrono::steady_clock::time_point deadline) {
    std::vector<std::vector<char>> matrix(faults.size(), std::vector<char>(patterns.size(), 0));
    if (patterns.empty() || faults.empty()) return matrix;
    const auto packed = pack(c, patterns);
    const auto sim = simulate_faults(c, m, faults, patterns.size(), packed, false, deadline);
    for (std::size_t fi = 0; fi < sim.faults.size(); ++fi)
        for (std::size_t p : sim.faults[fi].detecting_patterns) matrix[fi][p] = 1;
    return matrix;
}

} // namespace

const char* atpg_status_name(AtpgStatus s) {
    switch (s) {
        case AtpgStatus::Detected: return "DETECTED";
        case AtpgStatus::Undetectable: return "UNDETECTABLE";
        case AtpgStatus::Aborted: return "ABORTED";
    }
    return "UNKNOWN";
}

AtpgResult generate_tests(const Circuit& c, const FaultModel& model,
                          const std::vector<StuckAtFault>& faults,
                          const AtpgOptions& options) {
    if (options.x_fill != XFillMode::Zero && options.x_fill != XFillMode::Random)
        throw std::invalid_argument("invalid ATPG X-fill mode");
    if (options.time_limit.count() < 0)
        throw std::invalid_argument("ATPG time limit must not be negative");
    const auto started = std::chrono::steady_clock::now();
    const auto available = std::chrono::steady_clock::time_point::max() - started;
    const auto available_ms = std::chrono::duration_cast<std::chrono::milliseconds>(available);
    const auto deadline = options.time_limit >= available_ms
        ? std::chrono::steady_clock::time_point::max() : started + options.time_limit;
    // Reuse faultsim's structural checks even when no random patterns were requested.
    (void)simulate_faults(c, model, faults, 0, {}, options.fault_dropping);
    AtpgResult out;
    out.faults.reserve(faults.size());
    for (const auto& f : faults) out.faults.push_back({f, AtpgStatus::Aborted, {}, 0});
    std::mt19937 rng(options.seed);

    std::vector<std::size_t> pending;
    for (std::size_t i = 0; i < faults.size(); ++i) pending.push_back(i);
    std::vector<AtpgVector> random_patterns;
    random_patterns.reserve(options.random_pattern_count);
    constexpr std::size_t kRandomBatchSize = 32;
    while (random_patterns.size() < options.random_pattern_count && !pending.empty()) {
        if (std::chrono::steady_clock::now() >= deadline) {
            out.time_limit_reached = true;
            break;
        }
        std::vector<AtpgVector> batch;
        const std::size_t batch_limit = std::min(kRandomBatchSize,
            options.random_pattern_count - random_patterns.size());
        batch.reserve(batch_limit);
        for (std::size_t p = 0; p < batch_limit; ++p) {
            if (std::chrono::steady_clock::now() >= deadline) break;
            AtpgVector v;
            v.pi_values.reserve(c.pis.size());
            for (std::size_t pi = 0; pi < c.pis.size(); ++pi)
                v.pi_values.push_back(static_cast<unsigned char>(rng() & 1U));
            batch.push_back(std::move(v));
        }
        if (batch.empty()) {
            out.time_limit_reached = true;
            break;
        }
        const auto packed = pack(c, batch);
        std::vector<StuckAtFault> active;
        for (std::size_t i : pending) active.push_back(faults[i]);
        FaultSimulationResult sim;
        try {
            sim = simulate_faults(c, model, active, batch.size(), packed,
                                  options.fault_dropping, deadline);
        } catch (const FaultSimulationTimeout&) {
            out.time_limit_reached = true;
            break;
        }
        random_patterns.insert(random_patterns.end(), batch.begin(), batch.end());
        std::vector<std::size_t> still_pending;
        for (std::size_t k = 0; k < pending.size(); ++k) {
            if (sim.faults[k].detected) {
                auto& result = out.faults[pending[k]];
                result.status = AtpgStatus::Detected;
                result.first_vector = random_patterns.size() - batch.size() +
                                      sim.faults[k].first_detecting_pattern + 1;
            }
            else still_pending.push_back(pending[k]);
        }
        pending.swap(still_pending);
    }
    out.random_patterns_used = random_patterns.size();
    out.patterns_before_compaction = random_patterns;

    for (std::size_t idx : pending) {
        if (std::chrono::steady_clock::now() >= deadline) {
            out.time_limit_reached = true;
            break;
        }
        // Earlier vectors may have detected this target collaterally.
        if (out.faults[idx].status == AtpgStatus::Detected) continue;
        SearchResult sr = podem(c, model, faults[idx], options.backtrack_limit, deadline);
        out.faults[idx].backtracks = sr.backtracks;
        if (sr.timed_out) {
            out.time_limit_reached = true;
            break;
        }
        if (sr.aborted && options.backtrack_limit > 0) {
            try {
                sr.found = find_neighbor(c, model, faults[idx], random_patterns, sr.cube, deadline);
                sr.aborted = !sr.found;
            } catch (const FaultSimulationTimeout&) {
                out.time_limit_reached = true;
                break;
            }
        }
        if (sr.found) {
            AtpgVector v = fill_cube(sr.cube, options.x_fill, rng);
            out.patterns_before_compaction.push_back(v);
            // Validate the concrete X-filled vector and allow collateral dropping.
            std::vector<std::size_t> active_ids;
            std::vector<StuckAtFault> active_faults;
            for (std::size_t i = 0; i < out.faults.size(); ++i)
                if (out.faults[i].status != AtpgStatus::Detected) { active_ids.push_back(i); active_faults.push_back(faults[i]); }
            const std::vector<AtpgVector> one{v};
            FaultSimulationResult checked;
            try {
                checked = simulate_faults(c, model, active_faults, 1, pack(c, one),
                                          options.fault_dropping, deadline);
            } catch (const FaultSimulationTimeout&) {
                out.patterns_before_compaction.pop_back();
                out.time_limit_reached = true;
                break;
            }
            bool target_ok = false;
            for (std::size_t k = 0; k < active_ids.size(); ++k) {
                if (!checked.faults[k].detected) continue;
                out.faults[active_ids[k]].status = AtpgStatus::Detected;
                out.faults[active_ids[k]].first_vector = out.patterns_before_compaction.size();
                if (active_ids[k] == idx) target_ok = true;
            }
            if (!target_ok) throw std::logic_error("ATPG emitted an unvalidated vector for fault index " +
                std::to_string(idx) + " line " + std::to_string(faults[idx].line_id) +
                (faults[idx].stuck == StuckValue::SA0 ? " SA0" : " SA1") + " vector " +
                (v.pi_values.empty() ? std::string("<empty>") : std::to_string(v.pi_values[0])) +
                (v.pi_values.size() < 2 ? std::string("") : std::to_string(v.pi_values[1])));
            out.faults[idx].pi_cube = sr.cube;
        } else {
            out.faults[idx].status = sr.aborted ? AtpgStatus::Aborted : AtpgStatus::Undetectable;
        }
    }

    out.pattern_count_before_compaction = out.patterns_before_compaction.size();
    if (!out.time_limit_reached) {
        try {
            const auto matrix = detection_matrix(c, model, faults, out.patterns_before_compaction, deadline);
            std::vector<std::size_t> coverage(faults.size(), 0);
            for (std::size_t f = 0; f < matrix.size(); ++f)
                for (char hit : matrix[f]) if (hit) ++coverage[f];
            std::vector<char> keep(out.patterns_before_compaction.size(), 1);
            for (std::size_t rev = keep.size(); rev > 0; --rev) {
                const std::size_t p = rev - 1;
                bool essential = false;
                for (std::size_t f = 0; f < faults.size(); ++f)
                    if (matrix[f][p] && coverage[f] == 1) { essential = true; break; }
                if (!essential) {
                    keep[p] = 0;
                    for (std::size_t f = 0; f < faults.size(); ++f) if (matrix[f][p]) --coverage[f];
                }
            }
            for (auto& fault : out.faults) fault.first_vector = 0;
            for (std::size_t p = 0; p < keep.size(); ++p) {
                if (!keep[p]) continue;
                out.patterns.push_back(out.patterns_before_compaction[p]);
                for (std::size_t f = 0; f < faults.size(); ++f)
                    if (matrix[f][p] && out.faults[f].first_vector == 0)
                        out.faults[f].first_vector = out.patterns.size();
            }
        } catch (const FaultSimulationTimeout&) {
            out.time_limit_reached = true;
        }
    }
    if (out.time_limit_reached) out.patterns = out.patterns_before_compaction;
    out.pattern_count_after_compaction = out.patterns.size();
    return out;
}

} // namespace fatag
