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
    test_c17_and_determinism();
    std::cout << "ATPG checks passed: " << checks << '\n';
}
