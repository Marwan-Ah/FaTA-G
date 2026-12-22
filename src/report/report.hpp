// Deterministic plain-text and JSON reporting with consistency checks.
#pragma once

#include <cstdint>
#include <string>

#include "atpg.hpp"

namespace fatag {

struct ReportOptions {
    std::string circuit_name;
    std::uint32_t seed = 1;
    CollapseMode collapse = CollapseMode::StructuralEquivalence;
    std::size_t random_pattern_count = 256;
    std::size_t backtrack_limit = 1000;
    std::size_t time_limit_seconds = 60;
    double cpu_seconds = -1; // Negative when no timing measurement was supplied.
};

struct ReportPair {
    std::string text;
    std::string json;
};

// Throws std::logic_error if counts, vectors, or pattern totals are inconsistent.
void validate_report_consistency(const Circuit& circuit,
                                 const std::vector<StuckAtFault>& evaluated_faults,
                                 const AtpgResult& atpg);

ReportPair build_report(const Circuit& circuit, const FaultModel& fault_model,
                        const std::vector<StuckAtFault>& evaluated_faults,
                        const AtpgResult& atpg, const ReportOptions& options);

} // namespace fatag
