// Parallel-pattern single stuck-at fault simulation with optional dropping.
#pragma once

#include <cstddef>
#include <chrono>
#include <vector>

#include "faults.hpp"
#include "sim.hpp"

namespace fatag {

using FaultSimulationTimeout = SimulationTimeout;

struct FaultDetection {
    StuckAtFault fault;
    bool detected = false;
    std::size_t first_detecting_pattern = static_cast<std::size_t>(-1);
    // With dropping enabled, only patterns from the first detecting 64-pattern
    // batch are recorded. With dropping disabled, this contains every pattern.
    std::vector<std::size_t> detecting_patterns;
};

struct FaultSimulationResult {
    std::size_t pattern_count = 0;
    std::size_t detected_count = 0;
    std::size_t undetected_count = 0;
    std::size_t fault_word_evaluations = 0;
    std::vector<FaultDetection> faults; // same order as the requested fault list
};

// Input words use simulate2's PI-major layout. Each active word represents up
// to 64 patterns. `faults` is explicit so callers can pass either collapsed or
// uncollapsed candidates. If dropping is enabled, a detected fault is skipped
// in all later words. No-drop evaluates every fault on every word.
FaultSimulationResult simulate_faults(const Circuit& circuit,
                                      const FaultModel& fault_model,
                                      const std::vector<StuckAtFault>& faults,
                                      std::size_t pattern_count,
                                      const std::vector<SimWord>& input_words,
                                      bool fault_dropping = true,
                                      std::chrono::steady_clock::time_point deadline =
                                          std::chrono::steady_clock::time_point::max());

}  // namespace fatag
