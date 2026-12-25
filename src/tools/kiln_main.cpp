#include <exception>
#include <iostream>

#include "kiln/cli/cli.h"

int main(int argc, char** argv) {
    try {
        return kiln::run_cli({argv + 1, argv + argc}, std::cin, std::cout, std::cerr);
    } catch (const std::exception& error) {
        std::cerr << "error: internal failure: " << error.what() << "\n";
        return 2;
    }
}
