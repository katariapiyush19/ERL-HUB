#include "relief/dispatch.hpp"
#include "relief/snapshot.hpp"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <sstream>
#include <stdexcept>

namespace {
using namespace ReliefOps::Inventory;
using namespace ReliefOps::Logistics;
namespace fs = std::filesystem;

void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

template<class Exception, class Action>
void expects(Action action, const char* message) {
    try {
        action();
    } catch (const Exception&) {
        return;
    }
    throw std::runtime_error(message);
}

Manifest cargo(Supply supply, std::uint32_t units) {
    Manifest result;
    result.add({supply, units});
    return result;
}

class TestDirectory {
public:
    TestDirectory() {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        const auto root = fs::current_path();
        for (unsigned index = 0; index < 100; ++index) {
            path_ = root / ("erl-hub-test-" + std::to_string(stamp) + "-" + std::to_string(index));
            if (fs::create_directory(path_)) return;
        }
        throw std::runtime_error("Cannot create isolated test directory");
    }
    ~TestDirectory() {
        std::error_code ignored;
        fs::remove_all(path_, ignored);
    }
    const fs::path& path() const noexcept { return path_; }

private:
    fs::path path_;
};

void inventoryTest() {
    auto original = cargo(Supply::Medicine, 5);
    Manifest copy(original);
    copy.add({Supply::Rations, 10});
    check(original.size() == 1 && copy.size() == 2, "Deep copy was not independent");
    Manifest assigned;
    assigned = copy;
    check(assigned == copy, "Deep copy assignment failed");
    check(&assigned.at(0) != &copy.at(0), "Copy assignment shared manifest storage");
    Manifest same = cargo(Supply::Rations, 10);
    same.add({Supply::Medicine, 5});
    check(same == copy, "Manifest equality depends on row order");
    expects<std::invalid_argument>([&] { copy.add({Supply::Medicine, 1}); }, "Duplicate cargo accepted");
    check(copy.grams() == 14500 && copy.milliliters() == 33500, "Invalid manifest totals");
    std::stringstream serialized;
    serialized << copy;
    Manifest roundTrip;
    check(static_cast<bool>(serialized >> roundTrip) && roundTrip == copy, "Manifest stream round trip failed");
    for (const auto* invalid : {"2 2 1 2 1", "1 2 -1", "1 9 1", "1 2 0", "1 2"}) {
        std::istringstream input(invalid);
        check(!(input >> roundTrip) && roundTrip == copy, "Invalid input replaced valid manifest");
    }
    DistributionDepot depot;
    (depot += {Supply::Medicine, 20}) += {Supply::Rations, 5};
    expects<std::runtime_error>([&] { depot -= copy; }, "Accepted over-deduction");
    check(depot.quantity(Supply::Medicine) == 20 && depot.quantity(Supply::Rations) == 5,
          "Over-deduction changed depot stock");
    depot -= original;
    check(depot.quantity(Supply::Medicine) == 15, "Valid stock deduction failed");
    depot += {Supply::Water, std::numeric_limits<std::uint32_t>::max()};
    expects<std::overflow_error>([&] { depot += {Supply::Water, 1}; }, "Stock overflow went undetected");

    Manifest two = cargo(Supply::Rations, 1);
    two.add({Supply::Medicine, 1});
    const PayloadLimits limit{1200, 2600};
    const auto volume = allocateSupplies(depot, VolumeRequest{two}, limit);
    const auto medical = allocateSupplies(depot, TriageRequest{two}, limit);
    check(volume.allocated.quantity(Supply::Rations) == 1 && volume.unfilled.quantity(Supply::Medicine) == 1 &&
          medical.allocated.quantity(Supply::Medicine) == 1 && medical.unfilled.quantity(Supply::Rations) == 1,
          "Allocation overloads failed to apply their own ordering");
}

void dispatchTest() {
    const auto previousLive = ReliefVehicle::liveVehicles();
    TestDirectory directory;
    {
        const auto scenario = makeScenario();
        check(ReliefVehicle::liveVehicles() == previousLive + scenario.fleet.size(),
              "Hybrid created more than one virtual base");
        SnapshotStore store(directory.path());
        DispatchService service(scenario, store, seedState(scenario));
        const auto routine = service.submit(1, 2, Mode::Volume, cargo(Supply::Rations, 3), 5);
        const auto urgent = service.submit(3, 1, Mode::Triage, cargo(Supply::Medicine, 5), 4);
        const auto second = service.submit(3, 1, Mode::Triage, cargo(Supply::Medicine, 1), 4);
        check(service.pendingInPriorityOrder() == std::vector<Id>{urgent, second, routine},
              "Medical priority or arrival order failed");
        service.overridePriority(second, 5, "Hospital escalation");
        check(service.pendingInPriorityOrder().front() == second && service.state().overrides.size() == 1,
              "Override did not update order and audit");
        expects<DamagedCorridorException>([&] { service.dispatch(urgent, 1); }, "Blocked road was accepted");
        const auto heavy = service.submit(2, 2, Mode::Volume, cargo(Supply::Water, 1), 2);
        expects<CargoOverweightException>([&] { service.dispatch(heavy, 3); }, "Overweight cargo accepted");
        const auto bulky = service.submit(2, 2, Mode::Volume, cargo(Supply::Blankets, 2), 2);
        expects<std::length_error>([&] { service.dispatch(bulky, 3); }, "Oversized cargo accepted");
        const auto unavailable = service.submit(2, 2, Mode::Volume, cargo(Supply::Rations, 31), 2);
        expects<std::runtime_error>([&] { service.dispatch(unavailable, 1); }, "Incomplete mission dispatched");
        check(service.state().departures.empty() && service.state().depot.quantity(Supply::Medicine) == 20,
              "Rejected departures mutated state");
        const auto departure = service.dispatch(urgent, 5);
        check(departure.transit.route == 3 && departure.transit.energyUsed == 50 &&
              service.state().remainingEnergy.at(4) == 110 && service.state().depot.quantity(Supply::Medicine) == 15,
              "Hybrid dispatch did not apply expected state");
        expects<std::logic_error>([&] { service.dispatch(urgent, 5); }, "Duplicate mission dispatched");
        service.dispatch(second, 2);
        const auto energy = service.state().remainingEnergy.at(1);
        const auto stock = service.state().depot.quantity(Supply::Medicine);
        const auto last = service.submit(3, 1, Mode::Triage, cargo(Supply::Medicine, 1), 4);
        expects<FuelDepletionException>([&] { service.dispatch(last, 2); }, "Fuel reserve was ignored");
        check(service.state().remainingEnergy.at(1) == energy && service.state().depot.quantity(Supply::Medicine) == stock,
              "Fuel rejection mutated state");
        check(DispatchService::dispatchedMetricTons(service.state()) == 0.003, "Metric tonnage is incorrect");
    }
    check(ReliefVehicle::liveVehicles() == previousLive, "Virtual fleet destructor did not release every vehicle");
}

void persistenceTest() {
    const auto scenario = makeScenario();
    TestDirectory directory;
    const auto& folder = directory.path();
    SnapshotStore store(folder);
    DispatchService service(scenario, store, seedState(scenario));
    check(!service.restored(), "Empty directory restored a snapshot");
    const auto urgent = service.submit(3, 1, Mode::Triage, cargo(Supply::Medicine, 5), 4);

    const auto blocked = folder / "snapshot-2.bin";
    fs::create_directory(blocked);
    expects<fs::filesystem_error>([&] { service.dispatch(urgent, 5); }, "Publish failure was not reported");
    check(service.state().departures.empty() && service.state().depot.quantity(Supply::Medicine) == 20 &&
          service.pendingInPriorityOrder() == std::vector<Id>{urgent} &&
          service.state().remainingEnergy.at(4) == 160, "Publish failure changed live state");
    fs::remove(blocked);
    {
        DispatchService restarted(scenario, store, seedState(scenario));
        check(restarted.restored() && restarted.state().departures.empty() &&
              restarted.state().depot.quantity(Supply::Medicine) == 20, "Pending file was loaded as committed");
    }
    service.dispatch(urgent, 5);
    service.restock({Supply::Rations, 1});
    {
        DispatchService restarted(scenario, store, seedState(scenario));
        check(restarted.restored() && !restarted.recoveredOlderSnapshot() &&
              restarted.state().depot.quantity(Supply::Medicine) == 15 &&
              restarted.state().depot.quantity(Supply::Rations) == 31 &&
              restarted.state().departures.at(0).manifest == cargo(Supply::Medicine, 5) &&
              DispatchService::dispatchedMetricTons(restarted.state()) == 0.0025, "Snapshot round trip failed");
        expects<std::logic_error>([&] { restarted.dispatch(urgent, 5); }, "Restored departure was dispatched twice");
    }
    {
        std::ofstream truncated(folder / "snapshot-3.bin", std::ios::binary | std::ios::trunc);
        truncated << "ERLH";
    }
    {
        DispatchService recovered(scenario, store, seedState(scenario));
        check(recovered.recoveredOlderSnapshot() && recovered.state().depot.quantity(Supply::Rations) == 30 &&
              recovered.state().depot.quantity(Supply::Medicine) == 15, "Fallback did not recover generation 2");
        recovered.restock({Supply::Rations, 2});
        check(fs::exists(folder / "snapshot-4.bin"), "Recovery reused a generation number");
    }
    {
        DispatchService restarted(scenario, store, seedState(scenario));
        check(!restarted.recoveredOlderSnapshot() && restarted.state().depot.quantity(Supply::Rations) == 32,
              "State written after recovery did not restore");
    }
    TestDirectory invalid;
    {
        std::ofstream corrupt(invalid.path() / "snapshot-1.bin", std::ios::binary);
        corrupt << "invalid";
    }
    SnapshotStore broken(invalid.path());
    expects<SnapshotFormatError>([&] { DispatchService unused(scenario, broken, seedState(scenario)); },
                                 "All-invalid store silently reseeded");
}
}  // namespace

int main(int argc, char* argv[]) {
    try {
        const std::string suite = argc == 2 ? argv[1] : "all";
        if (suite == "all" || suite == "inventory") inventoryTest();
        if (suite == "all" || suite == "dispatch") dispatchTest();
        if (suite == "all" || suite == "persistence") persistenceTest();
        if (suite != "all" && suite != "inventory" && suite != "dispatch" && suite != "persistence") {
            throw std::invalid_argument("Unknown test suite");
        }
        std::cout << suite << " passed\n";
    } catch (const std::exception& error) {
        std::cerr << "Test failure: " << error.what() << '\n';
        return 1;
    }
}
