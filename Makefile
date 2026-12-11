CXX      ?= g++
CXXFLAGS ?= -std=c++17 -Wall -Wextra -pedantic -O2
SRC = main.cpp Utils.cpp Models.cpp SolarSystem.cpp SolarSystemReports.cpp SolarSystemIO.cpp Menu.cpp TestRunner.cpp
HDR = Common.h Models.h SolarSystem.h Menu.h TestRunner.h

solar: $(SRC) $(HDR)
	$(CXX) $(CXXFLAGS) $(SRC) -o $@

test: solar
	./solar --test

clean:
	rm -f solar solar.exe

.PHONY: test clean
