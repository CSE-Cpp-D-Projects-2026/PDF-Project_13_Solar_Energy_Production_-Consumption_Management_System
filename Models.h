// Models.h - entity classes, transaction records and the generic Registry container.
#pragma once

#include <map>
#include <string>
#include <vector>

#include "Common.h"

namespace solar {

// ------------------------------------------------------------ master data
class Inverter {
public:
    Inverter(std::string id, std::string model, double ratedKw, double efficiency);
    const std::string& id() const { return id_; }
    const std::string& model() const { return model_; }
    double ratedKw() const { return ratedKw_; }
    double efficiency() const { return efficiency_; }
    void update(const std::string& model, double ratedKw, double efficiency);
    std::string describe() const;

private:
    std::string id_, model_;
    double ratedKw_, efficiency_;
};

class Installation {
public:
    Installation(std::string id, std::string customer, double capacityKw, int panelCount,
                 std::string inverterId, std::string commissioned, InstStatus status = InstStatus::Active);
    const std::string& id() const { return id_; }
    const std::string& customer() const { return customer_; }
    double capacityKw() const { return capacityKw_; }
    int panelCount() const { return panelCount_; }
    const std::string& inverterId() const { return inverterId_; }
    const std::string& commissioned() const { return commissioned_; }
    InstStatus status() const { return status_; }
    void update(const std::string& customer, double capacityKw, int panelCount);
    void setStatus(InstStatus s) { status_ = s; }
    std::string describe() const;

private:
    std::string id_, customer_;
    double capacityKw_;
    int panelCount_;
    std::string inverterId_, commissioned_;
    InstStatus status_;
};

class PanelGroup {
public:
    PanelGroup(std::string id, std::string installationId, std::string model, double wattPeak, int count);
    const std::string& id() const { return id_; }
    const std::string& installationId() const { return installationId_; }
    const std::string& model() const { return model_; }
    double wattPeak() const { return wattPeak_; }
    int count() const { return count_; }
    double totalKw() const { return wattPeak_ * count_ / 1000.0; }
    std::string describe() const;

private:
    std::string id_, installationId_, model_;
    double wattPeak_;
    int count_;
};

class Battery {
public:
    Battery(std::string id, std::string installationId, double capacity, double level,
            double totalCharged = 0.0, double totalDischarged = 0.0);
    const std::string& id() const { return id_; }
    const std::string& installationId() const { return installationId_; }
    double capacity() const { return capacity_; }
    double level() const { return level_; }
    double freeSpace() const { return capacity_ - level_; }
    double totalCharged() const { return totalCharged_; }
    double totalDischarged() const { return totalDischarged_; }
    double soc() const { return capacity_ > 0 ? level_ / capacity_ * 100.0 : 0.0; }
    void charge(double kwh);       // callers validate availability first
    void discharge(double kwh);
    void undoCharge(double kwh);
    void undoDischarge(double kwh);
    std::string describe() const;

private:
    std::string id_, installationId_;
    double capacity_, level_, totalCharged_, totalDischarged_;
};

// ------------------------------------------------------------ transactions
struct GenerationRecord {
    std::string id, installationId, date;
    double kwh = 0.0;
    std::string describe() const;
};

struct ConsumptionRecord {
    std::string id, installationId, date, category;
    double kwh = 0.0;
    std::string describe() const;
};

struct GridRecord {
    std::string id, installationId, date;
    GridType type = GridType::Export;
    double kwh = 0.0, rate = 0.0, amount = 0.0;   // amount is fixed when the transaction is recorded
    std::string describe() const;
};

struct BatteryOp {
    std::string id, batteryId, date;
    OpType type = OpType::Charge;
    double kwh = 0.0;
    OpStatus status = OpStatus::Pending;
    std::string describe() const;
};

struct Bill {
    std::string id, installationId, month;
    double due = 0.0, paid = 0.0;
    double outstanding() const { return due - paid; }
    std::string statusText() const;
    std::string describe() const;
};

struct Tariff {
    double importRate = 8.0;   // Rs per kWh bought from the grid
    double exportRate = 3.0;   // Rs per kWh sold to the grid
};

struct DayBalance {
    double generated = 0, consumed = 0, selfUse = 0, surplus = 0, deficit = 0;
    double exported = 0, imported = 0, charged = 0, discharged = 0, exportable = 0;
};

struct SavingsSummary {
    double generated = 0, consumed = 0, selfUseKwh = 0, savings = 0;
    double exportedKwh = 0, importedKwh = 0, exportRevenue = 0, importCost = 0;
    double netBill = 0, netBenefit = 0;
};

// ------------------------------------------------------------ registry
// Keyed, case-insensitive store for the master-data entities (ordered by ID).
template <typename T>
class Registry {
public:
    explicit Registry(std::string kind) : kind_(std::move(kind)) {}

    bool contains(const std::string& id) const { return items_.count(key(id)) > 0; }
    const T* find(const std::string& id) const {
        auto it = items_.find(key(id));
        return it == items_.end() ? nullptr : &it->second;
    }
    T* find(const std::string& id) {
        auto it = items_.find(key(id));
        return it == items_.end() ? nullptr : &it->second;
    }
    const T& get(const std::string& id) const {
        if (const T* p = find(id)) return *p;
        throw NotFoundError(kind_ + " '" + key(id) + "' not found");
    }
    T& get(const std::string& id) {
        if (T* p = find(id)) return *p;
        throw NotFoundError(kind_ + " '" + key(id) + "' not found");
    }
    void add(const T& item) { items_.emplace(item.id(), item); }

    std::size_t size() const { return items_.size(); }
    bool empty() const { return items_.empty(); }
    std::vector<const T*> all() const {
        std::vector<const T*> v;
        for (const auto& kv : items_) v.push_back(&kv.second);
        return v;
    }
    std::vector<T*> all() {
        std::vector<T*> v;
        for (auto& kv : items_) v.push_back(&kv.second);
        return v;
    }

private:
    static std::string key(const std::string& id) { return toUpper(trim(id)); }
    std::string kind_;
    std::map<std::string, T> items_;
};

}  // namespace solar
