#include "TestRunner.h"

#include <filesystem>
#include <fstream>
#include <sstream>

#include "Menu.h"
#include "SolarSystem.h"

namespace fs = std::filesystem;

namespace solar {

namespace {

// ------------------------------------------------------------ test context
struct Ctx {
    std::ostringstream log;
    bool ok = true;

    void step(const std::string& s) { log << "        " << s << '\n'; }
    void check(bool cond, const std::string& what) {
        log << "        [" << (cond ? "OK  " : "FAIL") << "] " << what << '\n';
        if (!cond) ok = false;
    }
    // The operation MUST throw Ex, and the stored data must be byte-for-byte unchanged afterwards.
    template <typename Ex, typename F>
    void reject(SolarSystem& sys, const std::string& what, F operation) {
        const std::string before = sys.fingerprint();
        try {
            operation();
            check(false, what + " -> NOT rejected");
        } catch (const Ex& e) {
            check(true, what + " -> rejected: " + e.what());
        } catch (const std::exception& e) {
            check(false, what + " -> wrong exception type: " + e.what());
        }
        check(sys.fingerprint() == before, "stored data unchanged after the rejection");
    }
};

// A fresh system with one inverter and one installation (5 kW, 12 panels).
struct Fixture {
    SolarSystem sys;
    Fixture() {
        IdGenerator::reset();
        sys.addInverter("INV001", "SunPower 5K", 5.0, 96.0);
        sys.addInstallation("INS001", "Alice Kumar", 5.0, 12, "INV001", "2025-01-15");
    }
};

bool near(double a, double b) { return std::fabs(a - b) < 1e-6; }
bool has(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

// June scenario with known numbers (tariff import Rs10, export Rs4).
void buildBilling(SolarSystem& s) {
    s.setTariff(10.0, 4.0);
    s.addGeneration("INS001", "2026-06-01", 30.0);
    s.addConsumption("INS001", "2026-06-01", "Appliances", 12.0);
    s.addGrid("INS001", "2026-06-01", GridType::Export, 10.0);   // 10 x 4  = 40
    s.addGeneration("INS001", "2026-06-02", 5.0);
    s.addConsumption("INS001", "2026-06-02", "Appliances", 15.0);
    s.addGrid("INS001", "2026-06-02", GridType::Import, 6.0);    // 6 x 10 = 60
}

fs::path tempDir() { return fs::temp_directory_path() / "solar_tc_tests"; }

struct StreamRedirect {   // lets the real Menu run on scripted input
    std::streambuf* oldIn;
    std::streambuf* oldOut;
    StreamRedirect(std::istream& in, std::ostream& out)
        : oldIn(std::cin.rdbuf(in.rdbuf())), oldOut(std::cout.rdbuf(out.rdbuf())) {}
    ~StreamRedirect() { std::cin.rdbuf(oldIn); std::cout.rdbuf(oldOut); }
};

// ================================================================== tests
void tc01(Ctx& c) {
    Fixture f;
    c.step("Input   : add installation with blank ID, 'Bob Singh', 3 kW, 8 panels, INV001, 2025-03-01");
    c.step("Expected: record saved and a unique ID is assigned");
    const std::string id = f.sys.addInstallation("", "Bob Singh", 3.0, 8, "INV001", "2025-03-01");
    c.check(id == "INS002", "assigned unique ID = " + id + " (INS001 already existed)");
    c.check(f.sys.installations().size() == 2, "installation count is 2");
    c.check(has(f.sys.installations().get(id).describe(), "Bob Singh"), "stored record shows the customer name");
}

void tc02(Ctx& c) {
    Fixture f;
    c.step("Input   : add installation with existing ID INS001 (also 'ins001' in lower case), and duplicate inverter INV001");
    c.step("Expected: duplicates rejected, original record untouched");
    c.reject<DuplicateError>(f.sys, "duplicate installation INS001", [&] { f.sys.addInstallation("INS001", "Eve", 2.0, 4, "INV001", "2025-02-02"); });
    c.reject<DuplicateError>(f.sys, "duplicate installation 'ins001' (case-insensitive)", [&] { f.sys.addInstallation("ins001", "Eve", 2.0, 4, "INV001", "2025-02-02"); });
    c.reject<DuplicateError>(f.sys, "duplicate inverter INV001", [&] { f.sys.addInverter("INV001", "Other", 3.0, 95.0); });
    c.check(f.sys.installations().get("INS001").customer() == "Alice Kumar", "original customer name still 'Alice Kumar'");
}

void tc03(Ctx& c) {
    Fixture f;
    c.step("Input   : search ID INS001");
    c.step("Expected: matching details are displayed");
    const std::string text = f.sys.findAnyById("ins001");
    c.check(has(text, "Alice Kumar") && has(text, "5.00 kW") && has(text, "12 panels"), "found: " + text);
}

void tc04(Ctx& c) {
    Fixture f;
    c.step("Input   : search unknown ID INS999");
    c.step("Expected: not-found message");
    c.reject<NotFoundError>(f.sys, "search INS999", [&] { f.sys.findAnyById("INS999"); });
    try { f.sys.findAnyById("INS999"); } catch (const NotFoundError& e) { c.check(has(e.what(), "INS999"), std::string("message names the ID: ") + e.what()); }
}

void tc05(Ctx& c) {
    Fixture f;
    c.step("Input   : modify INS001 -> 'Alice K. Kumar', 6 kW, 14 panels; then invalid edits");
    c.step("Expected: valid update saved; invalid updates rejected without partial changes");
    f.sys.addPanel("PNL001", "INS001", "Mono 400W", 400, 10);
    f.sys.modifyInstallation("INS001", "Alice K. Kumar", 6.0, 14);
    const Installation& i = f.sys.installations().get("INS001");
    c.check(i.customer() == "Alice K. Kumar" && near(i.capacityKw(), 6.0) && i.panelCount() == 14, "updated values stored: " + i.describe());
    c.reject<ValidationError>(f.sys, "capacity -2 kW", [&] { f.sys.modifyInstallation("INS001", "X", -2.0, 14); });
    c.reject<CapacityError>(f.sys, "panel count 8 (10 panels already registered)", [&] { f.sys.modifyInstallation("INS001", "X", 6.0, 8); });
    f.sys.modifyInverter("INV001", "SunPower 6K", 6.0, 97.0);
    c.check(near(f.sys.inverters().get("INV001").ratedKw(), 6.0), "inverter modification also saved");
}

void tc06(Ctx& c) {
    Fixture f;
    c.step("Input   : leave mandatory fields blank (name, inverter, date, model, category)");
    c.step("Expected: each rejected with a clear message");
    c.reject<ValidationError>(f.sys, "blank customer name", [&] { f.sys.addInstallation("", "   ", 5, 10, "INV001", "2025-01-01"); });
    c.reject<ValidationError>(f.sys, "blank inverter ID", [&] { f.sys.addInstallation("", "Bob", 5, 10, "", "2025-01-01"); });
    c.reject<ValidationError>(f.sys, "blank commissioning date", [&] { f.sys.addInstallation("", "Bob", 5, 10, "INV001", ""); });
    c.reject<ValidationError>(f.sys, "blank inverter model", [&] { f.sys.addInverter("", "", 5, 95); });
    c.reject<ValidationError>(f.sys, "blank load category", [&] { f.sys.addConsumption("INS001", "2026-06-01", " ", 4.0); });
    c.reject<ValidationError>(f.sys, "text containing the '|' separator", [&] { f.sys.addInstallation("", "A|B", 5, 10, "INV001", "2025-01-01"); });
}

void tc07(Ctx& c) {
    Fixture f;
    c.step("Input   : register panel group (10 x 400 W) and a 10 kWh battery for INS001");
    c.step("Expected: related records saved");
    f.sys.addPanel("PNL001", "INS001", "Mono 400W", 400.0, 10);
    f.sys.addBattery("BAT001", "INS001", 10.0, 0.0);
    c.check(f.sys.panels().size() == 1 && has(f.sys.panels().get("PNL001").describe(), "4.00 kW"), "panel group saved: " + f.sys.panels().get("PNL001").describe());
    c.check(f.sys.batteries().size() == 1, "battery saved: " + f.sys.batteries().get("BAT001").describe());
}

void tc08(Ctx& c) {
    Fixture f;
    f.sys.addBattery("BAT001", "INS001", 10.0, 0.0);
    c.step("Input   : use IDs that do not exist (INS999, INV999, BAT999)");
    c.step("Expected: every transaction rejected");
    c.reject<NotFoundError>(f.sys, "panel for INS999", [&] { f.sys.addPanel("", "INS999", "M", 400, 1); });
    c.reject<NotFoundError>(f.sys, "installation with inverter INV999", [&] { f.sys.addInstallation("", "Bob", 3, 6, "INV999", "2025-01-01"); });
    c.reject<NotFoundError>(f.sys, "generation for INS999", [&] { f.sys.addGeneration("INS999", "2026-06-01", 5.0); });
    c.reject<NotFoundError>(f.sys, "battery operation on BAT999", [&] { f.sys.recordBatteryOp("BAT999", "2026-06-01", OpType::Charge, 1.0); });
    c.reject<NotFoundError>(f.sys, "grid export for INS999", [&] { f.sys.addGrid("INS999", "2026-06-01", GridType::Export, 1.0); });
}

void tc09(Ctx& c) {
    Fixture f;
    f.sys.addBattery("BAT001", "INS001", 10.0, 0.0);
    c.step("Input   : generation 25 kWh, consumption 10 kWh, export 5 kWh, battery charge 8 kWh (2026-06-01)");
    c.step("Expected: all transactions recorded; surplus 15 = 5 exported + 8 stored + 2 spare");
    f.sys.addGeneration("INS001", "2026-06-01", 25.0);
    f.sys.addConsumption("INS001", "2026-06-01", "Lighting", 10.0);
    const std::string g = f.sys.addGrid("INS001", "2026-06-01", GridType::Export, 5.0);
    const std::string op = f.sys.recordBatteryOp("BAT001", "2026-06-01", OpType::Charge, 8.0);
    c.check(f.sys.generation().size() == 1 && f.sys.consumption().size() == 1, "generation and consumption stored");
    c.check(has(f.sys.findAnyById(g), "Export") && has(f.sys.findAnyById(op), "Pending"), "grid " + g + " and battery op " + op + " stored");
    const DayBalance b = f.sys.balanceFor("INS001", "2026-06-01");
    c.check(near(b.selfUse, 10) && near(b.surplus, 15) && near(b.exportable, 7) && near(b.exported, 5), "balance: self-use 10, surplus 15, exportable after battery 7, exported 5");
    c.check(near(f.sys.batteries().get("BAT001").level(), 8.0), "battery level 8.00 kWh");
}

void tc10(Ctx& c) {
    Fixture f;
    f.sys.addBattery("BAT001", "INS001", 10.0, 0.0);
    c.step("Input   : zero, negative and out-of-range values");
    c.step("Expected: every invalid value rejected, nothing stored");
    c.reject<ValidationError>(f.sys, "generation 0 kWh", [&] { f.sys.addGeneration("INS001", "2026-06-01", 0.0); });
    c.reject<ValidationError>(f.sys, "generation -5 kWh", [&] { f.sys.addGeneration("INS001", "2026-06-01", -5.0); });
    c.reject<CapacityError>(f.sys, "generation 60.5 kWh (> 5 kW x 12 h)", [&] { f.sys.addGeneration("INS001", "2026-06-01", 60.5); });
    c.reject<ValidationError>(f.sys, "consumption -1 kWh", [&] { f.sys.addConsumption("INS001", "2026-06-01", "Lighting", -1.0); });
    c.reject<ValidationError>(f.sys, "battery charge 0 kWh", [&] { f.sys.recordBatteryOp("BAT001", "2026-06-01", OpType::Charge, 0.0); });
    c.reject<ValidationError>(f.sys, "zero battery capacity", [&] { f.sys.addBattery("", "INS001", 0.0, 0.0); });
    c.reject<ValidationError>(f.sys, "invalid date 2026-02-30", [&] { f.sys.addGeneration("INS001", "2026-02-30", 5.0); });
    c.reject<ValidationError>(f.sys, "import tariff 0", [&] { f.sys.setTariff(0.0, 3.0); });
    c.reject<ValidationError>(f.sys, "negative export tariff", [&] { f.sys.setTariff(8.0, -1.0); });
    c.reject<ValidationError>(f.sys, "inverter efficiency 120%", [&] { f.sys.addInverter("", "Bad", 5.0, 120.0); });
    c.check(f.sys.generation().empty(), "no invalid generation record was stored");
}
