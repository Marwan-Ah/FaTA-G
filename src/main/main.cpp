// End-to-end FaTA-G CLI: parse, model faults, generate patterns, report.
#include <cstdio>
#include <ctime>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

#include "atpg.hpp"
#include "parser.hpp"
#include "report.hpp"

namespace {
double process_cpu_seconds() {
#ifdef _WIN32
    FILETIME creation, exit_time, kernel, user;
    if (!GetProcessTimes(GetCurrentProcess(), &creation, &exit_time, &kernel, &user)) return -1;
    auto ticks = [](FILETIME value) {
        return (static_cast<unsigned long long>(value.dwHighDateTime) << 32) | value.dwLowDateTime;
    };
    return (ticks(kernel) + ticks(user)) / 1e7;
#else
    const auto ticks = std::clock();
    return ticks == static_cast<std::clock_t>(-1) ? -1 : static_cast<double>(ticks) / CLOCKS_PER_SEC;
#endif
}

struct Cli {
    std::string input, text_path, json_path;
    fatag::ReportOptions report;
    fatag::AtpgOptions atpg;
    bool all_errors=false;
};

void usage(std::ostream& out) {
    out << "Usage: fata-g --input <netlist.bench> [options]\n"
        << "  --seed N                 Random seed (default 1)\n"
        << "  --collapse MODE          structural (default) or none\n"
        << "  --random-patterns N      Random phase budget (default 256)\n"
        << "  --backtrack-limit N      Search limit per fault (default 1000)\n"
        << "  --time-limit N           ATPG wall-clock budget in seconds (default 60; 0 expires immediately)\n"
        << "  --x-fill MODE            random (default) or zero\n"
        << "  --no-drop                Disable fault dropping in random phase\n"
        << "  --text <path>            Text report path\n"
        << "  --json <path>            JSON report path\n"
        << "  --all-errors             Print all parser diagnostics\n"
        << "  --help                   Show this message\n";
}

std::size_t parse_size(const std::string& value, const char* option) {
    if(value.empty()||value[0]=='-') throw std::invalid_argument(std::string("invalid value for ")+option);
    std::size_t used=0; unsigned long long n=0;
    try { n=std::stoull(value,&used); } catch(...) { throw std::invalid_argument(std::string("invalid value for ")+option); }
    if(used!=value.size()||n>std::numeric_limits<std::size_t>::max())
        throw std::invalid_argument(std::string("invalid value for ")+option);
    return static_cast<std::size_t>(n);
}

std::uint32_t parse_seed(const std::string& value) {
    const std::size_t n=parse_size(value,"--seed");
    if(n>std::numeric_limits<std::uint32_t>::max()) throw std::invalid_argument("--seed is out of range");
    return static_cast<std::uint32_t>(n);
}

std::string take_value(int& i,int argc,char** argv,const char* option) {
    if(i+1>=argc) throw std::invalid_argument(std::string("missing value for ")+option);
    return argv[++i];
}

Cli parse_args(int argc,char** argv,bool& help) {
    Cli c; help=false;
    for(int i=1;i<argc;++i){const std::string a=argv[i];
        if(a=="--help"||a=="-h"){help=true;return c;}
        if(a=="--input")c.input=take_value(i,argc,argv,"--input");
        else if(a=="--seed"){c.atpg.seed=parse_seed(take_value(i,argc,argv,"--seed"));c.report.seed=c.atpg.seed;}
        else if(a=="--collapse"){const auto v=take_value(i,argc,argv,"--collapse");
            if(v=="none"){c.report.collapse=fatag::CollapseMode::None;}
            else if(v=="structural"||v=="structural-equivalence"){c.report.collapse=fatag::CollapseMode::StructuralEquivalence;}
            else throw std::invalid_argument("--collapse must be none or structural");}
        else if(a=="--random-patterns"){const auto n=parse_size(take_value(i,argc,argv,"--random-patterns"),"--random-patterns");c.atpg.random_pattern_count=n;c.report.random_pattern_count=n;}
        else if(a=="--backtrack-limit"){const auto n=parse_size(take_value(i,argc,argv,"--backtrack-limit"),"--backtrack-limit");c.atpg.backtrack_limit=n;c.report.backtrack_limit=n;}
        else if(a=="--time-limit"){
            const auto n=parse_size(take_value(i,argc,argv,"--time-limit"),"--time-limit");
            if(n>86400) throw std::invalid_argument("--time-limit must be between 0 and 86400 seconds");
            c.atpg.time_limit=std::chrono::seconds(n);
        }
        else if(a=="--x-fill"){const auto v=take_value(i,argc,argv,"--x-fill");
            if(v=="zero")c.atpg.x_fill=fatag::XFillMode::Zero;
            else if(v=="random")c.atpg.x_fill=fatag::XFillMode::Random;
            else throw std::invalid_argument("--x-fill must be random or zero");}
        else if(a=="--no-drop")c.atpg.fault_dropping=false;
        else if(a=="--all-errors")c.all_errors=true;
        else if(a=="--text")c.text_path=take_value(i,argc,argv,"--text");
        else if(a=="--json")c.json_path=take_value(i,argc,argv,"--json");
        else if(!a.empty()&&a[0]!='-'&&c.input.empty())c.input=a;
        else throw std::invalid_argument("unknown or duplicate argument: "+a);
    }
    if(c.input.empty()) throw std::invalid_argument("--input is required");
    const std::size_t dot=c.input.find_last_of('.');
    const std::string stem=dot==std::string::npos?c.input:c.input.substr(0,dot);
    if(c.text_path.empty())c.text_path=stem+".report.txt";
    if(c.json_path.empty())c.json_path=stem+".report.json";
    if(c.text_path==c.json_path)throw std::invalid_argument("text and JSON reports must use different paths");
    return c;
}

void write_pair(const std::string& text_path,const std::string& json_path,
                const fatag::ReportPair& report) {
    const std::string text_tmp=text_path+".tmp", json_tmp=json_path+".tmp";
    {std::ofstream f(text_tmp.c_str(),std::ios::binary|std::ios::trunc);if(!f)throw std::runtime_error("cannot create text report: "+text_tmp);f<<report.text;if(!f)throw std::runtime_error("cannot write text report: "+text_tmp);}
    {std::ofstream f(json_tmp.c_str(),std::ios::binary|std::ios::trunc);if(!f){std::remove(text_tmp.c_str());throw std::runtime_error("cannot create JSON report: "+json_tmp);}f<<report.json;if(!f){std::remove(text_tmp.c_str());std::remove(json_tmp.c_str());throw std::runtime_error("cannot write JSON report: "+json_tmp);}}
    std::remove(text_path.c_str()); std::remove(json_path.c_str());
    if(std::rename(text_tmp.c_str(),text_path.c_str())!=0){std::remove(text_tmp.c_str());std::remove(json_tmp.c_str());throw std::runtime_error("cannot publish text report: "+text_path);}
    if(std::rename(json_tmp.c_str(),json_path.c_str())!=0){std::remove(json_tmp.c_str());throw std::runtime_error("cannot publish JSON report: "+json_path);}
}
}

int main(int argc,char** argv) {
    bool help=false, show_all=false;
    try {
        const Cli cli=parse_args(argc,argv,help);
        if(help){usage(std::cout);return 0;}
        show_all=cli.all_errors;
        fatag::ReportOptions report_options=cli.report;
        report_options.circuit_name=cli.input;
        fatag::Circuit circuit=fatag::parse_file(cli.input);
        const fatag::FaultModel model=fatag::build_fault_model(circuit,report_options.collapse);
        const auto& faults=report_options.collapse==fatag::CollapseMode::None?model.uncollapsed_faults:model.collapsed_faults;
        const double cpu_start = process_cpu_seconds();
        const fatag::AtpgResult result=fatag::generate_tests(circuit,model,faults,cli.atpg);
        const double cpu_end = process_cpu_seconds();
        if (cpu_start >= 0 && cpu_end >= cpu_start) report_options.cpu_seconds = cpu_end - cpu_start;
        report_options.time_limit_seconds = std::chrono::duration_cast<std::chrono::seconds>(cli.atpg.time_limit).count();
        const fatag::ReportPair report=fatag::build_report(circuit,model,faults,result,report_options);
        write_pair(cli.text_path,cli.json_path,report);
        std::cout<<"Reports written:\n  "<<cli.text_path<<"\n  "<<cli.json_path<<'\n';
        if(result.time_limit_reached)
            std::cerr<<"WARNING: ATPG time limit reached; unresolved faults are reported as ABORTED.\n";
        return 0;
    } catch(const fatag::BenchError& e) {
        const auto& errors=e.errors(); for(std::size_t i=0;i<(show_all?errors.size():1);++i)std::cerr<<errors[i].str()<<'\n';
        return e.exit_code();
    } catch(const fatag::IoError& e) {
        std::cerr<<"ERROR IO line 0: "<<e.what()<<'\n';return 1;
    } catch(const std::invalid_argument& e) {
        std::cerr<<"ERROR USAGE line 0: "<<e.what()<<'\n';usage(std::cerr);return 1;
    } catch(const std::exception& e) {
        std::cerr<<"ERROR INTERNAL line 0: "<<e.what()<<'\n';return 1;
    }
}
