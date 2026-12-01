#ifndef SOLAR_TEST_RUNNER_H
#define SOLAR_TEST_RUNNER_H

#include <iostream>

namespace solar {

int runAllTests(std::ostream& out, bool verbose);

bool runSingleTest(int number, std::ostream& out);

}  // namespace solar
#endif
