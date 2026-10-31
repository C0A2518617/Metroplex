include_guard(GLOBAL)

# UI boundary code has no renderer, platform host, font or simulation ownership.
# Both the product and headless tests use this exact implementation.
add_library(metroplex_ui_contracts STATIC engine/ui/web_message_contract.cpp)
target_include_directories(metroplex_ui_contracts PUBLIC "${PROJECT_SOURCE_DIR}")
target_compile_features(metroplex_ui_contracts PUBLIC cxx_std_20)

# Application policies and snapshot formatting are pure, separately compiled
# contracts shared by the desktop entry point and platform-free tests.
add_library(metroplex_app_contracts STATIC
    engine/app/launch_options.cpp
    engine/app/save_library_snapshot.cpp
    engine/app/photo_commands.cpp
    engine/app/snapshot_transport_cache.cpp)
target_include_directories(metroplex_app_contracts PUBLIC "${PROJECT_SOURCE_DIR}")
target_compile_features(metroplex_app_contracts PUBLIC cxx_std_20)
target_link_libraries(metroplex_app_contracts PUBLIC metroplex_ui_contracts)

if(NOT BUILD_TESTING)
    return()
endif()

function(metroplex_add_cpu_test name)
    add_executable(${name} ${ARGN})
    target_include_directories(${name} PRIVATE "${PROJECT_SOURCE_DIR}")
    target_compile_features(${name} PRIVATE cxx_std_20)
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES TIMEOUT 30 LABELS "cpu;regression")
endfunction()

metroplex_add_cpu_test(metroplex_snapshot_transport_cache_tests tests/snapshot_transport_cache_tests.cpp)
target_link_libraries(metroplex_snapshot_transport_cache_tests PRIVATE metroplex_app_contracts)

metroplex_add_cpu_test(metroplex_photo_commands_tests tests/photo_commands_tests.cpp)
target_link_libraries(metroplex_photo_commands_tests PRIVATE metroplex_app_contracts)
metroplex_add_cpu_test(metroplex_app_launch_options_tests tests/app_launch_options_tests.cpp)
target_link_libraries(metroplex_app_launch_options_tests PRIVATE metroplex_app_contracts)
metroplex_add_cpu_test(metroplex_save_library_snapshot_tests tests/save_library_snapshot_tests.cpp)
target_link_libraries(metroplex_save_library_snapshot_tests PRIVATE metroplex_app_contracts)

metroplex_add_cpu_test(metroplex_web_message_contract_tests tests/web_message_contract_tests.cpp)
target_link_libraries(metroplex_web_message_contract_tests PRIVATE metroplex_ui_contracts)
metroplex_add_cpu_test(metroplex_web_command_queue_tests tests/web_command_queue_tests.cpp)
target_link_libraries(metroplex_web_command_queue_tests PRIVATE metroplex_ui_contracts)
metroplex_add_cpu_test(metroplex_city_presentation_tests tests/city_presentation_tests.cpp)
metroplex_add_cpu_test(metroplex_overlay_pass_ranges_tests tests/overlay_pass_ranges_tests.cpp)
metroplex_add_cpu_test(metroplex_terrain_visualization_tests tests/terrain_visualization_tests.cpp)
metroplex_add_cpu_test(metroplex_empty_overlay_retention_tests tests/empty_overlay_retention_tests.cpp)
metroplex_add_cpu_test(metroplex_shared_mesh_cache_pinning_tests tests/shared_mesh_cache_pinning_tests.cpp)
metroplex_add_cpu_test(metroplex_bc7_image_tests tests/bc7_image_tests.cpp)
metroplex_add_cpu_test(metroplex_household_eligibility_tests
    tests/household_eligibility_tests.cpp engine/economy/household_resilience.cpp)
set_tests_properties(metroplex_household_eligibility_tests PROPERTIES
    TIMEOUT 10 LABELS "economy;household;cpu;regression")
metroplex_add_cpu_test(metroplex_weather_transition_tests tests/weather_transition_tests.cpp)
set_tests_properties(metroplex_weather_transition_tests PROPERTIES
    TIMEOUT 10 LABELS "environment;weather;cpu;regression")

find_package(Threads REQUIRED)
metroplex_add_cpu_test(metroplex_single_flight_cache_tests tests/single_flight_cache_tests.cpp)
target_link_libraries(metroplex_single_flight_cache_tests PRIVATE Threads::Threads)
metroplex_add_cpu_test(metroplex_profiling_cpu_probe tests/profiling_cpu_probe.cpp)
target_link_libraries(metroplex_profiling_cpu_probe PRIVATE metroplex_profiling Threads::Threads)
# Capture/export tools are optional developer tools. Never fetch/build the Tracy
# viewer or capture tools as a dependency of the product or its ordinary tests.
set(METROPLEX_TRACY_CAPTURE_EXECUTABLE "" CACHE FILEPATH "Official tracy-capture executable")
set(METROPLEX_TRACY_CSVEXPORT_EXECUTABLE "" CACHE FILEPATH "Official tracy-csvexport executable")
if(METROPLEX_ENABLE_TRACY AND METROPLEX_TRACY_CAPTURE_EXECUTABLE AND METROPLEX_TRACY_CSVEXPORT_EXECUTABLE)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    add_test(NAME metroplex_profiling_cpu_capture
        COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tests/profiling_cpu_capture.py"
            --probe $<TARGET_FILE:metroplex_profiling_cpu_probe>
            --capture "${METROPLEX_TRACY_CAPTURE_EXECUTABLE}"
            --csvexport "${METROPLEX_TRACY_CSVEXPORT_EXECUTABLE}"
            --output-dir "${CMAKE_CURRENT_BINARY_DIR}/profiling-capture")
    set_tests_properties(metroplex_profiling_cpu_capture PROPERTIES
        TIMEOUT 60 RUN_SERIAL TRUE LABELS "cpu;profiling;integration")
endif()

# Actual shared material rules and fixed-budget foliage generator.
metroplex_add_cpu_test(metroplex_terrain_review_tests tests/terrain_review_tests.cpp)
