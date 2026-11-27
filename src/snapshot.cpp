#include "relief/snapshot.hpp"

#include <charconv>
#include <fstream>
#include <limits>
#include <string_view>
#include <utility>

namespace ReliefOps::Logistics {
namespace {

namespace fs = std::filesystem;
using Bytes = std::vector<unsigned char>;
constexpr std::uint32_t magic = 0x484C5245;  // ERLH in little endian
constexpr std::uint32_t version = 1;
constexpr std::size_t maxSnapshotSize = 8 * 1024 * 1024;
constexpr std::size_t maxFleetSize = 1000;
constexpr std::string_view prefix = "snapshot-";
constexpr std::string_view suffix = ".bin";

std::uint32_t checksum(const Bytes& bytes, std::size_t size) noexcept {
    std::uint32_t hash = 2166136261u;
    for (std::size_t index = 0; index < size; ++index) {
        hash = (hash ^ bytes[index]) * 16777619u;
    }
    return hash;
}

class Writer {
public:
    void number(std::uint32_t value) {
        for (unsigned shift = 0; shift < 32; shift += 8) {
            bytes.push_back(static_cast<unsigned char>((value >> shift) & 0xffu));
        }
    }
    void count(std::size_t value, std::size_t limit) {
        if (value > limit) throw std::length_error("Too many snapshot records");
        number(static_cast<std::uint32_t>(value));
    }
    void string(const std::string& value) {
        count(value.size(), maxAuditReason);
        bytes.insert(bytes.end(), value.begin(), value.end());
    }
    void manifest(const Inventory::Manifest& value) {
        count(value.size(), Inventory::supplyCount);
        for (std::size_t index = 0; index < value.size(); ++index) {
            const auto line = value.at(index);
            number(static_cast<std::uint32_t>(line.supply));
            number(line.quantity);
        }
    }
    Bytes bytes;
};

class Reader {
public:
    Reader(const Bytes& bytes, std::size_t end) : bytes_(bytes), position_(0), end_(end) {}
    std::uint32_t number() {
        require(4);
        std::uint32_t value{};
        for (unsigned shift = 0; shift < 32; shift += 8) {
            value |= std::uint32_t{bytes_[position_++]} << shift;
        }
        return value;
    }
    std::uint32_t count(std::size_t limit) {
        const auto value = number();
        if (value > limit) throw SnapshotFormatError("Invalid snapshot record count");
        return value;
    }
    std::string string() {
        const auto size = count(maxAuditReason);
        require(size);
        const auto* start = reinterpret_cast<const char*>(bytes_.data() + position_);
        position_ += size;
        return std::string(start, size);
    }
    Inventory::Manifest manifest() {
        const auto size = count(Inventory::supplyCount);
        Inventory::Manifest value;
        for (std::uint32_t index = 0; index < size; ++index) {
            value.add({static_cast<Inventory::Supply>(number()), number()});
        }
        return value;
    }
    bool done() const noexcept { return position_ == end_; }

private:
    void require(std::size_t size) const {
        if (size > end_ - position_) throw SnapshotFormatError("Truncated snapshot");
    }
    const Bytes& bytes_;
    std::size_t position_;
    std::size_t end_;
};

Bytes encode(const HubState& state) {
    Writer writer;
    writer.number(magic);
    writer.number(version);
    for (const auto supply : Inventory::supplies) writer.number(state.depot.quantity(supply));
    writer.count(state.remainingEnergy.size(), maxFleetSize);
    for (const auto energy : state.remainingEnergy) writer.number(energy);
    writer.count(state.missions.size(), maxMissions);
    for (const auto& mission : state.missions) {
        writer.number(mission.id());
        writer.number(mission.agency());
        writer.number(mission.destination());
        writer.number(static_cast<std::uint32_t>(mission.mode()));
        writer.number(mission.priority());
        writer.manifest(mission.request());
    }
    writer.count(state.departures.size(), maxMissions);
    for (const auto& record : state.departures) {
        writer.number(record.transit.mission);
        writer.number(record.transit.vehicle);
        writer.number(record.transit.route);
        writer.number(record.transit.energyUsed);
        writer.manifest(record.manifest);
    }
    writer.count(state.overrides.size(), maxOverrides);
    for (const auto& audit : state.overrides) {
        writer.number(audit.mission);
        writer.number(audit.previous);
        writer.number(audit.updated);
        writer.string(audit.reason);
    }
    writer.number(checksum(writer.bytes, writer.bytes.size()));
    return std::move(writer.bytes);
}

HubState decode(const Bytes& bytes) {
    if (bytes.size() < 12) throw SnapshotFormatError("Snapshot header is incomplete");
    const auto payloadSize = bytes.size() - 4;
    std::uint32_t storedChecksum{};
    for (unsigned index = 0; index < 4; ++index) {
        storedChecksum |= std::uint32_t{bytes[payloadSize + index]} << (index * 8);
    }
    if (storedChecksum != checksum(bytes, payloadSize)) throw SnapshotFormatError("Snapshot checksum mismatch");

    Reader reader(bytes, payloadSize);
    if (reader.number() != magic || reader.number() != version) throw SnapshotFormatError("Unsupported snapshot");
    HubState state;
    for (const auto supply : Inventory::supplies) {
        const auto units = reader.number();
        if (units != 0) state.depot += {supply, units};
    }
    const auto fleetSize = reader.count(maxFleetSize);
    for (std::uint32_t index = 0; index < fleetSize; ++index) state.remainingEnergy.push_back(reader.number());
    const auto missions = reader.count(maxMissions);
    for (std::uint32_t index = 0; index < missions; ++index) {
        const auto id = reader.number();
        const auto agency = reader.number();
        const auto destination = reader.number();
        const auto mode = static_cast<Mode>(reader.number());
        const auto priority = reader.number();
        state.missions.emplace_back(id, agency, destination, mode, reader.manifest(), priority);
    }
    const auto departures = reader.count(missions);
    for (std::uint32_t index = 0; index < departures; ++index) {
        const TransitLog transit{reader.number(), reader.number(), reader.number(), reader.number()};
        state.departures.push_back({transit, reader.manifest()});
    }
    const auto overrides = reader.count(maxOverrides);
    for (std::uint32_t index = 0; index < overrides; ++index) {
        state.overrides.push_back({reader.number(), reader.number(), reader.number(), reader.string()});
    }
    if (!reader.done()) throw SnapshotFormatError("Unexpected snapshot data");
    return state;
}

HubState readSnapshot(const fs::path& path) {
    std::fstream file(path, std::ios::in | std::ios::binary | std::ios::ate);
    if (!file) throw SnapshotFormatError("Cannot open published snapshot");
    const auto size = file.tellg();
    if (size < 0 || size > static_cast<std::streamoff>(maxSnapshotSize)) {
        throw SnapshotFormatError("Invalid snapshot file size");
    }
    Bytes bytes(static_cast<std::size_t>(size));
    file.seekg(0);
    if (!bytes.empty()) file.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    if (!file) throw SnapshotFormatError("Cannot read published snapshot");
    try {
        return decode(bytes);
    } catch (const std::invalid_argument& error) {
        throw SnapshotFormatError(error.what());
    }
}

struct Generation {
    std::uint64_t number;
    fs::path path;
};

std::vector<Generation> generations(const fs::path& folder) {
    std::vector<Generation> result;
    if (!fs::exists(folder)) return result;
    for (const auto& file : fs::directory_iterator(folder)) {
        const auto name = file.path().filename().u8string();
        if (name.size() <= prefix.size() + suffix.size() || name.compare(0, prefix.size(), prefix) != 0 ||
            name.compare(name.size() - suffix.size(), suffix.size(), suffix) != 0) continue;
        const auto* first = name.data() + prefix.size();
        const auto* last = name.data() + name.size() - suffix.size();
        std::uint64_t number{};
        const auto parsed = std::from_chars(first, last, number);
        if (*first != '0' && parsed.ec == std::errc{} && parsed.ptr == last && file.is_regular_file()) {
            result.push_back({number, file.path()});
        }
    }
    std::sort(result.begin(), result.end(), [](const auto& left, const auto& right) {
        return left.number > right.number;
    });
    return result;
}
}  // namespace

SnapshotStore::SnapshotStore(fs::path folder) : folder_(std::move(folder)) {
    if (folder_.empty()) throw std::invalid_argument("Snapshot directory is required");
}

SnapshotLoad SnapshotStore::load(const std::function<void(const HubState&)>& validate) const {
    bool skipped{};
    for (const auto& generation : generations(folder_)) {
        try {
            auto state = readSnapshot(generation.path);
            validate(state);
            return {std::move(state), skipped};
        } catch (const SnapshotFormatError&) {
            skipped = true;
        }
    }
    if (skipped) throw SnapshotFormatError("All published snapshots are invalid");
    return {};
}

void SnapshotStore::save(const HubState& state) {
    const auto bytes = encode(state);
    if (bytes.size() > maxSnapshotSize) throw std::length_error("Snapshot exceeds file size limit");
    fs::create_directories(folder_);
    const auto existing = generations(folder_);
    const auto latest = existing.empty() ? 0 : existing.front().number;
    if (latest == std::numeric_limits<std::uint64_t>::max()) throw std::overflow_error("Snapshot sequence exhausted");
    const auto finalPath = folder_ / ("snapshot-" + std::to_string(latest + 1) + ".bin");
    const auto stagingPath = folder_ / "snapshot.pending";
    std::fstream file(stagingPath, std::ios::out | std::ios::binary | std::ios::trunc);
    if (!file) throw std::runtime_error("Cannot open staging snapshot");
    file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    file.flush();
    file.close();
    if (!file) throw std::runtime_error("Cannot write staging snapshot");
    fs::rename(stagingPath, finalPath);
}

}  // namespace ReliefOps::Logistics
