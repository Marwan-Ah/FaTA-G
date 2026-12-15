// fata-g command line. Currently parse-only: later modules (fault list, fault
// simulation, ATPG, report) plug in after the parse step.
#include <cstdio>
#include <iostream>
#include <string>
#include <vector>

#include "parser.hpp"

int main(int argc, char** argv) {
    bool show_all = false;
    std::vector<std::string> positional;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--all-errors") show_all = true;
        else positional.push_back(a);
    }
    if (positional.size() != 1) {
        std::fprintf(stderr, "ERROR USAGE line 0: usage: fata-g <netlist.bench> [--all-errors]\n");
        return 1;
    }
    try {
        fatag::Circuit c = fatag::parse_file(positional[0]);
        std::cout << c.summary();
        return 0;
    } catch (const fatag::BenchError& e) {
        const auto& errs = e.errors();
        for (size_t i = 0; i < (show_all ? errs.size() : 1); ++i)
            std::fprintf(stderr, "%s\n", errs[i].str().c_str());
        return e.exit_code();
    } catch (const fatag::IoError& e) {
        std::fprintf(stderr, "ERROR IO line 0: %s\n", e.what());
        return 1;
    }
}
