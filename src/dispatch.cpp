#include "relief/dispatch.hpp"
#include "relief/snapshot.hpp"

#include <optional>
#include <utility>

namespace ReliefOps::Logistics {
using namespace Inventory;

Mission::Mission(Id id, Id agency, Id destination, Mode mode, Manifest request, std::uint32_t priority)
    : id_(id), agency_(agency), destination_(destination), mode_(mode), request_(std::move(request)) {
    if (id == 0 || agency == 0 || destination == 0 || request_.size() == 0 ||
        (mode != Mode::Volume && mode != Mode::Triage)) {
        throw std::invalid_argument("Invalid mission");
    }
    if (mode == Mode::Triage && request_.quantity(Supply::Medicine) == 0) {
        throw std::invalid_argument("A triage request must include medicine");
    }
    setPriority(priority);
}

Mission& Mission::setPriority(std::uint32_t priority) {
    if (priority == 0 || priority > maxPriority) throw std::invalid_argument("Priority must be 1 to 5");
    priority_ = priority;
    return *this;
}

PriorityAudit IncidentCommander::reprioritize(Mission& mission, std::uint32_t priority, std::string reason) {
    if (reason.size() > maxAuditReason || reason.find_first_not_of(" \t\r\n") == std::string::npos) {
        throw std::invalid_argument("Override requires a reason of up to 200 characters");
    }
    if (mission.priority() == priority) throw std::invalid_argument("Choose a different priority");
    const auto previous = mission.priority();
    auto& updated = mission.setPriority(priority);
    return {updated.id(), previous, updated.priority(), std::move(reason)};
}

namespace {
void includeLine(const DistributionDepot& depot, ManifestLine line, PayloadLimits& remaining,
                 Allocation& result) {
    const auto& cargo = ReliefCargo::lookup(line.supply);
    const auto units = std::min({std::uint64_t{line.quantity}, std::uint64_t{depot.quantity(line.supply)},
                                 remaining.grams / cargo.grams(), remaining.milliliters / cargo.milliliters()});
    if (units != 0) result.allocated.add({line.supply, static_cast<std::uint32_t>(units)});
    if (units < line.quantity) result.unfilled.add({line.supply, line.quantity - static_cast<std::uint32_t>(units)});
    remaining.grams -= units * cargo.grams();
    remaining.milliliters -= units * cargo.milliliters();
}

bool containsId(const std::vector<NamedLocation>& locations, Id id) {
    return std::any_of(locations.begin(), locations.end(), [id](const auto& location) { return location.id == id; });
}

bool departed(const HubState& state, Id id) {
    return std::any_of(state.departures.begin(), state.departures.end(),
                       [id](const auto& record) { return record.transit.mission == id; });
}

struct EvaluatedRoute {
    const Route* route;
    std::uint64_t energy;
};

EvaluatedRoute chooseRoute(const Scenario& scenario, Id destination, std::size_t vehicleIndex,
                           std::uint32_t available) {
    const ReliefVehicle* vehicle = scenario.fleet.at(vehicleIndex).get();
    std::optional<EvaluatedRoute> selected;
    bool compatible{};
    for (const auto& route : scenario.routes) {
        if (route.destination != destination) continue;
        std::uint64_t energy;
        try {
            energy = vehicle->evaluateRoute(route);
        } catch (const DamagedCorridorException&) {
            continue;
        }
        compatible = true;
        if (energy + vehicle->specs().reserve() > available) continue;
        if (!selected || route.meters < selected->route->meters ||
            (route.meters == selected->route->meters && route.id < selected->route->id)) {
            selected = EvaluatedRoute{&route, energy};
        }
    }
    if (selected) return *selected;
    if (compatible) throw FuelDepletionException{};
    throw DamagedCorridorException{};
}
}  // namespace

Allocation allocateSupplies(const DistributionDepot& depot, VolumeRequest request, PayloadLimits limits) {
    Allocation result;
    for (std::size_t index = 0; index < request.lines.size(); ++index) {
        includeLine(depot, request.lines.at(index), limits, result);
    }
    return result;
}

Allocation allocateSupplies(const DistributionDepot& depot, TriageRequest request, PayloadLimits limits) {
    Allocation result;
    const auto medicine = request.lines.quantity(Supply::Medicine);
    if (medicine != 0) includeLine(depot, {Supply::Medicine, medicine}, limits, result);
    for (std::size_t index = 0; index < request.lines.size(); ++index) {
        const auto line = request.lines.at(index);
        if (line.supply != Supply::Medicine) includeLine(depot, line, limits, result);
    }
    return result;
}

bool UrgentMedicalFirst::operator()(const Mission* left, const Mission* right) const noexcept {
    if (left->mode() != right->mode()) return left->mode() != Mode::Triage;
    if (left->priority() != right->priority()) return left->priority() < right->priority();
    return left->id() > right->id();
}

DispatchService::DispatchService(const Scenario& scenario, SnapshotRepository& snapshots, HubState initial)
    : scenario_(scenario), snapshots_(snapshots) {
    auto loaded = snapshots_.load([this](const HubState& state) { validateState(state); });
    restored_ = loaded.state.has_value();
    recoveredOlderSnapshot_ = loaded.recoveredOlder;
    if (loaded.state) {
        state_ = std::make_unique<HubState>(std::move(*loaded.state));
    } else {
        validateState(initial);
        state_ = std::make_unique<HubState>(std::move(initial));
    }
}

void DispatchService::validateState(const HubState& state) const {
    if (state.remainingEnergy.size() != scenario_.fleet.size()) throw SnapshotFormatError("Fleet size mismatch");
    std::vector<std::uint32_t> expectedEnergy;
    for (const auto& vehicle : scenario_.fleet) expectedEnergy.push_back(vehicle->specs().energyCapacity());
    Id expectedId = 1;
    for (const auto& mission : state.missions) {
        if (mission.id() != expectedId++ || !containsId(scenario_.agencies, mission.agency()) ||
            !containsId(scenario_.destinations, mission.destination())) {
            throw SnapshotFormatError("Invalid mission references");
        }
    }
    std::vector<bool> seen(state.missions.size());
    for (const auto& record : state.departures) {
        const auto& log = record.transit;
        if (log.mission == 0 || log.mission > state.missions.size() || seen[log.mission - 1]) {
            throw SnapshotFormatError("Invalid or duplicate departure");
        }
        seen[log.mission - 1] = true;
        const auto& mission = state.missions[log.mission - 1];
        if (!(record.manifest == mission.request())) throw SnapshotFormatError("Manifest differs from mission");
        try {
            const auto index = vehicleIndex(log.vehicle);
            const auto& specs = scenario_.fleet[index]->specs();
            const auto route = chooseRoute(scenario_, mission.destination(), index, expectedEnergy[index]);
            if (route.route->id != log.route || route.energy != log.energyUsed ||
                !fitsPayload(record.manifest.grams(), specs.grams()) ||
                !fitsPayload(record.manifest.milliliters(), specs.milliliters())) {
                throw SnapshotFormatError("Invalid recorded route, energy, or load");
            }
            expectedEnergy[index] -= log.energyUsed;
        } catch (const std::out_of_range&) {
            throw SnapshotFormatError("Unknown vehicle in transit log");
        } catch (const DamagedCorridorException&) {
            throw SnapshotFormatError("Incompatible route in transit log");
        } catch (const FuelDepletionException&) {
            throw SnapshotFormatError("Insufficient energy in transit log");
        }
    }
    if (expectedEnergy != state.remainingEnergy) throw SnapshotFormatError("Vehicle energy mismatch");
    std::vector<std::uint32_t> priorities;
    for (const auto& mission : state.missions) priorities.push_back(mission.priority());
    for (auto it = state.overrides.rbegin(); it != state.overrides.rend(); ++it) {
        if (it->mission == 0 || it->mission > priorities.size() || it->previous == 0 ||
            it->previous > maxPriority || it->previous == it->updated ||
            it->updated != priorities[it->mission - 1] || it->reason.size() > maxAuditReason ||
            it->reason.find_first_not_of(" \t\r\n") == std::string::npos) {
            throw SnapshotFormatError("Invalid priority audit");
        }
        priorities[it->mission - 1] = it->previous;
    }
}

const Mission& DispatchService::pendingMission(Id id) const {
    if (id == 0 || id > state_->missions.size()) throw std::out_of_range("Unknown mission ID");
    if (departed(*state_, id)) throw std::logic_error("Mission has already departed");
    return state_->missions.at(id - 1);
}

std::size_t DispatchService::vehicleIndex(Id vehicle) const {
    for (std::size_t index = 0; index < scenario_.fleet.size(); ++index) {
        if (scenario_.fleet[index]->specs().id() == vehicle) return index;
    }
    throw std::out_of_range("Unknown vehicle ID");
}

void DispatchService::commit(std::unique_ptr<HubState> staged) {
    snapshots_.save(*staged);
    state_.swap(staged);
}

void DispatchService::restock(ManifestLine line) {
    auto staged = std::make_unique<HubState>(*state_);
    staged->depot += line;
    commit(std::move(staged));
}

Id DispatchService::submit(Id agency, Id destination, Mode mode, Manifest request, std::uint32_t priority) {
    if (!containsId(scenario_.agencies, agency) || !containsId(scenario_.destinations, destination)) {
        throw std::invalid_argument("Unknown agency or destination");
    }
    if (state_->missions.size() >= maxMissions) throw std::length_error("Mission storage is full");
    auto staged = std::make_unique<HubState>(*state_);
    const auto id = static_cast<Id>(staged->missions.size() + 1);
    staged->missions.emplace_back(id, agency, destination, mode, std::move(request), priority);
    commit(std::move(staged));
    return id;
}

void DispatchService::overridePriority(Id mission, std::uint32_t priority, std::string reason) {
    pendingMission(mission);
    if (state_->overrides.size() >= maxOverrides) throw std::length_error("Priority audit storage is full");
    auto staged = std::make_unique<HubState>(*state_);
    auto audit = IncidentCommander::reprioritize(staged->missions.at(mission - 1), priority, std::move(reason));
    staged->overrides.push_back(std::move(audit));
    commit(std::move(staged));
}

Allocation DispatchService::preview(Id missionId, Id vehicleId) const {
    const auto& mission = pendingMission(missionId);
    const auto& specs = scenario_.fleet[vehicleIndex(vehicleId)]->specs();
    const PayloadLimits limits{specs.grams(), specs.milliliters()};
    if (mission.mode() == Mode::Triage) return allocateSupplies(state_->depot, TriageRequest{mission.request()}, limits);
    return allocateSupplies(state_->depot, VolumeRequest{mission.request()}, limits);
}

DispatchRecord DispatchService::dispatch(Id missionId, Id vehicleId) {
    const auto& mission = pendingMission(missionId);
    const auto index = vehicleIndex(vehicleId);
    const auto& specs = scenario_.fleet[index]->specs();
    if (!fitsPayload(mission.request().grams(), specs.grams())) throw CargoOverweightException{};
    if (!fitsPayload(mission.request().milliliters(), specs.milliliters())) {
        throw std::length_error("Cargo exceeds vehicle volume capacity");
    }
    auto allocation = preview(missionId, vehicleId);
    if (allocation.unfilled.size() != 0) throw std::runtime_error("Insufficient stock for the full mission");
    const auto selected = chooseRoute(scenario_, mission.destination(), index, state_->remainingEnergy[index]);
    DispatchRecord record{{missionId, vehicleId, selected.route->id, static_cast<std::uint32_t>(selected.energy)},
                          std::move(allocation.allocated)};

    auto staged = std::make_unique<HubState>(*state_);
    staged->depot -= record.manifest;
    staged->remainingEnergy[index] -= record.transit.energyUsed;
    staged->departures.push_back(record);
    commit(std::move(staged));
    return record;
}

std::vector<Id> DispatchService::pendingInPriorityOrder() const {
    PriorityDispatchQueue<const Mission*, UrgentMedicalFirst> queue;
    std::vector<bool> dispatched(state_->missions.size());
    for (const auto& record : state_->departures) dispatched[record.transit.mission - 1] = true;
    for (const auto& mission : state_->missions) {
        if (!dispatched[mission.id() - 1]) queue.push(&mission);
    }
    std::vector<Id> ids;
    while (!queue.empty()) {
        ids.push_back(queue.top()->id());
        queue.pop();
    }
    return ids;
}

std::size_t DispatchService::operationalVehicles() const noexcept {
    std::size_t count = 0;
    for (std::size_t index = 0; index < scenario_.fleet.size(); ++index) {
        if (state_->remainingEnergy[index] > scenario_.fleet[index]->specs().reserve()) ++count;
    }
    return count;
}

double DispatchService::dispatchedMetricTons(const HubState& state) {
    std::uint64_t grams = 0;
    for (const auto& record : state.departures) grams += record.manifest.grams();
    return static_cast<double>(grams) / 1000000.0;
}

}  // namespace ReliefOps::Logistics
