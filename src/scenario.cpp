#include "relief/dispatch.hpp"

namespace ReliefOps::Logistics {

Scenario makeScenario() {
    Scenario scenario;
    scenario.agencies = {{1, "NDRF"}, {2, "Relief convoy team"}, {3, "Emergency medical team"}};
    scenario.destinations = {{1, "North field hospital"}, {2, "East relief camp"}};
    const GPSBeacon depot{0, 0};
    const GPSBeacon hospital{7000, 2000};
    const GPSBeacon camp{3000, 1000};
    const auto hospitalGrid = static_cast<std::uint32_t>(gridDistance(depot, hospital));
    const auto campGrid = static_cast<std::uint32_t>(gridDistance(depot, camp));
    scenario.routes = {
        {1, 1, Corridor::Road, hospitalGrid + 3000, false},
        {2, 1, Corridor::Air, hospitalGrid, true},
        {3, 1, Corridor::Water, hospitalGrid + 1000, true},
        {4, 2, Corridor::Road, campGrid + 2000, true},
        {5, 2, Corridor::Air, campGrid, true},
        {6, 2, Corridor::Water, campGrid + 3000, true}
    };
    scenario.fleet.push_back(std::make_unique<GroundConvoy>(
        TransportVehicle{1, "Heavy all-terrain truck", 3500000, 8000000, 220, 20},
        depot, EmergencyLifeSupportUnit{0}));
    scenario.fleet.push_back(std::make_unique<AerialTransport>(
        TransportVehicle{2, "Medical helicopter", 700000, 1800000, 200, 25},
        depot, EmergencyLifeSupportUnit{2}, 12));
    scenario.fleet.push_back(std::make_unique<AerialTransport>(
        TransportVehicle{3, "Search-and-rescue quadcopter", 3000, 9000, 60, 10},
        depot, EmergencyLifeSupportUnit{0}, 5));
    scenario.fleet.push_back(std::make_unique<AmphibiousCraft>(
        TransportVehicle{4, "Amphibious boat", 450000, 750000, 160, 15},
        depot, EmergencyLifeSupportUnit{0}));
    scenario.fleet.push_back(std::make_unique<AmphibiousMedicalUnit>(
        TransportVehicle{5, "Hybrid amphibious medical unit", 550000, 1000000, 160, 20},
        depot, EmergencyLifeSupportUnit{3}));
    return scenario;
}

HubState seedState(const Scenario& scenario) {
    using Inventory::Supply;
    HubState state;
    state.depot += {Supply::Rations, 30};
    state.depot += {Supply::Medicine, 20};
    state.depot += {Supply::Water, 12};
    state.depot += {Supply::Blankets, 25};
    for (const auto& vehicle : scenario.fleet) state.remainingEnergy.push_back(vehicle->specs().energyCapacity());
    return state;
}

}  // namespace ReliefOps::Logistics
