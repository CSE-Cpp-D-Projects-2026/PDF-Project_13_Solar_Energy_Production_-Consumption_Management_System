// SolarSystem.h - the central service class: master data, transactions, billing, reports and persistence.
#pragma once

#include <ostream>
#include <queue>
#include <string>
#include <vector>

#include "Common.h"
#include "Models.h"

namespace solar {

// Everything that is stored and persisted. Loading builds a new Data and swaps it in only on success.
struct Data {
    Registry<Inverter> inverters{"Inverter"};
    Registry<Installation> installations{"Installation"};
    Registry<PanelGroup> panels{"Panel group"};
    Registry<Battery> batteries{"Battery"};
    std::vector<GenerationRecord> generation;
    std::vector<ConsumptionRecord> consumption;
    std::vector<GridRecord> grid;
    std::vector<BatteryOp> ops;
    std::vector<Bill> bills;
    Tariff tariff;
    std::size_t recordCount() const;   // every record plus the tariff
};

// Filter predicates passed by function pointer.
using InstallationFilter = bool (*)(const Installation&, double);
bool filterByMinCapacity(const Installation& i, double minKw);
bool filterByStatus(const Installation& i, double status);

class SolarSystem {
public:
    // ---------------------------------------------------------- master data (blank ID = generate one)
    std::string addInverter(const std::string& id, const std::string& model, double ratedKw, double efficiency);
    void modifyInverter(const std::string& id, const std::string& model, double ratedKw, double efficiency);
    std::string addInstallation(const std::string& id, const std::string& customer, double capacityKw,
                                int panelCount, const std::string& inverterId, const std::string& commissioned);
    void modifyInstallation(const std::string& id, const std::string& customer, double capacityKw, int panelCount);
    void changeInstallationStatus(const std::string& id, InstStatus newStatus);
    std::string addPanel(const std::string& id, const std::string& installationId, const std::string& model,
                         double wattPeak, int count);
    std::string addBattery(const std::string& id, const std::string& installationId, double capacityKwh,
                           double initialLevel);

    // ---------------------------------------------------------- energy transactions
    std::string addGeneration(const std::string& installationId, const std::string& date, double kwh);
    std::string addConsumption(const std::string& installationId, const std::string& date,
                               const std::string& category, double kwh);
    std::string addGrid(const std::string& installationId, const std::string& date, GridType type, double kwh);
    DayBalance balanceFor(const std::string& installationId, const std::string& date) const;

    // ---------------------------------------------------------- battery operations
    std::string recordBatteryOp(const std::string& batteryId, const std::string& date, OpType type, double kwh);
    void confirmBatteryOp(const std::string& opId);
    void cancelBatteryOp(const std::string& opId);
    std::string cancelLatestPendingOp();   // LIFO: undo the most recent pending operation
    std::size_t queueBatteryRequest(const std::string& batteryId, const std::string& date, OpType type, double kwh);
    std::size_t queuedRequests() const { return queue_.size(); }
    std::vector<std::string> processQueue();   // FIFO: first submitted, first processed

    // ---------------------------------------------------------- tariff & billing
    void setTariff(double importRate, double exportRate);
    const Tariff& tariff() const { return d_.tariff; }
    SavingsSummary savings(const std::string& installationId, const std::string& month) const;
    std::string generateBill(const std::string& installationId, const std::string& month);
    void payBill(const std::string& billId, double amount);

    // ---------------------------------------------------------- read access
    const Registry<Inverter>& inverters() const { return d_.inverters; }
    const Registry<Installation>& installations() const { return d_.installations; }
    const Registry<PanelGroup>& panels() const { return d_.panels; }
    const Registry<Battery>& batteries() const { return d_.batteries; }
    const std::vector<GenerationRecord>& generation() const { return d_.generation; }
    const std::vector<ConsumptionRecord>& consumption() const { return d_.consumption; }
    const std::vector<GridRecord>& grid() const { return d_.grid; }
    const std::vector<BatteryOp>& batteryOps() const { return d_.ops; }
    const std::vector<Bill>& bills() const { return d_.bills; }

    // ---------------------------------------------------------- search, sort, filter
    std::string findAnyById(const std::string& id) const;
    std::vector<Installation*> sortedInstallations(InstSort by);
    std::vector<GenerationRecord> sortedGeneration(bool byEnergy, bool descending) const;
    std::vector<Installation*> filterInstallations(InstallationFilter predicate, double value);
    std::vector<GenerationRecord> filterGeneration(const std::string& from, const std::string& to, double minKwh) const;
    std::vector<ConsumptionRecord> filterConsumption(const std::string& category) const;
    std::string bestGenerationDay() const;

    // ---------------------------------------------------------- reports (return number of data rows)
    int dailyReport(const std::string& date, std::ostream& out) const;
    int monthlyReport(const std::string& month, std::ostream& out) const;
    int yearlyMatrix(const std::string& year, std::ostream& out) const;
    int summaryReport(const std::string& from, const std::string& to, std::ostream& out) const;
    int exceptionReport(ExceptionKind kind, std::ostream& out) const;

    // ---------------------------------------------------------- persistence
    void saveText(const std::string& path);
    void saveBinary(const std::string& path);
    std::size_t loadText(const std::string& path, std::vector<std::string>& warnings);
    std::size_t loadBinary(const std::string& path);
    std::string fingerprint() const;   // canonical dump of all stored data
    bool dirty() const { return dirty_; }
    void resyncIds() const;            // make the ID generator continue after every stored ID

private:
    struct Request {
        std::string batteryId, date;
        OpType type;
        double kwh;
    };

    std::string serializeText() const;
    bool idExists(const std::string& id) const;
    std::string newId(const std::string& prefix) const;
    std::string takeId(const std::string& requested, const std::string& prefix) const;
    int registeredPanels(const std::string& installationId) const;
    BatteryOp& op(const std::string& opId);

    Data d_;
    bool dirty_ = false;
    std::queue<Request> queue_;
};

}  // namespace solar
