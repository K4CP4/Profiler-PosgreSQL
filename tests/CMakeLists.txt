find_package(GTest REQUIRED)
include(GoogleTest)

add_executable(unit_tests
    unit/catalog_test.cpp
    unit/config_test.cpp
    unit/draft_test.cpp
    unit/experiment_test.cpp
    unit/monitor_test.cpp
    unit/process_test.cpp
    unit/run_parameters_test.cpp
    unit/session_test.cpp
    unit/tui_test.cpp
    unit/version_test.cpp
    unit/workload_test.cpp
)

target_link_libraries(unit_tests PRIVATE profiler_tui GTest::gtest_main)
target_compile_definitions(unit_tests PRIVATE PROFILER_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
gtest_discover_tests(unit_tests DISCOVERY_MODE PRE_TEST)

add_executable(integration_tests
    integration/campaign_test.cpp
    integration/databases_test.cpp
    integration/experiment_test.cpp
    integration/monitor_test.cpp
    integration/session_test.cpp
    integration/stress_test.cpp
)

target_link_libraries(integration_tests PRIVATE profiler_core GTest::gtest_main)
target_include_directories(integration_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(integration_tests PRIVATE PROFILER_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
gtest_discover_tests(integration_tests PROPERTIES LABELS integration DISCOVERY_MODE PRE_TEST)
