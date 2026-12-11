// main.cpp - entry point.
//   solar            interactive menu (loads solar_data.txt if it exists)
//   solar --test     run test cases TC01-TC28 and exit (add -v for step-by-step detail)
#include <filesystem>
#include <iostream>
#include <string>

#include "Menu.h"
#include "SolarSystem.h"
#include "TestRunner.h"

int main(int argc, char* argv[]) {
    using namespace solar;
    const std::string arg = argc > 1 ? argv[1] : "";
    if (arg == "--test") {
        const bool verbose = argc > 2 && std::string(argv[2]) == "-v";
        return runAllTests(std::cout, verbose) == 0 ? 0 : 1;
    }

    const std::string base = "solar_data";
    SolarSystem system;
    if (std::filesystem::exists(base + ".txt")) {
        try {
            std::vector<std::string> warnings;
            const std::size_t n = system.loadText(base + ".txt", warnings);
            std::cout << "Loaded " << n << " records from " << base << ".txt\n";
            for (const auto& w : warnings) std::cout << "  Warning: " << w << '\n';
        } catch (const std::exception& e) {
            std::cout << "Could not load saved data: " << e.what() << "\nStarting with empty data.\n";
        }
    }
    Menu(system, base).run();
    return 0;
}
