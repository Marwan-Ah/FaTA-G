#include "atpg.hpp"
#include "parser.hpp"

#include <cstdlib>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
int checks = 0;
void require(bool ok, const std::string& msg) {
    ++checks;
    if (!ok) { std::cerr << "FAIL: " << msg << '\n'; std::exit(1); }
}

std::vector<fatag::SimWord> pack(const fatag::Circuit& c,
                                 const std::vector<fatag::AtpgVector>& ps) {
    const std::size_t words = ps.size() / 64 + (ps.size() % 64 != 0);
    std::vector<fatag::SimWord> bits(c.pis.size() * words, 0);
    for (std::size_t p = 0; p < ps.size(); ++p)
        for (std::size_t i = 0; i < c.pis.size(); ++i)
            if (ps[p].pi_values[i]) bits[i * words + p / 64] |= fatag::SimWord{1} << (p % 64);
    return bits;
}

void test_detect_and_compact() {
    const auto c = fatag::parse_text("INPUT(a)\nINPUT(b)\nOUTPUT(y)\ny = AND(a, b)\n");
    const auto m = fatag::build_fault_model(c, fatag::CollapseMode::None);
    fatag::AtpgOptions o; o.random_pattern_count = 0; o.backtrack_limit = 100;
    o.x_fill = fatag::XFillMode::Zero;
    const auto r = fatag::generate_tests(c, m, m.uncollapsed_faults, o);
    require(r.faults.size() == m.uncollapsed_faults.size(), "one result per requested fault");
    for (const auto& f : r.faults) require(f.status == fatag::AtpgStatus::Detected,
                                           "AND circuit stuck-at faults are detected");
    require(r.pattern_count_before_compaction >= r.pattern_count_after_compaction,
            "compaction does not increase pattern count");
    const auto sim = fatag::simulate_faults(c, m, m.uncollapsed_faults, r.patterns.size(),
                                             pack(c, r.patterns), false);
    for (const auto& f : sim.faults) require(f.detected, "compacted set still detects every fault");
}

void test_proof_and_abort() {
    const auto c = fatag::parse_text(
        "INPUT(a)\nINPUT(b)\nOUTPUT(y)\nx = AND(a, b)\ny = OR(a, x)\n");
    const auto m = fatag::build_fault_model(c, fatag::CollapseMode::None);
    const std::size_t x = static_cast<std::size_t>(c.id_of.at("x"));
    const std::size_t b_branch = m.gate_input_line_ids[x][1];
    const fatag::StuckAtFault redundant{b_branch, fatag::StuckValue::SA0};
    fatag::AtpgOptions o; o.random_pattern_count = 0; o.backtrack_limit = 100;
    auto result = fatag::generate_tests(c, m, {redundant}, o);
    require(result.faults[0].status == fatag::AtpgStatus::Undetectable,
            "redundant branch fault declared undetectable only after full search");
    o.backtrack_limit = 0;
    result = fatag::generate_tests(c, m, {redundant}, o);
    require(result.faults[0].status == fatag::AtpgStatus::Aborted,
            "search limit prevents a false undetectable proof");
}

void test_branch_masking_and_reconvergence() {
    // One branch may be unobservable even though another path from the
    // same source is observable. Check every fault against all PI vectors.
    for (const auto& netlist : {
        "INPUT(a)\nINPUT(b)\nOUTPUT(y)\nn=NOT(b)\nx=AND(a,n)\ny=AND(x,b)\nz=BUFF(a)\nOUTPUT(z)\n",
        "INPUT(a)\nINPUT(b)\nOUTPUT(y)\nn=NOT(b)\nx=OR(a,n)\ny=OR(x,b)\nOUTPUT(a)\n",
        "INPUT(a)\nINPUT(b)\nOUTPUT(y)\nx=AND(a,a)\ny=XOR(x,b)\n",
        "INPUT(a)\nINPUT(b)\nOUTPUT(y)\nx=NAND(a,b)\ny=NOR(x,a)\n"}) {
        const auto c = fatag::parse_text(netlist);
        const auto m = fatag::build_fault_model(c, fatag::CollapseMode::None);
        const auto& faults = m.uncollapsed_faults;
        const auto truth = fatag::simulate_faults(c, m, faults, 4, {0b1100, 0b1010}, false);
        fatag::AtpgOptions options;
        options.random_pattern_count = 0;
        const auto result = fatag::generate_tests(c, m, faults, options);
        for (std::size_t i = 0; i < faults.size(); ++i) {
            const auto expected = truth.faults[i].detected ? fatag::AtpgStatus::Detected
                                                           : fatag::AtpgStatus::Undetectable;
            require(result.faults[i].status == expected, "branch proof agrees with exhaustive simulation");
        }
    }
}

void test_one_bit_search() {
    const auto c = fatag::parse_file("benchmarks/iscas85/c432.bench");
    const auto m = fatag::build_fault_model(c);
    const auto line = m.gate_input_line_ids[c.id_of.at("N198")][1];
    const std::vector<fatag::StuckAtFault> target{{line, fatag::StuckValue::SA0}};
    fatag::AtpgOptions options;
    options.random_pattern_count = 65; // a partial last word must keep its padding clear
    options.backtrack_limit = 1;
    const auto r = fatag::generate_tests(c, m, target, options);
    require(r.random_patterns_used == 65 && r.faults[0].backtracks > 0,
            "the random phase and initial PI choice miss this branch");
    require(r.faults[0].status == fatag::AtpgStatus::Detected && r.patterns.size() == 1,
            "a one-bit neighbor detects the target after the search stalls");
    const auto sim = fatag::simulate_faults(c, m, target, r.patterns.size(), pack(c, r.patterns), false);
    require(sim.detected_count == 1, "the retained neighbor replays successfully");
    options.backtrack_limit = 0;
    require(fatag::generate_tests(c, m, target, options).faults[0].status == fatag::AtpgStatus::Aborted,
            "zero search budget disables neighbor trials");
}

void test_c17_and_determinism() {
    const auto c = fatag::parse_file("benchmarks/iscas85/c17.bench");
    const auto m = fatag::build_fault_model(c, fatag::CollapseMode::None);
    fatag::AtpgOptions o; o.random_pattern_count = 0; o.backtrack_limit = 5000;
    const auto a = fatag::generate_tests(c, m, m.uncollapsed_faults, o);
    const auto b = fatag::generate_tests(c, m, m.uncollapsed_faults, o);
    require(a.faults.size() == 34, "c17 has 34 uncollapsed fault targets");
    for (std::size_t i = 0; i < a.faults.size(); ++i) {
        require(a.faults[i].status == fatag::AtpgStatus::Detected,
                "PODEM detects every c17 fault");
        require(a.faults[i].status == b.faults[i].status &&
                a.faults[i].backtracks == b.faults[i].backtracks,
                "PODEM result is repeatable");
    }
    const auto checked = fatag::simulate_faults(c, m, m.uncollapsed_faults, a.patterns.size(),
                                                pack(c, a.patterns), false);
    for (const auto& f : checked.faults) require(f.detected, "c17 final set passes fault simulation");

    o.random_pattern_count = 256; o.seed = 7;
    const auto random_a = fatag::generate_tests(c, m, m.uncollapsed_faults, o);
    const auto random_b = fatag::generate_tests(c, m, m.uncollapsed_faults, o);
    require(random_a.random_patterns_used > 0 && random_a.random_patterns_used <= 256,
            "seeded random phase runs within its configured budget");
    for (const auto& f : random_a.faults) require(f.status == fatag::AtpgStatus::Detected,
                                                   "random phase plus PODEM detects all c17 faults");
    require(random_a.pattern_count_before_compaction == random_b.pattern_count_before_compaction &&
            random_a.patterns.size() == random_b.patterns.size(), "seeded generation has stable vector counts");
    for (std::size_t p = 0; p < random_a.patterns.size(); ++p)
        require(random_a.patterns[p].pi_values == random_b.patterns[p].pi_values,
                "fixed seed produces identical compacted patterns");
}
}

int main() {
    test_detect_and_compact();
    test_proof_and_abort();
    test_branch_masking_and_reconvergence();
    test_one_bit_search();
    test_c17_and_determinism();
    std::cout << "ATPG checks passed: " << checks << '\n';
}
