#pragma once

#include "relief/inventory.hpp"
#include "relief/vehicles.hpp"

#include <algorithm>
#include <functional>
#include <memory>
#include <queue>
#include <string>
#include <utility>
#include <vector>

namespace ReliefOps::Logistics {

enum class Mode : std::uint32_t { Volume = 1, Triage };
inline constexpr std::uint32_t maxPriority = 5;
inline constexpr std::size_t maxAuditReason = 200;
inline constexpr std::size_t maxMissions = 10000;
inline constexpr std::size_t maxOverrides = 10000;

class Mission {
public:
    Mission(Id id, Id agency, Id destination, Mode mode, Inventory::Manifest request, std::uint32_t priority);
    Id id() const noexcept { return id_; }
    Id agency() const noexcept { return agency_; }
    Id destination() const noexcept { return destination_; }
    Mode mode() const noexcept { return mode_; }
    std::uint32_t priority() const noexcept { return priority_; }
    const Inventory::Manifest& request() const noexcept { return request_; }

private:
    friend class IncidentCommander;
    Mission& setPriority(std::uint32_t priority);
    Id id_;
    Id agency_;
    Id destination_;
    Mode mode_;
    std::uint32_t priority_{};
    Inventory::Manifest request_;
};

struct PriorityAudit {
    Id mission;
    std::uint32_t previous;
    std::uint32_t updated;
    std::string reason;
};

class IncidentCommander {
public:
    static PriorityAudit reprioritize(Mission& mission, std::uint32_t priority, std::string reason);
};

struct VolumeRequest { const Inventory::Manifest& lines; };
struct TriageRequest { const Inventory::Manifest& lines; };
struct PayloadLimits { std::uint64_t grams; std::uint64_t milliliters; };

struct Allocation {
    Inventory::Manifest allocated;
    Inventory::Manifest unfilled;
};

Allocation allocateSupplies(const Inventory::DistributionDepot& depot, VolumeRequest request, PayloadLimits limits);
Allocation allocateSupplies(const Inventory::DistributionDepot& depot, TriageRequest request, PayloadLimits limits);

template<class T, class Compare = std::less<T>>
class PriorityDispatchQueue {
public:
    void push(T value) { queue_.push(std::move(value)); }
    const T& top() const { return queue_.top(); }
    void pop() { queue_.pop(); }
    bool empty() const noexcept { return queue_.empty(); }

private:
    std::priority_queue<T, std::vector<T>, Compare> queue_;
};

struct UrgentMedicalFirst {
    bool operator()(const Mission* left, const Mission* right) const noexcept;
};

struct TransitLog {
    Id mission;
    Id vehicle;
    Id route;
    std::uint32_t energyUsed;
};

struct DispatchRecord {
    TransitLog transit;
    Inventory::Manifest manifest;
};

struct HubState {
    Inventory::DistributionDepot depot;
    std::vector<std::uint32_t> remainingEnergy;
    std::vector<Mission> missions;
    std::vector<DispatchRecord> departures;
    std::vector<PriorityAudit> overrides;
};

struct NamedLocation { Id id; std::string name; };

struct Scenario {
    std::vector<NamedLocation> agencies;
    std::vector<NamedLocation> destinations;
    std::vector<Route> routes;
    std::vector<std::unique_ptr<ReliefVehicle>> fleet;
};

class SnapshotRepository;

class DispatchService {
public:
    DispatchService(const Scenario& scenario, SnapshotRepository& snapshots, HubState initial);
    const HubState& state() const noexcept { return *state_; }
    std::vector<Id> pendingInPriorityOrder() const;
    std::size_t operationalVehicles() const noexcept;
    static double dispatchedMetricTons(const HubState& state);
    bool restored() const noexcept { return restored_; }
    bool recoveredOlderSnapshot() const noexcept { return recoveredOlderSnapshot_; }

    void restock(Inventory::ManifestLine line);
    Id submit(Id agency, Id destination, Mode mode, Inventory::Manifest request, std::uint32_t priority);
    void overridePriority(Id mission, std::uint32_t priority, std::string reason);
    Allocation preview(Id mission, Id vehicle) const;
    DispatchRecord dispatch(Id mission, Id vehicle);

private:
    const Mission& pendingMission(Id id) const;
    std::size_t vehicleIndex(Id vehicle) const;
    void commit(std::unique_ptr<HubState> staged);
    void validateState(const HubState& state) const;

    const Scenario& scenario_;
    SnapshotRepository& snapshots_;
    std::unique_ptr<HubState> state_;
    bool restored_{};
    bool recoveredOlderSnapshot_{};
};

Scenario makeScenario();
HubState seedState(const Scenario& scenario);

}  // namespace ReliefOps::Logistics
