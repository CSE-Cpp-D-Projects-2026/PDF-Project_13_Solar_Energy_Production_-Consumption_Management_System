// SolarSystem.cpp - master data, transactions, battery operations, billing, search/sort/filter.
// Every operation validates completely before it changes anything, so a rejected request
// never leaves partial changes behind.
#include <algorithm>

#include "SolarSystem.h"

namespace solar {

namespace {

std::string cleanId(const std::string& raw) {
    const std::string id = toUpper(trim(raw));
    if (id.find_first_of("| \t\r\n") != std::string::npos)
        throw ValidationError("ID '" + raw + "' may not contain spaces or the '|' character");
    return id;
}

std::string requireText(const std::string& value, const std::string& field) {
    const std::string t = trim(value);
    if (t.empty()) throw ValidationError(field + " is required and cannot be blank");
    if (t.find_first_of("|\r\n") != std::string::npos)
        throw ValidationError(field + " may not contain the '|' character or line breaks");
    return t;
}

void requirePositive(double v, const std::string& field) {
    if (!std::isfinite(v) || v <= 0) throw ValidationError(field + " must be greater than zero (got " + formatValue(v) + ")");
}

std::string requireDate(const std::string& date) {
    const std::string d = trim(date);
    if (d.empty()) throw ValidationError("Date is required (YYYY-MM-DD)");
    if (!isValidDate(d)) throw ValidationError("Invalid date '" + date + "' - enter a real date as YYYY-MM-DD");
    return d;
}

std::string requireMonth(const std::string& month) {
    const std::string m = trim(month);
    if (!isValidMonth(m)) throw ValidationError("Invalid month '" + month + "' - use YYYY-MM");
    return m;
}

void requireNotDecommissioned(const Installation& i) {
    if (i.status() == InstStatus::Decommissioned)
        throw StatusError("Installation " + i.id() + " is Decommissioned - no new transactions are allowed");
}

}  // namespace

std::size_t Data::recordCount() const {
    return inverters.size() + installations.size() + panels.size() + batteries.size() + generation.size() +
           consumption.size() + grid.size() + ops.size() + bills.size() + 1;   // + tariff
}

bool filterByMinCapacity(const Installation& i, double minKw) { return i.capacityKw() + EPS >= minKw; }
bool filterByStatus(const Installation& i, double status) { return static_cast<int>(i.status()) == static_cast<int>(status); }

// ================================================================== ID helpers
bool SolarSystem::idExists(const std::string& id) const {
    if (d_.inverters.contains(id) || d_.installations.contains(id) || d_.panels.contains(id) || d_.batteries.contains(id))
        return true;
    auto in = [&](const auto& v) { return std::any_of(v.begin(), v.end(), [&](const auto& r) { return r.id == id; }); };
    return in(d_.generation) || in(d_.consumption) || in(d_.grid) || in(d_.ops) || in(d_.bills);
}

std::string SolarSystem::newId(const std::string& prefix) const {
    std::string id;
    do { id = IdGenerator::next(prefix); } while (idExists(id));
    return id;
}

std::string SolarSystem::takeId(const std::string& requested, const std::string& prefix) const {
    if (requested.empty()) return newId(prefix);
    IdGenerator::observe(requested);
    return requested;
}

void SolarSystem::resyncIds() const {
    for (auto* p : d_.inverters.all()) IdGenerator::observe(p->id());
    for (auto* p : d_.installations.all()) IdGenerator::observe(p->id());
    for (auto* p : d_.panels.all()) IdGenerator::observe(p->id());
    for (auto* p : d_.batteries.all()) IdGenerator::observe(p->id());
    for (const auto& r : d_.generation) IdGenerator::observe(r.id);
    for (const auto& r : d_.consumption) IdGenerator::observe(r.id);
    for (const auto& r : d_.grid) IdGenerator::observe(r.id);
    for (const auto& r : d_.ops) IdGenerator::observe(r.id);
    for (const auto& r : d_.bills) IdGenerator::observe(r.id);
}

int SolarSystem::registeredPanels(const std::string& installationId) const {
    int n = 0;
    for (const auto* p : d_.panels.all())
        if (p->installationId() == installationId) n += p->count();
    return n;
}

// ================================================================== master data
std::string SolarSystem::addInverter(const std::string& id, const std::string& model, double ratedKw, double efficiency) {
    const std::string key = cleanId(id);
    if (!key.empty() && d_.inverters.contains(key)) throw DuplicateError("Inverter ID " + key + " already exists");
    const std::string m = requireText(model, "Inverter model");
    requirePositive(ratedKw, "Inverter rating (kW)");
    if (ratedKw > MAX_CAPACITY_KW) throw ValidationError("Inverter rating cannot exceed " + formatValue(MAX_CAPACITY_KW) + " kW");
    if (!(efficiency > 0 && efficiency <= 100)) throw ValidationError("Inverter efficiency must be between 0 and 100 %");
    const std::string newKey = takeId(key, "INV");
    d_.inverters.add(Inverter(newKey, m, ratedKw, efficiency));
    dirty_ = true;
    return newKey;
}

void SolarSystem::modifyInverter(const std::string& id, const std::string& model, double ratedKw, double efficiency) {
    Inverter& inv = d_.inverters.get(id);
    const std::string m = requireText(model, "Inverter model");
    requirePositive(ratedKw, "Inverter rating (kW)");
    if (ratedKw > MAX_CAPACITY_KW) throw ValidationError("Inverter rating cannot exceed " + formatValue(MAX_CAPACITY_KW) + " kW");
    if (!(efficiency > 0 && efficiency <= 100)) throw ValidationError("Inverter efficiency must be between 0 and 100 %");
    inv.update(m, ratedKw, efficiency);
    dirty_ = true;
}

std::string SolarSystem::addInstallation(const std::string& id, const std::string& customer, double capacityKw,
                                         int panelCount, const std::string& inverterId, const std::string& commissioned) {
    const std::string key = cleanId(id);
    if (!key.empty() && d_.installations.contains(key)) throw DuplicateError("Installation ID " + key + " already exists");
    const std::string name = requireText(customer, "Customer name");
    requirePositive(capacityKw, "System capacity (kW)");
    if (capacityKw > MAX_CAPACITY_KW + EPS)
        throw ValidationError("System capacity " + formatValue(capacityKw) + " kW exceeds the maximum of " + formatValue(MAX_CAPACITY_KW) + " kW");
    if (panelCount <= 0) throw ValidationError("Panel count must be at least 1");
    const std::string inv = cleanId(inverterId);
    if (inv.empty()) throw ValidationError("Inverter ID is required and cannot be blank");
    const std::string date = requireDate(commissioned);
    const Inverter& inverter = d_.inverters.get(inv);
    const std::string newKey = takeId(key, "INS");
    d_.installations.add(Installation(newKey, name, capacityKw, panelCount, inverter.id(), date));
    dirty_ = true;
    return newKey;
}

void SolarSystem::modifyInstallation(const std::string& id, const std::string& customer, double capacityKw, int panelCount) {
    Installation& ins = d_.installations.get(id);
    const std::string name = requireText(customer, "Customer name");
    requirePositive(capacityKw, "System capacity (kW)");
    if (capacityKw > MAX_CAPACITY_KW + EPS)
        throw ValidationError("System capacity cannot exceed " + formatValue(MAX_CAPACITY_KW) + " kW");
    if (panelCount <= 0) throw ValidationError("Panel count must be at least 1");
    const int registered = registeredPanels(ins.id());
    if (panelCount < registered)
        throw CapacityError("Panel count " + std::to_string(panelCount) + " is below the " + std::to_string(registered) +
                            " panels already registered for " + ins.id());
    ins.update(name, capacityKw, panelCount);
    dirty_ = true;
}

void SolarSystem::changeInstallationStatus(const std::string& id, InstStatus newStatus) {
    Installation& ins = d_.installations.get(id);
    if (ins.status() == newStatus) throw StatusError("Installation " + ins.id() + " is already " + toString(newStatus));
    if (ins.status() == InstStatus::Decommissioned)
        throw StatusError("Installation " + ins.id() + " is Decommissioned; it cannot change to " + toString(newStatus));
    ins.setStatus(newStatus);
    dirty_ = true;
}

std::string SolarSystem::addPanel(const std::string& id, const std::string& installationId, const std::string& model,
                                  double wattPeak, int count) {
    const std::string key = cleanId(id);
    if (!key.empty() && d_.panels.contains(key)) throw DuplicateError("Panel group ID " + key + " already exists");
    const Installation& ins = d_.installations.get(installationId);
    const std::string m = requireText(model, "Panel model");
    requirePositive(wattPeak, "Panel rating (Wp)");
    if (count <= 0) throw ValidationError("Number of panels must be at least 1");
    requireNotDecommissioned(ins);
    const int registered = registeredPanels(ins.id());
    if (registered + count > ins.panelCount())
        throw CapacityError("Installation " + ins.id() + " allows " + std::to_string(ins.panelCount()) + " panels; " +
                            std::to_string(registered) + " already registered, cannot add " + std::to_string(count));
    const std::string newKey = takeId(key, "PNL");
    d_.panels.add(PanelGroup(newKey, ins.id(), m, wattPeak, count));
    dirty_ = true;
    return newKey;
}

std::string SolarSystem::addBattery(const std::string& id, const std::string& installationId, double capacityKwh, double initialLevel) {
    const std::string key = cleanId(id);
    if (!key.empty() && d_.batteries.contains(key)) throw DuplicateError("Battery ID " + key + " already exists");
    const Installation& ins = d_.installations.get(installationId);
    requirePositive(capacityKwh, "Battery capacity (kWh)");
    if (!std::isfinite(initialLevel) || initialLevel < 0 || initialLevel > capacityKwh + EPS)
        throw ValidationError("Initial level must be between 0 and the capacity " + formatValue(capacityKwh) + " kWh");
    requireNotDecommissioned(ins);
    const std::string newKey = takeId(key, "BAT");
    d_.batteries.add(Battery(newKey, ins.id(), capacityKwh, std::min(initialLevel, capacityKwh)));
    dirty_ = true;
    return newKey;
}

// ================================================================== energy transactions
std::string SolarSystem::addGeneration(const std::string& installationId, const std::string& date, double kwh) {
    const Installation& ins = d_.installations.get(installationId);
    const std::string day = requireDate(date);
    requirePositive(kwh, "Generated energy (kWh)");
    requireNotDecommissioned(ins);
    double already = 0;
    for (const auto& g : d_.generation)
        if (g.installationId == ins.id() && g.date == day) already += g.kwh;
    const double limit = ins.capacityKw() * MAX_SUN_HOURS;
    if (already + kwh > limit + EPS)
        throw CapacityError("Generation of " + formatValue(already + kwh) + " kWh on " + day + " exceeds the physical limit of " +
                            formatValue(limit) + " kWh (" + formatValue(ins.capacityKw()) + " kW x " +
                            formatValue(MAX_SUN_HOURS, 0) + " h)");
    GenerationRecord r{newId("GEN"), ins.id(), day, kwh};
    d_.generation.push_back(r);
    dirty_ = true;
    return r.id;
}

std::string SolarSystem::addConsumption(const std::string& installationId, const std::string& date,
                                        const std::string& category, double kwh) {
    const Installation& ins = d_.installations.get(installationId);
    const std::string day = requireDate(date);
    const std::string cat = requireText(category, "Load category");
    requirePositive(kwh, "Consumed energy (kWh)");
    requireNotDecommissioned(ins);
    ConsumptionRecord r{newId("CON"), ins.id(), day, cat, kwh};
    d_.consumption.push_back(r);
    dirty_ = true;
    return r.id;
}

DayBalance SolarSystem::balanceFor(const std::string& installationId, const std::string& date) const {
    const Installation& ins = d_.installations.get(installationId);
    DayBalance b;
    for (const auto& g : d_.generation)
        if (g.installationId == ins.id() && g.date == date) b.generated += g.kwh;
    for (const auto& c : d_.consumption)
        if (c.installationId == ins.id() && c.date == date) b.consumed += c.kwh;
    for (const auto& t : d_.grid)
        if (t.installationId == ins.id() && t.date == date) (t.type == GridType::Export ? b.exported : b.imported) += t.kwh;
    for (const auto& o : d_.ops) {
        if (o.status == OpStatus::Cancelled || o.date != date) continue;
        const Battery* bat = d_.batteries.find(o.batteryId);
        if (bat && bat->installationId() == ins.id()) (o.type == OpType::Charge ? b.charged : b.discharged) += o.kwh;
    }
    b.selfUse = std::min(b.generated, b.consumed);
    b.surplus = std::max(0.0, b.generated - b.consumed);
    b.deficit = std::max(0.0, b.consumed - b.generated);
    b.exportable = std::max(0.0, b.surplus - b.charged);
    return b;
}

std::string SolarSystem::addGrid(const std::string& installationId, const std::string& date, GridType type, double kwh) {
    const Installation& ins = d_.installations.get(installationId);
    const std::string day = requireDate(date);
    requirePositive(kwh, "Grid energy (kWh)");
    requireNotDecommissioned(ins);
    const DayBalance b = balanceFor(ins.id(), day);
    if (type == GridType::Export) {
        const double available = std::max(0.0, b.exportable - b.exported);
        if (kwh > available + EPS)
            throw CapacityError("Cannot export " + formatValue(kwh) + " kWh on " + day + ": surplus is " + formatValue(b.surplus) +
                                " kWh, battery charging " + formatValue(b.charged) + " kWh, already exported " +
                                formatValue(b.exported) + " kWh (available " + formatValue(available) + " kWh)");
    } else {
        const double available = std::max(0.0, b.deficit - b.imported);
        if (kwh > available + EPS)
            throw CapacityError("Cannot import " + formatValue(kwh) + " kWh on " + day + ": deficit is " + formatValue(b.deficit) +
                                " kWh, already imported " + formatValue(b.imported) + " kWh (available " +
                                formatValue(available) + " kWh)");
    }
    GridRecord r;
    r.id = newId("GRD");
    r.installationId = ins.id();
    r.date = day;
    r.type = type;
    r.kwh = kwh;
    r.rate = type == GridType::Export ? d_.tariff.exportRate : d_.tariff.importRate;
    r.amount = kwh * r.rate;   // fixed now; later tariff changes do not alter it
    d_.grid.push_back(r);
    dirty_ = true;
    return r.id;
}

// ================================================================== battery operations
BatteryOp& SolarSystem::op(const std::string& opId) {
    const std::string key = toUpper(trim(opId));
    for (auto& o : d_.ops)
        if (o.id == key) return o;
    throw NotFoundError("Battery operation '" + key + "' not found");
}

std::string SolarSystem::recordBatteryOp(const std::string& batteryId, const std::string& date, OpType type, double kwh) {
    Battery& bat = d_.batteries.get(batteryId);
    const std::string day = requireDate(date);
    requirePositive(kwh, "Battery energy (kWh)");
    if (const Installation* ins = d_.installations.find(bat.installationId())) requireNotDecommissioned(*ins);
    if (type == OpType::Charge && kwh > bat.freeSpace() + EPS)
        throw CapacityError("Cannot charge " + formatValue(kwh) + " kWh: battery " + bat.id() + " has only " +
                            formatValue(bat.freeSpace()) + " kWh free");
    if (type == OpType::Discharge && kwh > bat.level() + EPS)
        throw CapacityError("Cannot discharge " + formatValue(kwh) + " kWh: battery " + bat.id() + " holds only " +
                            formatValue(bat.level()) + " kWh");
    BatteryOp o;
    o.id = newId("OP");
    o.batteryId = bat.id();
    o.date = day;
    o.type = type;
    o.kwh = kwh;
    o.status = OpStatus::Pending;
    if (type == OpType::Charge) bat.charge(kwh); else bat.discharge(kwh);
    d_.ops.push_back(o);
    dirty_ = true;
    return o.id;
}

void SolarSystem::confirmBatteryOp(const std::string& opId) {
    BatteryOp& o = op(opId);
    if (o.status != OpStatus::Pending)
        throw StatusError("Operation " + o.id + " is " + toString(o.status) + "; only Pending operations can be confirmed");
    o.status = OpStatus::Completed;
    dirty_ = true;
}

void SolarSystem::cancelBatteryOp(const std::string& opId) {
    BatteryOp& o = op(opId);
    if (o.status != OpStatus::Pending)
        throw StatusError("Operation " + o.id + " is " + toString(o.status) + "; only Pending operations can be cancelled");
    Battery& bat = d_.batteries.get(o.batteryId);
    if (o.type == OpType::Charge) {
        if (o.kwh > bat.level() + EPS)
            throw CapacityError("Cannot cancel " + o.id + ": the charged energy has already been used");
        bat.undoCharge(o.kwh);
    } else {
        if (o.kwh > bat.freeSpace() + EPS)
            throw CapacityError("Cannot cancel " + o.id + ": the battery has no room to restore the discharged energy");
        bat.undoDischarge(o.kwh);
    }
    o.status = OpStatus::Cancelled;
    dirty_ = true;
}

std::string SolarSystem::cancelLatestPendingOp() {
    for (auto it = d_.ops.rbegin(); it != d_.ops.rend(); ++it) {
        if (it->status == OpStatus::Pending) {
            const std::string id = it->id;
            cancelBatteryOp(id);
            return id;
        }
    }
    throw StatusError("There is no pending battery operation to cancel");
}

std::size_t SolarSystem::queueBatteryRequest(const std::string& batteryId, const std::string& date, OpType type, double kwh) {
    const Battery& bat = d_.batteries.get(batteryId);
    const std::string day = requireDate(date);
    requirePositive(kwh, "Battery energy (kWh)");
    queue_.push(Request{bat.id(), day, type, kwh});
    return queue_.size();
}

std::vector<std::string> SolarSystem::processQueue() {
    std::vector<std::string> results;
    int n = 0;
    while (!queue_.empty()) {
        const Request r = queue_.front();
        queue_.pop();
        std::string line = "Request " + std::to_string(++n) + ": " + toString(r.type) + " " + formatValue(r.kwh) +
                           " kWh on " + r.batteryId + " - ";
        try {
            const std::string id = recordBatteryOp(r.batteryId, r.date, r.type, r.kwh);
            line += "accepted as " + id + " (level now " + formatValue(d_.batteries.get(r.batteryId).level()) + " kWh)";
        } catch (const std::exception& e) {
            line += std::string("REJECTED: ") + e.what();
        }
        results.push_back(line);
    }
    return results;
}

// ================================================================== tariff & billing
void SolarSystem::setTariff(double importRate, double exportRate) {
    if (!std::isfinite(importRate) || importRate <= 0) throw ValidationError("Import tariff must be greater than zero");
    if (!std::isfinite(exportRate) || exportRate < 0) throw ValidationError("Export tariff cannot be negative");
    d_.tariff.importRate = importRate;
    d_.tariff.exportRate = exportRate;
    dirty_ = true;
}

SavingsSummary SolarSystem::savings(const std::string& installationId, const std::string& month) const {
    const Installation& ins = d_.installations.get(installationId);
    const std::string m = requireMonth(month);
    std::map<std::string, std::pair<double, double>> days;   // date -> (generated, consumed)
    for (const auto& g : d_.generation)
        if (g.installationId == ins.id() && g.date.compare(0, 7, m) == 0) days[g.date].first += g.kwh;
    for (const auto& c : d_.consumption)
        if (c.installationId == ins.id() && c.date.compare(0, 7, m) == 0) days[c.date].second += c.kwh;
    SavingsSummary s;
    for (const auto& kv : days) {
        s.generated += kv.second.first;
        s.consumed += kv.second.second;
        s.selfUseKwh += std::min(kv.second.first, kv.second.second);
    }
    for (const auto& t : d_.grid) {
        if (t.installationId != ins.id() || t.date.compare(0, 7, m) != 0) continue;
        if (t.type == GridType::Export) {
            s.exportedKwh += t.kwh;
            s.exportRevenue += t.amount;
        } else {
            s.importedKwh += t.kwh;
            s.importCost += t.amount;
        }
    }
    s.savings = s.selfUseKwh * d_.tariff.importRate;    // grid purchases avoided by using own solar
    s.netBill = s.importCost - s.exportRevenue;         // what the customer owes the utility
    s.netBenefit = s.savings + s.exportRevenue;         // total financial value of the solar system
    return s;
}

std::string SolarSystem::generateBill(const std::string& installationId, const std::string& month) {
    const Installation& ins = d_.installations.get(installationId);
    const std::string m = requireMonth(month);
    for (const auto& b : d_.bills)
        if (b.installationId == ins.id() && b.month == m)
            throw DuplicateError("A bill for " + ins.id() + " in " + m + " already exists (" + b.id + ")");
    const SavingsSummary s = savings(ins.id(), m);
    Bill b;
    b.id = newId("BIL");
    b.installationId = ins.id();
    b.month = m;
    b.due = std::max(0.0, s.netBill);
    d_.bills.push_back(b);
    dirty_ = true;
    return b.id;
}

void SolarSystem::payBill(const std::string& billId, double amount) {
    const std::string key = toUpper(trim(billId));
    auto it = std::find_if(d_.bills.begin(), d_.bills.end(), [&](const Bill& b) { return b.id == key; });
    if (it == d_.bills.end()) throw NotFoundError("Bill '" + key + "' not found");
    requirePositive(amount, "Payment amount");
    if (amount > it->outstanding() + EPS)
        throw CapacityError("Payment of " + formatValue(amount) + " exceeds the outstanding amount of " + formatValue(it->outstanding()));
    it->paid += amount;
    if (it->outstanding() < EPS) it->paid = it->due;   // settle exactly
    dirty_ = true;
}

// ================================================================== search, sort, filter
std::string SolarSystem::findAnyById(const std::string& id) const {
    const std::string key = toUpper(trim(id));
    if (key.empty()) throw ValidationError("Please enter an ID to search for");
    if (const auto* p = d_.installations.find(key)) return p->describe();
    if (const auto* p = d_.inverters.find(key)) return p->describe();
    if (const auto* p = d_.panels.find(key)) return p->describe();
    if (const auto* p = d_.batteries.find(key)) return p->describe();
    for (const auto& r : d_.generation) if (r.id == key) return r.describe();
    for (const auto& r : d_.consumption) if (r.id == key) return r.describe();
    for (const auto& r : d_.grid) if (r.id == key) return r.describe();
    for (const auto& r : d_.ops) if (r.id == key) return r.describe();
    for (const auto& r : d_.bills) if (r.id == key) return r.describe();
    throw NotFoundError("No record with ID '" + key + "' was found");
}

std::vector<Installation*> SolarSystem::sortedInstallations(InstSort by) {
    std::vector<Installation*> v = d_.installations.all();
    std::stable_sort(v.begin(), v.end(), [by](const Installation* a, const Installation* b) {
        switch (by) {
            case InstSort::ByCapacity: return a->capacityKw() < b->capacityKw();
            case InstSort::ByName: return toLower(a->customer()) < toLower(b->customer());
            case InstSort::ByDate: return a->commissioned() < b->commissioned();
        }
        return false;
    });
    return v;
}

std::vector<GenerationRecord> SolarSystem::sortedGeneration(bool byEnergy, bool descending) const {
    std::vector<GenerationRecord> v = d_.generation;
    std::stable_sort(v.begin(), v.end(), [&](const GenerationRecord& a, const GenerationRecord& b) {
        if (byEnergy) return descending ? a.kwh > b.kwh : a.kwh < b.kwh;
        return descending ? a.date > b.date : a.date < b.date;
    });
    return v;
}

std::vector<Installation*> SolarSystem::filterInstallations(InstallationFilter predicate, double value) {
    std::vector<Installation*> out;
    for (Installation* i : d_.installations.all())
        if (predicate(*i, value)) out.push_back(i);
    return out;
}

std::vector<GenerationRecord> SolarSystem::filterGeneration(const std::string& from, const std::string& to, double minKwh) const {
    const std::string f = trim(from), t = trim(to);
    if (!f.empty() && !isValidDate(f)) throw ValidationError("Invalid start date '" + from + "'");
    if (!t.empty() && !isValidDate(t)) throw ValidationError("Invalid end date '" + to + "'");
    std::vector<GenerationRecord> out;
    std::copy_if(d_.generation.begin(), d_.generation.end(), std::back_inserter(out), [&](const GenerationRecord& g) {
        return (f.empty() || g.date >= f) && (t.empty() || g.date <= t) && g.kwh + EPS >= minKwh;
    });
    return out;
}

std::vector<ConsumptionRecord> SolarSystem::filterConsumption(const std::string& category) const {
    const std::string wanted = toLower(trim(category));
    std::vector<ConsumptionRecord> out;
    for (const auto& c : d_.consumption)
        if (toLower(c.category) == wanted) out.push_back(c);
    return out;
}

std::string SolarSystem::bestGenerationDay() const {
    if (d_.generation.empty()) return "";
    const auto it = std::max_element(d_.generation.begin(), d_.generation.end(),
                                     [](const GenerationRecord& a, const GenerationRecord& b) { return a.kwh < b.kwh; });
    return it->describe();
}

}  // namespace solar
