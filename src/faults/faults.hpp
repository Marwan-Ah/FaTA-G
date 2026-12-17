// Fault sites, stuck-at faults, and structural equivalence collapsing.
#pragma once

#include <cstddef>
#include <vector>

#include "circuit.hpp"

namespace fatag {

enum class FaultLineKind : unsigned char { Stem, GateBranch, PrimaryOutputBranch };
enum class StuckValue : unsigned char { SA0, SA1 };
enum class CollapseMode : unsigned char { None, StructuralEquivalence };

struct FaultLine {
    int net_id = -1;
    FaultLineKind kind = FaultLineKind::Stem;
    int sink_gate = -1;  // set for GateBranch only
    int input_pin = -1;  // set for GateBranch only
};

struct StuckAtFault {
    std::size_t line_id = 0;
    StuckValue stuck = StuckValue::SA0;
};

inline bool operator==(const StuckAtFault& a, const StuckAtFault& b) {
    return a.line_id == b.line_id && a.stuck == b.stuck;
}

struct FaultClass {
    StuckAtFault representative;
    std::vector<StuckAtFault> members;
};

struct FaultModel {
    static constexpr std::size_t kNoLine = static_cast<std::size_t>(-1);

    std::vector<FaultLine> lines;
    std::vector<StuckAtFault> uncollapsed_faults;
    std::vector<StuckAtFault> collapsed_faults;
    std::vector<FaultClass> equivalence_classes;

    // Lookup tables useful to fault simulation:
    std::vector<std::size_t> stem_line_ids;                    // indexed by net ID
    std::vector<std::vector<std::size_t>> gate_input_line_ids; // [sink gate][input pin]
    std::vector<std::size_t> po_line_ids;                      // indexed by net ID; kNoLine if not PO
};

// Creates one stem for every net. When a net has more than one destination,
// it also creates one branch per gate pin and one branch for a PO tap.
// StructuralEquivalence collapses only equivalent faults; None keeps all.
FaultModel build_fault_model(const Circuit& circuit,
                             CollapseMode mode = CollapseMode::StructuralEquivalence);

}  // namespace fatag
