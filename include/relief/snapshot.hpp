#pragma once

#include "relief/dispatch.hpp"

#include <filesystem>
#include <functional>
#include <optional>
#include <stdexcept>

namespace ReliefOps::Logistics {

class SnapshotFormatError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

struct SnapshotLoad {
    std::optional<HubState> state;
    bool recoveredOlder{};
};

class SnapshotRepository {
public:
    virtual ~SnapshotRepository() = default;
    virtual SnapshotLoad load(const std::function<void(const HubState&)>& validate) const = 0;
    virtual void save(const HubState& state) = 0;
};

class SnapshotStore final : public SnapshotRepository {
public:
    explicit SnapshotStore(std::filesystem::path folder);
    SnapshotLoad load(const std::function<void(const HubState&)>& validate) const override;
    void save(const HubState& state) override;

private:
    std::filesystem::path folder_;
};

}  // namespace ReliefOps::Logistics
