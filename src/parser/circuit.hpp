// Circuit graph: nets, gates, fanin/fanout, levels (spec section 4.1).
#pragma once
#include <array>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace fatag {

enum class GateType : unsigned char { Input, And, Or, Not, Nand, Nor, Xor, Xnor, Buff };

constexpr int kNumGateKinds = 8;  // AND OR NOT NAND NOR XOR XNOR BUFF (excludes Input)

const char* gate_type_name(GateType t);

struct Levelization {
    std::vector<int> topo;      // Kahn order
    std::vector<int> level;     // PIs = 0, gate = 1 + max(fanin levels)
    std::vector<int> leftover;  // non-empty iff the graph has a cycle
};

// Kahn's algorithm over fanin lists (net ids).
Levelization levelize(const std::vector<std::vector<int>>& fanin);

// Combinational netlist; treat as immutable after construction.
// Net ids: primary inputs first (declared INPUT order), then gate outputs in
// definition order. Every net is a stem; gtype[n] is Input for PIs.
class Circuit {
public:
    Circuit(std::vector<std::string> names, std::vector<GateType> gtype,
            std::vector<std::vector<int>> fanin, std::vector<int> pis,
            std::vector<int> pos, std::vector<int> line_of);

    std::vector<std::string> names;
    std::unordered_map<std::string, int> id_of;
    std::vector<GateType> gtype;
    std::vector<std::vector<int>> fanin;                    // source nets, netlist order
    std::vector<std::vector<std::pair<int, int>>> fanout;   // (sink net, input pin), gate pins only
    std::vector<int> pis;                                   // declared INPUT order
    std::vector<int> pos;                                   // declared OUTPUT order
    std::vector<char> is_po;
    std::vector<int> line_of;                               // definition line per net
    std::vector<int> topo;
    std::vector<int> level;
    int depth = 0;

    int num_nets() const { return static_cast<int>(names.size()); }
    int num_pis() const { return static_cast<int>(pis.size()); }
    int num_pos() const { return static_cast<int>(pos.size()); }
    int num_gates() const { return num_nets() - num_pis(); }

    // Gate input pins driven, plus 1 if the net is also a PO.
    int fanout_count(int net) const {
        return static_cast<int>(fanout[net].size()) + (is_po[net] ? 1 : 0);
    }
    int num_branches() const;  // sum of fanout over nets with fanout > 1
    int num_lines() const { return num_nets() + num_branches(); }

    // Counts in order AND OR NOT NAND NOR XOR XNOR BUFF.
    std::array<int, kNumGateKinds> gate_type_counts() const;

    // Spec 8.2 section-1 lines ("Key : value").
    std::string summary() const;
};

}  // namespace fatag
