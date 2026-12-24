#include "report.hpp"

#include <algorithm>
#include <iomanip>
#include <cmath>
#include <ctime>
#include <map>
#include <sstream>
#include <stdexcept>
#include <tuple>

namespace fatag {
namespace {

struct Counts { std::size_t total=0, detected=0, undetectable=0, aborted=0; };

Counts count_statuses(const std::vector<AtpgFaultResult>& faults) {
    Counts c; c.total = faults.size();
    for (const auto& f : faults) {
        switch (f.status) {
            case AtpgStatus::Detected: ++c.detected; break;
            case AtpgStatus::Undetectable: ++c.undetectable; break;
            case AtpgStatus::Aborted: ++c.aborted; break;
            default: throw std::logic_error("invalid ATPG status in report");
        }
    }
    return c;
}

std::string metric(std::size_t numerator, std::size_t denominator) {
    if (denominator == 0) return "N/A";
    // Explicit half-up rounding to two percentage points, independent of iostream rounding.
    const double value = static_cast<double>(numerator) * 100.0 / static_cast<double>(denominator);
    const double rounded = std::floor(value * 100.0 + 0.5) / 100.0;
    std::ostringstream s; s.setf(std::ios::fixed); s.precision(2); s << rounded << '%';
    return s.str();
}

std::string report_date() {
    const std::time_t now = std::time(nullptr);
    const std::tm* local = std::localtime(&now);
    if (local == nullptr) return "N/A";
    char value[17] = {};
    if (std::strftime(value, sizeof(value), "%Y-%m-%d %H:%M", local) == 0) return "N/A";
    return value;
}

std::string json_escape(const std::string& value) {
    std::string out; out.reserve(value.size()+2);
    for (unsigned char c : value) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default: if (c < 0x20) { const char hex[]="0123456789abcdef"; out += "\\u00"; out += hex[c>>4]; out += hex[c&15]; }
                     else out += static_cast<char>(c);
        }
    }
    return out;
}

std::string pattern_string(const AtpgVector& pattern) {
    std::string s; s.reserve(pattern.pi_values.size());
    for (unsigned char bit : pattern.pi_values) s += bit ? '1' : '0';
    return s;
}

using GroupKey = std::pair<std::string, int>;
std::map<GroupKey, Counts> grouped_counts(const Circuit& circuit, const FaultModel& model,
                                           const std::vector<AtpgFaultResult>& faults) {
    std::map<GroupKey, Counts> groups;
    for (const auto& result : faults) {
        if (result.fault.line_id >= model.lines.size()) throw std::logic_error("report fault line is invalid");
        const FaultLine& line = model.lines[result.fault.line_id];
        const int net = line.net_id;
        if (net < 0 || net >= circuit.num_nets()) throw std::logic_error("report line net is invalid");
        Counts& c = groups[GroupKey{gate_type_name(circuit.gtype[static_cast<std::size_t>(net)]),
                                   circuit.level[static_cast<std::size_t>(net)]}];
        ++c.total;
        switch (result.status) {
            case AtpgStatus::Detected: ++c.detected; break;
            case AtpgStatus::Undetectable: ++c.undetectable; break;
            case AtpgStatus::Aborted: ++c.aborted; break;
            default: throw std::logic_error("invalid ATPG status in report group");
        }
    }
    return groups;
}

std::string numbered_id(char prefix, std::size_t number) {
    std::ostringstream out;
    out << prefix << std::setfill('0') << std::setw(3) << number;
    return out.str();
}

std::string line_name(const Circuit& circuit, const FaultLine& line) {
    std::string name = circuit.names.at(line.net_id);
    if (line.kind == FaultLineKind::GateBranch)
        name += " -> " + circuit.names.at(line.sink_gate) + "[" + std::to_string(line.input_pin + 1) + "]";
    if (line.kind == FaultLineKind::PrimaryOutputBranch) name += " -> PO";
    return name;
}

template<typename Value>
void field(std::ostream& out, const std::string& label, const Value& value, int width) {
    out << "   " << std::left << std::setw(width) << label << " : " << value << '\n';
}

template<typename Key>
std::string coverage_list(const std::map<Key, Counts>& groups, const char* prefix = "") {
    std::ostringstream out;
    for (const auto& entry : groups) {
        if (entry.first != groups.begin()->first) out << ' ';
        out << prefix << entry.first << ':' << metric(entry.second.detected, entry.second.total);
    }
    return groups.empty() ? "N/A" : out.str();
}

std::size_t count_sa0(const std::vector<StuckAtFault>& faults) {
    return static_cast<std::size_t>(std::count_if(faults.begin(), faults.end(),
        [](const StuckAtFault& f) { return f.stuck == StuckValue::SA0; }));
}

void fault_totals(std::ostream& out, const std::string& label, const std::vector<StuckAtFault>& faults) {
    const auto zeros = std::count_if(faults.begin(), faults.end(),
        [](const StuckAtFault& f) { return f.stuck == StuckValue::SA0; });
    field(out, label + " faults", faults.size(), 20);
    field(out, label + " SA0", zeros, 20);
    field(out, label + " SA1", faults.size() - zeros, 20);
}

void write_counts_json(std::ostream& out, const Counts& c) {
    out << "{\"total\":" << c.total << ",\"detected\":" << c.detected
        << ",\"undetectable\":" << c.undetectable << ",\"aborted\":" << c.aborted
        << ",\"FC\":\"" << metric(c.detected,c.total) << "\",\"TC\":\""
        << metric(c.detected,c.total-c.undetectable) << "\",\"AE\":\""
        << metric(c.detected+c.undetectable,c.total) << "\"}";
}

} // namespace

void validate_report_consistency(const Circuit& circuit,
                                 const std::vector<StuckAtFault>& evaluated_faults,
                                 const AtpgResult& atpg) {
    if (atpg.faults.size() != evaluated_faults.size())
        throw std::logic_error("fault result count differs from evaluated fault list");
    for (std::size_t i=0;i<evaluated_faults.size();++i)
        if (!(atpg.faults[i].fault == evaluated_faults[i]))
            throw std::logic_error("fault results are not in evaluated-list order");
    const Counts c = count_statuses(atpg.faults);
    if (c.detected+c.undetectable+c.aborted != c.total)
        throw std::logic_error("fault status counts do not sum to total");
    if (atpg.pattern_count_before_compaction != atpg.patterns_before_compaction.size())
        throw std::logic_error("pre-compaction pattern count is inconsistent");
    if (atpg.pattern_count_after_compaction != atpg.patterns.size())
        throw std::logic_error("post-compaction pattern count is inconsistent");
    if (atpg.pattern_count_after_compaction > atpg.pattern_count_before_compaction)
        throw std::logic_error("compaction increased the pattern count");
    auto validate_patterns = [&](const std::vector<AtpgVector>& patterns) {
        for (const auto& p : patterns) {
            if (p.pi_values.size() != circuit.pis.size())
                throw std::logic_error("pattern PI width is invalid");
            for (unsigned char b : p.pi_values)
                if (b > 1) throw std::logic_error("pattern is not binary");
        }
    };
    validate_patterns(atpg.patterns_before_compaction);
    validate_patterns(atpg.patterns);
}

ReportPair build_report(const Circuit& circuit, const FaultModel& fault_model,
                        const std::vector<StuckAtFault>& evaluated_faults,
                        const AtpgResult& atpg, const ReportOptions& options) {
    validate_report_consistency(circuit,evaluated_faults,atpg);
    const Counts c = count_statuses(atpg.faults);
    const auto groups = grouped_counts(circuit,fault_model,atpg.faults);
    Counts grouped_total;
    for (const auto& group : groups) {
        grouped_total.total += group.second.total;
        grouped_total.detected += group.second.detected;
        grouped_total.undetectable += group.second.undetectable;
        grouped_total.aborted += group.second.aborted;
    }
    if (grouped_total.total != c.total || grouped_total.detected != c.detected ||
        grouped_total.undetectable != c.undetectable || grouped_total.aborted != c.aborted)
        throw std::logic_error("coverage-by-category counts do not sum to overall counts");
    const std::size_t effective = c.total-c.undetectable;

    std::ostringstream text;
    const std::string rule(56, '=');
    const auto basename = options.circuit_name.substr(options.circuit_name.find_last_of("/\\") + 1);
    text << rule << "\n  FaTA-G Fault Analysis Report\n";
    field(text, "Netlist", basename.empty() ? "N/A" : basename, 7);
    field(text, "Date", report_date(), 7);
    text << rule << "\n\n1. CIRCUIT STATISTICS\n";
    field(text, "Primary inputs", circuit.num_pis(), 18);
    field(text, "Primary outputs", circuit.num_pos(), 18);
    field(text, "Gates", circuit.num_gates(), 18);
    const auto types = circuit.gate_type_counts();
    std::ostringstream gate_types;
    for (int k = 0; k < kNumGateKinds; ++k) {
        if (k) gate_types << ' ';
        gate_types << gate_type_name(static_cast<GateType>(k + 1)) << ':' << types[k];
    }
    field(text, "Gate types", gate_types.str(), 18);
    field(text, "Nets", circuit.num_nets(), 18);
    field(text, "Lines", circuit.num_lines(), 18);
    field(text, "Levels (max depth)", circuit.depth, 18);

    text << "\n2. FAULT LIST\n";
    fault_totals(text, "Uncollapsed", fault_model.uncollapsed_faults);
    const bool collapsed = options.collapse != CollapseMode::None;
    field(text, "Collapsing method", collapsed ? "equivalence" : "none", 20);
    fault_totals(text, "Collapsed", fault_model.collapsed_faults);
    field(text, "Evaluated list", collapsed ? "collapsed" : "uncollapsed", 20);

    text << "\n3. TEST PATTERN GENERATION\n";
    field(text, "Algorithm", "Random patterns + PODEM-style guided search", 28);
    field(text, "Seed", options.seed, 28);
    field(text, "Backtrack limit", options.backtrack_limit, 28);
    field(text, "Time limit (s)", options.time_limit_seconds, 28);
    field(text, "Patterns (before compaction)", atpg.pattern_count_before_compaction, 28);
    field(text, "Patterns (after compaction)", atpg.pattern_count_after_compaction, 28);
    field(text, "Faults detected", c.detected, 28);
    field(text, "Undetectable", c.undetectable, 28);
    field(text, "Aborted", c.aborted, 28);
    std::ostringstream cpu;
    if (options.cpu_seconds >= 0) cpu << std::fixed << std::setprecision(2) << options.cpu_seconds;
    field(text, "CPU time (s)", cpu.str().empty() ? "N/A" : cpu.str(), 28);

    Counts polarities[2];
    std::map<std::string, Counts> drivers;
    std::map<int, Counts> levels;
    for (const auto& f : atpg.faults) {
        const int net = fault_model.lines.at(f.fault.line_id).net_id;
        for (auto* group : {&polarities[static_cast<int>(f.fault.stuck)],
                            &drivers[gate_type_name(circuit.gtype.at(net))],
                            &levels[circuit.level.at(net)]}) {
            ++group->total;
            if (f.status == AtpgStatus::Detected) ++group->detected;
        }
    }
    text << "\n4. FAULT COVERAGE ANALYSIS\n";
    field(text, "Fault coverage (FC)", metric(c.detected,c.total), 24);
    field(text, "Test coverage (TC)", metric(c.detected,effective), 24);
    field(text, "ATPG effectiveness (AE)", metric(c.detected+c.undetectable,c.total), 24);
    field(text, "SA0 fault coverage", metric(polarities[0].detected, polarities[0].total), 24);
    field(text, "SA1 fault coverage", metric(polarities[1].detected, polarities[1].total), 24);
    field(text, "Coverage by driver type", coverage_list(drivers), 24);
    field(text, "Coverage by level", coverage_list(levels, "L"), 24);

    text << "\n5. DETECTION TABLE (first detecting vector)\n";
    std::size_t width = 4;
    for (const auto& f : atpg.faults)
        width = std::max(width, line_name(circuit, fault_model.lines.at(f.fault.line_id)).size());
    const auto id_width = std::max(std::size_t{8}, numbered_id('F', atpg.faults.size()).size());
    text << "   " << std::setw(id_width) << "Fault id" << " | " << std::setw(width) << "Line"
         << " | Type | Detecting vector(s)\n";
    for (std::size_t i = 0; i < atpg.faults.size(); ++i) {
        const auto& f = atpg.faults[i];
        text << "   " << std::setw(id_width) << numbered_id('F', i + 1) << " | "
             << std::setw(width) << line_name(circuit, fault_model.lines.at(f.fault.line_id))
             << " | " << (f.fault.stuck == StuckValue::SA0 ? "SA0 " : "SA1 ") << " | "
             << (f.first_vector ? numbered_id('v', f.first_vector) : atpg_status_name(f.status)) << '\n';
    }
    text << "\nAPPENDIX A: TEST VECTORS\n";
    for (std::size_t i = 0; i < atpg.patterns.size(); ++i)
        text << "   " << numbered_id('v', i + 1) << ' ' << pattern_string(atpg.patterns[i]) << '\n';

    // JSON companion (spec section 8.4): top-level keys circuit, faults, atpg,
    // coverage, detection_table and vectors mirror sections 1 to 5 and Appendix A
    // of the text report. Every value is taken from the same variables as the text.
    const auto& uncollapsed = fault_model.uncollapsed_faults;
    const auto& collapsed_list = fault_model.collapsed_faults;
    const auto uncollapsed_sa0 = count_sa0(uncollapsed);
    const auto collapsed_sa0 = count_sa0(collapsed_list);
    auto fault_count_json = [](std::ostream& out, std::size_t total, std::size_t sa0) {
        out << "{\"total\":" << total << ",\"sa0\":" << sa0 << ",\"sa1\":" << total - sa0 << '}';
    };
    std::ostringstream json;
    json << "{\n  \"schema\":\"FaTA-G-report-v2\",\n  \"circuit\":{\"netlist\":\"" << json_escape(basename)
         << "\",\"source\":\"" << json_escape(options.circuit_name)
         << "\",\"primary_inputs\":" << circuit.num_pis()
         << ",\"primary_outputs\":" << circuit.num_pos() << ",\"gates\":" << circuit.num_gates()
         << ",\"gate_types\":{";
    for (int k = 0; k < kNumGateKinds; ++k) {
        if (k) json << ',';
        json << '"' << gate_type_name(static_cast<GateType>(k + 1)) << "\":" << types[k];
    }
    json << "},\"nets\":" << circuit.num_nets() << ",\"lines\":" << circuit.num_lines()
         << ",\"levels\":" << circuit.depth << "},\n  \"faults\":{\"uncollapsed\":";
    fault_count_json(json, uncollapsed.size(), uncollapsed_sa0);
    json << ",\"collapsing_method\":\"" << (collapsed ? "equivalence" : "none") << "\",\"collapsed\":";
    fault_count_json(json, collapsed_list.size(), collapsed_sa0);
    json << ",\"evaluated_list\":\"" << (collapsed ? "collapsed" : "uncollapsed")
         << "\",\"evaluated_total\":" << c.total << "},\n  \"atpg\":{\"algorithm\":\"Random patterns + PODEM-style guided search\",\"seed\":"
         << options.seed << ",\"backtrack_limit\":" << options.backtrack_limit
         << ",\"time_limit_s\":" << options.time_limit_seconds
         << ",\"random_pattern_budget\":" << options.random_pattern_count
         << ",\"random_patterns_used\":" << atpg.random_patterns_used
         << ",\"patterns_before_compaction\":" << atpg.pattern_count_before_compaction
         << ",\"patterns_after_compaction\":" << atpg.pattern_count_after_compaction
         << ",\"detected\":" << c.detected << ",\"undetectable\":" << c.undetectable
         << ",\"aborted\":" << c.aborted << ",\"cpu_time_s\":";
    if (options.cpu_seconds >= 0) json << std::fixed << std::setprecision(2) << options.cpu_seconds;
    else json << "null";
    json << "},\n  \"coverage\":{\"FC\":\"" << metric(c.detected,c.total) << "\",\"TC\":\""
         << metric(c.detected,effective) << "\",\"AE\":\"" << metric(c.detected+c.undetectable,c.total)
         << "\",\"sa0_coverage\":\"" << metric(polarities[0].detected, polarities[0].total)
         << "\",\"sa1_coverage\":\"" << metric(polarities[1].detected, polarities[1].total)
         << "\",\"by_driver_type\":[";
    bool first = true;
    for (const auto& d : drivers) {
        if (!first) json << ',';
        first = false;
        json << "{\"driver_type\":\"" << d.first << "\",\"total\":" << d.second.total
             << ",\"detected\":" << d.second.detected << ",\"coverage\":\""
             << metric(d.second.detected, d.second.total) << "\"}";
    }
    json << "],\"by_level\":[";
    first = true;
    for (const auto& l : levels) {
        if (!first) json << ',';
        first = false;
        json << "{\"level\":" << l.first << ",\"total\":" << l.second.total
             << ",\"detected\":" << l.second.detected << ",\"coverage\":\""
             << metric(l.second.detected, l.second.total) << "\"}";
    }
    json << "],\"by_driver_and_level\":[";
    first = true;
    for (const auto& g : groups) {
        if (!first) json << ',';
        first = false;
        json << "{\"driver_type\":\"" << g.first.first << "\",\"level\":" << g.first.second
             << ",\"metrics\":";
        write_counts_json(json, g.second);
        json << '}';
    }
    json << "]},\n  \"detection_table\":[";
    for (std::size_t i = 0; i < atpg.faults.size(); ++i) {
        const auto& f = atpg.faults[i];
        json << (i ? "," : "") << "{\"fault_id\":\"" << numbered_id('F', i + 1) << "\",\"line\":\""
             << json_escape(line_name(circuit, fault_model.lines.at(f.fault.line_id)))
             << "\",\"line_id\":" << f.fault.line_id << ",\"type\":\""
             << (f.fault.stuck == StuckValue::SA0 ? "SA0" : "SA1") << "\",\"status\":\""
             << atpg_status_name(f.status) << "\",\"detecting_vector\":";
        if (f.status == AtpgStatus::Detected && f.first_vector > 0)
            json << '"' << numbered_id('v', f.first_vector) << '"';
        else json << "null";
        json << ",\"backtracks\":" << f.backtracks << '}';
    }
    json << "],\n  \"vectors\":[";
    for (std::size_t i = 0; i < atpg.patterns.size(); ++i)
        json << (i ? "," : "") << "{\"id\":\"" << numbered_id('v', i + 1) << "\",\"bits\":\""
             << pattern_string(atpg.patterns[i]) << "\"}";
    json << "]\n}\n";    return ReportPair{text.str(),json.str()};
}

} // namespace fatag
