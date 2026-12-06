cmake_minimum_required(VERSION 3.28)

project(postgres_profiler
    VERSION 0.1.0
    LANGUAGES CXX
)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Pomiary wydajności mają sens tylko na zoptymalizowanym kodzie.
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Typ budowania" FORCE)
endif()

execute_process(
    COMMAND git describe --always --dirty
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    OUTPUT_VARIABLE PROFILER_GIT_REVISION
    OUTPUT_STRIP_TRAILING_WHITESPACE
    ERROR_QUIET
)

option(PROFILER_BUILD_TESTS "Buduj testy jednostkowe" ON)
set(PROFILER_SANITIZER "" CACHE STRING "Sanitizer: address, thread, undefined lub puste")

# libpqxx z pakietu systemowego (7.8) jest zbudowana w C++17, a jej nagłówki w trybie C++20
# oczekują innego ABI (std::source_location), więc biblioteka jest budowana razem z projektem.
include(FetchContent)
set(SKIP_BUILD_TEST ON CACHE BOOL "" FORCE)
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
FetchContent_Declare(libpqxx
    GIT_REPOSITORY https://github.com/jtv/libpqxx.git
    GIT_TAG 7.10.5
    GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(libpqxx)

set(FTXUI_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(FTXUI_BUILD_DOCS OFF CACHE BOOL "" FORCE)
set(FTXUI_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(FTXUI_ENABLE_INSTALL OFF CACHE BOOL "" FORCE)
FetchContent_Declare(ftxui
    GIT_REPOSITORY https://github.com/ArthurSonzogni/FTXUI.git
    GIT_TAG v6.1.9
    GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(ftxui)

find_package(nlohmann_json CONFIG REQUIRED)
find_package(Threads REQUIRED)
find_package(ZLIB REQUIRED)

add_library(profiler_core STATIC
    src/catalog/database_def.cpp
    src/app/campaign.cpp
    src/app/draft.cpp
    src/app/plans.cpp
    src/config/config.cpp
    src/config/presets.cpp
    src/workload/session.cpp
    src/workload/dataset_loader.cpp
    src/experiment/environment.cpp
    src/experiment/run_parameters.cpp
    src/experiment/runner.cpp
    src/experiment/summary.cpp
    src/monitor/docker.cpp
    src/monitor/http.cpp
    src/monitor/sampler.cpp
    src/experiment/csv_writer.cpp
    src/experiment/run_writer.cpp
    src/util/log.cpp
    src/util/process.cpp
    src/version.cpp
    src/workload/operations.cpp
    src/workload/runner.cpp
)

# Nagłówki libpqxx wywołują w trybie Release fałszywe -Wmaybe-uninitialized (GCC 13).
target_compile_options(profiler_core PUBLIC -Wno-maybe-uninitialized)
target_include_directories(profiler_core PUBLIC src)
if(PROFILER_GIT_REVISION)
    target_compile_definitions(profiler_core PRIVATE PROFILER_GIT_REVISION="${PROFILER_GIT_REVISION}")
endif()

target_link_libraries(profiler_core
    PUBLIC
        pqxx
        nlohmann_json::nlohmann_json
        Threads::Threads
        ZLIB::ZLIB
)

add_library(profiler_tui STATIC
    src/tui/app.cpp
    src/tui/context.cpp
    src/tui/view_editor.cpp
    src/tui/view_menu.cpp
    src/tui/view_overhead.cpp
    src/tui/view_results.cpp
    src/tui/view_run.cpp
)
target_link_libraries(profiler_tui PUBLIC profiler_core ftxui::component ftxui::dom ftxui::screen)

add_executable(profiler src/main.cpp)
target_link_libraries(profiler PRIVATE profiler_tui)

foreach(target profiler_core profiler_tui profiler)
    target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
    if(PROFILER_SANITIZER)
        target_compile_options(${target} PUBLIC -fsanitize=${PROFILER_SANITIZER} -fno-omit-frame-pointer)
        target_link_options(${target} PUBLIC -fsanitize=${PROFILER_SANITIZER})
    endif()
endforeach()

if(PROFILER_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
