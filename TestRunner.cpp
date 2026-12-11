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

void tc11(Ctx& c) {
    Fixture f;
    f.sys.addBattery("BAT001", "INS001", 10.0, 6.0);
    f.sys.addGeneration("INS001", "2026-06-01", 20.0);
    f.sys.addConsumption("INS001", "2026-06-01", "Lighting", 8.0);
    f.sys.addPanel("PNL001", "INS001", "Mono 400W", 400, 12);
    c.step("Input   : battery (10 kWh, level 6) charge 5 / discharge 7; export 13 kWh when surplus is 12; 13th panel");
    c.step("Expected: every request beyond capacity/availability is prevented");
    c.reject<CapacityError>(f.sys, "charge 5 kWh (only 4 kWh free)", [&] { f.sys.recordBatteryOp("BAT001", "2026-06-01", OpType::Charge, 5.0); });
    c.reject<CapacityError>(f.sys, "discharge 7 kWh (only 6 kWh stored)", [&] { f.sys.recordBatteryOp("BAT001", "2026-06-01", OpType::Discharge, 7.0); });
    c.reject<CapacityError>(f.sys, "export 13 kWh (surplus is 12 kWh)", [&] { f.sys.addGrid("INS001", "2026-06-01", GridType::Export, 13.0); });
    c.reject<CapacityError>(f.sys, "import 1 kWh (no deficit that day)", [&] { f.sys.addGrid("INS001", "2026-06-01", GridType::Import, 1.0); });
    c.reject<CapacityError>(f.sys, "13th panel (installation allows 12)", [&] { f.sys.addPanel("", "INS001", "Mono", 400, 1); });
    c.check(near(f.sys.batteries().get("BAT001").level(), 6.0), "battery level still 6.00 kWh");
}

void tc12(Ctx& c) {
    Fixture f;
    f.sys.addBattery("BAT001", "INS001", 10.0, 0.0);
    c.step("Input   : INS001 Active -> Maintenance -> Active; battery operation Pending -> Completed");
    c.step("Expected: each valid status change is stored");
    f.sys.changeInstallationStatus("INS001", InstStatus::Maintenance);
    c.check(f.sys.installations().get("INS001").status() == InstStatus::Maintenance, "status is Maintenance");
    f.sys.changeInstallationStatus("INS001", InstStatus::Active);
    c.check(f.sys.installations().get("INS001").status() == InstStatus::Active, "status is Active again");
    const std::string op = f.sys.recordBatteryOp("BAT001", "2026-06-01", OpType::Charge, 3.0);
    f.sys.confirmBatteryOp(op);
    c.check(f.sys.batteryOps().front().status == OpStatus::Completed, "operation " + op + " is Completed");
}

void tc13(Ctx& c) {
    Fixture f;
    f.sys.addBattery("BAT001", "INS001", 10.0, 0.0);
    const std::string op = f.sys.recordBatteryOp("BAT001", "2026-06-01", OpType::Charge, 3.0);
    f.sys.confirmBatteryOp(op);
    c.step("Input   : Active -> Active, Decommissioned -> Active, confirm/cancel a Completed operation");
    c.step("Expected: all unsupported changes rejected");
    c.reject<StatusError>(f.sys, "Active -> Active", [&] { f.sys.changeInstallationStatus("INS001", InstStatus::Active); });
    c.reject<StatusError>(f.sys, "confirm an already Completed operation", [&] { f.sys.confirmBatteryOp(op); });
    c.reject<StatusError>(f.sys, "cancel a Completed operation", [&] { f.sys.cancelBatteryOp(op); });
    f.sys.changeInstallationStatus("INS001", InstStatus::Decommissioned);
    c.reject<StatusError>(f.sys, "Decommissioned -> Active", [&] { f.sys.changeInstallationStatus("INS001", InstStatus::Active); });
    c.reject<StatusError>(f.sys, "new generation for a decommissioned installation", [&] { f.sys.addGeneration("INS001", "2026-06-02", 5.0); });
}

void tc14(Ctx& c) {
    Fixture f;
    f.sys.addBattery("BAT001", "INS001", 10.0, 2.0);
    c.step("Input   : battery level 2.00; charge 5 (Pending) then cancel; discharge 1 (Pending) then cancel; cancel a Completed op");
    c.step("Expected: status becomes Cancelled and the battery level is restored; Completed cannot be cancelled");
    const std::string a = f.sys.recordBatteryOp("BAT001", "2026-06-01", OpType::Charge, 5.0);
    c.check(near(f.sys.batteries().get("BAT001").level(), 7.0), "after charge: level 7.00");
    f.sys.cancelBatteryOp(a);
    c.check(near(f.sys.batteries().get("BAT001").level(), 2.0) && f.sys.batteryOps()[0].status == OpStatus::Cancelled, "after cancel: level restored to 2.00, status Cancelled");
    const std::string b = f.sys.recordBatteryOp("BAT001", "2026-06-01", OpType::Discharge, 1.0);
    c.check(near(f.sys.batteries().get("BAT001").level(), 1.0), "after discharge: level 1.00");
    f.sys.cancelBatteryOp(b);
    c.check(near(f.sys.batteries().get("BAT001").level(), 2.0), "after cancel: level restored to 2.00");
    const std::string d = f.sys.recordBatteryOp("BAT001", "2026-06-01", OpType::Charge, 2.0);
    const std::string cancelled = f.sys.cancelLatestPendingOp();   // stack: most recent pending
    c.check(cancelled == d && near(f.sys.batteries().get("BAT001").level(), 2.0), "cancel-latest cancelled " + cancelled + " and restored the level");
    const std::string e = f.sys.recordBatteryOp("BAT001", "2026-06-01", OpType::Charge, 3.0);
    f.sys.confirmBatteryOp(e);
    c.reject<StatusError>(f.sys, "cancel Completed operation " + e, [&] { f.sys.cancelBatteryOp(e); });
    c.check(near(f.sys.batteries().get("BAT001").totalCharged(), 3.0), "charged total counts only the surviving operation (3.00)");
}

void tc15(Ctx& c) {
    Fixture f;
    f.sys.addBattery("BAT001", "INS001", 10.0, 0.0);
    c.step("Input   : queue [Charge 4, Discharge 6, Charge 5, Charge 2] on a 10 kWh empty battery, then process");
    c.step("Expected: processed in submission order: accept, reject (holds 4), accept (level 9), reject (1 kWh free)");
    f.sys.queueBatteryRequest("BAT001", "2026-06-01", OpType::Charge, 4.0);
    f.sys.queueBatteryRequest("BAT001", "2026-06-01", OpType::Discharge, 6.0);
    f.sys.queueBatteryRequest("BAT001", "2026-06-01", OpType::Charge, 5.0);
    f.sys.queueBatteryRequest("BAT001", "2026-06-01", OpType::Charge, 2.0);
    c.check(f.sys.queuedRequests() == 4, "4 requests queued");
    const std::vector<std::string> r = f.sys.processQueue();
    c.check(r.size() == 4, "4 results returned");
    c.check(has(r[0], "accepted") && has(r[1], "REJECTED") && has(r[2], "accepted") && has(r[3], "REJECTED"), "order of outcomes: accepted, REJECTED, accepted, REJECTED");
    for (const auto& line : r) c.step("   " + line);
    c.check(f.sys.queuedRequests() == 0 && near(f.sys.batteries().get("BAT001").level(), 9.0), "queue empty, final level 9.00 kWh");
    c.check(f.sys.batteryOps().size() == 2 && near(f.sys.batteryOps()[0].kwh, 4.0) && near(f.sys.batteryOps()[1].kwh, 5.0), "stored operations keep FIFO order (4 kWh then 5 kWh)");
}

void tc16(Ctx& c) {
    Fixture f;
    c.step("Input   : tariff import Rs10 / export Rs4; 06-01 gen 30 use 12 export 10; 06-02 gen 5 use 15 import 6");
    c.step("Expected: export revenue 40, import cost 60, self-use 17 kWh, savings 170, net bill 20, net benefit 210");
    buildBilling(f.sys);
    const SavingsSummary s = f.sys.savings("INS001", "2026-06");
    c.check(near(f.sys.grid()[0].amount, 40.0) && near(f.sys.grid()[1].amount, 60.0), "transaction totals: export 10 x 4 = 40.00, import 6 x 10 = 60.00");
    c.check(near(s.selfUseKwh, 17.0), "self-consumed solar = min(30,12) + min(5,15) = 17.00 kWh");
    c.check(near(s.savings, 170.0) && near(s.exportRevenue, 40.0) && near(s.importCost, 60.0), "savings 170.00, export revenue 40.00, import cost 60.00");
    c.check(near(s.netBill, 20.0) && near(s.netBenefit, 210.0), "net bill 20.00, net financial benefit 210.00");
    f.sys.setTariff(20.0, 9.0);
    c.check(near(f.sys.grid()[0].amount, 40.0), "later tariff change does not alter stored transaction amounts");
    const DayBalance b = f.sys.balanceFor("INS001", "2026-06-01");
    c.check(near(b.generated, b.selfUse + b.surplus) && near(b.consumed, b.selfUse + b.deficit), "energy identities hold: generated = self-use + surplus; consumed = self-use + deficit");
}

void tc17(Ctx& c) {
    Fixture f;
    buildBilling(f.sys);
    c.step("Input   : bill for 2026-06 (due 20.00); pay 5, then 15, then 1 more, then -3");
    c.step("Expected: outstanding 15.00 (Partial) -> 0.00 (Paid); overpayment and negative payment rejected");
    const std::string id = f.sys.generateBill("INS001", "2026-06");
    c.check(near(f.sys.bills()[0].due, 20.0) && f.sys.bills()[0].statusText() == "Unpaid", "bill " + id + " due 20.00 (60 import - 40 export), Unpaid");
    f.sys.payBill(id, 5.0);
    c.check(near(f.sys.bills()[0].outstanding(), 15.0) && f.sys.bills()[0].statusText() == "Partial", "after paying 5: outstanding 15.00, Partial");
    c.reject<CapacityError>(f.sys, "payment 15.01 (more than outstanding)", [&] { f.sys.payBill(id, 15.01); });
    c.reject<ValidationError>(f.sys, "payment -3", [&] { f.sys.payBill(id, -3.0); });
    f.sys.payBill(id, 15.0);
    c.check(near(f.sys.bills()[0].outstanding(), 0.0) && f.sys.bills()[0].statusText() == "Paid", "after paying 15: outstanding 0.00, Paid");
    c.reject<CapacityError>(f.sys, "payment of 1 on a settled bill", [&] { f.sys.payBill(id, 1.0); });
    c.reject<DuplicateError>(f.sys, "second bill for the same month", [&] { f.sys.generateBill("INS001", "2026-06"); });
}

void fillSummaryData(SolarSystem& s) {
    s.addGeneration("INS001", "2026-06-01", 20.0);
    s.addGeneration("INS001", "2026-06-02", 15.0);
    s.addGeneration("INS001", "2026-06-10", 12.0);
    s.addConsumption("INS001", "2026-06-01", "Lighting", 4.0);
    s.addConsumption("INS001", "2026-06-01", "Cooling", 6.0);
    s.addConsumption("INS001", "2026-06-02", "Lighting", 5.0);
    s.addConsumption("INS001", "2026-06-10", "Cooling", 3.0);
}

void tc18(Ctx& c) {
    Fixture f;
    fillSummaryData(f.sys);
    c.step("Input   : summary 2026-06-01..2026-06-05 and daily report 2026-06-01");
    c.step("Expected: only matching dates; category totals Lighting 9.00 and Cooling 6.00; 06-10 excluded");
    std::ostringstream o;
    const int rows = f.sys.summaryReport("2026-06-01", "2026-06-05", o);
    c.check(rows == 4, "summary returned 4 rows (2 dates + 2 categories)");
    c.check(has(o.str(), "2026-06-01") && has(o.str(), "2026-06-02") && !has(o.str(), "2026-06-10"), "date-wise section lists 06-01 and 06-02 only");
    c.check(has(o.str(), "LIGHTING") && has(o.str(), "9.00") && has(o.str(), "COOLING") && has(o.str(), "6.00"), "category-wise totals shown");
    std::ostringstream d;
    c.check(f.sys.dailyReport("2026-06-01", d) == 1 && has(d.str(), "INS001") && has(d.str(), "20.00") && has(d.str(), "10.00"), "daily report shows INS001: generated 20.00, consumed 10.00");
    std::ostringstream m;
    f.sys.monthlyReport("2026-06", m);
    c.check(has(m.str(), "47.00 kWh") && has(m.str(), "cumulative check 47.00 kWh"), "monthly report: generation 47.00 kWh, recursive cumulative check 47.00 kWh");
}

void tc19(Ctx& c) {
    Fixture f;
    buildBilling(f.sys);
    f.sys.addBattery("BAT001", "INS001", 10.0, 1.0);
    f.sys.addBattery("BAT002", "INS001", 10.0, 8.0);
    f.sys.generateBill("INS001", "2026-06");
    c.step("Input   : exception reports with BAT001 at 10% SOC, BAT002 at 80%, one unpaid bill, nothing pending, INS001 Active");
    c.step("Expected: only matching records appear in each report");
    std::ostringstream low, pending, bills, maint;
    c.check(f.sys.exceptionReport(ExceptionKind::LowBattery, low) == 1 && has(low.str(), "BAT001") && !has(low.str(), "BAT002"), "low battery report: BAT001 only");
    c.check(f.sys.exceptionReport(ExceptionKind::PendingOperations, pending) == 0 && has(pending.str(), "No matching"), "pending operations: none (informative message)");
    f.sys.recordBatteryOp("BAT002", "2026-06-03", OpType::Discharge, 1.0);
    std::ostringstream pending2;
    c.check(f.sys.exceptionReport(ExceptionKind::PendingOperations, pending2) == 1 && has(pending2.str(), "BAT002"), "after a discharge: 1 pending operation listed");
    c.check(f.sys.exceptionReport(ExceptionKind::UnpaidBills, bills) == 1 && has(bills.str(), "20.00"), "unpaid bills: 1 listed (outstanding 20.00)");
    c.check(f.sys.exceptionReport(ExceptionKind::UnderMaintenance, maint) == 0, "maintenance report empty while INS001 is Active");
    f.sys.changeInstallationStatus("INS001", InstStatus::Maintenance);
    std::ostringstream maint2;
    c.check(f.sys.exceptionReport(ExceptionKind::UnderMaintenance, maint2) == 1 && has(maint2.str(), "INS001"), "maintenance report lists INS001 after the status change");
}

void tc20(Ctx& c) {
    Fixture f;
    f.sys.addInstallation("INS002", "Zed Patel", 3.0, 8, "INV001", "2024-05-01");
    f.sys.addInstallation("INS003", "Carl Dsouza", 8.0, 20, "INV001", "2026-02-10");
    fillSummaryData(f.sys);
    c.step("Input   : sort installations by capacity / name / date; sort generation by energy descending");
    c.step("Expected: records appear in the requested order");
    auto ids = [](const std::vector<Installation*>& v) { std::string s; for (auto* i : v) s += i->id() + " "; return s; };
    c.check(ids(f.sys.sortedInstallations(InstSort::ByCapacity)) == "INS002 INS001 INS003 ", "by capacity (3, 5, 8 kW): INS002 INS001 INS003");
    c.check(ids(f.sys.sortedInstallations(InstSort::ByName)) == "INS001 INS003 INS002 ", "by name (Alice, Carl, Zed): INS001 INS003 INS002");
    c.check(ids(f.sys.sortedInstallations(InstSort::ByDate)) == "INS002 INS001 INS003 ", "by date (2024, 2025, 2026): INS002 INS001 INS003");
    const auto g = f.sys.sortedGeneration(true, true);
    c.check(g.size() == 3 && near(g[0].kwh, 20.0) && near(g[1].kwh, 15.0) && near(g[2].kwh, 12.0), "generation by energy descending: 20, 15, 12");
    const auto byDate = f.sys.sortedGeneration(false, false);
    c.check(byDate.front().date == "2026-06-01" && byDate.back().date == "2026-06-10", "generation by date ascending");
}

void tc21(Ctx& c) {
    Fixture f;
    f.sys.addInstallation("INS002", "Zed Patel", 3.0, 8, "INV001", "2024-05-01");
    f.sys.addInstallation("INS003", "Carl Dsouza", 8.0, 20, "INV001", "2026-02-10");
    f.sys.changeInstallationStatus("INS003", InstStatus::Maintenance);
    fillSummaryData(f.sys);
    c.step("Input   : filter installations (>= 5 kW, Maintenance), generation (06-02..06-10, >= 13 kWh), consumption 'lighting'");
    c.step("Expected: only matching records returned");
    c.check(f.sys.filterInstallations(filterByMinCapacity, 5.0).size() == 2, "capacity >= 5 kW returns INS001 and INS003 (2)");
    const auto m = f.sys.filterInstallations(filterByStatus, static_cast<double>(InstStatus::Maintenance));
    c.check(m.size() == 1 && m[0]->id() == "INS003", "status Maintenance returns INS003 only");
    const auto g = f.sys.filterGeneration("2026-06-02", "2026-06-10", 13.0);
    c.check(g.size() == 1 && near(g[0].kwh, 15.0), "generation 06-02..06-10 with >= 13 kWh returns the 15 kWh day only");
    const auto l = f.sys.filterConsumption("lighting");
    c.check(l.size() == 2, "consumption category 'lighting' (case-insensitive) returns 2 records");
    c.check(has(f.sys.bestGenerationDay(), "20.00"), "best generation day (max_element) is the 20.00 kWh day");
}

void tc22(Ctx& c) {
    Fixture f;
    c.step("Input   : boundary values: 60.00 kWh (=5 kW x 12 h), battery 10 -> exactly full/empty, 12th panel, 1000 kW system");
    c.step("Expected: exact boundary accepted; first value beyond it rejected");
    f.sys.addGeneration("INS001", "2026-06-01", 60.0);
    c.check(near(f.sys.generation()[0].kwh, 60.0), "generation exactly 60.00 kWh accepted");
    c.reject<CapacityError>(f.sys, "generation 60.01 kWh", [&] { f.sys.addGeneration("INS001", "2026-06-02", 60.01); });
    f.sys.addBattery("BAT001", "INS001", 10.0, 0.0);
    f.sys.recordBatteryOp("BAT001", "2026-06-02", OpType::Charge, 10.0);
    c.check(near(f.sys.batteries().get("BAT001").soc(), 100.0), "charging exactly to capacity gives 100.0% SOC");
    c.reject<CapacityError>(f.sys, "charge 0.01 kWh when full", [&] { f.sys.recordBatteryOp("BAT001", "2026-06-03", OpType::Charge, 0.01); });
    f.sys.recordBatteryOp("BAT001", "2026-06-03", OpType::Discharge, 10.0);
    c.check(near(f.sys.batteries().get("BAT001").soc(), 0.0), "discharging exactly everything gives 0.0% SOC");
    c.reject<CapacityError>(f.sys, "discharge 0.01 kWh when empty", [&] { f.sys.recordBatteryOp("BAT001", "2026-06-04", OpType::Discharge, 0.01); });
    f.sys.addPanel("PNL001", "INS001", "Mono 400W", 400, 12);
    c.check(f.sys.panels().size() == 1, "12 of 12 panels registered (exact limit)");
    c.reject<CapacityError>(f.sys, "13th panel", [&] { f.sys.addPanel("", "INS001", "Mono", 400, 1); });
    f.sys.addInstallation("BIG", "Solar Farm", MAX_CAPACITY_KW, 3000, "INV001", "2026-01-01");
    c.check(near(f.sys.installations().get("BIG").capacityKw(), 1000.0), "maximum system size 1000 kW accepted");
    c.reject<ValidationError>(f.sys, "system size 1000.01 kW", [&] { f.sys.addInstallation("BIG2", "Farm 2", 1000.01, 3000, "INV001", "2026-01-01"); });
}

void tc23(Ctx& c) {
    Fixture f;
    c.step("Input   : reports and filters on a system that has no matching data");
    c.step("Expected: informative empty messages, zero rows, no errors");
    std::ostringstream d, m, y, s, e;
    c.check(f.sys.dailyReport("2026-12-25", d) == 0 && has(d.str(), "No records found for 2026-12-25"), "daily report: 'No records found'");
    c.check(f.sys.monthlyReport("2026-12", m) == 0 && has(m.str(), "No data recorded"), "monthly report: 'No data recorded'");
    c.check(f.sys.yearlyMatrix("2026", y) == 0 && has(y.str(), "No data recorded"), "yearly overview: 'No data recorded'");
    c.check(f.sys.summaryReport("2026-01-01", "2026-01-31", s) == 0 && has(s.str(), "No generation or consumption"), "summary report: empty message");
    c.check(f.sys.exceptionReport(ExceptionKind::LowBattery, e) == 0 && has(e.str(), "No matching exceptions"), "exception report: 'No matching exceptions'");
    c.check(f.sys.filterGeneration("", "", 0.0).empty() && f.sys.filterConsumption("Cooling").empty(), "filters return empty lists");
    c.check(f.sys.bestGenerationDay().empty(), "best-day lookup returns nothing");
}

void tc24(Ctx& c) {
    Fixture f;
    fs::remove_all(tempDir());
    buildBilling(f.sys);
    f.sys.addBattery("BAT001", "INS001", 10.0, 2.5);
    f.sys.addPanel("PNL001", "INS001", "Mono 400W", 400, 12);
    c.step("Input   : create/update data, then save text and binary files");
    c.step("Expected: both files are written");
    c.check(f.sys.dirty(), "system reports unsaved changes before saving");
    const std::string t = (tempDir() / "solar_data.txt").string(), b = (tempDir() / "solar_data.bin").string();
    f.sys.saveText(t);
    f.sys.saveBinary(b);
    c.check(fs::exists(t) && fs::file_size(t) > 0, "text file written: " + std::to_string(fs::file_size(t)) + " bytes");
    c.check(fs::exists(b) && fs::file_size(b) > 0, "binary file written: " + std::to_string(fs::file_size(b)) + " bytes");
    std::ifstream in(t);
    std::string header, first;
    std::getline(in, header);
    std::getline(in, first);
    c.check(header == "SOLAR_DATA_V1" && has(first, "INV001|SunPower 5K"), "text file is human readable: '" + first + "'");
    c.check(!fs::exists(t + ".tmp"), "no leftover temporary file");
    fs::remove_all(tempDir());
}

void tc25(Ctx& c) {
    Fixture f;
    fs::remove_all(tempDir());
    buildBilling(f.sys);
    f.sys.addBattery("BAT001", "INS001", 10.0, 2.5);
    f.sys.recordBatteryOp("BAT001", "2026-06-01", OpType::Charge, 1.5);
    f.sys.generateBill("INS001", "2026-06");
    const std::string t = (tempDir() / "solar_data.txt").string();
    f.sys.saveText(t);
    const std::string original = f.sys.fingerprint();
    c.step("Input   : save, then 'restart' (brand-new system) and load the text file twice");
    c.step("Expected: all records restored; second load creates no duplicates; new IDs continue after the loaded ones");
    SolarSystem restarted;
    std::vector<std::string> warnings;
    const std::size_t n = restarted.loadText(t, warnings);
    c.check(n > 0 && warnings.empty(), "loaded " + std::to_string(n) + " records without warnings");
    c.check(restarted.fingerprint() == original, "restored data identical to the saved data");
    restarted.loadText(t, warnings);
    c.check(restarted.generation().size() == 2 && restarted.installations().size() == 1 && restarted.bills().size() == 1, "loading again does not duplicate records");
    const std::string newId = restarted.addGeneration("INS001", "2026-06-03", 8.0);
    c.check(newId == "GEN0003", "next generated ID continues the sequence: " + newId);
    c.check(near(restarted.batteries().get("BAT001").level(), 4.0) && !restarted.dirty() == false, "battery level 4.00 restored; new change marks data as unsaved");
    fs::remove_all(tempDir());
}

void tc26(Ctx& c) {
    Fixture f;
    fs::remove_all(tempDir());
    fs::create_directories(tempDir());
    buildBilling(f.sys);
    const std::string before = f.sys.fingerprint();
    c.step("Input   : load a missing text file, a missing binary file, a file with a bad header, and a partly corrupted text file");
    c.step("Expected: handled safely - clear message, live data unchanged; corrupted lines skipped, good lines kept");
    std::vector<std::string> w;
    c.reject<FileError>(f.sys, "missing text file", [&] { f.sys.loadText((tempDir() / "nope.txt").string(), w); });
    c.reject<FileError>(f.sys, "missing binary file", [&] { f.sys.loadBinary((tempDir() / "nope.bin").string()); });
    { std::ofstream o(tempDir() / "bad.txt"); o << "not a solar file\n"; }
    c.reject<FileError>(f.sys, "file with wrong header", [&] { f.sys.loadText((tempDir() / "bad.txt").string(), w); });
    {
        std::ofstream o(tempDir() / "partial.txt");
        o << "SOLAR_DATA_V1\n"
          << "INV|INV001|SunPower 5K|5|96\n"
          << "INS|INS001|Alice Kumar|5|12|INV001|2025-01-15|0\n"
          << "INS|INS002|Broken|abc|12|INV001|2025-01-15|0\n"          // corrupted number
          << "GEN|GEN0001|INS001|2026-06-01\n"                          // incomplete record (missing kWh)
          << "GEN|GEN0002|INS001|2026-06-01|12.5\n"
          << "GEN|GEN0003|INS999|2026-06-01|3\n"                         // unknown reference
          << "XYZ|what\n";                                                // unknown record type
    }
    SolarSystem fresh;
    std::vector<std::string> warnings;
    const std::size_t good = fresh.loadText((tempDir() / "partial.txt").string(), warnings);
    c.check(good == 4 && warnings.size() == 4, "partial file: 4 good records kept, 4 damaged lines skipped");
    for (const auto& line : warnings) c.step("   warning: " + line);
    c.check(fresh.installations().size() == 1 && fresh.generation().size() == 1, "only valid data present: 1 installation, 1 generation record");
    c.check(f.sys.fingerprint() == before, "the original system was never modified by any failed load");
    fs::remove_all(tempDir());
}

void tc27(Ctx& c) {
    Fixture f;
    fs::remove_all(tempDir());
    c.step("Input   : fill every record type (incl. awkward decimals), write binary file, read it back; then damage the file");
    c.step("Expected: every field restored exactly (bit-for-bit doubles); damaged binary rejected without touching live data");
    f.sys.setTariff(8.37, 3.1);
    f.sys.addPanel("PNL001", "INS001", "Mono 400W", 410.5, 12);
    f.sys.addBattery("BAT001", "INS001", 13.7, 0.1);
    f.sys.addGeneration("INS001", "2026-06-01", 29.9);
    f.sys.addConsumption("INS001", "2026-06-01", "Cooling & Fans", 11.3);
    f.sys.addGrid("INS001", "2026-06-01", GridType::Export, 7.7);
    f.sys.addGeneration("INS001", "2026-06-02", 4.4);
    f.sys.addConsumption("INS001", "2026-06-02", "Lighting", 9.1);
    f.sys.addGrid("INS001", "2026-06-02", GridType::Import, 3.3);
    f.sys.recordBatteryOp("BAT001", "2026-06-02", OpType::Charge, 0.2);   // level 0.1 + 0.2 = 0.30000000000000004
    const std::string op2 = f.sys.recordBatteryOp("BAT001", "2026-06-03", OpType::Charge, 1.1);
    f.sys.confirmBatteryOp(op2);
    f.sys.generateBill("INS001", "2026-06");
    f.sys.changeInstallationStatus("INS001", InstStatus::Maintenance);
    const std::string path = (tempDir() / "solar_data.bin").string();
    f.sys.saveBinary(path);

    SolarSystem back;
    const std::size_t n = back.loadBinary(path);
    c.check(n >= 14, "binary load restored " + std::to_string(n) + " records");
    const Battery& b1 = f.sys.batteries().get("BAT001");
    const Battery& b2 = back.batteries().get("BAT001");
    c.check(b1.level() == b2.level() && b1.capacity() == b2.capacity() && b1.totalCharged() == b2.totalCharged(), "battery doubles identical bit-for-bit (level " + formatValue(b2.level()) + ")");
    const Installation& i1 = f.sys.installations().get("INS001");
    const Installation& i2 = back.installations().get("INS001");
    c.check(i1.customer() == i2.customer() && i1.capacityKw() == i2.capacityKw() && i1.panelCount() == i2.panelCount() && i1.status() == i2.status() && i1.commissioned() == i2.commissioned(), "installation fields identical (incl. status Maintenance and date)");
    c.check(back.panels().get("PNL001").wattPeak() == 410.5 && back.tariff().importRate == 8.37 && back.tariff().exportRate == 3.1, "panel rating and tariff identical");
    c.check(back.consumption()[0].category == "Cooling & Fans" && back.batteryOps()[1].status == OpStatus::Completed && back.bills().size() == 1, "category text, operation status and bill restored");
    c.check(back.fingerprint() == f.sys.fingerprint(), "complete canonical dump of both systems is identical");

    std::ifstream in(path, std::ios::binary);
    std::string bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    in.close();
    const std::string before = f.sys.fingerprint();
    { std::ofstream o(tempDir() / "cut.bin", std::ios::binary); o.write(bytes.data(), static_cast<std::streamsize>(bytes.size() / 2)); }
    c.reject<FileError>(f.sys, "binary file cut in half", [&] { f.sys.loadBinary((tempDir() / "cut.bin").string()); });
    std::string wrong = bytes;
    wrong[5] = 'X';                                    // damage the magic text
    { std::ofstream o(tempDir() / "magic.bin", std::ios::binary); o.write(wrong.data(), static_cast<std::streamsize>(wrong.size())); }
    c.reject<FileError>(f.sys, "binary file with damaged signature", [&] { f.sys.loadBinary((tempDir() / "magic.bin").string()); });
    c.check(f.sys.fingerprint() == before, "live data intact after both damaged-file attempts");
    fs::remove_all(tempDir());
}

void tc28(Ctx& c) {
    c.step("Input   : main menu choices 99, abc, 0, -5, 16, then 15 (exit); second run: submenu choice 9, then 0, then 15");
    c.step("Expected: an error message for each unsupported choice and the menu keeps running");
    SolarSystem sys;
    std::string output;
    {
        std::istringstream in("99\nabc\n0\n-5\n16\n15\n");
        std::ostringstream out;
        StreamRedirect redirect(in, out);
        Menu menu(sys, (tempDir() / "menu_data").string());
        menu.run();
        output = out.str();
    }
    auto count = [&](const std::string& text, const std::string& part) { int n = 0; for (std::size_t p = text.find(part); p != std::string::npos; p = text.find(part, p + 1)) ++n; return n; };
    c.check(count(output, "Invalid option") == 5, "5 invalid main-menu entries each produced 'Invalid option'");
    c.check(count(output, "SOLAR ENERGY PRODUCTION & CONSUMPTION MANAGEMENT SYSTEM") == 6, "the main menu was shown again after every error (6 times)");
    c.check(has(output, "Goodbye!"), "application exited normally on option 15");
    std::string output2;
    {
        std::istringstream in("1\n9\nxyz\n0\n15\n");
        std::ostringstream out;
        StreamRedirect redirect(in, out);
        Menu menu(sys, (tempDir() / "menu_data").string());
        menu.run();
        output2 = out.str();
    }
    c.check(count(output2, "Invalid option") == 2 && has(output2, "Goodbye!"), "submenu: 2 invalid entries rejected, then back to main menu and exit");
    c.check(sys.installations().size() == 0 && !sys.dirty(), "no data was created or corrupted by invalid choices");
}

// -------------------------------------------------------------- test table
struct TestCase { const char* id; const char* title; void (*fn)(Ctx&); };

const TestCase TESTS[28] = {   // function pointers select the test to run
    {"TC01", "Create a primary record", tc01},
    {"TC02", "Duplicate identifier", tc02},
    {"TC03", "Search existing record", tc03},
    {"TC04", "Search missing record", tc04},
    {"TC05", "Modify record", tc05},
    {"TC06", "Invalid mandatory field", tc06},
    {"TC07", "Register related entity", tc07},
    {"TC08", "Unknown reference", tc08},
    {"TC09", "Valid transaction", tc09},
    {"TC10", "Invalid quantity/value", tc10},
    {"TC11", "Availability/capacity check", tc11},
    {"TC12", "Status update", tc12},
    {"TC13", "Invalid status transition", tc13},
    {"TC14", "Cancel transaction", tc14},
    {"TC15", "Process multiple requests", tc15},
    {"TC16", "Calculate charge/total", tc16},
    {"TC17", "Partial payment/update", tc17},
    {"TC18", "Generate summary report", tc18},
    {"TC19", "Generate exception report", tc19},
    {"TC20", "Sort records", tc20},
    {"TC21", "Search/filter records", tc21},
    {"TC22", "Boundary condition", tc22},
    {"TC23", "No data available", tc23},
    {"TC24", "Save records", tc24},
    {"TC25", "Reload records", tc25},
    {"TC26", "Missing file", tc26},
    {"TC27", "Binary persistence", tc27},
    {"TC28", "Invalid menu option", tc28},
};

bool runOne(const TestCase& t, std::ostream& out, bool verbose) {
    Ctx ctx;
    try {
        t.fn(ctx);
    } catch (const std::exception& e) {
        ctx.check(false, std::string("unexpected exception: ") + e.what());
    }
    out << "  " << t.id << "  " << (ctx.ok ? "PASS" : "FAIL") << "  " << t.title << '\n';
    if (verbose || !ctx.ok) out << ctx.log.str();
    return ctx.ok;
}

}  // namespace

int runAllTests(std::ostream& out, bool verbose) {
    printBanner(out, "TEST CASES TC01 - TC28 (executed now against fresh in-memory data)");
    int failed = 0;
    for (const auto& t : TESTS) if (!runOne(t, out, verbose)) ++failed;
    out << "\nResult: " << (28 - failed) << " of 28 test cases passed, " << failed << " failed.\n";
    return failed;
}

bool runSingleTest(int number, std::ostream& out) {
    if (number < 1 || number > 28) {
        out << "Invalid test number " << number << ". Choose 1-28.\n";
        return false;
    }
    return runOne(TESTS[number - 1], out, true);
}

}  // namespace solar
