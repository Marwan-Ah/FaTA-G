// Automatic test pattern generation: random patterns followed by PODEM-style
// guided exhaustive PI decisions, X-fill, fault dropping, and compaction.
#pragma once

#include <cstddef>
#include <cstdint>
#include <chrono>
#include <vector>

#include "faultsim.hpp"

namespace fatag {

enum class AtpgStatus : unsigned char { Detected, Undetectable, Aborted };
enum class XFillMode : unsigned char { Zero, Random };

struct AtpgOptions {
    std::uint32_t seed = 1;
    std::size_t random_pattern_count = 256;
    std::size_t backtrack_limit = 1000;
    std::chrono::milliseconds time_limit{60000};
    XFillMode x_fill = XFillMode::Random;
    bool fault_dropping = true;
};

struct AtpgFaultResult {
    StuckAtFault fault;
    AtpgStatus status = AtpgStatus::Aborted;
    std::vector<Logic3> pi_cube; // meaningful for detected faults; X denotes don't-care
    std::size_t backtracks = 0;
    std::size_t first_vector = 0; // One-based index in final patterns, zero if undetected.
};

struct AtpgVector {
    std::vector<unsigned char> pi_values; // PI order; each entry is 0 or 1
};

struct AtpgResult {
    std::vector<AtpgFaultResult> faults; // same order as requested faults
    std::vector<AtpgVector> patterns_before_compaction;
    std::vector<AtpgVector> patterns;
    std::size_t random_patterns_used = 0;
    std::size_t pattern_count_before_compaction = 0;
    std::size_t pattern_count_after_compaction = 0;
    bool time_limit_reached = false;
};

AtpgResult generate_tests(const Circuit& circuit, const FaultModel& fault_model,
                          const std::vector<StuckAtFault>& faults,
                          const AtpgOptions& options = AtpgOptions{});

const char* atpg_status_name(AtpgStatus status);

} // namespace fatag
