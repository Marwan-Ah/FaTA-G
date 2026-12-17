#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

#include "parser.hpp"

namespace {

int checks = 0;

void require(bool condition, const std::string& message) {
    ++checks;
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        std::exit(1);
    }
}

void test_fanin_fanout_and_levels() {
    fatag::Circuit c = fatag::parse_text(
        "INPUT(a)\n"
        "INPUT(b)\n"
        "OUTPUT(y)\n"
        "y = AND(a, b)\n");

    const int a = c.id_of.at("a");
    const int b = c.id_of.at("b");
    const int y = c.id_of.at("y");
    require(c.fanin[y] == std::vector<int>({a, b}), "fanin source order is preserved");
    require(c.fanout[a] == std::vector<std::pair<int, int>>({{y, 0}}), "first fanout pin mapping");
    require(c.fanout[b] == std::vector<std::pair<int, int>>({{y, 1}}), "second fanout pin mapping");
    require(c.is_po[a] == 0 && c.is_po[y] == 1, "primary output flags");
    require(c.level[a] == 0 && c.level[b] == 0 && c.level[y] == 1, "PI and gate levels");
    require(c.topo == std::vector<int>({a, b, y}), "topological order for one-level circuit");
    require(c.depth == 1, "one-level circuit depth");
    require(c.num_lines() == 3 && c.num_branches() == 0, "no extra branches for single fanout");
}

void test_branch_count_with_po_tap() {
    fatag::Circuit c = fatag::parse_text(
        "INPUT(a)\n"
        "INPUT(b)\n"
        "INPUT(c)\n"
        "OUTPUT(a)\n"
        "OUTPUT(y)\n"
        "x = AND(a, b)\n"
        "y = OR(a, c)\n");

    const int a = c.id_of.at("a");
    const int b = c.id_of.at("b");
    const int cc = c.id_of.at("c");
    const int x = c.id_of.at("x");
    const int y = c.id_of.at("y");
    require(c.is_po[a] == 1, "input can also be a primary output");
    require(c.fanout_count(a) == 3, "PO tap adds one fanout beside two gate pins");
    require(c.fanout_count(b) == 1 && c.fanout_count(cc) == 1, "single sink nets are unbranched");
    require(c.fanout[x].empty() && c.is_po[x] == 0, "unused internal net has no fanout or PO flag");
    require(c.fanout_count(y) == 1 && c.is_po[y] == 1, "PO-only gate output has one line endpoint");
    require(c.num_branches() == 3, "branch count includes all three destinations of branched net a");
    require(c.num_nets() == 5 && c.num_lines() == 8, "net plus branch line count with PO tap");
}

void test_repeated_fanin_pins_are_distinct_branches() {
    fatag::Circuit c = fatag::parse_text(
        "INPUT(a)\n"
        "OUTPUT(y)\n"
        "y = AND(a, a)\n");

    const int a = c.id_of.at("a");
    const int y = c.id_of.at("y");
    require(c.fanin[y] == std::vector<int>({a, a}), "repeated fanin pins are preserved");
    require(c.fanout[a] == std::vector<std::pair<int, int>>({{y, 0}, {y, 1}}),
            "same source on two pins creates two fanout entries");
    require(c.fanout_count(a) == 2, "two input pins count as two branches");
    require(c.num_branches() == 2 && c.num_lines() == 4, "repeated pins contribute two branch lines");
}

void test_forward_reference_topology() {
    fatag::Circuit c = fatag::parse_text(
        "INPUT(a)\n"
        "OUTPUT(x)\n"
        "x = NOT(y)\n"
        "y = NOT(a)\n");

    const int a = c.id_of.at("a");
    const int x = c.id_of.at("x");
    const int y = c.id_of.at("y");
    require(c.topo == std::vector<int>({a, y, x}), "topological order differs from definition order when needed");
    require(c.level[a] == 0 && c.level[y] == 1 && c.level[x] == 2, "forward-reference levels");
    require(c.depth == 2, "forward-reference circuit depth");
}

void test_gate_counts_and_summary() {
    fatag::Circuit c = fatag::parse_text(
        "INPUT(i0)\n"
        "INPUT(i1)\n"
        "OUTPUT(g1)\nOUTPUT(g2)\nOUTPUT(g3)\nOUTPUT(g4)\n"
        "OUTPUT(g5)\nOUTPUT(g6)\nOUTPUT(g7)\nOUTPUT(g8)\n"
        "g1 = AND(i0, i1)\n"
        "g2 = OR(i0, i1)\n"
        "g3 = NOT(i0)\n"
        "g4 = NAND(i0, i1)\n"
        "g5 = NOR(i0, i1)\n"
        "g6 = XOR(i0, i1)\n"
        "g7 = XNOR(i0, i1)\n"
        "g8 = BUFF(i0)\n");

    const auto counts = c.gate_type_counts();
    require(c.num_gates() == 8, "all eight supported gate kinds are represented");
    for (int count : counts) require(count == 1, "one gate counted for each gate kind");
    require(c.num_branches() == 14 && c.num_lines() == 24, "all fanout branches included in line count");
    const std::string summary = c.summary();
    require(summary.find("Primary inputs : 2\n") != std::string::npos, "summary PI line");
    require(summary.find("Primary outputs : 8\n") != std::string::npos, "summary PO line");
    require(summary.find("Gates : 8\n") != std::string::npos, "summary gate count line");
    require(summary.find("AND:1 OR:1 NOT:1 NAND:1 NOR:1 XOR:1 XNOR:1 BUFF:1") != std::string::npos,
            "summary gate-type counts and order");
    require(summary.find("Nets : 10\n") != std::string::npos, "summary net count line");
    require(summary.find("Lines : 24\n") != std::string::npos, "summary line count");
    require(summary.find("Levels (max depth) : 1\n") != std::string::npos, "summary depth");
}

}  // namespace

int main() {
    test_fanin_fanout_and_levels();
    test_branch_count_with_po_tap();
    test_repeated_fanin_pins_are_distinct_branches();
    test_forward_reference_topology();
    test_gate_counts_and_summary();
    std::cout << "Circuit checks passed: " << checks << '\n';
    return 0;
}
