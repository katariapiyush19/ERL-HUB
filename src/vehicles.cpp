#include "relief/vehicles.hpp"

#include <utility>

namespace ReliefOps::Logistics {

TransportVehicle::TransportVehicle(Id id, std::string name, std::uint32_t grams,
                                   std::uint32_t milliliters, std::uint32_t energyCapacity,
                                   std::uint32_t reserve)
    : id_(id), name_(std::move(name)), grams_(grams), milliliters_(milliliters),
      energyCapacity_(energyCapacity), reserve_(reserve) {
    if (id == 0 || name_.empty() || grams == 0 || milliliters == 0 || energyCapacity <= reserve) {
        throw std::invalid_argument("Invalid vehicle specifications");
    }
}

std::atomic<std::size_t> ReliefVehicle::liveVehicles_{0};

ReliefVehicle::ReliefVehicle(TransportVehicle specs, GPSBeacon beacon, EmergencyLifeSupportUnit lifeSupport)
    : specs_(std::move(specs)), beacon_(beacon), lifeSupport_(lifeSupport) {
    ++liveVehicles_;
}

ReliefVehicle::~ReliefVehicle() { --liveVehicles_; }

std::size_t ReliefVehicle::liveVehicles() noexcept { return liveVehicles_.load(); }

std::uint64_t ReliefVehicle::energyFor(const Route& route, Corridor supported, std::uint32_t unitsPerKm) {
    if (!route.open || route.corridor != supported) throw DamagedCorridorException{};
    const auto meterUnits = std::uint64_t{route.meters} * unitsPerKm;
    return meterUnits / 1000 + (meterUnits % 1000 != 0);
}

AerialTransport::AerialTransport(TransportVehicle specs, GPSBeacon beacon,
                                 EmergencyLifeSupportUnit lifeSupport, std::uint32_t unitsPerKm)
    : ReliefVehicle(std::move(specs), beacon, lifeSupport), unitsPerKm_(unitsPerKm) {
    if (unitsPerKm == 0) throw std::invalid_argument("Energy rate must be positive");
}

std::uint64_t AerialTransport::evaluateRoute(const Route& route) const {
    return energyFor(route, Corridor::Air, unitsPerKm_);
}

std::uint64_t GroundConvoy::evaluateRoute(const Route& route) const {
    return energyFor(route, Corridor::Road, 3);
}

std::uint64_t AmphibiousCraft::evaluateRoute(const Route& route) const {
    return energyFor(route, Corridor::Water, 5);
}

AmphibiousMedicalUnit::AmphibiousMedicalUnit(TransportVehicle specs, GPSBeacon beacon,
                                           EmergencyLifeSupportUnit lifeSupport)
    : ReliefVehicle(std::move(specs), beacon, lifeSupport),
      GroundConvoy(this->specs(), beacon, lifeSupport),
      AmphibiousCraft(this->specs(), beacon, lifeSupport) {}

std::uint64_t AmphibiousMedicalUnit::evaluateRoute(const Route& route) const {
    if (route.corridor == Corridor::Road) return GroundConvoy::evaluateRoute(route);
    return AmphibiousCraft::evaluateRoute(route);
}

}  // namespace ReliefOps::Logistics
