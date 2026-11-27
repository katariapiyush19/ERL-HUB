cmake_minimum_required(VERSION 3.16)
project(ERLHub LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(relief_core
    src/inventory.cpp
    src/vehicles.cpp
    src/dispatch.cpp
    src/snapshot.cpp
    src/scenario.cpp
)
target_include_directories(relief_core PUBLIC include)
if(MSVC)
    target_compile_options(relief_core PRIVATE /W4 /permissive-)
else()
    target_compile_options(relief_core PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_executable(erl_hub src/main.cpp)
target_link_libraries(erl_hub PRIVATE relief_core)

include(CTest)
if(BUILD_TESTING)
    add_executable(erl_hub_tests tests/hub_tests.cpp)
    target_link_libraries(erl_hub_tests PRIVATE relief_core)
    add_test(NAME inventory COMMAND erl_hub_tests inventory)
    add_test(NAME dispatch COMMAND erl_hub_tests dispatch)
    add_test(NAME persistence COMMAND erl_hub_tests persistence)
endif()
