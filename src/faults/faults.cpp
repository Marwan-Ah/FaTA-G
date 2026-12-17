#include "faults.hpp"

#include <stdexcept>

namespace fatag {
constexpr std::size_t FaultModel::kNoLine;

namespace {

std::size_t fault_index(std::size_t line, StuckValue stuck) {
    return line * 2 + static_cast<std::size_t>(stuck);
}

class DisjointSets {
public:
    explicit DisjointSets(std::size_t count) : parent_(count) {
        for (std::size_t i = 0; i < count; ++i) parent_[i] = i;
    }

    std::size_t find(std::size_t value) {
        if (parent_[value] != value) parent_[value] = find(parent_[value]);
        return parent_[value];
    }

    // Keep the preferred fault as the class root, ensuring deterministic,
    // input-side representatives for structural equivalence classes.
    void unite_prefer(std::size_t preferred, std::size_t member) {
        const std::size_t root = find(preferred);
        const std::size_t other = find(member);
        if (root == other) return;
        parent_[other] = root;
    }

private:
    std::vector<std::size_t> parent_;
};

void relate(DisjointSets& sets, std::size_t first_line, StuckValue first_stuck,
            std::size_t other_line, StuckValue other_stuck) {
    sets.unite_prefer(fault_index(first_line, first_stuck),
                      fault_index(other_line, other_stuck));
}

}  // namespace

FaultModel build_fault_model(const Circuit& circuit, CollapseMode mode) {
    FaultModel model;
    const std::size_t net_count = static_cast<std::size_t>(circuit.num_nets());
    model.stem_line_ids.resize(net_count);
    model.gate_input_line_ids.resize(net_count);
    model.po_line_ids.assign(net_count, FaultModel::kNoLine);

    // Every net owns a stem. Creating these first makes stem IDs stable and
    // allows every non-branching destination to refer directly to its stem.
    for (std::size_t net = 0; net < net_count; ++net) {
        model.stem_line_ids[net] = model.lines.size();
        model.lines.push_back(FaultLine{static_cast<int>(net), FaultLineKind::Stem, -1, -1});
        if (circuit.is_po[net] && circuit.fanout_count(static_cast<int>(net)) <= 1)
            model.po_line_ids[net] = model.stem_line_ids[net];
    }

    for (std::size_t sink = 0; sink < net_count; ++sink) {
        model.gate_input_line_ids[sink].reserve(circuit.fanin[sink].size());
        for (int source : circuit.fanin[sink])
            model.gate_input_line_ids[sink].push_back(
                model.stem_line_ids[static_cast<std::size_t>(source)]);
    }

    // For a net with multiple destinations, model each gate pin separately;
    // a simultaneous primary-output observation is its own branch too.
    for (std::size_t source = 0; source < net_count; ++source) {
        if (circuit.fanout_count(static_cast<int>(source)) <= 1) continue;
        for (const auto& edge : circuit.fanout[source]) {
            const int sink = edge.first;
            const int pin = edge.second;
            const std::size_t line_id = model.lines.size();
            model.lines.push_back(FaultLine{static_cast<int>(source), FaultLineKind::GateBranch,
                                            sink, pin});
            model.gate_input_line_ids[static_cast<std::size_t>(sink)]
                                     [static_cast<std::size_t>(pin)] = line_id;
        }
        if (circuit.is_po[source]) {
            model.po_line_ids[source] = model.lines.size();
            model.lines.push_back(FaultLine{static_cast<int>(source),
                                            FaultLineKind::PrimaryOutputBranch, -1, -1});
        }
    }

    model.uncollapsed_faults.reserve(model.lines.size() * 2);
    for (std::size_t line = 0; line < model.lines.size(); ++line) {
        model.uncollapsed_faults.push_back(StuckAtFault{line, StuckValue::SA0});
        model.uncollapsed_faults.push_back(StuckAtFault{line, StuckValue::SA1});
    }

    DisjointSets sets(model.uncollapsed_faults.size());
    if (mode == CollapseMode::StructuralEquivalence) {
        // Gate output stuck-at faults can be structurally equivalent to
        // selected faults on its input lines. XOR/XNOR have no such rule.
        for (std::size_t output = 0; output < net_count; ++output) {
            const GateType type = circuit.gtype[output];
            if (type == GateType::Input || type == GateType::Xor || type == GateType::Xnor)
                continue;
            const std::size_t output_line = model.stem_line_ids[output];
            const auto& inputs = model.gate_input_line_ids[output];
            if (inputs.empty()) continue;

            StuckValue input_stuck = StuckValue::SA0;
            StuckValue output_stuck = StuckValue::SA0;
            bool has_rule = true;
            switch (type) {
                case GateType::And:  input_stuck = StuckValue::SA0; output_stuck = StuckValue::SA0; break;
                case GateType::Nand: input_stuck = StuckValue::SA0; output_stuck = StuckValue::SA1; break;
                case GateType::Or:   input_stuck = StuckValue::SA1; output_stuck = StuckValue::SA1; break;
                case GateType::Nor:  input_stuck = StuckValue::SA1; output_stuck = StuckValue::SA0; break;
                case GateType::Not:  input_stuck = StuckValue::SA1; output_stuck = StuckValue::SA0; break;
                case GateType::Buff: input_stuck = StuckValue::SA0; output_stuck = StuckValue::SA0; break;
                case GateType::Input:
                case GateType::Xor:
                case GateType::Xnor: has_rule = false; break;
            }
            if (!has_rule) continue;

            if (type == GateType::Not || type == GateType::Buff) {
                // Unary gates have one equivalence pair for each polarity.
                relate(sets, inputs[0], input_stuck, output_line, output_stuck);
                const StuckValue other_input = input_stuck == StuckValue::SA0
                                                   ? StuckValue::SA1 : StuckValue::SA0;
                const StuckValue other_output = output_stuck == StuckValue::SA0
                                                    ? StuckValue::SA1 : StuckValue::SA0;
                relate(sets, inputs[0], other_input, output_line, other_output);
            } else {
                // Preserve the first pin's fault as the deterministic class
                // representative, including when a source is repeated.
                const std::size_t preferred = inputs.front();
                for (std::size_t pin = 1; pin < inputs.size(); ++pin)
                    relate(sets, preferred, input_stuck, inputs[pin], input_stuck);
                relate(sets, preferred, input_stuck, output_line, output_stuck);
            }
        }
    }

    std::vector<std::size_t> class_for_root(model.uncollapsed_faults.size(), FaultModel::kNoLine);
    for (std::size_t index = 0; index < model.uncollapsed_faults.size(); ++index) {
        const std::size_t root = sets.find(index);
        if (class_for_root[root] == FaultModel::kNoLine) {
            class_for_root[root] = model.equivalence_classes.size();
            const StuckAtFault representative = model.uncollapsed_faults[root];
            model.equivalence_classes.push_back(FaultClass{representative, {}});
            model.collapsed_faults.push_back(representative);
        }
        model.equivalence_classes[class_for_root[root]].members.push_back(
            model.uncollapsed_faults[index]);
    }
    return model;
}

}  // namespace fatag
