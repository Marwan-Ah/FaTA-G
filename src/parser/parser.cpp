#include "parser.hpp"

#include <cerrno>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <unordered_map>
#include <unordered_set>

namespace fatag {
namespace {

bool is_space(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\v' || c == '\f'; }
bool is_alpha(char c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'); }
bool is_digit(char c) { return c >= '0' && c <= '9'; }

// Net names: letters, digits and _ . [ ] $  (spec 5.1)
bool is_name_char(char c) {
    return is_alpha(c) || is_digit(c) || c == '_' || c == '.' || c == '[' || c == ']' || c == '$';
}
bool is_valid_name(const std::string& s) {
    if (s.empty()) return false;
    for (char c : s)
        if (!is_name_char(c)) return false;
    return true;
}

std::string trim(const std::string& s) {
    size_t b = 0, e = s.size();
    while (b < e && is_space(s[b])) ++b;
    while (e > b && is_space(s[e - 1])) --e;
    return s.substr(b, e - b);
}

std::string upper(std::string s) {
    for (char& c : s)
        if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
    return s;
}

// Splits on \r\n, \n and \r so line numbers match what editors show.
std::vector<std::string> split_lines(const std::string& text) {
    std::vector<std::string> lines;
    size_t start = 0;
    if (text.size() >= 3 && static_cast<unsigned char>(text[0]) == 0xEF &&
        static_cast<unsigned char>(text[1]) == 0xBB && static_cast<unsigned char>(text[2]) == 0xBF)
        start = 3;  // UTF-8 BOM
    std::string cur;
    for (size_t i = start; i < text.size(); ++i) {
        char c = text[i];
        if (c == '\n') {
            lines.push_back(cur);
            cur.clear();
        } else if (c == '\r') {
            lines.push_back(cur);
            cur.clear();
            if (i + 1 < text.size() && text[i + 1] == '\n') ++i;
        } else {
            cur.push_back(c);
        }
    }
    lines.push_back(cur);
    return lines;
}

bool lookup_gate(const std::string& upper_name, GateType& out) {
    static const std::pair<const char*, GateType> table[] = {
        {"AND", GateType::And}, {"OR", GateType::Or},   {"NOT", GateType::Not},
        {"NAND", GateType::Nand}, {"NOR", GateType::Nor}, {"XOR", GateType::Xor},
        {"XNOR", GateType::Xnor}, {"BUFF", GateType::Buff}, {"BUF", GateType::Buff}};
    for (const auto& e : table)
        if (upper_name == e.first) {
            out = e.second;
            return true;
        }
    return false;
}

struct GateDef {
    std::string name;
    GateType type;
    std::vector<std::string> args;
    int line;
};

// Real cycle (signal-flow order) among `leftover` nodes: every leftover node
// has at least one fanin that is also leftover, so walking fanins must repeat.
std::vector<int> find_cycle(const std::vector<std::vector<int>>& fanin, const std::vector<int>& leftover) {
    std::vector<char> in_left(fanin.size(), 0);
    for (int v : leftover) in_left[v] = 1;
    std::vector<int> pos(fanin.size(), -1), path;
    int cur = leftover.front();
    while (pos[cur] < 0) {
        pos[cur] = static_cast<int>(path.size());
        path.push_back(cur);
        int nxt = -1;
        for (int f : fanin[cur])
            if (in_left[f]) {
                nxt = f;
                break;
            }
        cur = nxt;
    }
    std::vector<int> cycle(path.begin() + pos[cur], path.end());
    std::reverse(cycle.begin(), cycle.end());
    return cycle;
}

}  // namespace

ParseResult check_text(const std::string& text) {
    ParseResult result;
    auto& errors = result.errors;
    auto err = [&](const char* code, int line, std::string msg) {
        errors.push_back(ParseError{code, line, std::move(msg)});
    };

    std::vector<std::pair<std::string, int>> inputs, outputs;
    std::unordered_map<std::string, int> input_line, output_line, gate_index;
    std::vector<GateDef> gates;

    // ---------------- phase 1: line by line ----------------
    const std::vector<std::string> lines = split_lines(text);
    for (size_t li = 0; li < lines.size(); ++li) {
        const int lineno = static_cast<int>(li) + 1;
        std::string s = lines[li];
        size_t hash = s.find('#');
        if (hash != std::string::npos) s.resize(hash);
        s = trim(s);
        if (s.empty()) continue;

        size_t eq = s.find('=');
        if (eq != std::string::npos) {
            // ----- gate definition:  lhs = GATE(a, b, ...) -----
            std::string lhs = trim(s.substr(0, eq));
            std::string rest = trim(s.substr(eq + 1));
            size_t i = 0;
            while (i < rest.size() && (is_alpha(rest[i]) || is_digit(rest[i]) || rest[i] == '_')) ++i;
            std::string gname = rest.substr(0, i);
            size_t j = i;
            while (j < rest.size() && is_space(rest[j])) ++j;
            bool shape_ok = is_valid_name(lhs) && !gname.empty() && is_alpha(gname[0]) &&
                            j < rest.size() && rest[j] == '(' && rest.back() == ')' && rest.size() - 1 > j;
            if (!shape_ok) {
                err("E02", lineno, "malformed gate definition");
                continue;
            }
            std::string argstr = trim(rest.substr(j + 1, rest.size() - 1 - (j + 1)));

            std::string G = upper(gname);
            if (G == "DFF") {
                err("E10", lineno, "unsupported construct: DFF (sequential element)");
                continue;
            }
            GateType gt;
            if (!lookup_gate(G, gt)) {
                err("E01", lineno, "unknown gate type '" + gname + "'");
                continue;
            }

            std::vector<std::string> args;
            bool bad = false;
            if (!argstr.empty()) {
                size_t b = 0;
                while (true) {
                    size_t c = argstr.find(',', b);
                    std::string a = trim(argstr.substr(b, c == std::string::npos ? std::string::npos : c - b));
                    if (a.empty()) {
                        err("E02", lineno, "empty argument in gate input list");
                        bad = true;
                        break;
                    }
                    if (!is_valid_name(a)) {
                        err("E02", lineno, "invalid net name '" + a + "'");
                        bad = true;
                        break;
                    }
                    args.push_back(a);
                    if (c == std::string::npos) break;
                    b = c + 1;
                }
            }
            if (bad) continue;

            const bool unary = (gt == GateType::Not || gt == GateType::Buff);
            if ((unary && args.size() != 1) || (!unary && args.size() < 2)) {
                err("E03", lineno,
                    std::string(gate_type_name(gt)) + " requires " +
                        (unary ? "exactly 1 input" : "at least 2 inputs") + ", got " +
                        std::to_string(args.size()));
                continue;
            }
            auto in_it = input_line.find(lhs);
            auto g_it = gate_index.find(lhs);
            if (in_it != input_line.end() || g_it != gate_index.end()) {
                int first = in_it != input_line.end() ? in_it->second : gates[g_it->second].line;
                err("E04", lineno,
                    "net '" + lhs + "' has more than one driver (first defined at line " +
                        std::to_string(first) + ")");
                continue;
            }
            gate_index[lhs] = static_cast<int>(gates.size());
            gates.push_back(GateDef{lhs, gt, std::move(args), lineno});
        } else {
            // ----- declaration:  INPUT(x) / OUTPUT(x) -----
            std::string kind;
            size_t i = 0;
            std::string head5 = upper(s.substr(0, 5)), head6 = upper(s.substr(0, 6));
            if (head5 == "INPUT") { kind = "INPUT"; i = 5; }
            else if (head6 == "OUTPUT") { kind = "OUTPUT"; i = 6; }
            while (i < s.size() && is_space(s[i])) ++i;
            if (kind.empty() || i >= s.size() || s[i] != '(' || s.back() != ')' || s.size() - 1 <= i) {
                err("E02", lineno, "malformed line");
                continue;
            }
            std::string name = trim(s.substr(i + 1, s.size() - 1 - (i + 1)));
            if (!is_valid_name(name)) {
                err("E02", lineno, kind + " needs a valid net name, got '" + name + "'");
                continue;
            }
            if (kind == "INPUT") {
                auto it = input_line.find(name);
                if (it != input_line.end()) {
                    err("E08", lineno, "duplicate INPUT '" + name + "' (first at line " + std::to_string(it->second) + ")");
                } else if (gate_index.count(name)) {
                    err("E04", lineno,
                        "net '" + name + "' is declared INPUT but driven by a gate (line " +
                            std::to_string(gates[gate_index[name]].line) + ")");
                } else {
                    input_line[name] = lineno;
                    inputs.emplace_back(name, lineno);
                }
            } else {
                auto it = output_line.find(name);
                if (it != output_line.end()) {
                    err("E08", lineno, "duplicate OUTPUT '" + name + "' (first at line " + std::to_string(it->second) + ")");
                } else {
                    output_line[name] = lineno;
                    outputs.emplace_back(name, lineno);
                }
            }
        }
    }
    if (!errors.empty()) return result;

    // ---------------- phase 2: whole netlist ----------------
    if (inputs.empty()) err("E09", 0, "no INPUT declared");
    if (outputs.empty()) err("E09", 0, "no OUTPUT declared");

    auto is_defined = [&](const std::string& n) { return input_line.count(n) || gate_index.count(n); };
    for (const auto& o : outputs)
        if (!is_defined(o.first))
            err("E06", o.second, "OUTPUT '" + o.first + "' is not a declared INPUT or gate output");

    std::unordered_set<std::string> reported;
    for (const auto& g : gates)
        for (const auto& a : g.args)
            if (!is_defined(a) && reported.insert(a).second)
                err("E05", g.line, "net '" + a + "' is used as an input but never defined");

    std::vector<std::string> names;
    std::vector<GateType> gtype;
    std::vector<int> line_of;
    std::unordered_map<std::string, int> id_of;
    for (const auto& in : inputs) {
        id_of[in.first] = static_cast<int>(names.size());
        names.push_back(in.first);
        gtype.push_back(GateType::Input);
        line_of.push_back(in.second);
    }
    for (const auto& g : gates) {
        id_of[g.name] = static_cast<int>(names.size());
        names.push_back(g.name);
        gtype.push_back(g.type);
        line_of.push_back(g.line);
    }
    std::vector<std::vector<int>> fanin(names.size());
    for (size_t k = 0; k < gates.size(); ++k)
        for (const auto& a : gates[k].args) {
            auto it = id_of.find(a);
            if (it != id_of.end()) fanin[inputs.size() + k].push_back(it->second);  // undefined nets already reported
        }

    Levelization lv = levelize(fanin);
    if (!lv.leftover.empty()) {
        std::vector<int> cycle = find_cycle(fanin, lv.leftover);
        std::string path;
        int min_line = line_of[cycle.front()];
        for (int v : cycle) {
            path += names[v] + " -> ";
            if (line_of[v] < min_line) min_line = line_of[v];
        }
        path += names[cycle.front()];
        err("E07", min_line, "combinational loop: " + path);
    }
    if (!errors.empty()) return result;

    std::vector<int> pis(inputs.size()), pos;
    for (size_t i = 0; i < inputs.size(); ++i) pis[i] = static_cast<int>(i);
    for (const auto& o : outputs) pos.push_back(id_of[o.first]);
    result.circuit = std::make_unique<Circuit>(std::move(names), std::move(gtype), std::move(fanin),
                                               std::move(pis), std::move(pos), std::move(line_of));
    return result;
}

Circuit parse_text(const std::string& text) {
    ParseResult r = check_text(text);
    if (!r.errors.empty()) throw BenchError(std::move(r.errors));
    return std::move(*r.circuit);
}

Circuit parse_file(const std::string& path) {
    std::error_code ec;
    if (std::filesystem::is_directory(path, ec))
        throw IoError("cannot read '" + path + "': Is a directory");
    std::ifstream in(path, std::ios::binary);
    if (!in) throw IoError("cannot read '" + path + "': " + std::strerror(errno));
    std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (in.bad()) throw IoError("cannot read '" + path + "': read error");
    return parse_text(text);
}

}  // namespace fatag
