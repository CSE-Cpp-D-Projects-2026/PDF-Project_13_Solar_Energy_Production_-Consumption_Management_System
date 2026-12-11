// SolarSystemReports.cpp - daily / monthly / yearly / summary / exception reports.
#include <array>
#include <iomanip>

#include "SolarSystem.h"

namespace solar {

namespace {

struct Agg {
    double generated = 0, consumed = 0, exported = 0, imported = 0;
};

// Recursive running total, used as an independent cross-check of the monthly generation total.
double recursiveSum(const std::vector<double>& values, std::size_t index) {
    if (index >= values.size()) return 0.0;
    return values[index] + recursiveSum(values, index + 1);
}

void row(std::ostream& out, const std::vector<std::string>& cells, const std::vector<int>& widths) {
    for (std::size_t i = 0; i < cells.size(); ++i) {
        if (i == 0) out << "  " << std::left << std::setw(widths[i]) << cells[i];
        else out << std::right << std::setw(widths[i]) << cells[i];
    }
    out << std::left << '\n';
}

}  // namespace

int SolarSystem::dailyReport(const std::string& date, std::ostream& out) const {
    const std::string day = trim(date);
    if (!isValidDate(day)) throw ValidationError("Invalid date '" + date + "' - use YYYY-MM-DD");
    printBanner(out, "DAILY ENERGY REPORT - " + day);
    std::map<std::string, Agg> per;
    for (const auto& g : d_.generation) if (g.date == day) per[g.installationId].generated += g.kwh;
    for (const auto& c : d_.consumption) if (c.date == day) per[c.installationId].consumed += c.kwh;
    for (const auto& t : d_.grid)
        if (t.date == day) (t.type == GridType::Export ? per[t.installationId].exported : per[t.installationId].imported) += t.kwh;
    if (per.empty()) {
        out << "  No records found for " << day << ".\n";
        return 0;
    }
    const std::vector<int> w = {14, 12, 12, 12, 12, 12};
    row(out, {"Installation", "Generated", "Consumed", "Self-use", "Exported", "Imported"}, w);
    Agg total;
    for (const auto& kv : per) {
        const Agg& a = kv.second;
        row(out, {kv.first, formatValue(a.generated), formatValue(a.consumed), formatValue(std::min(a.generated, a.consumed)),
                  formatValue(a.exported), formatValue(a.imported)}, w);
        total.generated += a.generated;
        total.consumed += a.consumed;
        total.exported += a.exported;
        total.imported += a.imported;
    }
    out << "  " << std::string(70, '-') << '\n';
    row(out, {"TOTAL (kWh)", formatValue(total.generated), formatValue(total.consumed), "",
              formatValue(total.exported), formatValue(total.imported)}, w);
    return static_cast<int>(per.size());
}

int SolarSystem::monthlyReport(const std::string& month, std::ostream& out) const {
    const std::string m = trim(month);
    if (!isValidMonth(m)) throw ValidationError("Invalid month '" + month + "' - use YYYY-MM");
    printBanner(out, "MONTHLY ENERGY & SAVINGS REPORT - " + m);
    std::map<std::string, bool> ids;
    std::vector<double> genValues;
    for (const auto& g : d_.generation)
        if (g.date.compare(0, 7, m) == 0) { ids[g.installationId] = true; genValues.push_back(g.kwh); }
    for (const auto& c : d_.consumption)
        if (c.date.compare(0, 7, m) == 0) ids[c.installationId] = true;
    if (ids.empty()) {
        out << "  No data recorded for " << m << ".\n";
        return 0;
    }
    const std::vector<int> w = {12, 11, 11, 11, 12, 12, 12};
    row(out, {"Install.", "Gen kWh", "Use kWh", "Self kWh", "Savings Rs", "Export Rs", "Import Rs"}, w);
    SavingsSummary t;
    for (const auto& kv : ids) {
        const SavingsSummary s = savings(kv.first, m);
        row(out, {kv.first, formatValue(s.generated), formatValue(s.consumed), formatValue(s.selfUseKwh), formatValue(s.savings),
                  formatValue(s.exportRevenue), formatValue(s.importCost)}, w);
        t.generated += s.generated;
        t.consumed += s.consumed;
        t.savings += s.savings;
        t.exportRevenue += s.exportRevenue;
        t.importCost += s.importCost;
    }
    out << "  " << std::string(80, '-') << '\n';
    out << "  Total generation   : " << formatValue(t.generated) << " kWh\n";
    out << "  Total consumption  : " << formatValue(t.consumed) << " kWh\n";
    out << "  Total savings      : Rs " << formatValue(t.savings) << '\n';
    out << "  Net grid bill      : Rs " << formatValue(t.importCost - t.exportRevenue) << '\n';
    out << "  Recursive cumulative check " << formatValue(recursiveSum(genValues, 0)) << " kWh\n";
    return static_cast<int>(ids.size());
}

int SolarSystem::yearlyMatrix(const std::string& year, std::ostream& out) const {
    const std::string y = trim(year);
    if (!isValidMonth(y + "-01")) throw ValidationError("Invalid year '" + year + "' - use YYYY");
    printBanner(out, "YEARLY GENERATION OVERVIEW (kWh) - " + y);
    std::map<std::string, std::array<double, 12>> matrix;   // installation x month
    for (const auto& g : d_.generation) {
        if (g.date.compare(0, 4, y) != 0) continue;
        auto it = matrix.find(g.installationId);
        if (it == matrix.end()) it = matrix.emplace(g.installationId, std::array<double, 12>{}).first;
        it->second[static_cast<std::size_t>(std::stoi(g.date.substr(5, 2)) - 1)] += g.kwh;
    }
    if (matrix.empty()) {
        out << "  No data recorded for " << y << ".\n";
        return 0;
    }
    static const char* names[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    out << "  " << std::left << std::setw(10) << "Install.";
    for (const char* n : names) out << std::right << std::setw(9) << n;
    out << std::right << std::setw(11) << "Total" << std::left << '\n';
    for (const auto& kv : matrix) {
        double total = 0;
        out << "  " << std::left << std::setw(10) << kv.first;
        for (double v : kv.second) {
            out << std::right << std::setw(9) << formatValue(v, 1);
            total += v;
        }
        out << std::right << std::setw(11) << formatValue(total) << std::left << '\n';
    }
    return static_cast<int>(matrix.size());
}

int SolarSystem::summaryReport(const std::string& from, const std::string& to, std::ostream& out) const {
    const std::string f = trim(from), t = trim(to);
    if (!isValidDate(f) || !isValidDate(t)) throw ValidationError("Enter both dates as YYYY-MM-DD");
    if (f > t) throw ValidationError("Start date " + f + " is after end date " + t);
    printBanner(out, "SUMMARY REPORT " + f + " to " + t);
    std::map<std::string, std::pair<double, double>> byDate;   // date -> (generated, consumed)
    std::map<std::string, double> byCategory;
    for (const auto& g : d_.generation)
        if (g.date >= f && g.date <= t) byDate[g.date].first += g.kwh;
    for (const auto& c : d_.consumption)
        if (c.date >= f && c.date <= t) {
            byDate[c.date].second += c.kwh;
            byCategory[toUpper(c.category)] += c.kwh;
        }
    if (byDate.empty()) {
        out << "  No generation or consumption records in this period.\n";
        return 0;
    }
    out << "  Date-wise totals (kWh)\n";
    const std::vector<int> w = {14, 12, 12, 12};
    row(out, {"Date", "Generated", "Consumed", "Net"}, w);
    for (const auto& kv : byDate)
        row(out, {kv.first, formatValue(kv.second.first), formatValue(kv.second.second),
                  formatValue(kv.second.first - kv.second.second)}, w);
    out << "\n  Category-wise consumption (kWh)\n";
    if (byCategory.empty()) out << "  (no consumption in this period)\n";
    for (const auto& kv : byCategory) row(out, {kv.first, formatValue(kv.second)}, {20, 12});
    return static_cast<int>(byDate.size() + byCategory.size());
}

int SolarSystem::exceptionReport(ExceptionKind kind, std::ostream& out) const {
    int n = 0;
    switch (kind) {
        case ExceptionKind::LowBattery:
            printBanner(out, "EXCEPTION REPORT - BATTERIES BELOW " + formatValue(LOW_SOC_PERCENT, 0) + "% SOC");
            for (const auto* b : d_.batteries.all())
                if (b->soc() < LOW_SOC_PERCENT) { out << "  " << b->describe() << '\n'; ++n; }
            break;
        case ExceptionKind::PendingOperations:
            printBanner(out, "EXCEPTION REPORT - PENDING BATTERY OPERATIONS");
            for (const auto& o : d_.ops)
                if (o.status == OpStatus::Pending) { out << "  " << o.describe() << '\n'; ++n; }
            break;
        case ExceptionKind::UnpaidBills:
            printBanner(out, "EXCEPTION REPORT - UNPAID / PARTLY PAID BILLS");
            for (const auto& b : d_.bills)
                if (b.outstanding() > EPS) { out << "  " << b.describe() << '\n'; ++n; }
            break;
        case ExceptionKind::UnderMaintenance:
            printBanner(out, "EXCEPTION REPORT - INSTALLATIONS UNDER MAINTENANCE");
            for (const auto* i : d_.installations.all())
                if (i->status() == InstStatus::Maintenance) { out << "  " << i->describe() << '\n'; ++n; }
            break;
    }
    if (n == 0) out << "  No matching exceptions found.\n";
    return n;
}

}  // namespace solar
