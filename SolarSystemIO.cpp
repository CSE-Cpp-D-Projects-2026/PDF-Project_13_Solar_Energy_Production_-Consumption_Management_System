// SolarSystemIO.cpp - text and binary persistence.
//
// Text file  : header "SOLAR_DATA_V1", then one '|'-separated record per line (human readable).
//              Damaged lines are skipped with a warning; good lines are kept.
// Binary file: signature "SOLAR_BIN_V1", raw little-endian fields, end marker. Any damage rejects
//              the whole file.
// Both loaders build a complete new data set first and only then replace the live data, and both
// writers write to "<file>.tmp" and rename it, so a failure never corrupts what is already stored.
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "SolarSystem.h"

namespace fs = std::filesystem;

namespace solar {

namespace {

const char* const TEXT_HEADER = "SOLAR_DATA_V1";
const char BIN_MAGIC[] = "SOLAR_BIN_V1";   // 12 bytes, written without the terminating zero
const char BIN_END[] = "END!";
constexpr std::uint32_t BIN_VERSION = 1;

// ------------------------------------------------------------ validated insertion (shared by both loaders)
struct LoadError : std::runtime_error { using std::runtime_error::runtime_error; };

std::string loadId(const std::string& raw) {
    const std::string id = toUpper(trim(raw));
    if (id.empty() || id.find_first_of(" \t|") != std::string::npos) throw LoadError("invalid ID '" + raw + "'");
    return id;
}
void need(bool ok, const std::string& what) { if (!ok) throw LoadError(what); }
void needDate(const std::string& d) { need(isValidDate(d), "invalid date '" + d + "'"); }
void needText(const std::string& s, const std::string& what) {
    need(!trim(s).empty() && s.find_first_of("|\r\n") == std::string::npos, "invalid " + what);
}
template <typename V>
bool hasId(const V& v, const std::string& id) {
    for (const auto& r : v) if (r.id == id) return true;
    return false;
}
void needInstallation(const Data& d, const std::string& id) {
    need(d.installations.contains(id), "unknown installation reference '" + id + "'");
}

void putInverter(Data& d, const std::string& rawId, const std::string& model, double rated, double eff) {
    const std::string id = loadId(rawId);
    need(!d.inverters.contains(id), "duplicate inverter " + id);
    needText(model, "inverter model");
    need(rated > 0 && rated <= MAX_CAPACITY_KW && eff > 0 && eff <= 100, "inverter values out of range");
    d.inverters.add(Inverter(id, model, rated, eff));
}

void putInstallation(Data& d, const std::string& rawId, const std::string& customer, double cap, long panels,
                     const std::string& inv, const std::string& date, long status) {
    const std::string id = loadId(rawId);
    need(!d.installations.contains(id), "duplicate installation " + id);
    needText(customer, "customer name");
    need(cap > 0 && cap <= MAX_CAPACITY_KW + EPS, "capacity out of range");
    need(panels > 0 && panels < 100000000, "panel count out of range");
    need(d.inverters.contains(inv), "unknown inverter reference '" + inv + "'");
    needDate(date);
    need(status >= 0 && status <= 2, "invalid installation status");
    d.installations.add(Installation(id, customer, cap, static_cast<int>(panels), toUpper(inv), date, static_cast<InstStatus>(status)));
}

void putPanel(Data& d, const std::string& rawId, const std::string& ins, const std::string& model, double watt, long count) {
    const std::string id = loadId(rawId);
    need(!d.panels.contains(id), "duplicate panel group " + id);
    needInstallation(d, ins);
    needText(model, "panel model");
    need(watt > 0 && count > 0 && count < 100000000, "panel values out of range");
    d.panels.add(PanelGroup(id, toUpper(ins), model, watt, static_cast<int>(count)));
}

void putBattery(Data& d, const std::string& rawId, const std::string& ins, double cap, double level, double charged, double discharged) {
    const std::string id = loadId(rawId);
    need(!d.batteries.contains(id), "duplicate battery " + id);
    needInstallation(d, ins);
    need(cap > 0 && level >= 0 && level <= cap + EPS && charged >= -EPS && discharged >= -EPS, "battery values out of range");
    d.batteries.add(Battery(id, toUpper(ins), cap, level, charged, discharged));
}

void putGeneration(Data& d, const std::string& rawId, const std::string& ins, const std::string& date, double kwh) {
    const std::string id = loadId(rawId);
    need(!hasId(d.generation, id), "duplicate generation record " + id);
    needInstallation(d, ins);
    needDate(date);
    need(kwh > 0, "generation must be positive");
    d.generation.push_back(GenerationRecord{id, toUpper(ins), date, kwh});
}

void putConsumption(Data& d, const std::string& rawId, const std::string& ins, const std::string& date,
                    const std::string& category, double kwh) {
    const std::string id = loadId(rawId);
    need(!hasId(d.consumption, id), "duplicate consumption record " + id);
    needInstallation(d, ins);
    needDate(date);
    needText(category, "load category");
    need(kwh > 0, "consumption must be positive");
    d.consumption.push_back(ConsumptionRecord{id, toUpper(ins), date, category, kwh});
}

void putGrid(Data& d, const std::string& rawId, const std::string& ins, const std::string& date, long type,
             double kwh, double rate, double amount) {
    const std::string id = loadId(rawId);
    need(!hasId(d.grid, id), "duplicate grid record " + id);
    needInstallation(d, ins);
    needDate(date);
    need(type == 0 || type == 1, "invalid grid direction");
    need(kwh > 0 && rate >= 0 && amount >= 0, "grid values out of range");
    GridRecord r;
    r.id = id;
    r.installationId = toUpper(ins);
    r.date = date;
    r.type = static_cast<GridType>(type);
    r.kwh = kwh;
    r.rate = rate;
    r.amount = amount;
    d.grid.push_back(r);
}

void putOp(Data& d, const std::string& rawId, const std::string& bat, const std::string& date, long type, double kwh, long status) {
    const std::string id = loadId(rawId);
    need(!hasId(d.ops, id), "duplicate battery operation " + id);
    need(d.batteries.contains(bat), "unknown battery reference '" + bat + "'");
    needDate(date);
    need((type == 0 || type == 1) && status >= 0 && status <= 2 && kwh > 0, "battery operation values out of range");
    BatteryOp o;
    o.id = id;
    o.batteryId = toUpper(bat);
    o.date = date;
    o.type = static_cast<OpType>(type);
    o.kwh = kwh;
    o.status = static_cast<OpStatus>(status);
    d.ops.push_back(o);
}

void putBill(Data& d, const std::string& rawId, const std::string& ins, const std::string& month, double due, double paid) {
    const std::string id = loadId(rawId);
    need(!hasId(d.bills, id), "duplicate bill " + id);
    needInstallation(d, ins);
    need(isValidMonth(month), "invalid month '" + month + "'");
    for (const auto& b : d.bills) need(!(b.installationId == toUpper(ins) && b.month == month), "second bill for the same month");
    need(due >= 0 && paid >= 0 && paid <= due + EPS, "bill amounts out of range");
    Bill b;
    b.id = id;
    b.installationId = toUpper(ins);
    b.month = month;
    b.due = due;
    b.paid = paid;
    d.bills.push_back(b);
}

void putTariff(Data& d, double imp, double exp) {
    need(imp > 0 && exp >= 0, "tariff values out of range");
    d.tariff.importRate = imp;
    d.tariff.exportRate = exp;
}

// ------------------------------------------------------------ text parsing
double num(const std::string& s) {
    double v;
    if (!parseDouble(s, v)) throw LoadError("invalid number '" + s + "'");
    return v;
}
long integer(const std::string& s) {
    long v;
    if (!parseInt(s, v)) throw LoadError("invalid whole number '" + s + "'");
    return v;
}

void parseLine(Data& d, const std::string& line) {
    const std::vector<std::string> f = split(line, '|');
    const std::string& t = f[0];
    auto fields = [&](std::size_t n) {
        if (f.size() != n)
            throw LoadError(t + " record has " + std::to_string(f.size()) + " fields, expected " + std::to_string(n));
    };
    if (t == "INV") { fields(5); putInverter(d, f[1], f[2], num(f[3]), num(f[4])); }
    else if (t == "INS") { fields(8); putInstallation(d, f[1], f[2], num(f[3]), integer(f[4]), f[5], f[6], integer(f[7])); }
    else if (t == "PNL") { fields(6); putPanel(d, f[1], f[2], f[3], num(f[4]), integer(f[5])); }
    else if (t == "BAT") { fields(7); putBattery(d, f[1], f[2], num(f[3]), num(f[4]), num(f[5]), num(f[6])); }
    else if (t == "GEN") { fields(5); putGeneration(d, f[1], f[2], f[3], num(f[4])); }
    else if (t == "CON") { fields(6); putConsumption(d, f[1], f[2], f[3], f[4], num(f[5])); }
    else if (t == "GRD") { fields(8); putGrid(d, f[1], f[2], f[3], integer(f[4]), num(f[5]), num(f[6]), num(f[7])); }
    else if (t == "OPS") { fields(7); putOp(d, f[1], f[2], f[3], integer(f[4]), num(f[5]), integer(f[6])); }
    else if (t == "BIL") { fields(6); putBill(d, f[1], f[2], f[3], num(f[4]), num(f[5])); }
    else if (t == "TAR") { fields(3); putTariff(d, num(f[1]), num(f[2])); }
    else throw LoadError("unknown record type '" + t + "'");
}

// ------------------------------------------------------------ atomic write
void writeAtomically(const std::string& path, const std::string& content) {
    std::error_code ec;
    const fs::path p(path);
    if (p.has_parent_path()) {
        fs::create_directories(p.parent_path(), ec);
        if (ec) throw FileError("Cannot create folder '" + p.parent_path().string() + "': " + ec.message());
    }
    const std::string tmp = path + ".tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out) throw FileError("Cannot open '" + tmp + "' for writing");
        out.write(content.data(), static_cast<std::streamsize>(content.size()));
        out.flush();
        if (!out) {
            out.close();
            fs::remove(tmp, ec);
            throw FileError("Writing '" + path + "' failed (disk full or no permission?)");
        }
    }
    fs::rename(tmp, path, ec);
    if (ec) {
        // Some platforms refuse to rename over an existing file: replace it explicitly.
        std::error_code ec2;
        fs::remove(path, ec2);
        fs::rename(tmp, path, ec);
        if (ec) {
            fs::remove(tmp, ec2);
            throw FileError("Cannot replace '" + path + "': " + ec.message());
        }
    }
}

// ------------------------------------------------------------ binary helpers
class BinWriter {
public:
    void raw(const char* p, std::size_t n) { buf_.append(p, n); }
    void u32(std::uint32_t v) { unsigned char b[4]; for (int i = 0; i < 4; ++i) b[i] = static_cast<unsigned char>(v >> (8 * i)); raw(reinterpret_cast<char*>(b), 4); }
    void i32(long v) { u32(static_cast<std::uint32_t>(static_cast<std::int32_t>(v))); }
    void f64(double v) {
        std::uint64_t bits;
        std::memcpy(&bits, &v, sizeof bits);
        unsigned char b[8];
        for (int i = 0; i < 8; ++i) b[i] = static_cast<unsigned char>(bits >> (8 * i));
        raw(reinterpret_cast<char*>(b), 8);
    }
    void str(const std::string& s) { u32(static_cast<std::uint32_t>(s.size())); raw(s.data(), s.size()); }
    const std::string& bytes() const { return buf_; }

private:
    std::string buf_;
};

class BinReader {
public:
    explicit BinReader(const std::string& data) : d_(data) {}
    const char* raw(std::size_t n) {
        if (n > d_.size() - pos_) throw FileError("Binary file is truncated or damaged (unexpected end of data)");
        const char* p = d_.data() + pos_;
        pos_ += n;
        return p;
    }
    std::uint32_t u32() {
        const unsigned char* b = reinterpret_cast<const unsigned char*>(raw(4));
        std::uint32_t v = 0;
        for (int i = 0; i < 4; ++i) v |= static_cast<std::uint32_t>(b[i]) << (8 * i);
        return v;
    }
    long i32() { return static_cast<long>(static_cast<std::int32_t>(u32())); }
    double f64() {
        const unsigned char* b = reinterpret_cast<const unsigned char*>(raw(8));
        std::uint64_t bits = 0;
        for (int i = 0; i < 8; ++i) bits |= static_cast<std::uint64_t>(b[i]) << (8 * i);
        double v;
        std::memcpy(&v, &bits, sizeof v);
        return v;
    }
    std::string str() {
        const std::uint32_t n = u32();
        return std::string(raw(n), n);
    }
    std::uint32_t count() {
        const std::uint32_t n = u32();
        if (n > d_.size()) throw FileError("Binary file is damaged (impossible record count)");
        return n;
    }
    bool atEnd() const { return pos_ == d_.size(); }

private:
    const std::string& d_;
    std::size_t pos_ = 0;
};

}  // namespace

// ================================================================== text
std::string SolarSystem::serializeText() const {
    std::ostringstream o;
    const auto x = exactNumber;
    o << TEXT_HEADER << '\n';
    for (const auto* v : d_.inverters.all())
        o << "INV|" << v->id() << '|' << v->model() << '|' << x(v->ratedKw()) << '|' << x(v->efficiency()) << '\n';
    for (const auto* i : d_.installations.all())
        o << "INS|" << i->id() << '|' << i->customer() << '|' << x(i->capacityKw()) << '|' << i->panelCount() << '|'
          << i->inverterId() << '|' << i->commissioned() << '|' << static_cast<int>(i->status()) << '\n';
    for (const auto* p : d_.panels.all())
        o << "PNL|" << p->id() << '|' << p->installationId() << '|' << p->model() << '|' << x(p->wattPeak()) << '|' << p->count() << '\n';
    for (const auto* b : d_.batteries.all())
        o << "BAT|" << b->id() << '|' << b->installationId() << '|' << x(b->capacity()) << '|' << x(b->level()) << '|'
          << x(b->totalCharged()) << '|' << x(b->totalDischarged()) << '\n';
    for (const auto& g : d_.generation)
        o << "GEN|" << g.id << '|' << g.installationId << '|' << g.date << '|' << x(g.kwh) << '\n';
    for (const auto& c : d_.consumption)
        o << "CON|" << c.id << '|' << c.installationId << '|' << c.date << '|' << c.category << '|' << x(c.kwh) << '\n';
    for (const auto& t : d_.grid)
        o << "GRD|" << t.id << '|' << t.installationId << '|' << t.date << '|' << static_cast<int>(t.type) << '|' << x(t.kwh)
          << '|' << x(t.rate) << '|' << x(t.amount) << '\n';
    for (const auto& p : d_.ops)
        o << "OPS|" << p.id << '|' << p.batteryId << '|' << p.date << '|' << static_cast<int>(p.type) << '|' << x(p.kwh) << '|'
          << static_cast<int>(p.status) << '\n';
    for (const auto& b : d_.bills)
        o << "BIL|" << b.id << '|' << b.installationId << '|' << b.month << '|' << x(b.due) << '|' << x(b.paid) << '\n';
    o << "TAR|" << x(d_.tariff.importRate) << '|' << x(d_.tariff.exportRate) << '\n';
    return o.str();
}

std::string SolarSystem::fingerprint() const { return serializeText(); }

void SolarSystem::saveText(const std::string& path) {
    writeAtomically(path, serializeText());
    dirty_ = false;
}

std::size_t SolarSystem::loadText(const std::string& path, std::vector<std::string>& warnings) {
    warnings.clear();
    std::ifstream in(path, std::ios::binary);
    if (!in) throw FileError("Cannot open '" + path + "': the file does not exist or cannot be read");
    std::string line;
    if (!std::getline(in, line)) throw FileError("'" + path + "' is empty");
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (line != TEXT_HEADER) throw FileError("'" + path + "' is not a solar data file (missing header " + TEXT_HEADER + ")");

    Data fresh;
    int lineNo = 1;
    while (std::getline(in, line)) {
        ++lineNo;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (trim(line).empty()) continue;
        try {
            parseLine(fresh, line);
        } catch (const std::exception& e) {
            warnings.push_back("line " + std::to_string(lineNo) + " skipped (" + e.what() + "): " + line);
        }
    }
    d_ = std::move(fresh);
    queue_ = {};
    dirty_ = false;
    resyncIds();
    return d_.recordCount();
}

// ================================================================== binary
void SolarSystem::saveBinary(const std::string& path) {
    BinWriter w;
    w.raw(BIN_MAGIC, sizeof BIN_MAGIC - 1);
    w.u32(BIN_VERSION);
    w.f64(d_.tariff.importRate);
    w.f64(d_.tariff.exportRate);
    w.u32(static_cast<std::uint32_t>(d_.inverters.size()));
    for (const auto* v : d_.inverters.all()) { w.str(v->id()); w.str(v->model()); w.f64(v->ratedKw()); w.f64(v->efficiency()); }
    w.u32(static_cast<std::uint32_t>(d_.installations.size()));
    for (const auto* i : d_.installations.all()) {
        w.str(i->id()); w.str(i->customer()); w.f64(i->capacityKw()); w.i32(i->panelCount());
        w.str(i->inverterId()); w.str(i->commissioned()); w.i32(static_cast<int>(i->status()));
    }
    w.u32(static_cast<std::uint32_t>(d_.panels.size()));
    for (const auto* p : d_.panels.all()) { w.str(p->id()); w.str(p->installationId()); w.str(p->model()); w.f64(p->wattPeak()); w.i32(p->count()); }
    w.u32(static_cast<std::uint32_t>(d_.batteries.size()));
    for (const auto* b : d_.batteries.all()) {
        w.str(b->id()); w.str(b->installationId()); w.f64(b->capacity()); w.f64(b->level()); w.f64(b->totalCharged()); w.f64(b->totalDischarged());
    }
    w.u32(static_cast<std::uint32_t>(d_.generation.size()));
    for (const auto& g : d_.generation) { w.str(g.id); w.str(g.installationId); w.str(g.date); w.f64(g.kwh); }
    w.u32(static_cast<std::uint32_t>(d_.consumption.size()));
    for (const auto& c : d_.consumption) { w.str(c.id); w.str(c.installationId); w.str(c.date); w.str(c.category); w.f64(c.kwh); }
    w.u32(static_cast<std::uint32_t>(d_.grid.size()));
    for (const auto& t : d_.grid) {
        w.str(t.id); w.str(t.installationId); w.str(t.date); w.i32(static_cast<int>(t.type)); w.f64(t.kwh); w.f64(t.rate); w.f64(t.amount);
    }
    w.u32(static_cast<std::uint32_t>(d_.ops.size()));
    for (const auto& o : d_.ops) {
        w.str(o.id); w.str(o.batteryId); w.str(o.date); w.i32(static_cast<int>(o.type)); w.f64(o.kwh); w.i32(static_cast<int>(o.status));
    }
    w.u32(static_cast<std::uint32_t>(d_.bills.size()));
    for (const auto& b : d_.bills) { w.str(b.id); w.str(b.installationId); w.str(b.month); w.f64(b.due); w.f64(b.paid); }
    w.raw(BIN_END, sizeof BIN_END - 1);
    writeAtomically(path, w.bytes());
    dirty_ = false;
}

std::size_t SolarSystem::loadBinary(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) throw FileError("Cannot open '" + path + "': the file does not exist or cannot be read");
    const std::string bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    BinReader r(bytes);
    if (bytes.size() < sizeof BIN_MAGIC - 1 || std::memcmp(bytes.data(), BIN_MAGIC, sizeof BIN_MAGIC - 1) != 0)
        throw FileError("'" + path + "' is not a solar binary file (bad signature)");
    r.raw(sizeof BIN_MAGIC - 1);
    if (r.u32() != BIN_VERSION) throw FileError("'" + path + "' has an unsupported binary version");

    Data fresh;
    try {
        const double imp = r.f64(), exp = r.f64();
        putTariff(fresh, imp, exp);
        for (std::uint32_t n = r.count(); n > 0; --n) {
            const std::string id = r.str(), model = r.str();
            const double rated = r.f64(), eff = r.f64();
            putInverter(fresh, id, model, rated, eff);
        }
        for (std::uint32_t n = r.count(); n > 0; --n) {
            const std::string id = r.str(), customer = r.str();
            const double cap = r.f64();
            const long panels = r.i32();
            const std::string inv = r.str(), date = r.str();
            const long status = r.i32();
            putInstallation(fresh, id, customer, cap, panels, inv, date, status);
        }
        for (std::uint32_t n = r.count(); n > 0; --n) {
            const std::string id = r.str(), ins = r.str(), model = r.str();
            const double watt = r.f64();
            const long count = r.i32();
            putPanel(fresh, id, ins, model, watt, count);
        }
        for (std::uint32_t n = r.count(); n > 0; --n) {
            const std::string id = r.str(), ins = r.str();
            const double cap = r.f64(), level = r.f64(), ch = r.f64(), dis = r.f64();
            putBattery(fresh, id, ins, cap, level, ch, dis);
        }
        for (std::uint32_t n = r.count(); n > 0; --n) {
            const std::string id = r.str(), ins = r.str(), date = r.str();
            const double kwh = r.f64();
            putGeneration(fresh, id, ins, date, kwh);
        }
        for (std::uint32_t n = r.count(); n > 0; --n) {
            const std::string id = r.str(), ins = r.str(), date = r.str(), cat = r.str();
            const double kwh = r.f64();
            putConsumption(fresh, id, ins, date, cat, kwh);
        }
        for (std::uint32_t n = r.count(); n > 0; --n) {
            const std::string id = r.str(), ins = r.str(), date = r.str();
            const long type = r.i32();
            const double kwh = r.f64(), rate = r.f64(), amount = r.f64();
            putGrid(fresh, id, ins, date, type, kwh, rate, amount);
        }
        for (std::uint32_t n = r.count(); n > 0; --n) {
            const std::string id = r.str(), bat = r.str(), date = r.str();
            const long type = r.i32();
            const double kwh = r.f64();
            const long status = r.i32();
            putOp(fresh, id, bat, date, type, kwh, status);
        }
        for (std::uint32_t n = r.count(); n > 0; --n) {
            const std::string id = r.str(), ins = r.str(), month = r.str();
            const double due = r.f64(), paid = r.f64();
            putBill(fresh, id, ins, month, due, paid);
        }
        if (std::string(r.raw(sizeof BIN_END - 1), sizeof BIN_END - 1) != BIN_END || !r.atEnd())
            throw FileError("Binary file is damaged (bad end marker)");
    } catch (const FileError&) {
        throw;
    } catch (const std::exception& e) {
        throw FileError(std::string("Binary file is damaged: ") + e.what());
    }
    d_ = std::move(fresh);
    queue_ = {};
    dirty_ = false;
    resyncIds();
    return d_.recordCount();
}

}  // namespace solar
