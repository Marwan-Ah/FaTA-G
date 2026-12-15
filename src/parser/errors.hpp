// Parser diagnostics (spec section 6) and exit-code mapping (section 5.3).
#pragma once
#include <exception>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace fatag {

struct ParseError {
    std::string code;     // "E01".."E10"
    int line;             // 1-based; 0 when no single line applies (e.g. E09)
    std::string message;

    // E01/E02/E03/E10 are detectable from one line alone -> syntax (exit 2).
    // E04-E09 need whole-netlist knowledge -> semantic (exit 3).
    int exit_code() const {
        return (code == "E01" || code == "E02" || code == "E03" || code == "E10") ? 2 : 3;
    }
    std::string str() const {
        return "ERROR " + code + " line " + std::to_string(line) + ": " + message;
    }
};

// Thrown when a netlist has one or more errors. errors() is never empty;
// errors().front() is the one the CLI prints.
class BenchError : public std::exception {
public:
    explicit BenchError(std::vector<ParseError> errs)
        : errors_(std::move(errs)), what_(errors_.front().str()) {}
    const std::vector<ParseError>& errors() const { return errors_; }
    int exit_code() const { return errors_.front().exit_code(); }
    const char* what() const noexcept override { return what_.c_str(); }

private:
    std::vector<ParseError> errors_;
    std::string what_;
};

// File could not be read (CLI exit code 1).
class IoError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

}  // namespace fatag
