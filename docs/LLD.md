# ERL-HUB Low-Level Design

ERL-HUB simulates one depot coordinating requests from three relief agencies. Vehicle and route definitions come from a fixed scenario. The application stores depot stock, mission requests, remaining vehicle energy, and audit history across sessions.

## Ownership and dependencies

`src/main.cpp` constructs a `Scenario`, a `SnapshotStore`, and a `DispatchService` in that order. The scenario owns the fleet through `std::unique_ptr<ReliefVehicle>`. The service borrows the scenario and repository and owns the current `HubState`. A state reference returned by `state()` is valid until the next successful mutation or service destruction. The CLI uses each reference within one read operation.

```mermaid
classDiagram
    ReliefVehicle <|-- AerialTransport
    ReliefVehicle <|-- GroundConvoy : virtual
    ReliefVehicle <|-- AmphibiousCraft : virtual
    GroundConvoy <|-- AmphibiousMedicalUnit
    AmphibiousCraft <|-- AmphibiousMedicalUnit
    ReliefVehicle *-- TransportVehicle
    ReliefVehicle *-- GPSBeacon
    ReliefVehicle *-- EmergencyLifeSupportUnit
    Scenario *-- ReliefVehicle
    DispatchService --> Scenario
    DispatchService --> SnapshotRepository
    SnapshotRepository <|.. SnapshotStore
    DispatchService *-- HubState
    HubState *-- DistributionDepot
    HubState *-- Mission
    HubState *-- DispatchRecord
    HubState *-- PriorityAudit
    DispatchRecord *-- TransitLog
    DispatchRecord *-- Manifest
    Mission *-- Manifest
    IncidentCommander ..> Mission : friendship
```

## Class contracts

| Type | State and invariants |
| --- | --- |
| `ReliefCargo` | Immutable catalog entry identified by supply ID. Each ID has a fixed mass and volume. |
| `Manifest` | Owns a heap buffer with up to four entries. Each entry has a unique known supply ID and a positive quantity. Copies own separate buffers. Equality compares quantities by ID. |
| `DistributionDepot` | Stores an unsigned quantity for each catalog supply. Restock validates overflow. Deduction validates all requested quantities before changing any entry. |
| `TransportVehicle` | Holds ID, name, payload limits, energy capacity, and reserve. Vehicle characteristics are shared by composition within `ReliefVehicle`. |
| `ReliefVehicle` | Abstract route evaluator with a virtual destructor. The five vehicle objects cover three corridor modes. The amphibious medical unit shares a single virtual base and supplies the final route override. |
| `Mission` | Stores the request, agency, destination, mode, and validated priority. Its sequential ID also records arrival order. A triage request includes medicine. |
| `IncidentCommander` | Has friend access to the private priority setter. A change returns an audit record with the previous value, new value, and reason. The dispatch service persists the audit and change together. |
| `PriorityDispatchQueue<T, Compare>` | Wraps the STL priority queue. For missions, triage comes first, higher severity comes next, and earlier arrival breaks ties. Temporary mission pointers stay scoped to one queue calculation. |
| `DispatchService` | Handles mission creation, preview, dispatch, restocking, and reprioritization. The existence of a departure record marks a mission as dispatched. Tonnage is derived from saved manifests and avoids double counting after restart. |

## Dispatch flow

Allocation always respects available stock and both payload limits. The volume overload processes manifest lines in their input order. The triage overload allocates medicine first. Both return the allocated and unfilled quantities. A dispatch rejects incomplete allocations so one departure always fulfills the whole mission.

```mermaid
sequenceDiagram
    actor Coordinator
    participant Service as DispatchService
    participant Vehicle as ReliefVehicle
    participant Store as SnapshotStore
    Coordinator->>Service: dispatch(missionId, vehicleId)
    Service->>Service: Check pending status and full cargo
    loop Candidate corridors for the destination
        Service->>Vehicle: evaluateRoute(route)
        Vehicle-->>Service: Energy cost or corridor rejection
    end
    Service->>Service: Select shortest feasible route and stage state
    Service->>Store: save(staged)
    Store->>Store: Write, flush, close, and rename snapshot
    Store-->>Service: Publication complete
    Service->>Service: Swap staged pointer into live state
    Service-->>Coordinator: Return confirmed departure
```

Among compatible routes with sufficient energy, the shortest wins and the route ID breaks distance ties. Route type, capacity, and fuel checks apply even after a commander override. Failures before snapshot publication leave stock, energy, and mission history unchanged. The CLI may dispatch the highest-priority mission or accept an explicit mission ID.

## Snapshot format and recovery

Snapshot version 1 uses little-endian unsigned 32-bit integers. Lists start with a record count. A manifest consists of its line count followed by supply ID and quantity pairs. The binary layout is:

1. `ERLH` magic, version, and four depot quantities in catalog order.
2. Fleet record count and remaining energy values in scenario fleet order.
3. Mission count and records containing ID, agency, destination, mode, priority, and requested manifest.
4. Departure count and records containing mission, vehicle, route, energy used, and the audited manifest.
5. Override count and records containing mission, previous priority, updated priority, reason length, and reason bytes.
6. A 32-bit FNV-1a checksum over the preceding bytes for accidental corruption detection.

The store writes `snapshot.pending` in the state directory and renames it to an unused numbered generation after the stream closes successfully. Startup reads generations newest first. It ignores staging files, checks record limits and the checksum, and validates mission references, manifest identity, energy accounting, and the override trail. If all published generations are invalid, startup reports an error. If an older generation is restored, the CLI reports that outcome and the next save uses a fresh generation number.

One process should write to a given state directory. Full generations are retained for recovery, so disk usage grows with each mutation. The design assumes local filesystem rename semantics and standard buffered file I/O. The scenario and its energy rules are fixed for a version 1 database. Route changes, fleet recharging, and real-world routing are outside the simulation.

## CIC-211 traceability

| Unit | Implementation |
| --- | --- |
| I | `Inventory` and `Logistics` namespaces, `allocateSupplies` overloads, reference arguments and returns, inline geometry and payload utilities, and `IncidentCommander` friendship |
| II | Private cargo, depot, and transport fields. Dynamic manifest constructor, deep copy and destructor. Required stock, equality, and stream operators. A static live-vehicle counter and static dispatched-tonnage calculation. |
| III | Virtual diamond, GPS and life-support composition, route evaluation through base pointers, and virtual destruction through `unique_ptr` |
| IV | Custom exceptions derived through `std::runtime_error`, a binary snapshot repository, the generic priority queue, STL containers, a priority functor, and the `manifestHeading` manipulator |
