#include "report.hpp"
#include "parser.hpp"

#include <cstdlib>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {
int checks=0;
void require(bool ok,const std::string& msg){++checks;if(!ok){std::cerr<<"FAIL: "<<msg<<'\n';std::exit(1);}}
}

int main(){
    const auto c=fatag::parse_text("INPUT(a)\nINPUT(b)\nOUTPUT(y)\ny = AND(a,b)\n");
    const auto m=fatag::build_fault_model(c,fatag::CollapseMode::None);
    fatag::AtpgOptions ao;ao.random_pattern_count=0;ao.x_fill=fatag::XFillMode::Zero;
    const auto a=fatag::generate_tests(c,m,m.uncollapsed_faults,ao);
    fatag::ReportOptions ro;ro.circuit_name="tiny\"quoted.bench";ro.collapse=fatag::CollapseMode::None;
    const auto r=fatag::build_report(c,m,m.uncollapsed_faults,a,ro);
    require(r.text.find("Uncollapsed faults   : 6")!=std::string::npos,"reports all six faults");
    require(r.text.find("Fault coverage (FC)      : 100.00%")!=std::string::npos,"FC formatted in aligned column");
    require(r.text.find("Patterns (after compaction)  : 3")!=std::string::npos,"compacted pattern count");
    require(r.text.find("AND:100.00% INPUT:100.00%")!=std::string::npos,"coverage grouped by driver");
    require(r.text.find("F001     | a    | SA0  | v001")!=std::string::npos,"fault row references first compacted vector");
    require(r.text.find("v001 11")!=std::string::npos,"appendix identifies vector bits");
    auto has=[&](const std::string& s){return r.json.find(s)!=std::string::npos;};
    require(has("\"schema\":\"FaTA-G-report-v2\""),"JSON schema version");
    for(const char* key:{"\"circuit\":{","\"faults\":{","\"atpg\":{","\"coverage\":{","\"detection_table\":[","\"vectors\":["})
        require(has(key),std::string("JSON has spec 8.4 key ")+key);
    for(const char* old:{"\"summary\"","\"fault_results\"","\"patterns_after_compaction\":[","\"coverage_by_driver_and_level\""})
        require(!has(old),std::string("JSON dropped old key ")+old);
    require(has("\"source\":\"tiny\\\"quoted.bench\""),"JSON escapes quotes in paths");
    require(has("\"netlist\":\"tiny\\\"quoted.bench\""),"JSON netlist is the file name");
    require(has("\"primary_inputs\":2,\"primary_outputs\":1,\"gates\":1"),"JSON circuit counts");
    require(has("\"gate_types\":{\"AND\":1,\"OR\":0"),"JSON gate types");
    require(has("\"uncollapsed\":{\"total\":6,\"sa0\":3,\"sa1\":3}"),"JSON uncollapsed fault counts");
    require(has("\"collapsing_method\":\"none\""),"JSON collapsing method");
    require(has("\"evaluated_list\":\"uncollapsed\",\"evaluated_total\":6"),"JSON evaluated list");
    require(has("\"detected\":6,\"undetectable\":0,\"aborted\":0"),"JSON ATPG status counts sum to evaluated list");
    require(has("\"patterns_before_compaction\":3,\"patterns_after_compaction\":3"),"JSON pattern counts");
    require(has("\"FC\":\"100.00%\",\"TC\":\"100.00%\",\"AE\":\"100.00%\""),"JSON includes formatted metrics");
    require(has("\"by_driver_type\":[{\"driver_type\":\"AND\",\"total\":2"),"JSON coverage by driver type");
    require(has("\"by_level\":[{\"level\":0"),"JSON coverage by level");
    require(has("{\"fault_id\":\"F001\",\"line\":\"a\",\"line_id\":0,\"type\":\"SA0\",\"status\":\"DETECTED\",\"detecting_vector\":\"v001\""),
            "JSON detection table row");
    require(has("\"vectors\":[{\"id\":\"v001\",\"bits\":\"11\"},{\"id\":\"v002\",\"bits\":\"01\"},{\"id\":\"v003\",\"bits\":\"10\"}]"),
            "JSON contains compacted PI vectors with ids");
    auto bad=a;bad.pattern_count_after_compaction++;
    bool threw=false;try{fatag::validate_report_consistency(c,m.uncollapsed_faults,bad);}catch(const std::logic_error&){threw=true;}
    require(threw,"consistency validator rejects mismatched pattern count");
    bad=a;bad.faults.pop_back();threw=false;
    try{fatag::validate_report_consistency(c,m.uncollapsed_faults,bad);}catch(const std::logic_error&){threw=true;}
    require(threw,"consistency validator rejects incomplete fault classification");
    std::cout<<"Report checks passed: "<<checks<<'\n';
}
