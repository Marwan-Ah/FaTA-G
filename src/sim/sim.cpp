#include "sim.hpp"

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

std::size_t checked_product(std::size_t a, std::size_t b, const char* what) {
    if (b != 0 && a > std::numeric_limits<std::size_t>::max() / b)
        throw std::length_error(what);
    return a * b;
}

void validate_inputs(const Circuit& circuit, std::size_t pattern_count,
                     const std::vector<SimWord>& values,
                     const std::vector<SimWord>* x_masks,
                     std::chrono::steady_clock::time_point deadline =
                         std::chrono::steady_clock::time_point::max()) {
    const std::size_t words = words_for(pattern_count);
    const std::size_t expected = checked_product(circuit.pis.size(), words,
                                                  "simulation input size overflow");
    if (values.size() != expected || (x_masks && x_masks->size() != expected))
        throw std::invalid_argument("simulation input word count does not match PI count and pattern count");

    for (std::size_t pi = 0; pi < circuit.pis.size(); ++pi) {
        for (std::size_t w = 0; w < words; ++w) {
            if (std::chrono::steady_clock::now() >= deadline) throw SimulationTimeout();
            const std::size_t index = pi * words + w;
            const SimWord mask = active_mask(pattern_count, w);
            if ((values[index] & ~mask) != 0 || (x_masks && ((*x_masks)[index] & ~mask) != 0))
                throw std::invalid_argument("simulation input sets bits beyond pattern_count");
            if (x_masks && (values[index] & (*x_masks)[index]) != 0)
                throw std::invalid_argument("three-state input value and X masks overlap");
        }
    }
}

void validate_net(const std::size_t net_count, int net, std::size_t word_index,
                  std::size_t words_per_net) {
    if (net < 0 || static_cast<std::size_t>(net) >= net_count)
        throw std::out_of_range("simulation net ID out of range");
    if (word_index >= words_per_net)
        throw std::out_of_range("simulation word index out of range");
}

void require_fanin(const Circuit& circuit, int net, std::size_t count,
                   bool exact) {
    const std::size_t actual = circuit.fanin[net].size();
    if ((exact && actual != count) || (!exact && actual < count))
        throw std::logic_error("Circuit contains a gate with an invalid fanin count");
}

}  // namespace

SimWord PackedSimulation2::word(int net, std::size_t word_index) const {
    validate_net(net_count, net, word_index, words_per_net);
    return value_words[static_cast<std::size_t>(net) * words_per_net + word_index];
}

bool PackedSimulation2::value(int net, std::size_t pattern) const {
    if (pattern >= pattern_count) throw std::out_of_range("simulation pattern index out of range");
    return ((word(net, pattern / 64) >> (pattern % 64)) & SimWord{1}) != 0;
}

SimWord PackedSimulation3::value_word(int net, std::size_t word_index) const {
    validate_net(net_count, net, word_index, words_per_net);
    return value_words[static_cast<std::size_t>(net) * words_per_net + word_index];
}

SimWord PackedSimulation3::x_word(int net, std::size_t word_index) const {
    validate_net(net_count, net, word_index, words_per_net);
    return x_words[static_cast<std::size_t>(net) * words_per_net + word_index];
}

Logic3 PackedSimulation3::value(int net, std::size_t pattern) const {
    if (pattern >= pattern_count) throw std::out_of_range("simulation pattern index out of range");
    const std::size_t w = pattern / 64;
    const SimWord bit = SimWord{1} << (pattern % 64);
    if ((x_word(net, w) & bit) != 0) return Logic3::X;
    return (value_word(net, w) & bit) != 0 ? Logic3::One : Logic3::Zero;
}

Logic5 PackedSimulation5::value(int net, std::size_t pattern) const {
    if (pattern >= pattern_count) throw std::out_of_range("simulation pattern index out of range");
    validate_net(net_count, net, pattern / 64, words_per_net);
    const std::size_t index = static_cast<std::size_t>(net) * words_per_net + pattern / 64;
    const SimWord bit = SimWord{1} << (pattern % 64);
    const unsigned code = ((code0_words[index] & bit) != 0 ? 1U : 0U) |
                          ((code1_words[index] & bit) != 0 ? 2U : 0U) |
                          ((code2_words[index] & bit) != 0 ? 4U : 0U);
    if (code > static_cast<unsigned>(Logic5::DBar))
        throw std::logic_error("five-state result contains an invalid logic code");
    return static_cast<Logic5>(code);
}

PackedSimulation2 simulate2(const Circuit& circuit, std::size_t pattern_count,
                            const std::vector<SimWord>& input_words,
                            std::chrono::steady_clock::time_point deadline) {
    validate_inputs(circuit, pattern_count, input_words, nullptr, deadline);
    PackedSimulation2 result;
    result.pattern_count = pattern_count;
    result.words_per_net = words_for(pattern_count);
    result.net_count = circuit.names.size();
    result.value_words.assign(checked_product(result.net_count, result.words_per_net,
                                              "simulation result size overflow"), 0);

    for (std::size_t pi = 0; pi < circuit.pis.size(); ++pi) {
        if (std::chrono::steady_clock::now() >= deadline) throw SimulationTimeout();
        const int net = circuit.pis[pi];
        if (net < 0 || static_cast<std::size_t>(net) >= result.net_count)
            throw std::logic_error("Circuit contains an invalid PI ID");
        for (std::size_t w = 0; w < result.words_per_net; ++w)
            result.value_words[static_cast<std::size_t>(net) * result.words_per_net + w] =
                input_words[pi * result.words_per_net + w];
    }

    for (int net : circuit.topo) {
        if (std::chrono::steady_clock::now() >= deadline) throw SimulationTimeout();
        if (circuit.gtype[net] == GateType::Input) continue;
        const auto& fanin = circuit.fanin[net];
        for (std::size_t w = 0; w < result.words_per_net; ++w) {
            if (std::chrono::steady_clock::now() >= deadline) throw SimulationTimeout();
            const SimWord mask = active_mask(pattern_count, w);
            SimWord value = 0;
            switch (circuit.gtype[net]) {
                case GateType::And:
                case GateType::Nand:
                    require_fanin(circuit, net, 1, false);
                    value = mask;
                    for (int source : fanin)
                        value &= result.word(source, w);
                    if (circuit.gtype[net] == GateType::Nand) value = ~value & mask;
                    break;
                case GateType::Or:
                case GateType::Nor:
                    require_fanin(circuit, net, 1, false);
                    for (int source : fanin)
                        value |= result.word(source, w);
                    if (circuit.gtype[net] == GateType::Nor) value = ~value & mask;
                    break;
                case GateType::Not:
                    require_fanin(circuit, net, 1, true);
                    value = ~result.word(fanin[0], w) & mask;
                    break;
                case GateType::Buff:
                    require_fanin(circuit, net, 1, true);
                    value = result.word(fanin[0], w);
                    break;
                case GateType::Xor:
                case GateType::Xnor:
                    require_fanin(circuit, net, 1, false);
                    for (int source : fanin)
                        value ^= result.word(source, w);
                    if (circuit.gtype[net] == GateType::Xnor) value = ~value & mask;
                    break;
                case GateType::Input:
                    break;
            }
            result.value_words[static_cast<std::size_t>(net) * result.words_per_net + w] = value & mask;
        }
    }
    return result;
}

PackedSimulation3 simulate3(const Circuit& circuit, std::size_t pattern_count,
                            const std::vector<SimWord>& input_value_words,
                            const std::vector<SimWord>& input_x_words) {
    validate_inputs(circuit, pattern_count, input_value_words, &input_x_words);
    PackedSimulation3 result;
    result.pattern_count = pattern_count;
    result.words_per_net = words_for(pattern_count);
    result.net_count = circuit.names.size();
    const std::size_t result_size = checked_product(result.net_count, result.words_per_net,
                                                    "simulation result size overflow");
    result.value_words.assign(result_size, 0);
    result.x_words.assign(result_size, 0);

    for (std::size_t pi = 0; pi < circuit.pis.size(); ++pi) {
        const int net = circuit.pis[pi];
        if (net < 0 || static_cast<std::size_t>(net) >= result.net_count)
            throw std::logic_error("Circuit contains an invalid PI ID");
        for (std::size_t w = 0; w < result.words_per_net; ++w) {
            const std::size_t dst = static_cast<std::size_t>(net) * result.words_per_net + w;
            const std::size_t src = pi * result.words_per_net + w;
            result.value_words[dst] = input_value_words[src];
            result.x_words[dst] = input_x_words[src];
        }
    }

    for (int net : circuit.topo) {
        if (circuit.gtype[net] == GateType::Input) continue;
        const auto& fanin = circuit.fanin[net];
        for (std::size_t w = 0; w < result.words_per_net; ++w) {
            const SimWord mask = active_mask(pattern_count, w);
            SimWord value = 0;
            SimWord x_mask = 0;
            switch (circuit.gtype[net]) {
                case GateType::And:
                case GateType::Nand: {
                    require_fanin(circuit, net, 1, false);
                    SimWord known_zero = 0;
                    SimWord known_one = mask;
                    for (int source : fanin) {
                        const SimWord src_value = result.value_word(source, w);
                        const SimWord src_x = result.x_word(source, w);
                        known_zero |= ~(src_value | src_x) & mask;
                        known_one &= src_value & ~src_x;
                    }
                    x_mask = ~(known_zero | known_one) & mask;
                    value = circuit.gtype[net] == GateType::And ? known_one : known_zero;
                    break;
                }
                case GateType::Or:
                case GateType::Nor: {
                    require_fanin(circuit, net, 1, false);
                    SimWord known_one = 0;
                    SimWord known_zero = mask;
                    for (int source : fanin) {
                        const SimWord src_value = result.value_word(source, w);
                        const SimWord src_x = result.x_word(source, w);
                        known_one |= src_value & ~src_x;
                        known_zero &= ~(src_value | src_x) & mask;
                    }
                    x_mask = ~(known_one | known_zero) & mask;
                    value = circuit.gtype[net] == GateType::Or ? known_one : known_zero;
                    break;
                }
                case GateType::Not:
                case GateType::Buff: {
                    require_fanin(circuit, net, 1, true);
                    const SimWord src_value = result.value_word(fanin[0], w);
                    x_mask = result.x_word(fanin[0], w);
                    value = circuit.gtype[net] == GateType::Not ? ~src_value & ~x_mask & mask
                                                                 : src_value & mask;
                    break;
                }
                case GateType::Xor:
                case GateType::Xnor: {
                    require_fanin(circuit, net, 1, false);
                    SimWord parity = 0;
                    for (int source : fanin) {
                        parity ^= result.value_word(source, w);
                        x_mask |= result.x_word(source, w);
                    }
                    value = circuit.gtype[net] == GateType::Xor ? parity : ~parity;
                    value &= ~x_mask & mask;
                    x_mask &= mask;
                    break;
                }
                case GateType::Input:
                    break;
            }
            const std::size_t dst = static_cast<std::size_t>(net) * result.words_per_net + w;
            result.value_words[dst] = value & mask;
            result.x_words[dst] = x_mask & mask;
        }
    }
    return result;
}

PackedSimulation5 simulate5(const Circuit& circuit, std::size_t pattern_count,
                            const std::vector<Logic5>& input_values) {
    const std::size_t expected_inputs = checked_product(
        circuit.pis.size(), pattern_count, "five-state simulation input size overflow");
    if (input_values.size() != expected_inputs)
        throw std::invalid_argument("five-state input count does not match PI count and pattern count");

    const std::size_t words = words_for(pattern_count);
    const std::size_t packed_input_count = checked_product(
        circuit.pis.size(), words, "five-state packed input size overflow");
    std::vector<SimWord> good_values(packed_input_count, 0);
    std::vector<SimWord> good_x(packed_input_count, 0);
    std::vector<SimWord> faulty_values(packed_input_count, 0);
    std::vector<SimWord> faulty_x(packed_input_count, 0);

    for (std::size_t pi = 0; pi < circuit.pis.size(); ++pi) {
        for (std::size_t pattern = 0; pattern < pattern_count; ++pattern) {
            const Logic5 input = input_values[pi * pattern_count + pattern];
            bool good = false;
            bool faulty = false;
            bool unknown = false;
            switch (input) {
                case Logic5::Zero:  good = false; faulty = false; break;
                case Logic5::One:   good = true;  faulty = true;  break;
                case Logic5::X:     unknown = true; break;
                case Logic5::D:     good = true;  faulty = false; break;
                case Logic5::DBar:  good = false; faulty = true;  break;
                default:
                    throw std::invalid_argument("five-state input contains an invalid logic value");
            }
            const std::size_t index = pi * words + pattern / 64;
            const SimWord bit = SimWord{1} << (pattern % 64);
            if (unknown) {
                good_x[index] |= bit;
                faulty_x[index] |= bit;
            } else {
                if (good) good_values[index] |= bit;
                if (faulty) faulty_values[index] |= bit;
            }
        }
    }

    // The five symbols are pairs of three-valued observations: the fault-free
    // circuit and the faulty circuit. Reusing simulate3 keeps gate semantics
    // identical and bit-parallel on both rails.
    const PackedSimulation3 good_result =
        simulate3(circuit, pattern_count, good_values, good_x);
    const PackedSimulation3 faulty_result =
        simulate3(circuit, pattern_count, faulty_values, faulty_x);

    PackedSimulation5 result;
    result.pattern_count = pattern_count;
    result.words_per_net = words;
    result.net_count = circuit.names.size();
    const std::size_t result_size = checked_product(
        result.net_count, result.words_per_net, "five-state simulation result size overflow");
    result.code0_words.assign(result_size, 0);
    result.code1_words.assign(result_size, 0);
    result.code2_words.assign(result_size, 0);

    for (std::size_t net = 0; net < result.net_count; ++net) {
        for (std::size_t w = 0; w < words; ++w) {
            const SimWord mask = active_mask(pattern_count, w);
            const SimWord good_x_mask = good_result.x_word(static_cast<int>(net), w);
            const SimWord faulty_x_mask = faulty_result.x_word(static_cast<int>(net), w);
            const SimWord known = ~(good_x_mask | faulty_x_mask) & mask;
            const SimWord good_value = good_result.value_word(static_cast<int>(net), w);
            const SimWord faulty_value = faulty_result.value_word(static_cast<int>(net), w);

            const SimWord one = good_value & faulty_value & known;
            const SimWord x = ~known & mask;
            const SimWord d = good_value & ~faulty_value & known;
            const SimWord dbar = ~good_value & faulty_value & known;
            const std::size_t index = net * words + w;
            // Logic5 codes: 0=000, 1=001, X=010, D=011, DBar=100.
            result.code0_words[index] = one | d;
            result.code1_words[index] = x | d;
            result.code2_words[index] = dbar;
        }
    }
    return result;
}

}  // namespace fatag
