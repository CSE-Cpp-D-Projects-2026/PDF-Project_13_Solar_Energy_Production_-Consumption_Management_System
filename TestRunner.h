// TestRunner.h - built-in test cases TC01-TC28, runnable from the menu or with "--test".
#pragma once

#include <ostream>

namespace solar {

// Runs every test case against fresh in-memory data. Returns the number of failed test cases.
int runAllTests(std::ostream& out, bool verbose = false);

// Runs one test case (1-28) with full step-by-step output. Returns true when it passed.
bool runSingleTest(int number, std::ostream& out);

}  // namespace solar
