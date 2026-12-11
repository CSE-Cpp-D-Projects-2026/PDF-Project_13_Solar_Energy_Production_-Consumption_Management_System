// Menu.cpp - console menus. Every invalid choice prints "Invalid option" and the menu keeps running.
#include "Menu.h"

#include <filesystem>
#include <iostream>

#include "TestRunner.h"

namespace solar {

namespace {
bool parseChoice(const std::string& text, int min, int max, int& out) {
    long v;
    if (!parseInt(text, v) || v < min || v > max) return false;
    out = static_cast<int>(v);
    return true;
}
}  // namespace

Menu::Menu(SolarSystem& system, std::string dataPath) : sys_(system), base_(std::move(dataPath)) {}

// ------------------------------------------------------------ input helpers
std::string Menu::ask(const std::string& prompt) {
    std::cout << prompt << std::flush;
    std::string line;
    if (!std::getline(std::cin, line)) throw InputClosed{};
    return trim(line);
}

double Menu::askNumber(const std::string& prompt) {
    while (true) {
        double v;
        if (parseDouble(ask(prompt), v)) return v;
        std::cout << "  Please enter a valid number.\n";
    }
}

int Menu::askInt(const std::string& prompt) {
    while (true) {
        long v;
        if (parseInt(ask(prompt), v) && v >= -2147483647L && v <= 2147483647L) return static_cast<int>(v);
        std::cout << "  Please enter a whole number.\n";
    }
}

int Menu::askChoice(const std::string& prompt, int min, int max) {
    while (true) {
        int c;
        if (parseChoice(ask(prompt), min, max, c)) return c;
        std::cout << "  Please enter a number from " << min << " to " << max << ".\n";
    }
}

InstStatus Menu::askStatus() {
    std::cout << "  1. Active   2. Maintenance   3. Decommissioned\n";
    return static_cast<InstStatus>(askChoice("  New status: ", 1, 3) - 1);
}

void Menu::subMenu(const std::string& title, const std::vector<std::string>& items, void (Menu::*handler)(int)) {
    const int n = static_cast<int>(items.size());
    while (true) {
        printBanner(std::cout, title);
        for (int i = 0; i < n; ++i) std::cout << "  " << (i + 1) << ". " << items[static_cast<std::size_t>(i)] << '\n';
        std::cout << "  0. Back to main menu\n";
        int c;
        if (!parseChoice(ask("Choose an option: "), 0, n, c)) {
            std::cout << "Invalid option. Please enter a number from 0 to " << n << ".\n";
            continue;
        }
        if (c == 0) return;
        try {
            (this->*handler)(c);
        } catch (const SolarError& e) {
            std::cout << "  Error: " << e.what() << '\n';
        } catch (const std::exception& e) {
            std::cout << "  Unexpected error: " << e.what() << '\n';
        }
    }
}

// ------------------------------------------------------------ main loop
void Menu::showMainMenu() const {
    printBanner(std::cout, "SOLAR ENERGY PRODUCTION & CONSUMPTION MANAGEMENT SYSTEM");
    std::cout << "   1. Installations & inverters\n"
                 "   2. Panels & batteries\n"
                 "   3. Energy records (generation, consumption, grid)\n"
                 "   4. Battery operations\n"
                 "   5. Tariff, savings & billing\n"
                 "   6. Search by ID\n"
                 "   7. Sort records\n"
                 "   8. Filter records\n"
                 "   9. Energy reports\n"
                 "  10. Exception reports\n"
                 "  11. Save data (text + binary)\n"
                 "  12. Load data\n"
                 "  13. Run all test cases\n"
                 "  14. Run a single test case\n"
                 "  15. Exit\n";
    if (sys_.dirty()) std::cout << "  (you have unsaved changes)\n";
}

void Menu::run() {
    try {
        while (true) {
            showMainMenu();
            int c;
            if (!parseChoice(ask("Choose an option (1-15): "), 1, 15, c)) {
                std::cout << "Invalid option. Please enter a number from 1 to 15.\n";
                continue;
            }
            try {
                if (!dispatch(c)) break;
            } catch (const SolarError& e) {
                std::cout << "  Error: " << e.what() << '\n';
            } catch (const std::exception& e) {
                std::cout << "  Unexpected error: " << e.what() << '\n';
            }
        }
    } catch (const InputClosed&) {
        std::cout << '\n';
    }
    std::cout << "Goodbye!\n";
}

bool Menu::dispatch(int choice) {
    switch (choice) {
        case 1:
            subMenu("INSTALLATIONS & INVERTERS",
                    {"Add inverter", "Add installation", "Modify installation", "Modify inverter",
                     "Change installation status", "List installations", "List inverters"},
                    &Menu::installations);
            break;
        case 2:
            subMenu("PANELS & BATTERIES", {"Register panel group", "Register battery", "List panel groups", "List batteries"},
                    &Menu::equipment);
            break;
        case 3:
            subMenu("ENERGY RECORDS",
                    {"Record generation", "Record consumption", "Record grid export", "Record grid import",
                     "Show daily energy balance", "List all energy records"},
                    &Menu::energy);
            break;
        case 4:
            subMenu("BATTERY OPERATIONS",
                    {"Charge battery", "Discharge battery", "Confirm pending operation", "Cancel pending operation",
                     "Cancel most recent pending operation", "Queue a request", "Process queued requests",
                     "List operations"},
                    &Menu::battery);
            break;
        case 5:
            subMenu("TARIFF, SAVINGS & BILLING",
                    {"Set tariff", "Monthly savings summary", "Generate monthly bill", "Record payment", "List bills"},
                    &Menu::billing);
            break;
        case 6: search(); break;
        case 7:
            subMenu("SORT RECORDS",
                    {"Installations by capacity", "Installations by customer name", "Installations by commissioning date",
                     "Generation by energy (highest first)", "Generation by date"},
                    &Menu::sorting);
            break;
        case 8:
            subMenu("FILTER RECORDS",
                    {"Installations with minimum capacity", "Installations by status", "Generation by date range / minimum",
                     "Consumption by category", "Best generation day"},
                    &Menu::filtering);
            break;
        case 9:
            subMenu("ENERGY REPORTS", {"Daily report", "Monthly report", "Yearly overview", "Summary for a date range"},
                    &Menu::reports);
            break;
        case 10:
            subMenu("EXCEPTION REPORTS",
                    {"Low battery charge", "Pending battery operations", "Unpaid bills", "Installations under maintenance"},
                    &Menu::exceptions);
            break;
        case 11: save(); break;
        case 12: load(); break;
        case 13:
            runAllTests(std::cout, false);
            sys_.resyncIds();   // the tests reset the ID counters; continue after the live data again
            break;
        case 14: runOneTest(); break;
        case 15: return !confirmExit();
    }
    return true;
}

// ------------------------------------------------------------ submenu handlers
void Menu::installations(int c) {
    switch (c) {
        case 1: {
            const std::string id = ask("Inverter ID (blank = automatic): ");
            const std::string model = ask("Model: ");
            const double kw = askNumber("Rated power (kW): ");
            const double eff = askNumber("Efficiency (%): ");
            { const auto result = sys_.addInverter(id, model, kw, eff); std::cout << "  Saved inverter " << result << ".\n"; }
            break;
        }
        case 2: {
            const std::string id = ask("Installation ID (blank = automatic): ");
            const std::string name = ask("Customer name: ");
            const double kw = askNumber("System capacity (kW): ");
            const int panels = askInt("Number of panels: ");
            const std::string inv = ask("Inverter ID: ");
            const std::string date = ask("Commissioning date (YYYY-MM-DD): ");
            { const auto result = sys_.addInstallation(id, name, kw, panels, inv, date); std::cout << "  Saved installation " << result << ".\n"; }
            break;
        }
        case 3: {
            const std::string id = ask("Installation ID: ");
            std::cout << "  Current: " << sys_.installations().get(id).describe() << '\n';
            const std::string name = ask("New customer name: ");
            const double kw = askNumber("New capacity (kW): ");
            const int panels = askInt("New number of panels: ");
            sys_.modifyInstallation(id, name, kw, panels);
            std::cout << "  Updated: " << sys_.installations().get(id).describe() << '\n';
            break;
        }
        case 4: {
            const std::string id = ask("Inverter ID: ");
            std::cout << "  Current: " << sys_.inverters().get(id).describe() << '\n';
            const std::string model = ask("New model: ");
            const double kw = askNumber("New rated power (kW): ");
            const double eff = askNumber("New efficiency (%): ");
            sys_.modifyInverter(id, model, kw, eff);
            std::cout << "  Updated: " << sys_.inverters().get(id).describe() << '\n';
            break;
        }
        case 5: {
            const std::string id = ask("Installation ID: ");
            std::cout << "  Current: " << sys_.installations().get(id).describe() << '\n';
            sys_.changeInstallationStatus(id, askStatus());
            std::cout << "  Status changed: " << sys_.installations().get(id).describe() << '\n';
            break;
        }
        case 6:
            if (sys_.installations().empty()) std::cout << "  No installations registered.\n";
            for (const auto* i : sys_.installations().all()) std::cout << "  " << i->describe() << '\n';
            break;
        case 7:
            if (sys_.inverters().empty()) std::cout << "  No inverters registered.\n";
            for (const auto* i : sys_.inverters().all()) std::cout << "  " << i->describe() << '\n';
            break;
    }
}

void Menu::equipment(int c) {
    switch (c) {
        case 1: {
            const std::string id = ask("Panel group ID (blank = automatic): ");
            const std::string ins = ask("Installation ID: ");
            const std::string model = ask("Panel model: ");
            const double watt = askNumber("Rating per panel (Wp): ");
            const int count = askInt("Number of panels: ");
            { const auto result = sys_.addPanel(id, ins, model, watt, count); std::cout << "  Saved panel group " << result << ".\n"; }
            break;
        }
        case 2: {
            const std::string id = ask("Battery ID (blank = automatic): ");
            const std::string ins = ask("Installation ID: ");
            const double cap = askNumber("Capacity (kWh): ");
            const double level = askNumber("Current charge level (kWh): ");
            { const auto result = sys_.addBattery(id, ins, cap, level); std::cout << "  Saved battery " << result << ".\n"; }
            break;
        }
        case 3:
            if (sys_.panels().empty()) std::cout << "  No panel groups registered.\n";
            for (const auto* p : sys_.panels().all()) std::cout << "  " << p->describe() << '\n';
            break;
        case 4:
            if (sys_.batteries().empty()) std::cout << "  No batteries registered.\n";
            for (const auto* b : sys_.batteries().all()) std::cout << "  " << b->describe() << '\n';
            break;
    }
}

void Menu::energy(int c) {
    if (c == 6) {
        if (sys_.generation().empty() && sys_.consumption().empty() && sys_.grid().empty()) std::cout << "  No energy records.\n";
        for (const auto& r : sys_.generation()) std::cout << "  " << r.describe() << '\n';
        for (const auto& r : sys_.consumption()) std::cout << "  " << r.describe() << '\n';
        for (const auto& r : sys_.grid()) std::cout << "  " << r.describe() << '\n';
        return;
    }
    const std::string ins = ask("Installation ID: ");
    const std::string date = ask("Date (YYYY-MM-DD): ");
    switch (c) {
        case 1: { const auto result = sys_.addGeneration(ins, date, askNumber("Generated energy (kWh): ")); std::cout << "  Recorded " << result << ".\n"; } break;
        case 2: {
            const std::string cat = ask("Load category (e.g. Lighting, Cooling): ");
            { const auto result = sys_.addConsumption(ins, date, cat, askNumber("Consumed energy (kWh): ")); std::cout << "  Recorded " << result << ".\n"; }
            break;
        }
        case 3: { const auto result = sys_.addGrid(ins, date, GridType::Export, askNumber("Exported energy (kWh): ")); std::cout << "  Recorded " << result << ".\n"; } break;
        case 4: { const auto result = sys_.addGrid(ins, date, GridType::Import, askNumber("Imported energy (kWh): ")); std::cout << "  Recorded " << result << ".\n"; } break;
        case 5: {
            const DayBalance b = sys_.balanceFor(ins, date);
            std::cout << "  Generated " << formatValue(b.generated) << ", consumed " << formatValue(b.consumed)
                      << ", self-use " << formatValue(b.selfUse) << ", surplus " << formatValue(b.surplus)
                      << ", deficit " << formatValue(b.deficit) << " kWh\n"
                      << "  Battery charged " << formatValue(b.charged) << ", exportable " << formatValue(b.exportable)
                      << ", exported " << formatValue(b.exported) << ", imported " << formatValue(b.imported) << " kWh\n";
            break;
        }
    }
}

void Menu::battery(int c) {
    switch (c) {
        case 1:
        case 2: {
            const std::string bat = ask("Battery ID: ");
            const std::string date = ask("Date (YYYY-MM-DD): ");
            const double kwh = askNumber("Energy (kWh): ");
            const std::string id = sys_.recordBatteryOp(bat, date, c == 1 ? OpType::Charge : OpType::Discharge, kwh);
            std::cout << "  Recorded " << id << " (Pending). " << sys_.batteries().get(bat).describe() << '\n';
            break;
        }
        case 3: {
            const std::string id = ask("Operation ID: ");
            sys_.confirmBatteryOp(id);
            std::cout << "  " << sys_.findAnyById(id) << '\n';
            break;
        }
        case 4: {
            const std::string id = ask("Operation ID: ");
            sys_.cancelBatteryOp(id);
            std::cout << "  " << sys_.findAnyById(id) << '\n';
            break;
        }
        case 5: { const auto result = sys_.cancelLatestPendingOp(); std::cout << "  Cancelled " << result << " and restored the battery level.\n"; } break;
        case 6: {
            const std::string bat = ask("Battery ID: ");
            const std::string date = ask("Date (YYYY-MM-DD): ");
            std::cout << "  1. Charge   2. Discharge\n";
            const OpType type = askChoice("  Type: ", 1, 2) == 1 ? OpType::Charge : OpType::Discharge;
            const double kwh = askNumber("Energy (kWh): ");
            { const auto result = sys_.queueBatteryRequest(bat, date, type, kwh); std::cout << "  Queued; " << result << " request(s) waiting.\n"; }
            break;
        }
        case 7: {
            if (sys_.queuedRequests() == 0) std::cout << "  The queue is empty.\n";
            for (const auto& line : sys_.processQueue()) std::cout << "  " << line << '\n';
            break;
        }
        case 8:
            if (sys_.batteryOps().empty()) std::cout << "  No battery operations.\n";
            for (const auto& o : sys_.batteryOps()) std::cout << "  " << o.describe() << '\n';
            break;
    }
}

void Menu::billing(int c) {
    switch (c) {
        case 1: {
            std::cout << "  Current tariff: import Rs " << formatValue(sys_.tariff().importRate) << ", export Rs "
                      << formatValue(sys_.tariff().exportRate) << " per kWh\n";
            const double imp = askNumber("Import tariff (Rs/kWh): ");
            const double exp = askNumber("Export tariff (Rs/kWh): ");
            sys_.setTariff(imp, exp);
            std::cout << "  Tariff updated (existing transactions keep their original amounts).\n";
            break;
        }
        case 2: {
            const std::string ins = ask("Installation ID: ");
            const std::string month = ask("Month (YYYY-MM): ");
            const SavingsSummary s = sys_.savings(ins, month);
            std::cout << "  Generated " << formatValue(s.generated) << " kWh, consumed " << formatValue(s.consumed)
                      << " kWh, self-consumed solar " << formatValue(s.selfUseKwh) << " kWh\n"
                      << "  Savings Rs " << formatValue(s.savings) << ", export revenue Rs " << formatValue(s.exportRevenue)
                      << ", import cost Rs " << formatValue(s.importCost) << '\n'
                      << "  Net bill Rs " << formatValue(s.netBill) << ", net financial benefit Rs " << formatValue(s.netBenefit) << '\n';
            break;
        }
        case 3: {
            const std::string ins = ask("Installation ID: ");
            const std::string month = ask("Month (YYYY-MM): ");
            const std::string id = sys_.generateBill(ins, month);
            std::cout << "  " << sys_.findAnyById(id) << '\n';
            break;
        }
        case 4: {
            const std::string id = ask("Bill ID: ");
            const double amount = askNumber("Amount paid (Rs): ");
            sys_.payBill(id, amount);
            std::cout << "  " << sys_.findAnyById(id) << '\n';
            break;
        }
        case 5:
            if (sys_.bills().empty()) std::cout << "  No bills generated.\n";
            for (const auto& b : sys_.bills()) std::cout << "  " << b.describe() << '\n';
            break;
    }
}

void Menu::sorting(int c) {
    if (c <= 3) {
        const InstSort by = c == 1 ? InstSort::ByCapacity : c == 2 ? InstSort::ByName : InstSort::ByDate;
        const auto list = sys_.sortedInstallations(by);
        if (list.empty()) std::cout << "  No installations registered.\n";
        for (const auto* i : list) std::cout << "  " << i->describe() << '\n';
    } else {
        const auto list = sys_.sortedGeneration(c == 4, c == 4);
        if (list.empty()) std::cout << "  No generation records.\n";
        for (const auto& g : list) std::cout << "  " << g.describe() << '\n';
    }
}

void Menu::filtering(int c) {
    switch (c) {
        case 1:
        case 2: {
            const auto list = c == 1 ? sys_.filterInstallations(filterByMinCapacity, askNumber("Minimum capacity (kW): "))
                                     : sys_.filterInstallations(filterByStatus, static_cast<double>(askStatus()));
            if (list.empty()) std::cout << "  No matching installations.\n";
            for (const auto* i : list) std::cout << "  " << i->describe() << '\n';
            break;
        }
        case 3: {
            const std::string from = ask("From date (YYYY-MM-DD, blank = any): ");
            const std::string to = ask("To date (YYYY-MM-DD, blank = any): ");
            const auto list = sys_.filterGeneration(from, to, askNumber("Minimum energy (kWh, 0 = any): "));
            if (list.empty()) std::cout << "  No matching generation records.\n";
            for (const auto& g : list) std::cout << "  " << g.describe() << '\n';
            break;
        }
        case 4: {
            const auto list = sys_.filterConsumption(ask("Category: "));
            if (list.empty()) std::cout << "  No matching consumption records.\n";
            for (const auto& r : list) std::cout << "  " << r.describe() << '\n';
            break;
        }
        case 5: {
            const std::string best = sys_.bestGenerationDay();
            std::cout << "  " << (best.empty() ? "No generation records." : best) << '\n';
            break;
        }
    }
}

void Menu::reports(int c) {
    switch (c) {
        case 1: sys_.dailyReport(ask("Date (YYYY-MM-DD): "), std::cout); break;
        case 2: sys_.monthlyReport(ask("Month (YYYY-MM): "), std::cout); break;
        case 3: sys_.yearlyMatrix(ask("Year (YYYY): "), std::cout); break;
        case 4: {
            const std::string from = ask("From date (YYYY-MM-DD): ");
            sys_.summaryReport(from, ask("To date (YYYY-MM-DD): "), std::cout);
            break;
        }
    }
}

void Menu::exceptions(int c) {
    static const ExceptionKind kinds[] = {ExceptionKind::LowBattery, ExceptionKind::PendingOperations,
                                          ExceptionKind::UnpaidBills, ExceptionKind::UnderMaintenance};
    sys_.exceptionReport(kinds[c - 1], std::cout);
}

// ------------------------------------------------------------ single actions
void Menu::search() {
    std::cout << "  " << sys_.findAnyById(ask("Enter any ID (installation, inverter, battery, record, bill): ")) << '\n';
}

void Menu::save() {
    sys_.saveText(base_ + ".txt");
    sys_.saveBinary(base_ + ".bin");
    std::cout << "  Data saved to " << base_ << ".txt (readable) and " << base_ << ".bin (binary).\n";
}

void Menu::load() {
    if (sys_.dirty() && toLower(ask("Unsaved changes will be lost. Continue? (y/n): ")) != "y") return;
    std::cout << "  1. Text file (" << base_ << ".txt)   2. Binary file (" << base_ << ".bin)\n";
    if (askChoice("  Load from: ", 1, 2) == 1) {
        std::vector<std::string> warnings;
        const std::size_t n = sys_.loadText(base_ + ".txt", warnings);
        std::cout << "  Loaded " << n << " records.\n";
        for (const auto& w : warnings) std::cout << "  Warning: " << w << '\n';
    } else {
        std::cout << "  Loaded " << sys_.loadBinary(base_ + ".bin") << " records.\n";
    }
}

void Menu::runOneTest() {
    runSingleTest(askChoice("Test case number (1-28): ", 1, 28), std::cout);
    sys_.resyncIds();
}

bool Menu::confirmExit() {
    if (!sys_.dirty()) return true;
    const std::string a = toLower(ask("You have unsaved changes. Save before exiting? (y/n, c = cancel): "));
    if (a == "c") return false;
    if (a == "y") {
        try {
            save();
        } catch (const std::exception& e) {
            std::cout << "  Error: " << e.what() << "\n  Exit cancelled so no data is lost.\n";
            return false;
        }
    }
    return true;
}

}  // namespace solar
