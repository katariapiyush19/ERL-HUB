# ERL-HUB

ERL-HUB is a C++17 console simulation of an emergency relief depot. It ranks agency requests, checks vehicle capacity and corridor conditions, and records confirmed departures in recoverable binary snapshots.

## Build and run

Use a C++17 compiler with `std::filesystem` support and CMake 3.16 or newer.

```powershell
cmake -S . -B build
cmake --build build --config Debug
ctest --test-dir build -C Debug --output-on-failure
./build/Debug/erl_hub.exe --demo
```

The example uses a Visual Studio generator. With a single-configuration Windows generator, run `./build/erl_hub.exe --demo`. On Linux or macOS the executable is normally `./build/erl_hub`.

With a modern MinGW-w64 compiler on the path, you can build and test directly in PowerShell.

```powershell
New-Item -ItemType Directory -Force build | Out-Null
$core = @('src/inventory.cpp', 'src/vehicles.cpp', 'src/dispatch.cpp',
          'src/snapshot.cpp', 'src/scenario.cpp')
g++ -std=c++17 -Wall -Wextra -Wpedantic -Iinclude -static @core src/main.cpp -o build/erl_hub.exe
g++ -std=c++17 -Wall -Wextra -Wpedantic -Iinclude -static @core tests/hub_tests.cpp -o build/erl_hub_tests.exe
./build/erl_hub_tests.exe
./build/erl_hub.exe --demo
```

## Console workflow

1. Start the executable without `--demo` for the interactive menu. The default state directory is `runtime/`. Use `--data-dir DIRECTORY` to select a different directory.
2. View the depot, fleet, and corridor IDs. Submit a mission using an agency, destination, allocation mode, priority, and quantities.
3. View the priority queue or preview a load for a vehicle. Preview can show a partial allocation. Departure requires the full request.
4. Dispatch a selected mission or enter mission ID `0` to select the highest-priority pending request. The dispatch records the vehicle, selected route, cargo, and energy used.
5. View the departure history and priority overrides. Restart with the same state directory to restore saved data.

The demo creates an isolated directory, attempts a truck dispatch over a blocked corridor, completes the medicine mission by water and the ration mission by road, then reloads both departures from disk. It prints the directory so you can inspect the generated snapshots.

## Project files

| Path | Responsibility |
| --- | --- |
| `include/relief/inventory.hpp`, `src/inventory.cpp` | Cargo catalog, depot, dynamically allocated manifests, stream operators, and tabular output |
| `include/relief/vehicles.hpp`, `src/vehicles.cpp` | Transport specifications, vehicle hierarchy, components, and route evaluation |
| `include/relief/dispatch.hpp`, `src/dispatch.cpp` | Mission API, allocator overloads, priority queue, transaction orchestration, and analytics |
| `include/relief/snapshot.hpp`, `src/snapshot.cpp` | Repository interface, versioned binary encoding, validation, and recovery |
| `src/scenario.cpp` | Seed fleet, agencies, routes, and starting stock |
| `src/main.cpp` | Interactive console and repeatable demo |
| `tests/hub_tests.cpp` | Inventory, dispatch, and persistence suites |
| [Low-level design](docs/LLD.md) | Class relationships, invariants, dispatch sequence, and storage format |
| [Project report](ERL-HUB-Project-Report.md) | Assignment coverage, results, and OpenAI Codex disclosure |
