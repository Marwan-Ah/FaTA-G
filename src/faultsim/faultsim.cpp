#include "faultsim.hpp"

#include <limits>
#include <stdexcept>

namespace fatag {
namespace {

std::size_t words_for(std::size_t pattern_count) {
    return pattern_count / 64 + (pattern_count % 64 != 0 ? 1 : 0);
}

SimWord active_mask(std::size_t pattern_count, std::size_t word_index) {
    const std::size_t start = word_index * 64;
    const std::size_t remaining = pattern_count - start;
    if (remaining >= 64) return ~SimWord{0};
    if (remaining == 0) return 0;
    return (SimWord{1} << remaining) - 1;
}

void check_deadline(std::chrono::steady_clock::time_point deadline) {
    if (std::chrono::steady_clock::now() >= deadline) throw FaultSimulationTimeout();
}

SimWord stuck_word(StuckValue value, SimWord mask) {
    return value == StuckValue::SA1 ? mask : 0;
}

void validate_fault(const Circuit& circuit, const FaultModel& model,
                    const StuckAtFault& fault) {
    if (fault.line_id >= model.lines.size())
        throw std::invalid_argument("fault line ID is outside the fault model");
    if (fault.stuck != StuckValue::SA0 && fault.stuck != StuckValue::SA1)
        throw std::invalid_argument("fault contains an invalid stuck-at value");

    const FaultLine& line = model.lines[fault.line_id];
    if (line.net_id < 0 || line.net_id >= circuit.num_nets())
        throw std::invalid_argument("fault line refers to an invalid net ID");
    const std::size_t net = static_cast<std::size_t>(line.net_id);
    switch (line.kind) {
        case FaultLineKind::Stem:
            if (model.stem_line_ids.size() != static_cast<std::size_t>(circuit.num_nets()) ||
                model.stem_line_ids[net] != fault.line_id)
                throw std::invalid_argument("fault model has an inconsistent stem lookup");
            break;
        case FaultLineKind::GateBranch:
            if (line.sink_gate < 0 || line.sink_gate >= circuit.num_nets() || line.input_pin < 0 ||
                static_cast<std::size_t>(line.input_pin) >= circuit.fanin[line.sink_gate].size() ||
                circuit.fanin[line.sink_gate][static_cast<std::size_t>(line.input_pin)] != line.net_id ||
                static_cast<std::size_t>(line.sink_gate) >= model.gate_input_line_ids.size() ||
                static_cast<std::size_t>(line.input_pin) >=
                    model.gate_input_line_ids[static_cast<std::size_t>(line.sink_gate)].size() ||
                model.gate_input_line_ids[static_cast<std::size_t>(line.sink_gate)]
                                         [static_cast<std::size_t>(line.input_pin)] != fault.line_id)
                throw std::invalid_argument("fault model has an inconsistent gate-branch lookup");
            break;
        case FaultLineKind::PrimaryOutputBranch:
            if (model.po_line_ids.size() != static_cast<std::size_t>(circuit.num_nets()) ||
                !circuit.is_po[net] ||
                model.po_line_ids[net] != fault.line_id)
                throw std::invalid_argument("fault model has an inconsistent primary-output branch");
            break;
        default:
            throw std::invalid_argument("fault line has an invalid kind");
    }
}

std::vector<SimWord> simulate_fault_word(const Circuit& circuit, const FaultLine& fault_line,
                                         StuckValue stuck, const std::vector<SimWord>& input_words,
                                         std::size_t word_index, std::size_t words_per_pattern,
                                         SimWord mask,
                                         std::chrono::steady_clock::time_point deadline) {
    const std::size_t net_count = static_cast<std::size_t>(circuit.num_nets());
    std::vector<SimWord> values(net_count, 0);
    const SimWord forced = stuck_word(stuck, mask);

    for (std::size_t pi = 0; pi < circuit.pis.size(); ++pi) {
        check_deadline(deadline);
        const int net = circuit.pis[pi];
        if (net < 0 || static_cast<std::size_t>(net) >= net_count)
            throw std::logic_error("Circuit contains an invalid PI ID");
        SimWord value = input_words[pi * words_per_pattern + word_index];
        if (fault_line.kind == FaultLineKind::Stem && fault_line.net_id == net)
            value = forced;
        values[static_cast<std::size_t>(net)] = value;
    }

    for (int net : circuit.topo) {
        check_deadline(deadline);
        if (net < 0 || static_cast<std::size_t>(net) >= net_count)
            throw std::logic_error("Circuit contains an invalid topological net ID");
        const GateType type = circuit.gtype[static_cast<std::size_t>(net)];
        if (type == GateType::Input) continue;
        const auto& fanin = circuit.fanin[static_cast<std::size_t>(net)];
        auto input_word = [&](std::size_t pin) {
            const int source = fanin[pin];
            if (source < 0 || static_cast<std::size_t>(source) >= net_count)
                throw std::logic_error("Circuit contains an invalid fanin net ID");
            if (fault_line.kind == FaultLineKind::GateBranch &&
                fault_line.sink_gate == net && fault_line.input_pin == static_cast<int>(pin))
                return forced;
            return values[static_cast<std::size_t>(source)];
        };

        SimWord value = 0;
        switch (type) {
            case GateType::And:
            case GateType::Nand:
                if (fanin.empty()) throw std::logic_error("AND/NAND gate has no inputs");
                value = mask;
                for (std::size_t pin = 0; pin < fanin.size(); ++pin) value &= input_word(pin);
                if (type == GateType::Nand) value = ~value & mask;
                break;
            case GateType::Or:
            case GateType::Nor:
                if (fanin.empty()) throw std::logic_error("OR/NOR gate has no inputs");
                for (std::size_t pin = 0; pin < fanin.size(); ++pin) value |= input_word(pin);
                if (type == GateType::Nor) value = ~value & mask;
                break;
            case GateType::Not:
                if (fanin.size() != 1) throw std::logic_error("NOT gate must have one input");
                value = ~input_word(0) & mask;
                break;
            case GateType::Buff:
                if (fanin.size() != 1) throw std::logic_error("BUFF gate must have one input");
                value = input_word(0);
                break;
            case GateType::Xor:
            case GateType::Xnor:
                if (fanin.empty()) throw std::logic_error("XOR/XNOR gate has no inputs");
                for (std::size_t pin = 0; pin < fanin.size(); ++pin) value ^= input_word(pin);
                if (type == GateType::Xnor) value = ~value & mask;
                break;
            case GateType::Input:
                break;
        }
        if (fault_line.kind == FaultLineKind::Stem && fault_line.net_id == net)
            value = forced;
        values[static_cast<std::size_t>(net)] = value & mask;
    }

    return values;
}

}  // namespace

FaultSimulationResult simulate_faults(const Circuit& circuit,
                                      const FaultModel& fault_model,
                                      const std::vector<StuckAtFault>& faults,
                                      std::size_t pattern_count,
                                      const std::vector<SimWord>& input_words,
                                      bool fault_dropping,
                                      std::chrono::steady_clock::time_point deadline) {
    const std::size_t words = words_for(pattern_count);
    const PackedSimulation2 good = simulate2(circuit, pattern_count, input_words, deadline);
    for (const StuckAtFault& fault : faults) validate_fault(circuit, fault_model, fault);

    FaultSimulationResult result;
    result.pattern_count = pattern_count;
    result.faults.reserve(faults.size());
    for (const StuckAtFault& fault : faults)
        result.faults.push_back(FaultDetection{fault, false,
                                               std::numeric_limits<std::size_t>::max(), {}});

    for (std::size_t word = 0; word < words; ++word) {
        const SimWord mask = active_mask(pattern_count, word);
        for (std::size_t i = 0; i < faults.size(); ++i) {
            check_deadline(deadline);
            FaultDetection& detection = result.faults[i];
            if (fault_dropping && detection.detected) continue;
            ++result.fault_word_evaluations;
            const FaultLine& line = fault_model.lines[faults[i].line_id];
            const std::vector<SimWord> faulty_values = simulate_fault_word(
                circuit, line, faults[i].stuck, input_words, word, words, mask, deadline);
            SimWord detected_bits = 0;
            for (int po : circuit.pos) {
                if (po < 0 || static_cast<std::size_t>(po) >= circuit.names.size())
                    throw std::logic_error("Circuit contains an invalid PO ID");
                SimWord faulty_output = faulty_values[static_cast<std::size_t>(po)];
                if (line.kind == FaultLineKind::PrimaryOutputBranch && line.net_id == po)
                    faulty_output = stuck_word(faults[i].stuck, mask);
                detected_bits |= good.word(po, word) ^ faulty_output;
            }
            detected_bits &= mask;
            if (detected_bits == 0) continue;

            detection.detected = true;
            std::size_t lane = 0;
            while (detected_bits != 0) {
                if ((detected_bits & SimWord{1}) != 0) {
                    const std::size_t pattern = word * 64 + lane;
                    detection.detecting_patterns.push_back(pattern);
                    if (detection.first_detecting_pattern == std::numeric_limits<std::size_t>::max())
                        detection.first_detecting_pattern = pattern;
                }
                detected_bits >>= 1;
                ++lane;
            }
        }
    }

    for (const FaultDetection& detection : result.faults) {
        if (detection.detected) ++result.detected_count;
        else ++result.undetected_count;
    }
    return result;
}

}  // namespace fatag
