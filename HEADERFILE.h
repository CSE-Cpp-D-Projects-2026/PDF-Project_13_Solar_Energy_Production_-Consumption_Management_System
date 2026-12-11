// TestRunner.h - executable demonstrations of test cases TC01 - TC28.
#ifndef SOLAR_TEST_RUNNER_H
#define SOLAR_TEST_RUNNER_H

#include <iostream>

namespace solar {

// Runs every test case against fresh in-memory systems (the user's data is never touched).
// Returns the number of FAILED tests (0 = all passed).
int runAllTests(std::ostream& out, bool verbose);

// Runs one test (1-28). Returns true when it passed; prints a message for invalid numbers.
bool runSingleTest(int number, std::ostream& out);

}  // namespace solar
#endif
