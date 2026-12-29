#include <exception>
#include <iostream>

#include "kiln/platform/folders.h"
#include "kiln/runtime/player.h"

int main(int argc, char** argv) {
    try {
        return kiln::run_player({argv + 1, argv + argc},
                                kiln::resources_folder() / kiln::kGameFolder,
                                kiln::user_data_folder(), std::cout, std::cerr);
    } catch (const std::exception& error) {
        std::cerr << "error: internal failure: " << error.what() << "\n";
        return 2;
    }
}
