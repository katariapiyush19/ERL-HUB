#include "relief/inventory.hpp"

#include <charconv>
#include <iomanip>
#include <istream>
#include <limits>
#include <ostream>
#include <stdexcept>
#include <string>
#include <utility>

namespace ReliefOps::Inventory {

const ReliefCargo& ReliefCargo::lookup(Supply id) {
    static const ReliefCargo catalog[] = {
        {Supply::Rations, "Ration kit", 1200, 2600},
        {Supply::Medicine, "Trauma medicine pack", 500, 1500},
        {Supply::Water, "Clean water tank", 20000, 22000},
        {Supply::Blankets, "Thermal blanket", 900, 6000}
    };
    for (const auto& cargo : catalog) {
        if (cargo.id() == id) return cargo;
    }
    throw std::invalid_argument("Unknown supply ID");
}

Manifest::Manifest(std::size_t capacity) : capacity_(capacity) {
    if (capacity > supplyCount) throw std::invalid_argument("Invalid manifest capacity");
    if (capacity != 0) lines_ = std::make_unique<ManifestLine[]>(capacity);
}

Manifest::Manifest(const Manifest& other) : Manifest(other.capacity_) {
    for (std::size_t index = 0; index < other.size_; ++index) lines_[index] = other.lines_[index];
    size_ = other.size_;
}

Manifest::Manifest(Manifest&& other) noexcept { swap(other); }
Manifest::~Manifest() = default;

Manifest& Manifest::operator=(Manifest other) noexcept {
    swap(other);
    return *this;
}

void Manifest::swap(Manifest& other) noexcept {
    lines_.swap(other.lines_);
    std::swap(size_, other.size_);
    std::swap(capacity_, other.capacity_);
}

void Manifest::add(ManifestLine line) {
    const auto& cargo = ReliefCargo::lookup(line.supply);
    if (line.quantity == 0) throw std::invalid_argument("Manifest quantity must be positive");
    for (std::size_t index = 0; index < size_; ++index) {
        if (ReliefCargo::lookup(lines_[index].supply) == cargo) {
            throw std::invalid_argument("Duplicate manifest supply");
        }
    }
    if (size_ == capacity_) throw std::length_error("Manifest is full");
    lines_[size_++] = line;
}

const ManifestLine& Manifest::at(std::size_t index) const {
    if (index >= size_) throw std::out_of_range("Invalid manifest row");
    return lines_[index];
}

std::uint32_t Manifest::quantity(Supply supply) const noexcept {
    for (std::size_t index = 0; index < size_; ++index) {
        if (lines_[index].supply == supply) return lines_[index].quantity;
    }
    return 0;
}

std::uint64_t Manifest::grams() const {
    std::uint64_t total = 0;
    for (std::size_t index = 0; index < size_; ++index) {
        const auto line = lines_[index];
        total += std::uint64_t{line.quantity} * ReliefCargo::lookup(line.supply).grams();
    }
    return total;
}

std::uint64_t Manifest::milliliters() const {
    std::uint64_t total = 0;
    for (std::size_t index = 0; index < size_; ++index) {
        const auto line = lines_[index];
        total += std::uint64_t{line.quantity} * ReliefCargo::lookup(line.supply).milliliters();
    }
    return total;
}

bool Manifest::operator==(const Manifest& other) const noexcept {
    if (size_ != other.size_) return false;
    for (std::size_t index = 0; index < size_; ++index) {
        const auto line = lines_[index];
        if (other.quantity(line.supply) != line.quantity) return false;
    }
    return true;
}

DistributionDepot::DistributionDepot() {
    for (const auto supply : supplies) stock_.emplace(supply, 0);
}

std::uint32_t DistributionDepot::quantity(Supply supply) const {
    return stock_.at(supply);
}

DistributionDepot& DistributionDepot::operator+=(ManifestLine line) {
    auto& current = stock_.at(line.supply);
    if (line.quantity == 0) throw std::invalid_argument("Restock quantity must be positive");
    if (line.quantity > std::numeric_limits<std::uint32_t>::max() - current) {
        throw std::overflow_error("Depot quantity exceeds its limit");
    }
    current += line.quantity;
    return *this;
}

DistributionDepot& DistributionDepot::operator-=(const Manifest& manifest) {
    for (std::size_t index = 0; index < manifest.size(); ++index) {
        const auto line = manifest.at(index);
        if (quantity(line.supply) < line.quantity) throw std::runtime_error("Insufficient depot stock");
    }
    for (std::size_t index = 0; index < manifest.size(); ++index) {
        const auto line = manifest.at(index);
        stock_.at(line.supply) -= line.quantity;
    }
    return *this;
}

std::ostream& operator<<(std::ostream& out, const Manifest& manifest) {
    out << std::to_string(manifest.size());
    for (std::size_t index = 0; index < manifest.size(); ++index) {
        const auto line = manifest.at(index);
        out << ' ' << std::to_string(static_cast<std::uint32_t>(line.supply))
            << ' ' << std::to_string(line.quantity);
    }
    return out;
}

namespace {
bool readUnsigned(std::istream& in, std::uint32_t& value) {
    std::string token;
    if (!(in >> token)) return false;
    const auto parsed = std::from_chars(token.data(), token.data() + token.size(), value);
    return parsed.ec == std::errc{} && parsed.ptr == token.data() + token.size();
}
}  // namespace

std::istream& operator>>(std::istream& in, Manifest& manifest) {
    std::uint32_t count{};
    if (!readUnsigned(in, count) || count > supplyCount) {
        in.setstate(std::ios::failbit);
        return in;
    }
    Manifest candidate;
    for (std::uint32_t index = 0; index < count; ++index) {
        std::uint32_t supply{}, quantity{};
        if (!readUnsigned(in, supply) || !readUnsigned(in, quantity)) {
            in.setstate(std::ios::failbit);
            return in;
        }
        try {
            candidate.add({static_cast<Supply>(supply), quantity});
        } catch (const std::invalid_argument&) {
            in.setstate(std::ios::failbit);
            return in;
        }
    }
    manifest.swap(candidate);
    return in;
}

std::ostream& manifestHeading(std::ostream& out) {
    const auto flags = out.flags();
    out << std::left << std::setw(26) << "Supply" << std::right << std::setw(10) << "Quantity" << '\n';
    out.flags(flags);
    return out;
}

void printManifest(std::ostream& out, const Manifest& manifest) {
    out << manifestHeading;
    const auto flags = out.flags();
    for (std::size_t index = 0; index < manifest.size(); ++index) {
        const auto line = manifest.at(index);
        out << std::left << std::setw(26) << ReliefCargo::lookup(line.supply).name()
            << std::right << std::setw(10) << line.quantity << '\n';
    }
    out.flags(flags);
}

}  // namespace ReliefOps::Inventory
