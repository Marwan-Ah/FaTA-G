// ISCAS bench parser with the E01-E10 diagnostics (spec sections 5.1, 6).
//
// Two phases:
//   1. Line phase (file order): E02, E10, E01, E03, E04, E08.
//   2. Whole-netlist phase (only if phase 1 found nothing): E09, E06, E05, E07.
// Phase 2 is skipped after phase-1 errors because a malformed line may have
// been meant to define a net, which would cause misleading E05/E06 cascades.
#pragma once
#include <memory>
#include <string>
#include <vector>

#include "circuit.hpp"
#include "errors.hpp"

namespace fatag {

struct ParseResult {
    std::unique_ptr<Circuit> circuit;  // null iff errors is non-empty
    std::vector<ParseError> errors;    // all errors found, in report order
};

ParseResult check_text(const std::string& text);

// Throw BenchError on any error.
Circuit parse_text(const std::string& text);

// Throw IoError if the file cannot be read, BenchError on netlist errors.
Circuit parse_file(const std::string& path);

}  // namespace fatag
