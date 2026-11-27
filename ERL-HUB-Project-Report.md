# ERL-HUB Project Report

**Post-Earthquake Multi-Agency Emergency Relief Logistics Hub**

Object-Oriented Programming Using C++ · CIC-211 · Option 2

Maharaja Agrasen Institute of Technology · Department of Computer Science and Engineering

**Student name and roll number** [Fill in]

**Second team member, if applicable** [Fill in]

**GitHub repository** [katariapiyush19/ERL-HUB](https://github.com/katariapiyush19/ERL-HUB)

## Abstract

ERL-HUB is a C++17 console simulation of a relief distribution hub after an earthquake. The hub receives supply requests from disaster-response agencies, ranks urgent medical missions, evaluates routes for the chosen vehicle, and records cargo departures. The simulation uses a fictional map and fleet to demonstrate encapsulation, operator overloading, runtime polymorphism, exception handling, and binary persistence from the CIC-211 syllabus.

## Project Scope

The scenario models one regional depot, two destination sites, and agency-tagged missions for NDRF, a relief convoy team, and an emergency medical team. The fleet consists of a heavy all-terrain truck, a medical helicopter, a search-and-rescue quadcopter, an amphibious boat, and a hybrid amphibious medical unit. The depot stocks ration kits, trauma medicine, clean water tanks, and thermal blankets. Each supply has a fixed per-unit mass in grams and volume in milliliters. Positions, distances, and vehicle consumption rates are simulated.

The console supports viewing stock and the fleet, restocking the depot, creating and ranking missions, dispatching a mission, viewing manifests and audit history, and restoring state on startup. The `--demo` option runs the evaluation scenario in its own state directory.

### Demonstration Scenario

Start with 20 trauma medicine packs and 30 ration kits. Queue a routine request for 10 ration kits and an urgent request for 5 medicine packs. Show the urgent request at the head of the queue and use the triage overload to build its proposed manifest. Attempt dispatch by truck over a blocked road and confirm that the depot still has 20 medicine packs. Evaluate an open water corridor through a hybrid vehicle's base pointer, dispatch the 5 packs, and print the manifest and audit entry. Restart the program and confirm that the depot has 15 medicine packs and the mission is recorded as dispatched. Use the volume overload on the routine ration-kit mission to demonstrate the second allocation path.

## System Design

A mission stores a sequential ID, requesting agency, destination, requested quantities, and priority. The ID also establishes arrival order. Each route stores its distance, corridor type, and condition. The service chooses the shortest compatible open corridor that preserves the selected vehicle's energy reserve and validates both payload limits before departure.

For volume allocation, add whole units in request order within stock, mass, and volume limits. For triage allocation, prioritize the medicine requested for the mission, using the same physical limits and reporting unfilled quantities. An override changes mission priority and records a reason while all dispatch validations still apply.

A dispatch stages the proposed manifest, depot deduction, energy usage, mission status, and audit records. Validate the staged state before committing it. Publish the binary snapshot, then adopt the staged state with a non-throwing swap or equivalent no-fail handoff. A failed validation or write leaves the mission pending and the live inventory unchanged. A restored dispatch ID prevents the same departure from deducting supplies a second time.

| Syllabus unit | Implementation and demonstration |
| --- | --- |
| I | Use `ReliefOps::Inventory` and `ReliefOps::Logistics`. Overload `allocateSupplies` on distinct `VolumeRequest` and `TriageRequest` types. Pass the depot by const reference for planning and pass the mission by mutable reference for an override. Stock operators return `DistributionDepot&`, and the private priority setter returns `Mission&`. Inline helpers handle distance and payload calculations. `IncidentCommander` has friend access to the mission's priority setter and returns an override audit. |
| II | Keep `ReliefCargo`, `DistributionDepot`, and `TransportVehicle` fields private. Use a capacity-based heap allocation in `Manifest`, a deep-copy constructor and assignment, and a destructor with RAII ownership. Use depot `+=` and `-=` for validated restocking and departure. Use cargo `==` for supply-ID identity and manifest `==` for matching cargo IDs and quantities independent of row order. Implement round-trip text `<<` and `>>` for manifests. A static counter tracks live vehicle objects. The service reports vehicles above their energy reserve and computes dispatched tonnage from the audited manifests. |
| III | Let `ReliefVehicle` be the abstract route-evaluation base and let it own a `TransportVehicle` value containing shared vehicle data. Derive `AerialTransport`, `GroundConvoy`, and `AmphibiousCraft`. Virtually inherit `ReliefVehicle` in the ground and amphibious branches so both can lead to one `AmphibiousMedicalUnit`. The hybrid initializes the virtual base and supplies its own route override. Compose `GPSBeacon` and `EmergencyLifeSupportUnit` as member objects. Own the fleet with `std::unique_ptr<ReliefVehicle>` and call virtual methods through `ReliefVehicle*`. Give the base a virtual destructor. |
| IV | Derive `CargoOverweightException`, `FuelDepletionException`, and `DamagedCorridorException` from `std::exception`, with `what() const noexcept`. Use `std::vector` for fleet and scenario records, and `std::unordered_map` for supply lookup. Implement the header-only `PriorityDispatchQueue<T, Compare>` and an urgent-medical functor ordering by severity and then arrival. Add a user-defined `manifestHeading` stream manipulator for tabular display. Use binary `std::fstream` for transit logs and manifest audits. |

### Manifest and Persistence

Use `std::unique_ptr<ManifestLine[]>` for the manifest buffer. A capacity constructor allocates the buffer at runtime. Copy construction allocates independent storage, and copy assignment can use copy-and-swap. Test independence by editing a copy and comparing it with the original. Reject duplicate cargo IDs during manifest insertion. For stream extraction, parse into a temporary manifest, set `failbit` on invalid input, and replace the destination only after validation.

One versioned binary snapshot stores depot stock, remaining fleet energy, mission requests, transit records, cargo manifests, and priority audits. Each departure record establishes that its mission was dispatched. The binary format uses explicit little-endian integers, bounded counts and strings, and a checksum. The dispatch queue and tonnage are derived from the restored records.

Write each snapshot to a temporary file in the target directory. Check the write, flush, and close before publishing it via a same-directory `std::filesystem::rename` to a new numbered snapshot file. Keep the previous snapshot. On startup, ignore temporary files and select the newest fully valid published generation. Exercise this with a truncated snapshot and a failed publish. Document the single-writer assumption and test rename behavior on the submission filesystem. The design targets atomic publication on the local filesystem. Power-loss durability would need filesystem-specific synchronization beyond standard C++ streams.

## File Architecture

```text
ERL-HUB/
  CMakeLists.txt
  README.md
  ERL-HUB-Project-Report.md
  include/relief/
    inventory.hpp
    vehicles.hpp
    dispatch.hpp
    snapshot.hpp
  src/
    inventory.cpp
    vehicles.cpp
    dispatch.cpp
    snapshot.cpp
    scenario.cpp
    main.cpp
  tests/
    hub_tests.cpp
  docs/
    LLD.md
```

Public interfaces live in `include/relief`, grouped by responsibility, and the implementations live in `src`. The console and test targets link the same core library. The [low-level design](docs/LLD.md) describes ownership, invariants, the dispatch transaction, and the binary format. The [README](README.md) documents the build and menu workflow.

## Implementation Sequence

1. **Build the inventory and manifest.** Configure CMake for strict C++17. Implement private cargo and stock fields, stock operators, dynamic manifest ownership, equality, and stream round trips. Finish when the tests prove that over-deduction leaves stock unchanged and modifying a copy leaves the original intact.
2. **Implement the fleet and corridor rules.** Add the abstract base, concrete vehicle types, hybrid, and component members. Verify through base pointers that a blocked road fails for the truck and that the hybrid can use a suitable open water corridor.
3. **Connect allocation and dispatch.** Implement both allocation overloads, the priority queue, the audited override, and the dispatch service. Verify equal-priority ordering, both weight and volume limits, the energy reserve, and exactly one stock deduction per dispatch. Apply deductions at departure.
4. **Add snapshot recovery and the console.** Build the binary codec and publication workflow. Connect the menu and `--demo`. Verify a round trip, restart recovery, corrupt-input handling, and a failed save with no partial dispatch.
5. **Collect evidence and prepare submission.** Run the project from a clean checkout, record the compiler and CTest output, and capture the demo. Replace the report placeholders with observed results. Push the tested code and documentation to GitHub, then prepare the ZIP described by the assignment.

The CMake build and test commands are:

```powershell
cmake -S . -B build
cmake --build build --config Debug
ctest --test-dir build -C Debug --output-on-failure
```

With a Visual Studio generator, run `./build/Debug/erl_hub.exe --demo`. Single-configuration generators commonly put the executable directly under `build/`.

## Verification and Results

The inventory, dispatch, and persistence suites passed on Windows with MinGW-w64 GCC 14.2.0, C++17, and warnings treated as errors. A separate CMake 4.5.1 build using the MinGW Makefiles generator also passed all three CTest cases.

An interactive smoke test ran two separate processes against the same data directory. The first restocked two medicine packs and dispatched five. The second restored 17 packs and the recorded departure on route 3.

| Test | Expected result | Observed result |
| --- | --- | --- |
| Restock, deduct, and attempt over-deduction | Valid operations update stock and rejection preserves it | Passed. The depot retained 20 medicine packs after over-deduction, then reached 15 after a valid deduction. |
| Copy, compare, and serialize a manifest | Independent storage and successful stream round trip | Passed. Duplicate, invalid, and truncated input preserved the destination manifest. |
| Submit volume and triage missions | Distinct allocation order, medical priority, and arrival tie-breaks | Passed. The demo displayed the medical mission first and recorded a priority override. |
| Attempt a blocked road and dispatch via the hybrid | Road rejection followed by an open water route | Passed. The hybrid used route 3 and 50 energy units. |
| Attempt excessive weight, volume, and energy use | Reject invalid departures and preserve state | Passed. The tests checked each rejection. |
| Dispatch, restart, and reopen records | Recover inventory, audits, and completed mission state | Passed. The demo restored 15 medicine packs, two departures, and 0.014500 metric tons. Duplicate departure was rejected in the persistence suite. |
| Truncate the latest generation and force publication failure | Fall back to valid data and preserve live state on a failed save | Passed. Recovery selected generation 2, and the next write used generation 4. |

**Demo screenshots** [Add screenshots if required for submission]

## Conclusion

The simulation demonstrates the four CIC-211 units in one dispatch workflow. Test runs covered inventory ownership, route polymorphism, safety checks on departure, and recovery after simulated write and file failures. Version 1 uses a fixed fictional scenario and a single writer per snapshot directory.

## AI Assistance Disclosure

**AI agent used** OpenAI Codex. Codex helped interpret the Option 2 requirements, design the class and persistence architecture, implement the C++ source and automated tests, run compiler and demo checks, and draft the project documentation. [Add the review and verification you personally perform before submission.]

## Reference

Maharaja Agrasen Institute of Technology, Department of Computer Science and Engineering. *Object-Oriented Programming Using C++ Project Assignment*, CIC-211, Option 2 and submission guidelines, pp. 1–3.
