#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>

namespace ReliefOps::Logistics {

using Id = std::uint32_t;
enum class Corridor { Road, Air, Water };

struct GPSBeacon {
    std::int32_t eastMeters{};
    std::int32_t northMeters{};
};

struct EmergencyLifeSupportUnit {
    std::uint32_t patientCapacity{};
};

inline std::uint64_t gridDistance(const GPSBeacon& origin, const GPSBeacon& destination) noexcept {
    const auto east = std::int64_t{destination.eastMeters} - origin.eastMeters;
    const auto north = std::int64_t{destination.northMeters} - origin.northMeters;
    return static_cast<std::uint64_t>((east < 0 ? -east : east) + (north < 0 ? -north : north));
}

inline bool fitsPayload(std::uint64_t amount, std::uint64_t capacity) noexcept {
    return amount <= capacity;
}

struct Route {
    Id id;
    Id destination;
    Corridor corridor;
    std::uint32_t meters;
    bool open;
};

class CargoOverweightException : public std::runtime_error {
public:
    CargoOverweightException() : std::runtime_error("Cargo exceeds vehicle weight capacity") {}
};

class FuelDepletionException : public std::runtime_error {
public:
    FuelDepletionException() : std::runtime_error("Trip would exceed available energy and reserve") {}
};

class DamagedCorridorException : public std::runtime_error {
public:
    DamagedCorridorException() : std::runtime_error("No compatible open corridor for this vehicle") {}
};

class TransportVehicle {
public:
    TransportVehicle(Id id, std::string name, std::uint32_t grams, std::uint32_t milliliters,
                     std::uint32_t energyCapacity, std::uint32_t reserve);
    Id id() const noexcept { return id_; }
    const std::string& name() const noexcept { return name_; }
    std::uint32_t grams() const noexcept { return grams_; }
    std::uint32_t milliliters() const noexcept { return milliliters_; }
    std::uint32_t energyCapacity() const noexcept { return energyCapacity_; }
    std::uint32_t reserve() const noexcept { return reserve_; }

private:
    Id id_;
    std::string name_;
    std::uint32_t grams_;
    std::uint32_t milliliters_;
    std::uint32_t energyCapacity_;
    std::uint32_t reserve_;
};

class ReliefVehicle {
public:
    ReliefVehicle(TransportVehicle specs, GPSBeacon beacon, EmergencyLifeSupportUnit lifeSupport);
    ReliefVehicle(const ReliefVehicle&) = delete;
    ReliefVehicle& operator=(const ReliefVehicle&) = delete;
    virtual ~ReliefVehicle();
    virtual std::uint64_t evaluateRoute(const Route& route) const = 0;
    const TransportVehicle& specs() const noexcept { return specs_; }
    const GPSBeacon& beacon() const noexcept { return beacon_; }
    const EmergencyLifeSupportUnit& lifeSupport() const noexcept { return lifeSupport_; }
    static std::size_t liveVehicles() noexcept;

protected:
    static std::uint64_t energyFor(const Route& route, Corridor supported, std::uint32_t unitsPerKm);

private:
    TransportVehicle specs_;
    GPSBeacon beacon_;
    EmergencyLifeSupportUnit lifeSupport_;
    static std::atomic<std::size_t> liveVehicles_;
};

class AerialTransport : public ReliefVehicle {
public:
    AerialTransport(TransportVehicle specs, GPSBeacon beacon, EmergencyLifeSupportUnit lifeSupport,
                    std::uint32_t unitsPerKm);
    std::uint64_t evaluateRoute(const Route& route) const override;

private:
    std::uint32_t unitsPerKm_;
};

class GroundConvoy : public virtual ReliefVehicle {
public:
    using ReliefVehicle::ReliefVehicle;
    std::uint64_t evaluateRoute(const Route& route) const override;
};

class AmphibiousCraft : public virtual ReliefVehicle {
public:
    using ReliefVehicle::ReliefVehicle;
    std::uint64_t evaluateRoute(const Route& route) const override;
};

class AmphibiousMedicalUnit final : public GroundConvoy, public AmphibiousCraft {
public:
    AmphibiousMedicalUnit(TransportVehicle specs, GPSBeacon beacon, EmergencyLifeSupportUnit lifeSupport);
    std::uint64_t evaluateRoute(const Route& route) const override;
};

}  // namespace ReliefOps::Logistics
