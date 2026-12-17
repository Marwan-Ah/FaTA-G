#include "faults.hpp"
#include "parser.hpp"

#include <cstdlib>
#include <iostream>
#include <string>

namespace {
int checks = 0;

void require(bool condition, const std::string& message) {
    ++checks;
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        std::exit(1);
    }
}

std::size_t count_classes_of_size(const fatag::FaultModel& model, std::size_t size) {
    std::size_t count = 0;
    for (const auto& fault_class : model.equivalence_classes)
        if (fault_class.members.size() == size) ++count;
    return count;
}

const fatag::FaultClass* find_class(const fatag::FaultModel& model,
                                    fatag::StuckAtFault fault) {
    for (const auto& fault_class : model.equivalence_classes)
        for (const auto& member : fault_class.members)
            if (member == fault) return &fault_class;
    return nullptr;
}

void test_simple_stems_and_faults() {
    const fatag::Circuit circuit = fatag::parse_text(
        "INPUT(a)\nINPUT(b)\nOUTPUT(y)\ny = AND(a, b)\n");
    const auto model = fatag::build_fault_model(circuit);
    require(model.lines.size() == 3, "simple circuit has only one stem per net");
    require(model.uncollapsed_faults.size() == 6, "each line has SA0 and SA1");
    require(model.gate_input_line_ids[2][0] == model.stem_line_ids[0], "single fanout uses source stem");
    require(model.gate_input_line_ids[2][1] == model.stem_line_ids[1], "second gate input uses its stem");
    require(model.po_line_ids[2] == model.stem_line_ids[2], "single-destination PO uses its stem");
    require(count_classes_of_size(model, 3) == 1, "AND has one three-member SA0 class");
    const auto* and_class = find_class(model, {model.stem_line_ids[0], fatag::StuckValue::SA0});
    require(and_class && and_class->representative.line_id == model.stem_line_ids[0],
            "AND class representative is the first input fault");
}

void test_fanout_and_primary_output_branch() {
    const fatag::Circuit circuit = fatag::parse_text(
        "INPUT(a)\nINPUT(b)\nINPUT(c)\nOUTPUT(a)\nOUTPUT(y)\n"
        "x = AND(a, b)\ny = OR(a, c)\n");
    const auto model = fatag::build_fault_model(circuit);
    const std::size_t a = static_cast<std::size_t>(circuit.id_of.at("a"));
    const std::size_t x = static_cast<std::size_t>(circuit.id_of.at("x"));
    const std::size_t y = static_cast<std::size_t>(circuit.id_of.at("y"));
    require(circuit.num_lines() == 8 && model.lines.size() == 8,
            "PO tap and gate fanouts produce the Circuit line count");
    require(model.lines[model.po_line_ids[a]].kind == fatag::FaultLineKind::PrimaryOutputBranch,
            "multiply-fanned-out PO receives a dedicated branch");
    require(model.lines[model.gate_input_line_ids[x][0]].kind == fatag::FaultLineKind::GateBranch,
            "first gate sink receives its own branch");
    require(model.lines[model.gate_input_line_ids[y][0]].kind == fatag::FaultLineKind::GateBranch,
            "second gate sink receives its own branch");
    require(model.po_line_ids[y] == model.stem_line_ids[y], "PO without other fanout uses its stem");
}

void test_repeated_source_pins_are_distinct_lines() {
    const fatag::Circuit circuit = fatag::parse_text(
        "INPUT(a)\nOUTPUT(y)\ny = AND(a, a)\n");
    const auto model = fatag::build_fault_model(circuit);
    require(model.lines.size() == 4, "repeated pins count as separate branches");
    require(model.gate_input_line_ids[1][0] != model.gate_input_line_ids[1][1],
            "repeated source pins retain separate line identities");
    require(count_classes_of_size(model, 3) == 1,
            "repeated input pin faults still form one structural class");
}

void test_collapse_mode_and_c17_reference() {
    const fatag::Circuit circuit = fatag::parse_file("benchmarks/iscas85/c17.bench");
    const auto collapsed = fatag::build_fault_model(circuit);
    require(collapsed.lines.size() == 17, "c17 line count matches specification");
    require(collapsed.uncollapsed_faults.size() == 34, "c17 has two faults per line");
    require(collapsed.collapsed_faults.size() == 22, "c17 structural collapse leaves 22 faults");
    require(count_classes_of_size(collapsed, 3) == 6, "c17 has six NAND triple classes");
    require(count_classes_of_size(collapsed, 1) == 16, "remaining c17 faults are singleton classes");
    std::size_t sa0 = 0, sa1 = 0;
    for (const auto& fault : collapsed.collapsed_faults)
        (fault.stuck == fatag::StuckValue::SA0 ? sa0 : sa1)++;
    require(sa0 == 11 && sa1 == 11, "c17 collapse keeps 11 SA0 and 11 SA1 representatives");

    const auto raw = fatag::build_fault_model(circuit, fatag::CollapseMode::None);
    require(raw.collapsed_faults.size() == 34, "None mode keeps every fault");
    require(count_classes_of_size(raw, 1) == 34, "None mode has singleton classes only");
}

void test_gate_type_equivalence_rules() {
    struct GateRule {
        const char* name;
        fatag::GateType type;
        fatag::StuckValue input_fault;
        fatag::StuckValue output_fault;
        bool collapses;
        bool unary;
    };
    const GateRule rules[] = {
        {"AND", fatag::GateType::And, fatag::StuckValue::SA0, fatag::StuckValue::SA0, true, false},
        {"NAND", fatag::GateType::Nand, fatag::StuckValue::SA0, fatag::StuckValue::SA1, true, false},
        {"OR", fatag::GateType::Or, fatag::StuckValue::SA1, fatag::StuckValue::SA1, true, false},
        {"NOR", fatag::GateType::Nor, fatag::StuckValue::SA1, fatag::StuckValue::SA0, true, false},
        {"XOR", fatag::GateType::Xor, fatag::StuckValue::SA0, fatag::StuckValue::SA0, false, false},
        {"XNOR", fatag::GateType::Xnor, fatag::StuckValue::SA0, fatag::StuckValue::SA0, false, false},
        {"NOT", fatag::GateType::Not, fatag::StuckValue::SA1, fatag::StuckValue::SA0, true, true},
        {"BUFF", fatag::GateType::Buff, fatag::StuckValue::SA0, fatag::StuckValue::SA0, true, true},
    };
    for (const GateRule& rule : rules) {
        const std::string text = rule.unary
            ? std::string("INPUT(a)\nOUTPUT(y)\ny = ") + rule.name + "(a)\n"
            : std::string("INPUT(a)\nINPUT(b)\nOUTPUT(y)\ny = ") + rule.name + "(a, b)\n";
        const fatag::Circuit circuit = fatag::parse_text(text);
        const auto model = fatag::build_fault_model(circuit);
        const std::size_t output = static_cast<std::size_t>(circuit.id_of.at("y"));
        if (rule.collapses) {
            require(model.collapsed_faults.size() == (rule.unary ? 2u : 4u),
                    std::string(rule.name) + " collapses only its equivalent classes");
            const auto* equivalence = find_class(
                model, {model.gate_input_line_ids[output][0], rule.input_fault});
            require(equivalence && equivalence->members.size() == (rule.unary ? 2u : 3u),
                    std::string(rule.name) + " has expected input/output equivalent faults");
            require(equivalence->representative.line_id == model.gate_input_line_ids[output][0],
                    std::string(rule.name) + " representative uses the first input line");
            require(find_class(model, {model.stem_line_ids[output], rule.output_fault}) == equivalence,
                    std::string(rule.name) + " output polarity maps to the expected class");
        } else {
            require(model.collapsed_faults.size() == model.uncollapsed_faults.size(),
                    std::string(rule.name) + " does not receive an unsupported collapse rule");
        }
    }
}
}  // namespace

int main() {
    test_simple_stems_and_faults();
    test_fanout_and_primary_output_branch();
    test_repeated_source_pins_are_distinct_lines();
    test_collapse_mode_and_c17_reference();
    test_gate_type_equivalence_rules();
    std::cout << "Fault model checks passed: " << checks << '\n';
    return 0;
}
