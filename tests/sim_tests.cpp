#include <cstdlib>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

#include "parser.hpp"
#include "sim.hpp"

namespace {

int checks = 0;

void require(bool condition, const std::string& message) {
    ++checks;
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        std::exit(1);
    }
}

template <typename F>
void require_invalid_argument(F action, const std::string& message) {
    bool threw = false;
    try {
        action();
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    require(threw, message);
}

template <typename F>
void require_out_of_range(F action, const std::string& message) {
    bool threw = false;
    try {
        action();
    } catch (const std::out_of_range&) {
        threw = true;
    }
    require(threw, message);
}

void test_two_state_gate_truth_tables() {
    fatag::Circuit c = fatag::parse_text(
        "INPUT(a)\n"
        "INPUT(b)\n"
        "OUTPUT(g_and)\nOUTPUT(g_or)\nOUTPUT(g_not)\nOUTPUT(g_nand)\n"
        "OUTPUT(g_nor)\nOUTPUT(g_xor)\nOUTPUT(g_xnor)\nOUTPUT(g_buf)\n"
        "g_and = AND(a, b)\n"
        "g_or = OR(a, b)\n"
        "g_not = NOT(a)\n"
        "g_nand = NAND(a, b)\n"
        "g_nor = NOR(a, b)\n"
        "g_xor = XOR(a, b)\n"
        "g_xnor = XNOR(a, b)\n"
        "g_buf = BUFF(a)\n");

    // Lanes 0..3 are (a,b) = 00, 01, 10, 11.
    fatag::PackedSimulation2 result = fatag::simulate2(c, 4, {0b1100, 0b1010});
    const char* names[] = {"g_and", "g_or", "g_not", "g_nand", "g_nor", "g_xor", "g_xnor", "g_buf"};
    const fatag::SimWord expected[] = {0b1000, 0b1110, 0b0011, 0b0111,
                                       0b0001, 0b0110, 0b1001, 0b1100};
    require(result.pattern_count == 4 && result.words_per_net == 1, "four patterns packed into one word");
    for (int i = 0; i < 8; ++i)
        require(result.word(c.id_of.at(names[i]), 0) == expected[i],
                std::string("two-state truth table for ") + names[i]);
    require(!result.value(c.id_of.at("g_xor"), 0) && result.value(c.id_of.at("g_xor"), 1) &&
                result.value(c.id_of.at("g_xor"), 2) && !result.value(c.id_of.at("g_xor"), 3),
            "per-pattern extraction from packed result");
}

bool c17_expected_g22(bool g1, bool g2, bool g3, bool g6) {
    const bool g10 = !(g1 && g3);
    const bool g11 = !(g3 && g6);
    const bool g16 = !(g2 && g11);
    return !(g10 && g16);
}

bool c17_expected_g23(bool g2, bool g3, bool g6, bool g7) {
    const bool g11 = !(g3 && g6);
    const bool g16 = !(g2 && g11);
    const bool g19 = !(g11 && g7);
    return !(g16 && g19);
}

void test_c17_all_binary_patterns() {
    fatag::Circuit c = fatag::parse_file("benchmarks/iscas85/c17.bench");
    std::vector<fatag::SimWord> inputs(c.num_pis(), 0);
    for (unsigned pattern = 0; pattern < 32; ++pattern)
        for (std::size_t pi = 0; pi < c.pis.size(); ++pi)
            if ((pattern >> pi) & 1U) inputs[pi] |= fatag::SimWord{1} << pattern;

    fatag::PackedSimulation2 result = fatag::simulate2(c, 32, inputs);
    fatag::PackedSimulation3 three_state =
        fatag::simulate3(c, 32, inputs, std::vector<fatag::SimWord>(c.num_pis(), 0));
    std::vector<fatag::Logic5> five_inputs(c.num_pis() * 32, fatag::Logic5::Zero);
    for (std::size_t pi = 0; pi < c.pis.size(); ++pi)
        for (unsigned pattern = 0; pattern < 32; ++pattern)
            five_inputs[pi * 32 + pattern] = ((pattern >> pi) & 1U)
                ? fatag::Logic5::One : fatag::Logic5::Zero;
    const fatag::PackedSimulation5 five_state = fatag::simulate5(c, 32, five_inputs);
    for (unsigned pattern = 0; pattern < 32; ++pattern) {
        const bool g1 = (pattern & 1U) != 0;
        const bool g2 = (pattern & 2U) != 0;
        const bool g3 = (pattern & 4U) != 0;
        const bool g6 = (pattern & 8U) != 0;
        const bool g7 = (pattern & 16U) != 0;
        require(result.value(c.pos[0], pattern) == c17_expected_g22(g1, g2, g3, g6),
                "c17 G22 for pattern " + std::to_string(pattern));
        require(result.value(c.pos[1], pattern) == c17_expected_g23(g2, g3, g6, g7),
                "c17 G23 for pattern " + std::to_string(pattern));
        require(three_state.value(c.pos[0], pattern) ==
                    (result.value(c.pos[0], pattern) ? fatag::Logic3::One : fatag::Logic3::Zero),
                "three-state c17 G22 agrees on binary pattern " + std::to_string(pattern));
        require(three_state.value(c.pos[1], pattern) ==
                    (result.value(c.pos[1], pattern) ? fatag::Logic3::One : fatag::Logic3::Zero),
                "three-state c17 G23 agrees on binary pattern " + std::to_string(pattern));
        require(five_state.value(c.pos[0], pattern) ==
                    (result.value(c.pos[0], pattern) ? fatag::Logic5::One : fatag::Logic5::Zero),
                "five-state c17 G22 agrees on binary pattern " + std::to_string(pattern));
        require(five_state.value(c.pos[1], pattern) ==
                    (result.value(c.pos[1], pattern) ? fatag::Logic5::One : fatag::Logic5::Zero),
                "five-state c17 G23 agrees on binary pattern " + std::to_string(pattern));
    }
}

void test_pattern_word_boundary() {
    fatag::Circuit c = fatag::parse_text(
        "INPUT(a)\n"
        "OUTPUT(y)\n"
        "y = BUFF(a)\n");
    fatag::PackedSimulation2 result =
        fatag::simulate2(c, 65, {(fatag::SimWord{1} << 63), fatag::SimWord{1}});
    const int y = c.id_of.at("y");
    require(result.words_per_net == 2, "65 patterns occupy two words per net");
    require(result.word(y, 0) == (fatag::SimWord{1} << 63), "pattern 63 remains in the first word");
    require(result.word(y, 1) == 1, "pattern 64 begins the second word");
    require(result.value(y, 0) == false && result.value(y, 63) && result.value(y, 64),
            "pattern extraction crosses the 64-bit word boundary");
}

void test_three_state_propagation() {
    fatag::Circuit c = fatag::parse_text(
        "INPUT(a)\n"
        "INPUT(b)\n"
        "OUTPUT(g_and)\nOUTPUT(g_or)\nOUTPUT(g_not)\nOUTPUT(g_nand)\n"
        "OUTPUT(g_nor)\nOUTPUT(g_xor)\nOUTPUT(g_xnor)\nOUTPUT(g_buf)\n"
        "g_and = AND(a, b)\n"
        "g_or = OR(a, b)\n"
        "g_not = NOT(a)\n"
        "g_nand = NAND(a, b)\n"
        "g_nor = NOR(a, b)\n"
        "g_xor = XOR(a, b)\n"
        "g_xnor = XNOR(a, b)\n"
        "g_buf = BUFF(a)\n");

    // Three lanes: (a,b) = (X,0), (X,1), (X,X).
    fatag::PackedSimulation3 result = fatag::simulate3(c, 3, {0, 0b010}, {0b111, 0b100});
    const char* names[] = {"g_and", "g_or", "g_not", "g_nand", "g_nor", "g_xor", "g_xnor", "g_buf"};
    const fatag::Logic3 expected[8][3] = {
        {fatag::Logic3::Zero, fatag::Logic3::X, fatag::Logic3::X},
        {fatag::Logic3::X, fatag::Logic3::One, fatag::Logic3::X},
        {fatag::Logic3::X, fatag::Logic3::X, fatag::Logic3::X},
        {fatag::Logic3::One, fatag::Logic3::X, fatag::Logic3::X},
        {fatag::Logic3::X, fatag::Logic3::Zero, fatag::Logic3::X},
        {fatag::Logic3::X, fatag::Logic3::X, fatag::Logic3::X},
        {fatag::Logic3::X, fatag::Logic3::X, fatag::Logic3::X},
        {fatag::Logic3::X, fatag::Logic3::X, fatag::Logic3::X},
    };
    for (int gate = 0; gate < 8; ++gate)
        for (std::size_t pattern = 0; pattern < 3; ++pattern)
            require(result.value(c.id_of.at(names[gate]), pattern) == expected[gate][pattern],
                    std::string("three-state propagation for ") + names[gate] +
                        " pattern " + std::to_string(pattern));
    require(result.value_word(c.id_of.at("g_or"), 0) == 0b010 &&
                result.x_word(c.id_of.at("g_or"), 0) == 0b101,
            "three-state result uses disjoint value and X bit planes");
}

void test_input_validation() {
    fatag::Circuit c = fatag::parse_text(
        "INPUT(a)\nOUTPUT(y)\ny = BUFF(a)\n");
    require_invalid_argument([&] { (void)fatag::simulate2(c, 1, {}); },
                             "two-state rejects wrong PI word count");
    require_invalid_argument([&] { (void)fatag::simulate2(c, 1, {0b10}); },
                             "two-state rejects set padding bits");
    require_invalid_argument([&] { (void)fatag::simulate3(c, 1, {1}, {1}); },
                             "three-state rejects overlapping value and X planes");
    require_invalid_argument([&] { (void)fatag::simulate3(c, 1, {0}, {0b10}); },
                             "three-state rejects set padding bits");
    require_invalid_argument([&] { (void)fatag::simulate3(c, 1, {0}, {}); },
                             "three-state rejects mismatched X plane length");
}

fatag::Logic3 logic5_rail(fatag::Logic5 value, bool faulty) {
    switch (value) {
        case fatag::Logic5::Zero: return fatag::Logic3::Zero;
        case fatag::Logic5::One: return fatag::Logic3::One;
        case fatag::Logic5::X: return fatag::Logic3::X;
        case fatag::Logic5::D: return faulty ? fatag::Logic3::Zero : fatag::Logic3::One;
        case fatag::Logic5::DBar: return faulty ? fatag::Logic3::One : fatag::Logic3::Zero;
    }
    throw std::logic_error("invalid test Logic5 value");
}

fatag::Logic3 eval_rail_gate(fatag::GateType type,
                             const std::vector<fatag::Logic3>& inputs) {
    using L = fatag::Logic3;
    if (type == fatag::GateType::Not || type == fatag::GateType::Buff) {
        if (type == fatag::GateType::Buff) return inputs[0];
        if (inputs[0] == L::X) return L::X;
        return inputs[0] == L::One ? L::Zero : L::One;
    }

    if (type == fatag::GateType::And || type == fatag::GateType::Nand) {
        bool has_zero = false, all_one = true;
        for (L value : inputs) {
            has_zero = has_zero || value == L::Zero;
            all_one = all_one && value == L::One;
        }
        L result = has_zero ? L::Zero : (all_one ? L::One : L::X);
        if (type == fatag::GateType::Nand && result != L::X)
            result = result == L::One ? L::Zero : L::One;
        return result;
    }
    if (type == fatag::GateType::Or || type == fatag::GateType::Nor) {
        bool has_one = false, all_zero = true;
        for (L value : inputs) {
            has_one = has_one || value == L::One;
            all_zero = all_zero && value == L::Zero;
        }
        L result = has_one ? L::One : (all_zero ? L::Zero : L::X);
        if (type == fatag::GateType::Nor && result != L::X)
            result = result == L::One ? L::Zero : L::One;
        return result;
    }

    L parity = L::Zero;
    for (L value : inputs) {
        if (parity == L::X || value == L::X) parity = L::X;
        else parity = (parity == value) ? L::Zero : L::One;
    }
    if (type == fatag::GateType::Xnor && parity != L::X)
        parity = parity == L::One ? L::Zero : L::One;
    return parity;
}

fatag::Logic5 encode_rails(fatag::Logic3 good, fatag::Logic3 faulty) {
    using L3 = fatag::Logic3;
    using L5 = fatag::Logic5;
    if (good == L3::X || faulty == L3::X) return L5::X;
    if (good == L3::Zero && faulty == L3::Zero) return L5::Zero;
    if (good == L3::One && faulty == L3::One) return L5::One;
    if (good == L3::One && faulty == L3::Zero) return L5::D;
    return L5::DBar;
}

void test_five_state_exhaustive_gate_truth_tables() {
    using fatag::GateType;
    using fatag::Logic5;
    const fatag::Circuit c = fatag::parse_text(
        "INPUT(a)\nINPUT(b)\nINPUT(c)\n"
        "OUTPUT(g_and)\nOUTPUT(g_or)\nOUTPUT(g_not)\nOUTPUT(g_nand)\n"
        "OUTPUT(g_nor)\nOUTPUT(g_xor)\nOUTPUT(g_xnor)\nOUTPUT(g_buf)\n"
        "OUTPUT(g_chain)\n"
        "g_and = AND(a, b, c)\n"
        "g_or = OR(a, b, c)\n"
        "g_not = NOT(a)\n"
        "g_nand = NAND(a, b, c)\n"
        "g_nor = NOR(a, b, c)\n"
        "g_xor = XOR(a, b, c)\n"
        "g_xnor = XNOR(a, b, c)\n"
        "g_buf = BUFF(a)\n"
        "g_chain = NAND(g_and, c)\n");
    const Logic5 symbols[] = {Logic5::Zero, Logic5::One, Logic5::X,
                              Logic5::D, Logic5::DBar};
    const std::size_t patterns = 125; // all 5^3 input combinations; spans word boundary
    std::vector<Logic5> inputs(c.num_pis() * patterns);
    for (std::size_t pattern = 0; pattern < patterns; ++pattern) {
        inputs[pattern] = symbols[pattern / 25];
        inputs[patterns + pattern] = symbols[(pattern / 5) % 5];
        inputs[2 * patterns + pattern] = symbols[pattern % 5];
    }
    const fatag::PackedSimulation5 result = fatag::simulate5(c, patterns, inputs);
    require(result.words_per_net == 2, "125 five-state patterns occupy two packed words");

    struct GateCase { const char* name; GateType type; int fanin_count; };
    const GateCase gates[] = {
        {"g_and", GateType::And, 3}, {"g_or", GateType::Or, 3},
        {"g_not", GateType::Not, 1}, {"g_nand", GateType::Nand, 3},
        {"g_nor", GateType::Nor, 3}, {"g_xor", GateType::Xor, 3},
        {"g_xnor", GateType::Xnor, 3}, {"g_buf", GateType::Buff, 1},
    };
    for (std::size_t pattern = 0; pattern < patterns; ++pattern) {
        for (int pi = 0; pi < c.num_pis(); ++pi)
            require(result.value(c.pis[pi], pattern) == inputs[pi * patterns + pattern],
                    "five-state PI value is preserved");
        for (const GateCase& gate : gates) {
            std::vector<fatag::Logic3> good_inputs, faulty_inputs;
            const int net = c.id_of.at(gate.name);
            for (int pin = 0; pin < gate.fanin_count; ++pin) {
                const int pi = c.fanin[net][pin]; // this test netlist uses only PIs as gate inputs
                const Logic5 symbol = inputs[static_cast<std::size_t>(pi) * patterns + pattern];
                good_inputs.push_back(logic5_rail(symbol, false));
                faulty_inputs.push_back(logic5_rail(symbol, true));
            }
            const Logic5 expected = encode_rails(eval_rail_gate(gate.type, good_inputs),
                                                 eval_rail_gate(gate.type, faulty_inputs));
            require(result.value(net, pattern) == expected,
                    std::string("five-state exhaustive table for ") + gate.name +
                        " pattern " + std::to_string(pattern));
        }
        const fatag::Logic3 good_ab = eval_rail_gate(
            GateType::And, {logic5_rail(inputs[pattern], false),
                            logic5_rail(inputs[patterns + pattern], false)});
        const fatag::Logic3 faulty_ab = eval_rail_gate(
            GateType::And, {logic5_rail(inputs[pattern], true),
                            logic5_rail(inputs[patterns + pattern], true)});
        const fatag::Logic5 chain_expected = encode_rails(
            eval_rail_gate(GateType::Nand,
                           {good_ab, logic5_rail(inputs[2 * patterns + pattern], false)}),
            eval_rail_gate(GateType::Nand,
                           {faulty_ab, logic5_rail(inputs[2 * patterns + pattern], true)}));
        require(result.value(c.id_of.at("g_chain"), pattern) == chain_expected,
                "five-state D/DBar propagation through multiple gate levels");
    }
}

void test_five_state_boundary_and_validation() {
    using fatag::Logic5;
    const fatag::Circuit c = fatag::parse_text(
        "INPUT(a)\nOUTPUT(y)\ny = BUFF(a)\n");
    const Logic5 values[] = {Logic5::Zero, Logic5::One, Logic5::X,
                             Logic5::D, Logic5::DBar};
    std::vector<Logic5> input(65);
    for (std::size_t i = 0; i < input.size(); ++i) input[i] = values[i % 5];
    const fatag::PackedSimulation5 result = fatag::simulate5(c, input.size(), input);
    require(result.words_per_net == 2, "65 five-state patterns occupy two words");
    for (std::size_t i = 0; i < input.size(); ++i)
        require(result.value(c.id_of.at("y"), i) == input[i],
                "five-state BUFF preserves each symbol across word boundary");
    require(result.value(c.id_of.at("y"), 64) == Logic5::DBar,
            "fifth logic symbol at pattern 64 decodes correctly");
    require_invalid_argument([&] { (void)fatag::simulate5(c, 2, {Logic5::One}); },
                             "five-state rejects an incorrect input count");
    require_invalid_argument([&] {
        (void)fatag::simulate5(c, 1, {static_cast<Logic5>(255)});
    }, "five-state rejects an invalid logic code");
    require_out_of_range([&] { (void)result.value(c.id_of.at("y"), 65); },
                         "five-state rejects an out-of-range pattern index");
    require_out_of_range([&] { (void)result.value(-1, 0); },
                         "five-state rejects an out-of-range net ID");
    const fatag::PackedSimulation5 empty = fatag::simulate5(c, 0, {});
    require(empty.words_per_net == 0 && empty.pattern_count == 0,
            "five-state accepts a zero-pattern batch");
}

}  // namespace

int main() {
    test_two_state_gate_truth_tables();
    test_c17_all_binary_patterns();
    test_pattern_word_boundary();
    test_three_state_propagation();
    test_input_validation();
    test_five_state_exhaustive_gate_truth_tables();
    test_five_state_boundary_and_validation();
    std::cout << "Simulation checks passed: " << checks << '\n';
    return 0;
}
