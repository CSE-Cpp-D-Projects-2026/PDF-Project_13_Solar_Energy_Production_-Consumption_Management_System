# Solar Energy Production & Consumption Management System (C++17)

## Files
| File | Purpose |
|------|---------|
| Common.h / Utils.cpp | Constants, enums, exception classes, helpers, ID generator |
| Models.h / Models.cpp | Inverter, Installation, PanelGroup, Battery, records, Bill, Registry<T> |
| SolarSystem.h / SolarSystem.cpp | Master data, transactions, battery ops (stack/queue), billing, search/sort/filter |
| SolarSystemReports.cpp | Daily, monthly (recursive check), yearly matrix, summary, exception reports |
| SolarSystemIO.cpp | Text + binary save/load (atomic write, safe partial load) |
| Menu.h / Menu.cpp | Console menu (15 options + submenus) |
| TestRunner.h / TestRunner.cpp | Test cases TC01-TC28 |
| main.cpp | Entry point |

## Build
    g++ -std=c++17 -Wall -O2 *.cpp -o solar        (MinGW/GCC 8: add -lstdc++fs)
or  make         or  cmake -B build && cmake --build build
Visual Studio: add all .cpp/.h files to a console project, set C++ Language Standard to C++17.

## Run
    ./solar              interactive menu (option 13 runs all tests, 14 runs one)
    ./solar --test       run TC01-TC28 and exit
    ./solar --test -v    same, with step-by-step details
Data is saved to solar_data.txt (readable) and solar_data.bin (binary) and reloaded at start-up.
