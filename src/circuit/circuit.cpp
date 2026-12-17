#include "circuit.hpp"
#include <algorithm>
#include <deque>
#include <stdexcept>

namespace fatag {

const char* gate_type_name(GateType t) {
    switch (t) {
        case GateType::Input: return "INPUT";
        case GateType::And:   return "AND";
        case GateType::Or:    return "OR";
        case GateType::Not:   return "NOT";
        case GateType::Nand:  return "NAND";
        case GateType::Nor:   return "NOR";
        case GateType::Xor:   return "XOR";
        case GateType::Xnor:  return "XNOR";
        case GateType::Buff:  return "BUFF";
    }
    return "?";
}

Levelization levelize(const std::vector<std::vector<int>>& fanin) {
    const int n = static_cast<int>(fanin.size());
    std::vector<std::vector<int>> out(n);
    std::vector<int> indeg(n);
    for (int sink = 0; sink < n; ++sink) {
        indeg[sink] = static_cast<int>(fanin[sink].size());
        for (int src : fanin[sink]) out[src].push_back(sink);
    }
    std::deque<int> queue;
    for (int i = 0; i < n; ++i)
        if (indeg[i] == 0) queue.push_back(i);

    Levelization r;
    r.level.assign(n, 0);
    r.topo.reserve(n);
    while (!queue.empty()) {
        int u = queue.front();
        queue.pop_front();
        r.topo.push_back(u);
        if (!fanin[u].empty()) {
            int mx = 0;
            for (int f : fanin[u]) mx = std::max(mx, r.level[f]);
            r.level[u] = 1 + mx;
        }
        for (int v : out[u])
            if (--indeg[v] == 0) queue.push_back(v);
    }
    for (int i = 0; i < n; ++i)
        if (indeg[i] > 0) r.leftover.push_back(i);
    return r;
}

Circuit::Circuit(std::vector<std::string> names_, std::vector<GateType> gtype_,
                 std::vector<std::vector<int>> fanin_, std::vector<int> pis_,
                 std::vector<int> pos_, std::vector<int> line_of_)
    : names(std::move(names_)),
      gtype(std::move(gtype_)),
      fanin(std::move(fanin_)),
      pis(std::move(pis_)),
      pos(std::move(pos_)),
      line_of(std::move(line_of_)) {
    const int n = num_nets();
    id_of.reserve(names.size() * 2);
    for (int i = 0; i < n; ++i) id_of.emplace(names[i], i);

    fanout.assign(n, {});
    for (int sink = 0; sink < n; ++sink)
        for (int pin = 0; pin < static_cast<int>(fanin[sink].size()); ++pin)
            fanout[fanin[sink][pin]].emplace_back(sink, pin);

    is_po.assign(n, 0);
    for (int p : pos) is_po[p] = 1;

    Levelization lv = levelize(fanin);
    if (!lv.leftover.empty()) throw std::logic_error("Circuit built from a cyclic graph");
    topo = std::move(lv.topo);
    level = std::move(lv.level);
    depth = level.empty() ? 0 : *std::max_element(level.begin(), level.end());
}

int Circuit::num_branches() const {
    int total = 0;
    for (int i = 0; i < num_nets(); ++i) {
        int c = fanout_count(i);
        if (c > 1) total += c;
    }
    return total;
}

std::array<int, kNumGateKinds> Circuit::gate_type_counts() const {
    std::array<int, kNumGateKinds> counts{};
    for (GateType t : gtype)
        if (t != GateType::Input) ++counts[static_cast<int>(t) - 1];
    return counts;
}

std::string Circuit::summary() const {
    auto counts = gate_type_counts();
    std::string types;
    for (int k = 0; k < kNumGateKinds; ++k) {
        if (k) types += ' ';
        types += gate_type_name(static_cast<GateType>(k + 1));
        types += ':' + std::to_string(counts[k]);
    }
    std::string s;
    s += "Primary inputs : " + std::to_string(num_pis()) + "\n";
    s += "Primary outputs : " + std::to_string(num_pos()) + "\n";
    s += "Gates : " + std::to_string(num_gates()) + "\n";
    s += "Gate types : " + types + "\n";
    s += "Nets : " + std::to_string(num_nets()) + "\n";
    s += "Lines : " + std::to_string(num_lines()) + "\n";
    s += "Levels (max depth) : " + std::to_string(depth) + "\n";
    return s;
}

}  // namespace fatag
