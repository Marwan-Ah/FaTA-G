#include "faultsim.hpp"
#include "parser.hpp"

#include <cstdlib>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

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
void require_throws(F action, const std::string& message) {
    bool threw = false;
    try { action(); } catch (const std::invalid_argument&) { threw = true; }
    require(threw, message);
}

std::vector<fatag::SimWord> packed_inputs(
    std::size_t pattern_count, const std::vector<std::vector<bool>>& pi_patterns) {
    const std::size_t words = pattern_count / 64 + (pattern_count % 64 != 0 ? 1 : 0);
    std::vector<fatag::SimWord> packed(pi_patterns.size() * words, 0);
    for (std::size_t pi = 0; pi < pi_patterns.size(); ++pi) {
        require(pi_patterns[pi].size() == pattern_count, "test PI input vector has requested pattern count");
        for (std::size_t pattern = 0; pattern < pattern_count; ++pattern)
            if (pi_patterns[pi][pattern])
                packed[pi * words + pattern / 64] |= fatag::SimWord{1} << (pattern % 64);
    }
    return packed;
}

bool eval_gate(fatag::GateType type, const std::vector<bool>& inputs) {
    switch (type) {
        case fatag::GateType::And:
        case fatag::GateType::Nand: {
            bool value = true;
            for (bool input : inputs) value = value && input;
            return type == fatag::GateType::And ? value : !value;
        }
        case fatag::GateType::Or:
        case fatag::GateType::Nor: {
            bool value = false;
            for (bool input : inputs) value = value || input;
            return type == fatag::GateType::Or ? value : !value;
        }
        case fatag::GateType::Not: return !inputs.at(0);
        case fatag::GateType::Buff: return inputs.at(0);
        case fatag::GateType::Xor:
        case fatag::GateType::Xnor: {
            bool parity = false;
            for (bool input : inputs) parity = parity != input;
            return type == fatag::GateType::Xor ? parity : !parity;
        }
        case fatag::GateType::Input: break;
    }
    throw std::logic_error("invalid gate in scalar test oracle");
}

std::vector<bool> scalar_run(const fatag::Circuit& circuit,
                             const fatag::FaultModel& model,
                             const std::vector<bool>& pi_values,
                             const fatag::StuckAtFault* fault) {
    std::vector<bool> values(static_cast<std::size_t>(circuit.num_nets()), false);
    const fatag::FaultLine* line = fault ? &model.lines.at(fault->line_id) : nullptr;
    for (std::size_t pi = 0; pi < circuit.pis.size(); ++pi) {
        const int net = circuit.pis[pi];
        bool value = pi_values[pi];
        if (line && line->kind == fatag::FaultLineKind::Stem && line->net_id == net)
            value = fault->stuck == fatag::StuckValue::SA1;
        values[static_cast<std::size_t>(net)] = value;
    }
    for (int net : circuit.topo) {
        if (circuit.gtype[net] == fatag::GateType::Input) continue;
        std::vector<bool> inputs;
        for (std::size_t pin = 0; pin < circuit.fanin[net].size(); ++pin) {
            const int source = circuit.fanin[net][pin];
            bool value = values[static_cast<std::size_t>(source)];
            if (line && line->kind == fatag::FaultLineKind::GateBranch &&
                line->sink_gate == net && line->input_pin == static_cast<int>(pin))
                value = fault->stuck == fatag::StuckValue::SA1;
            inputs.push_back(value);
        }
        bool value = eval_gate(circuit.gtype[net], inputs);
        if (line && line->kind == fatag::FaultLineKind::Stem && line->net_id == net)
            value = fault->stuck == fatag::StuckValue::SA1;
        values[static_cast<std::size_t>(net)] = value;
    }
    return values;
}

std::vector<std::size_t> scalar_detecting_patterns(
    const fatag::Circuit& circuit, const fatag::FaultModel& model,
    const fatag::StuckAtFault& fault,
    const std::vector<std::vector<bool>>& pi_patterns) {
    std::vector<std::size_t> found;
    for (std::size_t pattern = 0; pattern < pi_patterns.front().size(); ++pattern) {
        std::vector<bool> pis(circuit.pis.size());
        for (std::size_t pi = 0; pi < circuit.pis.size(); ++pi) pis[pi] = pi_patterns[pi][pattern];
        const std::vector<bool> good = scalar_run(circuit, model, pis, nullptr);
        const std::vector<bool> faulty = scalar_run(circuit, model, pis, &fault);
        for (int po : circuit.pos) {
            bool faulty_po = faulty[static_cast<std::size_t>(po)];
            const fatag::FaultLine& line = model.lines[fault.line_id];
            if (line.kind == fatag::FaultLineKind::PrimaryOutputBranch && line.net_id == po)
                faulty_po = fault.stuck == fatag::StuckValue::SA1;
            if (good[static_cast<std::size_t>(po)] != faulty_po) {
                found.push_back(pattern);
                break;
            }
        }
    }
    return found;
}

const fatag::FaultDetection& find_detection(const fatag::FaultSimulationResult& result,
                                           const fatag::StuckAtFault& fault) {
    for (const auto& entry : result.faults)
        if (entry.fault == fault) return entry;
    throw std::logic_error("fault result not found");
}

void test_stem_branch_and_po_injection() {
    const fatag::Circuit circuit = fatag::parse_text(
        "INPUT(a)\nINPUT(b)\nOUTPUT(a)\nOUTPUT(y)\ny = AND(a, b)\n");
    const fatag::FaultModel model = fatag::build_fault_model(circuit,
        fatag::CollapseMode::None);
    const int a = circuit.id_of.at("a"), y = circuit.id_of.at("y");
    const std::size_t stem_a = model.stem_line_ids[static_cast<std::size_t>(a)];
    const std::size_t gate_branch_a = model.gate_input_line_ids[static_cast<std::size_t>(y)][0];
    const std::size_t po_branch_a = model.po_line_ids[static_cast<std::size_t>(a)];
    require(model.lines[stem_a].kind == fatag::FaultLineKind::Stem,
            "shared source retains a distinct stem line");
    require(model.lines[gate_branch_a].kind == fatag::FaultLineKind::GateBranch,
            "gate input fault site is a gate branch");
    require(model.lines[po_branch_a].kind == fatag::FaultLineKind::PrimaryOutputBranch,
            "PO tap fault site is a separate branch");

    // Pattern order is 00, 01, 10, 11.
    const std::vector<std::vector<bool>> inputs = {
        {false, false, true, true}, {false, true, false, true}};
    const std::vector<fatag::StuckAtFault> faults = {
        {stem_a, fatag::StuckValue::SA0},
        {gate_branch_a, fatag::StuckValue::SA0},
        {po_branch_a, fatag::StuckValue::SA1},
    };
    const auto result = fatag::simulate_faults(circuit, model, faults, 4,
                                                packed_inputs(4, inputs), false);
    require(result.faults.size() == 3 && result.detected_count == 3,
            "stem, gate branch, and PO branch faults are all evaluated");
    require(find_detection(result, faults[0]).detecting_patterns ==
                std::vector<std::size_t>({2, 3}),
            "stem SA0 affects both PO observation and downstream gate");
    require(find_detection(result, faults[1]).detecting_patterns ==
                std::vector<std::size_t>({3}),
            "gate branch SA0 changes only behavior propagated by its selected pin");
    require(find_detection(result, faults[2]).detecting_patterns ==
                std::vector<std::size_t>({0, 1}),
            "PO branch SA1 changes only observation at that PO tap");
    require(result.fault_word_evaluations == 3,
            "one 4-pattern word is simulated once per fault");
}

void test_each_gate_kind_against_good_simulation() {
    const fatag::Circuit circuit = fatag::parse_text(
        "INPUT(a)\nINPUT(b)\n"
        "OUTPUT(g_and)\nOUTPUT(g_or)\nOUTPUT(g_not)\nOUTPUT(g_nand)\n"
        "OUTPUT(g_nor)\nOUTPUT(g_xor)\nOUTPUT(g_xnor)\nOUTPUT(g_buf)\n"
        "g_and = AND(a,b)\ng_or = OR(a,b)\ng_not = NOT(a)\n"
        "g_nand = NAND(a,b)\ng_nor = NOR(a,b)\ng_xor = XOR(a,b)\n"
        "g_xnor = XNOR(a,b)\ng_buf = BUFF(a)\n");
    const fatag::FaultModel model = fatag::build_fault_model(circuit,
        fatag::CollapseMode::None);
    const std::vector<std::vector<bool>> inputs = {
        {false, false, true, true}, {false, true, false, true}};
    const auto packed = packed_inputs(4, inputs);
    const auto good = fatag::simulate2(circuit, 4, packed);
    std::vector<fatag::StuckAtFault> faults;
    for (const char* name : {"g_and", "g_or", "g_not", "g_nand", "g_nor", "g_xor", "g_xnor", "g_buf"}) {
        const std::size_t line = model.stem_line_ids[static_cast<std::size_t>(circuit.id_of.at(name))];
        faults.push_back({line, fatag::StuckValue::SA0});
        faults.push_back({line, fatag::StuckValue::SA1});
    }
    const auto result = fatag::simulate_faults(circuit, model, faults, 4, packed, false);
    for (const auto& fault : faults) {
        std::vector<std::size_t> expected;
        const int net = model.lines[fault.line_id].net_id;
        for (std::size_t p = 0; p < 4; ++p)
            if (good.value(net, p) != (fault.stuck == fatag::StuckValue::SA1))
                expected.push_back(p);
        require(find_detection(result, fault).detecting_patterns == expected,
                std::string("fault injection truth table for ") +
                    fatag::gate_type_name(circuit.gtype[net]));
    }
    require(result.detected_count + result.undetected_count == faults.size(),
            "detected and undetected totals equal evaluated fault count");
}

void test_c17_against_scalar_detection_table() {
    const fatag::Circuit circuit = fatag::parse_file("benchmarks/iscas85/c17.bench");
    const fatag::FaultModel model = fatag::build_fault_model(circuit,
        fatag::CollapseMode::None);
    std::vector<std::vector<bool>> inputs(circuit.pis.size(), std::vector<bool>(32, false));
    for (std::size_t pi = 0; pi < circuit.pis.size(); ++pi)
        for (unsigned pattern = 0; pattern < 32; ++pattern)
            inputs[pi][pattern] = ((pattern >> pi) & 1U) != 0;

    const auto parallel = fatag::simulate_faults(circuit, model, model.uncollapsed_faults,
        32, packed_inputs(32, inputs), false);
    const auto dropped = fatag::simulate_faults(circuit, model, model.uncollapsed_faults,
        32, packed_inputs(32, inputs), true);
    require(parallel.faults.size() == 34, "c17 detection table includes all uncollapsed faults");
    require(parallel.detected_count + parallel.undetected_count == 34,
            "c17 result accounts for every uncollapsed fault");
    require(parallel.fault_word_evaluations == 34 && dropped.fault_word_evaluations == 34,
            "fault dropping changes nothing for a single 32-pattern batch");
    std::size_t scalar_detected = 0;
    for (const auto& fault : model.uncollapsed_faults) {
        const auto expected = scalar_detecting_patterns(circuit, model, fault, inputs);
        if (!expected.empty()) ++scalar_detected;
        require(find_detection(parallel, fault).detecting_patterns == expected,
                "c17 packed detection table agrees with scalar oracle");
        require(find_detection(dropped, fault).detected == !expected.empty(),
                "c17 dropping preserves each fault detection classification");
        require(find_detection(parallel, fault).first_detecting_pattern ==
                    (expected.empty() ? static_cast<std::size_t>(-1) : expected.front()),
                "c17 reports the first detecting pattern deterministically");
    }
    require(parallel.detected_count == scalar_detected &&
                parallel.undetected_count == model.uncollapsed_faults.size() - scalar_detected,
            "c17 detected/undetected totals match the scalar detection table");
    std::cout << "c17 detection table: detected=" << parallel.detected_count
              << ", undetected=" << parallel.undetected_count << '\n';
}

void test_fault_dropping_and_no_drop() {
    const fatag::Circuit circuit = fatag::parse_text(
        "INPUT(a)\nOUTPUT(y)\ny = BUFF(a)\n");
    const fatag::FaultModel model = fatag::build_fault_model(circuit,
        fatag::CollapseMode::None);
    const std::size_t line = model.stem_line_ids[static_cast<std::size_t>(circuit.id_of.at("a"))];
    const std::vector<fatag::StuckAtFault> faults = {
        {line, fatag::StuckValue::SA0}, {line, fatag::StuckValue::SA1}};
    std::vector<std::vector<bool>> inputs(1, std::vector<bool>(65, false));
    inputs[0][64] = true;
    const auto packed = packed_inputs(65, inputs);
    const auto drop = fatag::simulate_faults(circuit, model, faults, 65, packed, true);
    const auto no_drop = fatag::simulate_faults(circuit, model, faults, 65, packed, false);
    require(drop.fault_word_evaluations == 3 && no_drop.fault_word_evaluations == 4,
            "dropping skips the second word for a fault already detected in word one");
    require(find_detection(drop, faults[0]).detecting_patterns == std::vector<std::size_t>({64}),
            "SA0 first detects on the second word and records pattern 64");
    std::vector<std::size_t> zeros(64);
    for (std::size_t i = 0; i < zeros.size(); ++i) zeros[i] = i;
    require(find_detection(drop, faults[1]).detecting_patterns == zeros,
            "dropped SA1 retains every detection from its first detecting batch");
    require(find_detection(no_drop, faults[1]).detecting_patterns == zeros,
            "no-drop records all detecting patterns over every word");
    for (const auto& fault : faults)
        require(find_detection(drop, fault).detected == find_detection(no_drop, fault).detected,
                "dropping and no-drop classify each fault identically");
    require(drop.detected_count == no_drop.detected_count &&
                drop.undetected_count == no_drop.undetected_count,
            "dropping preserves aggregate detection totals");
}

void test_validation_and_empty_batches() {
    const fatag::Circuit circuit = fatag::parse_text(
        "INPUT(a)\nOUTPUT(y)\ny = BUFF(a)\n");
    const fatag::FaultModel model = fatag::build_fault_model(circuit);
    const std::size_t line = model.stem_line_ids[0];
    require_throws([&] {
        (void)fatag::simulate_faults(circuit, model,
            {{model.lines.size(), fatag::StuckValue::SA0}}, 1, {0});
    }, "rejects fault line ID outside model");
    require_throws([&] {
        (void)fatag::simulate_faults(circuit, model,
            {{line, static_cast<fatag::StuckValue>(9)}}, 1, {0});
    }, "rejects invalid stuck-at value");
    fatag::FaultModel malformed = model;
    malformed.lines[line].kind = fatag::FaultLineKind::PrimaryOutputBranch;
    require_throws([&] {
        (void)fatag::simulate_faults(circuit, malformed,
            {{line, fatag::StuckValue::SA0}}, 1, {0});
    }, "rejects a primary-output branch descriptor on a non-PO net");
    require_throws([&] {
        (void)fatag::simulate_faults(circuit, model, {{line, fatag::StuckValue::SA0}}, 1, {});
    }, "input validation is shared with simulate2");
    const auto empty = fatag::simulate_faults(circuit, model,
        {{line, fatag::StuckValue::SA0}}, 0, {}, true);
    require(empty.detected_count == 0 && empty.undetected_count == 1 &&
                empty.fault_word_evaluations == 0,
            "zero-pattern batch classifies candidates as not detected without evaluation");
}
}  // namespace

int main() {
    test_stem_branch_and_po_injection();
    test_each_gate_kind_against_good_simulation();
    test_c17_against_scalar_detection_table();
    test_fault_dropping_and_no_drop();
    test_validation_and_empty_batches();
    std::cout << "Fault simulation checks passed: " << checks << '\n';
    return 0;
}
