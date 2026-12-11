// Models.cpp - entity behaviour and human-readable descriptions.
#include "Models.h"

#include <algorithm>

namespace solar {

Inverter::Inverter(std::string id, std::string model, double ratedKw, double efficiency)
    : id_(std::move(id)), model_(std::move(model)), ratedKw_(ratedKw), efficiency_(efficiency) {}

void Inverter::update(const std::string& model, double ratedKw, double efficiency) {
    model_ = model;
    ratedKw_ = ratedKw;
    efficiency_ = efficiency;
}

std::string Inverter::describe() const {
    return id_ + ": inverter " + model_ + ", " + formatValue(ratedKw_) + " kW rated, " +
           formatValue(efficiency_, 1) + "% efficiency";
}

Installation::Installation(std::string id, std::string customer, double capacityKw, int panelCount,
                           std::string inverterId, std::string commissioned, InstStatus status)
    : id_(std::move(id)), customer_(std::move(customer)), capacityKw_(capacityKw), panelCount_(panelCount),
      inverterId_(std::move(inverterId)), commissioned_(std::move(commissioned)), status_(status) {}

void Installation::update(const std::string& customer, double capacityKw, int panelCount) {
    customer_ = customer;
    capacityKw_ = capacityKw;
    panelCount_ = panelCount;
}

std::string Installation::describe() const {
    return id_ + ": " + customer_ + ", " + formatValue(capacityKw_) + " kW, " + std::to_string(panelCount_) +
           " panels, inverter " + inverterId_ + ", commissioned " + commissioned_ + ", " + toString(status_);
}

PanelGroup::PanelGroup(std::string id, std::string installationId, std::string model, double wattPeak, int count)
    : id_(std::move(id)), installationId_(std::move(installationId)), model_(std::move(model)),
      wattPeak_(wattPeak), count_(count) {}

std::string PanelGroup::describe() const {
    return id_ + ": " + std::to_string(count_) + " x " + model_ + " (" + formatValue(wattPeak_) + " Wp) = " +
           formatValue(totalKw()) + " kW on " + installationId_;
}

Battery::Battery(std::string id, std::string installationId, double capacity, double level,
                 double totalCharged, double totalDischarged)
    : id_(std::move(id)), installationId_(std::move(installationId)), capacity_(capacity), level_(level),
      totalCharged_(totalCharged), totalDischarged_(totalDischarged) {}

void Battery::charge(double kwh) {
    level_ = std::min(capacity_, level_ + kwh);
    totalCharged_ += kwh;
}
void Battery::discharge(double kwh) {
    level_ = std::max(0.0, level_ - kwh);
    totalDischarged_ += kwh;
}
void Battery::undoCharge(double kwh) {
    level_ = std::max(0.0, level_ - kwh);
    totalCharged_ -= kwh;
}
void Battery::undoDischarge(double kwh) {
    level_ = std::min(capacity_, level_ + kwh);
    totalDischarged_ -= kwh;
}

std::string Battery::describe() const {
    return id_ + ": " + formatValue(capacity_) + " kWh battery on " + installationId_ + ", level " +
           formatValue(level_) + " kWh (" + formatValue(soc(), 1) + "% SOC)";
}

std::string GenerationRecord::describe() const {
    return id + ": " + installationId + " generated " + formatValue(kwh) + " kWh on " + date;
}

std::string ConsumptionRecord::describe() const {
    return id + ": " + installationId + " consumed " + formatValue(kwh) + " kWh (" + category + ") on " + date;
}

std::string GridRecord::describe() const {
    return id + ": " + toString(type) + " " + formatValue(kwh) + " kWh for " + installationId + " on " + date +
           " @ Rs " + formatValue(rate) + " = Rs " + formatValue(amount);
}

std::string BatteryOp::describe() const {
    return id + ": " + toString(type) + " " + formatValue(kwh) + " kWh on " + batteryId + " (" + date + ") - " +
           toString(status);
}

std::string Bill::statusText() const {
    if (outstanding() <= EPS) return "Paid";
    return paid > EPS ? "Partial" : "Unpaid";
}

std::string Bill::describe() const {
    return id + ": " + installationId + " " + month + " due Rs " + formatValue(due) + ", paid Rs " +
           formatValue(paid) + ", outstanding Rs " + formatValue(outstanding()) + " (" + statusText() + ")";
}

}  // namespace solar
