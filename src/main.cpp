#include "relief/dispatch.hpp"
#include "relief/snapshot.hpp"

#include <charconv>
#include <chrono>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <string>
#include <utility>

namespace {
using namespace ReliefOps::Inventory;
using namespace ReliefOps::Logistics;
namespace fs = std::filesystem;

struct EndOfInput {};

std::string readLine(const std::string& prompt) {
    std::cout << prompt;
    std::string value;
    if (!std::getline(std::cin, value)) throw EndOfInput{};
    return value;
}

std::uint32_t readNumber(const std::string& prompt) {
    const auto value = readLine(prompt);
    const auto first = value.find_first_not_of(" \t\r");
    if (first == std::string::npos) throw std::invalid_argument("Enter a whole nonnegative number");
    const auto last = value.find_last_not_of(" \t\r");
    const auto* end = value.data() + last + 1;
    std::uint32_t number{};
    const auto result = std::from_chars(value.data() + first, end, number);
    if (result.ec != std::errc{} || result.ptr != end) {
        throw std::invalid_argument("Enter a whole nonnegative number in range");
    }
    return number;
}

const char* corridorName(Corridor corridor) {
    switch (corridor) {
        case Corridor::Road: return "road";
        case Corridor::Air: return "air";
        case Corridor::Water: return "water";
    }
    return "unknown";
}

void showStock(const DistributionDepot& depot) {
    std::cout << manifestHeading;
    for (const auto id : supplies) {
        const auto& cargo = ReliefCargo::lookup(id);
        std::cout << std::left << std::setw(26) << cargo.name() << std::right << std::setw(10)
                  << depot.quantity(id) << "  [ID " << static_cast<Id>(id) << "]\n";
    }
}

void showFleet(const Scenario& scenario, const DispatchService& service) {
    std::cout << service.operationalVehicles() << " vehicles above reserve\n";
    std::cout << ReliefVehicle::liveVehicles() << " registered vehicle objects\n";
    for (std::size_t index = 0; index < scenario.fleet.size(); ++index) {
        const auto& vehicle = *scenario.fleet[index];
        const auto& specs = vehicle.specs();
        std::cout << specs.id() << ". " << specs.name() << " | " << specs.grams() << " g | "
                  << specs.milliliters() << " mL | energy " << service.state().remainingEnergy[index]
                  << " (reserve " << specs.reserve() << ") | patient capacity "
                  << vehicle.lifeSupport().patientCapacity << " | GPS (" << vehicle.beacon().eastMeters
                  << ", " << vehicle.beacon().northMeters << ")\n";
    }
    for (const auto& route : scenario.routes) {
        std::cout << "Route " << route.id << " to site " << route.destination << " | "
                  << corridorName(route.corridor) << " | " << route.meters << " m | "
                  << (route.open ? "open" : "blocked") << '\n';
    }
}

void showPending(const DispatchService& service) {
    const auto pending = service.pendingInPriorityOrder();
    if (pending.empty()) std::cout << "No pending missions\n";
    for (const auto id : pending) {
        const auto& mission = service.state().missions.at(id - 1);
        std::cout << '#' << id << " | " << (mission.mode() == Mode::Triage ? "medical triage" : "volume")
                  << " | priority " << mission.priority() << " | agency " << mission.agency()
                  << " | site " << mission.destination() << '\n';
        printManifest(std::cout, mission.request());
    }
}

void showDeparture(const DispatchRecord& record) {
    const auto& log = record.transit;
    std::cout << "Mission #" << log.mission << " departed on vehicle " << log.vehicle
              << " via route " << log.route << " using " << log.energyUsed << " energy units\n";
    printManifest(std::cout, record.manifest);
}

void showHistory(const HubState& state) {
    if (state.departures.empty()) std::cout << "No departures recorded\n";
    for (const auto& record : state.departures) showDeparture(record);
    for (const auto& audit : state.overrides) {
        std::cout << "Priority audit #" << audit.mission << " | " << audit.previous << " -> "
                  << audit.updated << " | " << audit.reason << '\n';
    }
    std::cout << "Dispatched mass: " << std::fixed << std::setprecision(6)
              << DispatchService::dispatchedMetricTons(state) << " metric tons\n";
}

void submitMission(const Scenario& scenario, DispatchService& service) {
    for (const auto& agency : scenario.agencies) std::cout << agency.id << ". " << agency.name << '\n';
    const auto agency = readNumber("Agency ID: ");
    for (const auto& site : scenario.destinations) std::cout << site.id << ". " << site.name << '\n';
    const auto site = readNumber("Destination ID: ");
    const auto mode = static_cast<Mode>(readNumber("Mode (1 volume, 2 medical triage): "));
    const auto priority = readNumber("Priority (1-5): ");
    Manifest request;
    for (const auto supply : supplies) {
        const auto units = readNumber(std::string(ReliefCargo::lookup(supply).name()) + " quantity: ");
        if (units != 0) request.add({supply, units});
    }
    const auto id = service.submit(agency, site, mode, std::move(request), priority);
    std::cout << "Queued mission #" << id << '\n';
}

void runConsole(const Scenario& scenario, DispatchService& service) {
    while (true) {
        std::cout << "\nERL-HUB\n"
                  << "1 Depot stock       2 Fleet and routes   3 Restock\n"
                  << "4 Submit mission    5 Pending missions  6 Override priority\n"
                  << "7 Preview cargo     8 Dispatch          9 Audit history\n"
                  << "0 Exit\n";
        try {
            switch (readNumber("Choice: ")) {
                case 0: return;
                case 1: showStock(service.state().depot); break;
                case 2: showFleet(scenario, service); break;
                case 3: {
                    showStock(service.state().depot);
                    const auto id = static_cast<Supply>(readNumber("Supply ID: "));
                    service.restock({id, readNumber("Units to add: ")});
                    std::cout << "Stock saved\n";
                    break;
                }
                case 4: submitMission(scenario, service); break;
                case 5: showPending(service); break;
                case 6: {
                    const auto id = readNumber("Mission ID: ");
                    const auto priority = readNumber("New priority (1-5): ");
                    service.overridePriority(id, priority, readLine("Override reason: "));
                    std::cout << "Priority override saved\n";
                    break;
                }
                case 7: {
                    const auto mission = readNumber("Mission ID: ");
                    const auto result = service.preview(mission, readNumber("Vehicle ID: "));
                    std::cout << "Allocated\n";
                    printManifest(std::cout, result.allocated);
                    if (result.unfilled.size() != 0) {
                        std::cout << "Unfilled\n";
                        printManifest(std::cout, result.unfilled);
                    }
                    break;
                }
                case 8: {
                    const auto pending = service.pendingInPriorityOrder();
                    if (pending.empty()) {
                        std::cout << "No pending missions\n";
                        break;
                    }
                    auto mission = readNumber("Mission ID (0 selects highest priority): ");
                    if (mission == 0) mission = pending.front();
                    showDeparture(service.dispatch(mission, readNumber("Vehicle ID: ")));
                    break;
                }
                case 9: showHistory(service.state()); break;
                default: std::cout << "Unknown choice\n"; break;
            }
        } catch (const EndOfInput&) {
            return;
        } catch (const std::exception& error) {
            std::cerr << "Operation rejected: " << error.what() << '\n';
        }
    }
}

fs::path newDemoFolder(const fs::path& parent) {
    fs::create_directories(parent);
    const auto timestamp = std::chrono::system_clock::now().time_since_epoch().count();
    for (unsigned index = 0; index < 100; ++index) {
        auto path = parent / ("demo-" + std::to_string(timestamp) + "-" + std::to_string(index));
        if (fs::create_directory(path)) return path;
    }
    throw std::runtime_error("Unable to create a demo directory");
}

void runDemo(const Scenario& scenario, const fs::path& parent) {
    const auto folder = newDemoFolder(parent);
    Manifest rations;
    rations.add({Supply::Rations, 10});
    Manifest medicine;
    medicine.add({Supply::Medicine, 5});
    {
        SnapshotStore store(folder);
        DispatchService service(scenario, store, seedState(scenario));
        const auto routine = service.submit(2, 2, Mode::Volume, std::move(rations), 2);
        const auto urgent = service.submit(3, 1, Mode::Triage, std::move(medicine), 4);
        service.overridePriority(urgent, 5, "Field hospital reported an urgent stock shortage");
        showPending(service);
        try {
            service.dispatch(urgent, 1);
            throw std::logic_error("Demo expected the road dispatch to fail");
        } catch (const DamagedCorridorException& error) {
            std::cout << "Truck rejected: " << error.what() << '\n';
        }
        std::cout << "Medicine after rejected dispatch: " << service.state().depot.quantity(Supply::Medicine) << '\n';
        showDeparture(service.dispatch(urgent, 5));
        showDeparture(service.dispatch(routine, 1));
    }
    {
        SnapshotStore store(folder);
        DispatchService restarted(scenario, store, seedState(scenario));
        std::cout << "\nRestored from disk: " << (restarted.restored() ? "yes" : "no") << '\n';
        std::cout << "Medicine after restart: " << restarted.state().depot.quantity(Supply::Medicine) << '\n';
        showHistory(restarted.state());
    }
    std::cout << "Demo snapshots: " << folder.string() << '\n';
}
}  // namespace

int main(int argc, char* argv[]) {
    try {
        fs::path folder{"runtime"};
        bool demo = false;
        for (int index = 1; index < argc; ++index) {
            const std::string argument = argv[index];
            if (argument == "--demo") {
                demo = true;
            } else if (argument == "--data-dir" && index + 1 < argc) {
                folder = fs::u8path(argv[++index]);
            } else if (argument == "--help") {
                std::cout << "Usage: erl_hub [--demo] [--data-dir DIRECTORY]\n";
                return 0;
            } else {
                throw std::invalid_argument("Usage: erl_hub [--demo] [--data-dir DIRECTORY]");
            }
        }
        const auto scenario = makeScenario();
        if (demo) {
            runDemo(scenario, folder);
        } else {
            SnapshotStore store(folder);
            DispatchService service(scenario, store, seedState(scenario));
            if (service.recoveredOlderSnapshot()) {
                std::cout << "Recovered the latest valid snapshot after skipping unreadable generations\n";
            } else if (service.restored()) {
                std::cout << "Saved hub state restored\n";
            }
            runConsole(scenario, service);
        }
    } catch (const std::exception& error) {
        std::cerr << "ERL-HUB: " << error.what() << '\n';
        return 1;
    }
}
