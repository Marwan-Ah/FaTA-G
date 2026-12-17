// Packed two-state, three-state, and five-state combinational simulation.
#pragma once

#include <cstddef>
#include <cstdint>
#include <chrono>
#include <stdexcept>
#include <vector>

#include "circuit.hpp"

namespace fatag {

using SimWord = std::uint64_t;

class SimulationTimeout : public std::runtime_error {
public:
    SimulationTimeout() : std::runtime_error("simulation time limit reached") {}
};

enum class Logic3 : unsigned char { Zero, One, X };
// D means good=1/faulty=0; DBar means good=0/faulty=1.
enum class Logic5 : unsigned char { Zero = 0, One = 1, X = 2, D = 3, DBar = 4 };

// Simulation results are net-major: word(net, w) addresses a word containing
// up to 64 patterns for one net. value(net, pattern) extracts one lane.
struct PackedSimulation2 {
    std::size_t pattern_count = 0;
    std::size_t words_per_net = 0;
    std::size_t net_count = 0;
    std::vector<SimWord> value_words;

    SimWord word(int net, std::size_t word_index) const;
    bool value(int net, std::size_t pattern) const;
};

struct PackedSimulation3 {
    std::size_t pattern_count = 0;
    std::size_t words_per_net = 0;
    std::size_t net_count = 0;
    std::vector<SimWord> value_words;  // meaningful only when X mask is clear
    std::vector<SimWord> x_words;      // one bit means Logic3::X

    SimWord value_word(int net, std::size_t word_index) const;
    SimWord x_word(int net, std::size_t word_index) const;
    Logic3 value(int net, std::size_t pattern) const;
};

// Five-valued results use three bit planes encoding Logic5's values. Each
// accessor decodes one pattern lane; patterns remain packed 64 per word.
struct PackedSimulation5 {
    std::size_t pattern_count = 0;
    std::size_t words_per_net = 0;
    std::size_t net_count = 0;
    std::vector<SimWord> code0_words;
    std::vector<SimWord> code1_words;
    std::vector<SimWord> code2_words;

    Logic5 value(int net, std::size_t pattern) const;
};

// Inputs are PI-major: input_words[pi_index * words_per_pattern + word_index].
// Unused high bits in the last word must be zero. Results contain every net,
// indexed by Circuit net ID, and preserve Circuit::pis input order.
PackedSimulation2 simulate2(const Circuit& circuit, std::size_t pattern_count,
                            const std::vector<SimWord>& input_words,
                            std::chrono::steady_clock::time_point deadline =
                                std::chrono::steady_clock::time_point::max());

// Three-state inputs use the same PI-major layout for both bit planes. An X
// bit is set in x_words; its corresponding value bit must be clear.
PackedSimulation3 simulate3(const Circuit& circuit, std::size_t pattern_count,
                            const std::vector<SimWord>& input_value_words,
                            const std::vector<SimWord>& input_x_words);

// Five-valued inputs are PI-major, then pattern-major, with one Logic5 value
// per PI/pattern pair. Internally each pattern is simulated on good and faulty
// three-valued rails; their outputs are encoded as 0/1/X/D/DBar.
PackedSimulation5 simulate5(const Circuit& circuit, std::size_t pattern_count,
                            const std::vector<Logic5>& input_values);

}  // namespace fatag
