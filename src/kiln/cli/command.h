#pragma once

#include <filesystem>
#include <functional>
#include <iosfwd>
#include <map>
#include <string>
#include <vector>

#include "kiln/core/json.h"

namespace kiln {

// What one command was asked to do, and where it writes its results.
struct Context {
    std::vector<std::string> arguments;
    std::map<std::string, std::string> options;
    std::filesystem::path project = ".";
    bool json = false;
    std::istream& in;
    std::ostream& out;
    std::ostream& err;

    std::string option(const std::string& name, const std::string& fallback = "") const;
};

struct Command {
    std::string name;
    std::string usage;
    std::string doc;
    size_t min_arguments;
    size_t max_arguments;
    std::function<int(Context&)> run;
    std::vector<std::string> options = {};
};

// Prints the errors and returns the exit code: 0 if there are none, otherwise 1.
int report(Context& context, const Errors& errors, Json details = Json::object());
void print(Context& context, const Json& value);

// Commands that simulate or render, in render_commands.cpp.
int run_capture(Context& context);
int run_game(Context& context);
int run_send(Context& context);
int run_benchmark_command(Context& context);
int run_tests(Context& context);

// In export_command.cpp.
int run_export(Context& context);

// In import_command.cpp.
int run_import(Context& context);

}  // namespace kiln
