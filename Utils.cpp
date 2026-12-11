// Utils.cpp - implementation of the shared helpers declared in Common.h.
#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <iomanip>
#include <sstream>

#include "Common.h"

namespace solar {

std::string toString(InstStatus s) {
    switch (s) {
        case InstStatus::Active: return "Active";
        case InstStatus::Maintenance: return "Maintenance";
        case InstStatus::Decommissioned: return "Decommissioned";
    }
    return "Unknown";
}
std::string toString(GridType t) { return t == GridType::Export ? "Export" : "Import"; }
std::string toString(OpType t) { return t == OpType::Charge ? "Charge" : "Discharge"; }
std::string toString(OpStatus s) {
    switch (s) {
        case OpStatus::Pending: return "Pending";
        case OpStatus::Completed: return "Completed";
        case OpStatus::Cancelled: return "Cancelled";
    }
    return "Unknown";
}

std::string trim(const std::string& s) {
    const auto b = s.find_first_not_of(" \t\r\n");
    if (b == std::string::npos) return "";
    const auto e = s.find_last_not_of(" \t\r\n");
    return s.substr(b, e - b + 1);
}

std::string toUpper(std::string s) {
    for (char& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return s;
}

std::string toLower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::string formatValue(double v, int decimals) {
    std::ostringstream o;
    o << std::fixed << std::setprecision(decimals) << v;
    return o.str();
}

std::string exactNumber(double v) {
    // Prefer the short form (8.37) when it reads back bit-for-bit, otherwise use 17 digits.
    char buf[64];
    std::snprintf(buf, sizeof buf, "%.15g", v);
    if (std::strtod(buf, nullptr) == v) return buf;
    std::snprintf(buf, sizeof buf, "%.17g", v);
    return buf;
}

bool parseDouble(const std::string& text, double& out) {
    const std::string t = trim(text);
    if (t.empty()) return false;
    errno = 0;
    char* end = nullptr;
    const double v = std::strtod(t.c_str(), &end);
    if (end != t.c_str() + t.size() || errno == ERANGE || !std::isfinite(v)) return false;
    out = v;
    return true;
}

bool parseInt(const std::string& text, long& out) {
    const std::string t = trim(text);
    if (t.empty()) return false;
    errno = 0;
    char* end = nullptr;
    const long v = std::strtol(t.c_str(), &end, 10);
    if (end != t.c_str() + t.size() || errno == ERANGE) return false;
    out = v;
    return true;
}

namespace {
bool digitsAt(const std::string& s, std::initializer_list<int> positions) {
    for (int p : positions)
        if (!std::isdigit(static_cast<unsigned char>(s[static_cast<std::size_t>(p)]))) return false;
    return true;
}
}  // namespace

bool isValidMonth(const std::string& m) {
    if (m.size() != 7 || m[4] != '-' || !digitsAt(m, {0, 1, 2, 3, 5, 6})) return false;
    const int year = std::stoi(m.substr(0, 4));
    const int month = std::stoi(m.substr(5, 2));
    return year >= 1900 && year <= 2100 && month >= 1 && month <= 12;
}

bool isValidDate(const std::string& d) {
    if (d.size() != 10 || d[7] != '-' || !isValidMonth(d.substr(0, 7)) || !digitsAt(d, {8, 9})) return false;
    const int year = std::stoi(d.substr(0, 4));
    const int month = std::stoi(d.substr(5, 2));
    const int day = std::stoi(d.substr(8, 2));
    static const int days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    int max = days[month - 1];
    const bool leap = (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
    if (month == 2 && leap) max = 29;
    return day >= 1 && day <= max;
}

std::vector<std::string> split(const std::string& s, char sep) {
    std::vector<std::string> parts;
    std::string cur;
    for (char c : s) {
        if (c == sep) {
            parts.push_back(cur);
            cur.clear();
        } else {
            cur += c;
        }
    }
    parts.push_back(cur);
    return parts;
}

void printBanner(std::ostream& out, const std::string& title) {
    const std::string line(std::max<std::size_t>(64, title.size() + 4), '=');
    out << '\n' << line << "\n  " << title << '\n' << line << '\n';
}

// ------------------------------------------------------------ IdGenerator
std::map<std::string, int>& IdGenerator::counters() {
    static std::map<std::string, int> c;
    return c;
}

int IdGenerator::width(const std::string& prefix) {
    return (prefix == "INV" || prefix == "INS" || prefix == "PNL" || prefix == "BAT") ? 3 : 4;
}

void IdGenerator::reset() { counters().clear(); }

std::string IdGenerator::next(const std::string& prefix) {
    const int n = ++counters()[prefix];
    std::ostringstream o;
    o << prefix << std::setw(width(prefix)) << std::setfill('0') << n;
    return o.str();
}

void IdGenerator::observe(const std::string& id) {
    std::size_t i = 0;
    while (i < id.size() && std::isalpha(static_cast<unsigned char>(id[i]))) ++i;
    if (i == 0 || i == id.size() || id.size() - i > 9) return;
    for (std::size_t j = i; j < id.size(); ++j)
        if (!std::isdigit(static_cast<unsigned char>(id[j]))) return;
    const std::string prefix = toUpper(id.substr(0, i));
    const int n = std::stoi(id.substr(i));
    int& c = counters()[prefix];
    c = std::max(c, n);
}

}  // namespace solar
