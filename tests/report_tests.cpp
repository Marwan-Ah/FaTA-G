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
    require(r.json.find("\"circuit\":\"tiny\\\"quoted.bench\"")!=std::string::npos,"JSON escapes quotes in paths");
    require(r.json.find("\"FC\":\"100.00%\"")!=std::string::npos,"JSON includes formatted metrics");
    require(r.json.find("\"patterns_after_compaction\":[\"11\",\"01\",\"10\"]")!=std::string::npos,
            "JSON contains compacted PI vectors");
    auto bad=a;bad.pattern_count_after_compaction++;
    bool threw=false;try{fatag::validate_report_consistency(c,m.uncollapsed_faults,bad);}catch(const std::logic_error&){threw=true;}
    require(threw,"consistency validator rejects mismatched pattern count");
    bad=a;bad.faults.pop_back();threw=false;
    try{fatag::validate_report_consistency(c,m.uncollapsed_faults,bad);}catch(const std::logic_error&){threw=true;}
    require(threw,"consistency validator rejects incomplete fault classification");
    std::cout<<"Report checks passed: "<<checks<<'\n';
}
