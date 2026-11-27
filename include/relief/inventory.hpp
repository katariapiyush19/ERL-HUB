#pragma once

#include <cstddef>
#include <cstdint>
#include <iosfwd>
#include <memory>
#include <string_view>
#include <unordered_map>

namespace ReliefOps::Inventory {

enum class Supply : std::uint32_t { Rations = 1, Medicine, Water, Blankets };
inline constexpr Supply supplies[] = {Supply::Rations, Supply::Medicine, Supply::Water, Supply::Blankets};
inline constexpr std::size_t supplyCount = 4;

class ReliefCargo {
public:
    static const ReliefCargo& lookup(Supply id);
    Supply id() const noexcept { return id_; }
    std::string_view name() const noexcept { return name_; }
    std::uint32_t grams() const noexcept { return grams_; }
    std::uint32_t milliliters() const noexcept { return milliliters_; }
    bool operator==(const ReliefCargo& other) const noexcept { return id_ == other.id_; }

private:
    ReliefCargo(Supply id, std::string_view name, std::uint32_t grams, std::uint32_t milliliters)
        : id_(id), name_(name), grams_(grams), milliliters_(milliliters) {}
    Supply id_;
    std::string_view name_;
    std::uint32_t grams_;
    std::uint32_t milliliters_;
};

struct ManifestLine {
    Supply supply{};
    std::uint32_t quantity{};
};

class Manifest {
public:
    explicit Manifest(std::size_t capacity = supplyCount);
    Manifest(const Manifest& other);
    Manifest(Manifest&& other) noexcept;
    Manifest& operator=(Manifest other) noexcept;
    ~Manifest();
    void swap(Manifest& other) noexcept;
    void add(ManifestLine line);
    const ManifestLine& at(std::size_t index) const;
    std::size_t size() const noexcept { return size_; }
    std::uint32_t quantity(Supply supply) const noexcept;
    std::uint64_t grams() const;
    std::uint64_t milliliters() const;
    bool operator==(const Manifest& other) const noexcept;

private:
    std::unique_ptr<ManifestLine[]> lines_;
    std::size_t size_{};
    std::size_t capacity_{};
};

class DistributionDepot {
public:
    DistributionDepot();
    std::uint32_t quantity(Supply supply) const;
    DistributionDepot& operator+=(ManifestLine line);
    DistributionDepot& operator-=(const Manifest& manifest);

private:
    std::unordered_map<Supply, std::uint32_t> stock_;
};

std::ostream& operator<<(std::ostream& out, const Manifest& manifest);
std::istream& operator>>(std::istream& in, Manifest& manifest);
std::ostream& manifestHeading(std::ostream& out);
void printManifest(std::ostream& out, const Manifest& manifest);

}  // namespace ReliefOps::Inventory
