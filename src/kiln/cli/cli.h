#pragma once

#include <iosfwd>
#include <string>
#include <vector>

namespace kiln {

// Runs one `kiln` command. Results go to out and problems to err. Returns the exit code.
int run_cli(const std::vector<std::string>& arguments, std::istream& in, std::ostream& out,
            std::ostream& err);

}  // namespace kiln
