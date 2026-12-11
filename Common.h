// Common.h - constants, enumerations, exception types and small helpers shared by every module.
#pragma once

#include <cmath>
#include <iostream>
#include <iterator>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

namespace solar {

// ------------------------------------------------------------ business limits
constexpr double MAX_CAPACITY_KW = 1000.0;   // largest system size accepted
constexpr double MAX_SUN_HOURS = 12.0;       // daily generation <= capacity x 12 h
constexpr double LOW_SOC_PERCENT = 20.0;     // batteries below this appear in the exception report
constexpr double EPS = 1e-9;                 // tolerance for floating-point comparisons

// ------------------------------------------------------------ enumerations
enum class InstStatus { Active = 0, Maintenance = 1, Decommissioned = 2 };
enum class GridType { Export = 0, Import = 1 };
enum class OpType { Charge = 0, Discharge = 1 };
enum class OpStatus { Pending = 0, Completed = 1, Cancelled = 2 };
enum class InstSort { ByCapacity, ByName, ByDate };
enum class ExceptionKind { LowBattery, PendingOperations, UnpaidBills, UnderMaintenance };

std::string toString(InstStatus s);
std::string toString(GridType t);
std::string toString(OpType t);
std::string toString(OpStatus s);

// ------------------------------------------------------------ exceptions
class SolarError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};
class ValidationError : public SolarError { public: using SolarError::SolarError; };  // bad / missing input
class DuplicateError : public SolarError { public: using SolarError::SolarError; };   // ID already used
class NotFoundError : public SolarError { public: using SolarError::SolarError; };    // unknown ID
class CapacityError : public SolarError { public: using SolarError::SolarError; };    // beyond capacity / availability
class StatusError : public SolarError { public: using SolarError::SolarError; };      // unsupported status change
class FileError : public SolarError { public: using SolarError::SolarError; };        // persistence problems

// ------------------------------------------------------------ helpers
std::string trim(const std::string& s);
std::string toUpper(std::string s);
std::string toLower(std::string s);
std::string formatValue(double v, int decimals = 2);   // fixed decimals, for display
std::string exactNumber(double v);                      // shortest text that round-trips exactly
bool parseDouble(const std::string& text, double& out);
bool parseInt(const std::string& text, long& out);
bool isValidDate(const std::string& date);    // YYYY-MM-DD, real calendar date
bool isValidMonth(const std::string& month);  // YYYY-MM
std::vector<std::string> split(const std::string& s, char sep);
void printBanner(std::ostream& out, const std::string& title);

// ------------------------------------------------------------ ID generation
// Produces IDs such as INS001 / GEN0001. Counters are shared and "observe" every ID that is
// stored explicitly or loaded from a file, so generated IDs always continue after existing ones.
class IdGenerator {
public:
    static void reset();
    static std::string next(const std::string& prefix);
    static void observe(const std::string& id);

private:
    static std::map<std::string, int>& counters();
    static int width(const std::string& prefix);
};

}  // namespace solar
