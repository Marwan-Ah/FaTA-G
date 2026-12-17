#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

#include "parser.hpp"

namespace {

int checks = 0;

void require(bool condition, const std::string& message) {
    ++checks;
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        std::exit(1);
    }
}

fatag::ParseError expect_error(const std::string& text, const std::string& code,
                               int line, const std::string& label) {
    fatag::ParseResult result = fatag::check_text(text);
    require(!result.circuit, label + ": invalid text returned a circuit");
    for (const auto& error : result.errors) {
        if (error.code == code) {
            require(error.line == line, label + ": wrong line number");
            return error;
        }
    }
    std::cerr << "FAIL: " << label << ": expected " << code << ", got";
    for (const auto& error : result.errors) std::cerr << ' ' << error.code;
    std::cerr << '\n';
    std::exit(1);
}

void test_valid_netlists() {
    // Forward references, mixed-case declarations/gates, aliases, numeric and
    // bracketed net names, comments, and CRLF line endings.
    const std::string text =
        "OUTPUT(y)\r\n"
        "y = bUf(n[0]) # inline comment\r\n"
        "INPUT(n[0])\r\n";
    fatag::Circuit c = fatag::parse_text(text);
    require(c.num_pis() == 1, "forward-reference netlist PI count");
    require(c.num_pos() == 1, "forward-reference netlist PO count");
    require(c.gtype[c.id_of.at("y")] == fatag::GateType::Buff, "BUF alias and case folding");
    require(c.names[c.pis[0]] == "n[0]", "bracketed net name preserved");

    const std::string numeric =
        "INPUT(1)\n"
        "INPUT(2)\n"
        "OUTPUT(3)\n"
        "3 = XOR(1, 2)\n";
    fatag::Circuit n = fatag::parse_text(numeric);
    require(n.names[n.pos[0]] == "3", "classic numeric net names");
    require(n.gtype[n.id_of.at("3")] == fatag::GateType::Xor, "XOR gate type");

    const std::string bom = "\xEF\xBB\xBFINPUT(a)\nOUTPUT(a)\n";
    fatag::Circuit b = fatag::parse_text(bom);
    require(b.num_pis() == 1 && b.num_pos() == 1, "UTF-8 BOM accepted");
}

void test_all_diagnostic_codes() {
    const auto& e01 = expect_error(
        "INPUT(a)\nOUTPUT(y)\ny = MAJ(a, a)\n", "E01", 3, "E01 unknown gate");
    require(e01.exit_code() == 2, "E01 syntax exit code");

    expect_error("INPUT(a)\nOUTPUT(y)\ny = AND(a,)\n", "E02", 3, "E02 malformed syntax");
    expect_error("INPUT(a)\nOUTPUT(y)\ny = NOT(a, a)\n", "E03", 3, "E03 arity");
    expect_error("INPUT(a)\nOUTPUT(y)\ny = NOT(a)\nINPUT(y)\n", "E04", 4, "E04 multiple drivers");
    const auto& e05 = expect_error(
        "INPUT(a)\nOUTPUT(y)\ny = AND(a, missing)\n", "E05", 3, "E05 undefined fanin");
    require(e05.exit_code() == 3, "E05 semantic exit code");
    expect_error("INPUT(a)\nOUTPUT(missing)\n", "E06", 2, "E06 undefined output");
    expect_error(
        "INPUT(a)\nOUTPUT(x)\nx = NOT(y)\ny = NOT(x)\n", "E07", 3, "E07 combinational loop");
    expect_error("INPUT(a)\nINPUT(a)\nOUTPUT(a)\n", "E08", 2, "E08 duplicate declaration");
    expect_error("INPUT(a)\n", "E09", 0, "E09 missing output declaration");
    expect_error("INPUT(a)\nOUTPUT(q)\nq = DFF(a)\n", "E10", 3, "E10 unsupported DFF");
}

void test_error_collection_and_exception_api() {
    fatag::ParseResult result = fatag::check_text("INPUT(a)\nOUTPUT(y)\ny = AND(a, missing)\n");
    require(!result.circuit && !result.errors.empty(), "check_text returns diagnostics without a circuit");

    bool threw = false;
    try {
        (void)fatag::parse_text("INPUT(a)\nOUTPUT(y)\ny = NOT(a, a)\n");
    } catch (const fatag::BenchError& error) {
        threw = true;
        require(error.errors().front().code == "E03", "BenchError preserves first parser error");
        require(error.exit_code() == 2, "BenchError preserves parser exit code");
    }
    require(threw, "parse_text throws BenchError on invalid input");
}

void test_c17_reference_counts() {
    fatag::Circuit c = fatag::parse_file("benchmarks/iscas85/c17.bench");
    require(c.num_pis() == 5, "c17 primary input count");
    require(c.num_pos() == 2, "c17 primary output count");
    require(c.num_gates() == 6, "c17 gate count");
    require(c.num_nets() == 11, "c17 net count");
    require(c.num_lines() == 17, "c17 line count");
    require(c.depth == 3, "c17 logic depth");
}

}  // namespace

int main() {
    test_valid_netlists();
    test_all_diagnostic_codes();
    test_error_collection_and_exception_api();
    test_c17_reference_counts();
    std::cout << "Parser checks passed: " << checks << '\n';
    return 0;
}
