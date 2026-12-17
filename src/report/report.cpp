#include "report.hpp"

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
    char value[11] = {};
    if (std::strftime(value, sizeof(value), "%Y-%m-%d", local) == 0) return "N/A";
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
    const char* collapse = options.collapse == CollapseMode::None ? "none" : "structural";

    std::ostringstream text;
    text << "FaTA-G Fault Analysis and Test Pattern Generation\n"
         << "Date : " << report_date() << "\n"
         << "Circuit : " << (options.circuit_name.empty()?"N/A":options.circuit_name) << "\n";
    text << circuit.summary()
         << "Fault collapse : " << collapse << "\n"
         << "Faults evaluated : " << c.total << "\n"
         << "Detected : " << c.detected << "\n"
         << "Undetectable : " << c.undetectable << "\n"
         << "Aborted : " << c.aborted << "\n"
         << "Fault coverage (FC) : " << metric(c.detected,c.total) << "\n"
         << "Test coverage (TC) : " << metric(c.detected,effective) << "\n"
         << "ATP effectiveness (AE) : " << metric(c.detected+c.undetectable,c.total) << "\n"
         << "Patterns (before compaction) : " << atpg.pattern_count_before_compaction << "\n"
         << "Patterns (after compaction) : " << atpg.pattern_count_after_compaction << "\n"
         << "Random patterns used : " << atpg.random_patterns_used << "\n"
         << "Seed : " << options.seed << "\n"
         << "Backtrack limit : " << options.backtrack_limit << "\n\n"
         << "Coverage by driver type and level\n";
    for (const auto& g : groups) {
        const Counts& x=g.second;
        text << "Driver type : " << g.first.first << ", Level : " << g.first.second
             << ", Total : " << x.total << ", Detected : " << x.detected
             << ", Undetectable : " << x.undetectable << ", Aborted : " << x.aborted
             << ", FC : " << metric(x.detected,x.total)
             << ", TC : " << metric(x.detected,x.total-x.undetectable)
             << ", AE : " << metric(x.detected+x.undetectable,x.total) << '\n';
    }
    text << "\nFault detection table\n";
    for (std::size_t i=0;i<atpg.faults.size();++i)
        text << "Fault " << i+1 << " : line=" << atpg.faults[i].fault.line_id
             << " stuck=" << (atpg.faults[i].fault.stuck==StuckValue::SA0?"SA0":"SA1")
             << " status=" << atpg_status_name(atpg.faults[i].status)
             << " backtracks=" << atpg.faults[i].backtracks << '\n';
    text << "\nTest patterns (PI order)\n";
    for (std::size_t i=0;i<atpg.patterns.size();++i)
        text << "Pattern " << i+1 << " : " << pattern_string(atpg.patterns[i]) << '\n';

    std::ostringstream json;
    json << "{\n  \"schema\":\"FaTA-G-report-v1\",\n"
         << "  \"summary\":{\"circuit\":\"" << json_escape(options.circuit_name)
         << "\",\"primary_inputs\":" << circuit.num_pis()
         << ",\"primary_outputs\":" << circuit.num_pos() << ",\"gates\":" << circuit.num_gates()
         << ",\"nets\":" << circuit.num_nets() << ",\"lines\":" << circuit.num_lines()
         << ",\"collapse\":\"" << collapse << "\",\"seed\":" << options.seed
         << ",\"backtrack_limit\":" << options.backtrack_limit << ",\"random_pattern_count\":"
         << options.random_pattern_count << ",\"random_patterns_used\":" << atpg.random_patterns_used << "},\n"
         << "  \"faults\":"; write_counts_json(json,c);
    json << ",\n  \"coverage_by_driver_and_level\":[";
    bool first=true;
    for(const auto& g:groups){if(!first)json<<',';first=false;json<<"{\"driver_type\":\""<<g.first.first
        <<"\",\"level\":"<<g.first.second<<",\"metrics\":";write_counts_json(json,g.second);json<<'}';}
    json << "],\n  \"patterns_before_compaction\":" << atpg.pattern_count_before_compaction
         << ",\n  \"patterns_after_compaction\":[";
    for(std::size_t i=0;i<atpg.patterns.size();++i){if(i)json<<',';json<<'"'<<pattern_string(atpg.patterns[i])<<'"';}
    json << "],\n  \"fault_results\":[";
    for(std::size_t i=0;i<atpg.faults.size();++i){if(i)json<<',';const auto& f=atpg.faults[i];
        json<<"{\"line_id\":"<<f.fault.line_id<<",\"stuck_at\":\""<<(f.fault.stuck==StuckValue::SA0?"SA0":"SA1")
            <<"\",\"status\":\""<<atpg_status_name(f.status)<<"\",\"backtracks\":"<<f.backtracks<<'}';}
    json << "]\n}\n";
    return ReportPair{text.str(),json.str()};
}

} // namespace fatag
