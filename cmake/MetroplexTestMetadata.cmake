include_guard(GLOBAL)

if(NOT BUILD_TESTING)
    return()
endif()

# Reviewed implementations, not an inference from a missing graphics label:
# diagnostics exercises finite in-memory vertex/configuration contracts;
# new-world creation exercises request validation and the admission state machine;
# procurement uses bounded component fixtures and in-memory save encoding.
# Preserve existing limits and all domain/scheduling labels (including startup).
foreach(test_name IN ITEMS
    metroplex_actor_geometry_diagnostics_tests
    metroplex_new_world_creation_tests
    metroplex_private_development_ledger_tests
    metroplex_private_procurement_bootstrap_tests
    metroplex_construction_goods_supply_tests
    metroplex_private_development_surplus_tests
    metroplex_private_procurement_save_tests)
    if(TEST "${test_name}")
        set_property(TEST "${test_name}" APPEND PROPERTY LABELS cpu)
    endif()
endforeach()

# Synthetic mesh faults/temporary diagnostic files need Python and a writable
# temporary directory, not a renderer. The same test also runs a 10,000-call
# patrol benchmark; keep it out of the fast planner despite its existing 30s cap.
if(TEST metroplex_actor_geometry_monitor_tests)
    set_property(TEST metroplex_actor_geometry_monitor_tests APPEND PROPERTY
        LABELS cpu performance)
endif()

include("${CMAKE_CURRENT_LIST_DIR}/MetroplexTestTimeouts.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/MetroplexTestRequirements.cmake")

# A review aid for this directory's registrations, not a test selector or an
# acceptance result. Unknown tests remain unknown; graphics alone proves neither
# CPU nor GPU execution. Full CTest still includes every registered test.
get_property(metadata_tests DIRECTORY PROPERTY TESTS)
list(SORT metadata_tests)
set(metadata_report "Metroplex root-directory CTest metadata audit\n")
string(APPEND metadata_report
    "Review metadata only; no tests executed and no acceptance implied.\n"
    "CPU classification is explicit. Scheduling labels do not prove GPU requirements.\n"
    "Inspect CTest JSON for commands, fixtures, working directories and environment.\n\n")
set(metadata_unclassified 0)
set(metadata_unreviewed 0)
foreach(test_name IN LISTS metadata_tests)
    get_property(test_labels TEST "${test_name}" PROPERTY LABELS)
    get_property(test_timeout TEST "${test_name}" PROPERTY TIMEOUT)
    if("cpu" IN_LIST test_labels AND
       ("dx12" IN_LIST test_labels OR "gpu" IN_LIST test_labels))
        set(test_class mixed-explicit)
    elseif("cpu" IN_LIST test_labels)
        set(test_class cpu)
    elseif("dx12" IN_LIST test_labels OR "gpu" IN_LIST test_labels)
        set(test_class explicit-gpu)
    elseif("desktop" IN_LIST test_labels)
        set(test_class desktop)
    elseif("long" IN_LIST test_labels OR "performance" IN_LIST test_labels OR
           "fresh-process" IN_LIST test_labels OR "startup" IN_LIST test_labels OR
           "city" IN_LIST test_labels OR "e2e" IN_LIST test_labels)
        set(test_class scheduling-only)
    else()
        set(test_class unclassified)
        math(EXPR metadata_unclassified "${metadata_unclassified} + 1")
    endif()
    if(test_class STREQUAL "unclassified" OR test_class STREQUAL "scheduling-only")
        math(EXPR metadata_unreviewed "${metadata_unreviewed} + 1")
    endif()
    set(timeout_note "${test_timeout}")
    if(NOT test_timeout)
        set(timeout_note "unset-or-unbounded")
    endif()
    string(APPEND metadata_report
        "${test_class}\t${test_name}\ttimeout=${timeout_note}\tlabels=${test_labels}\n")
endforeach()
list(LENGTH metadata_tests metadata_count)
string(APPEND metadata_report
    "\nregistered=${metadata_count}\nunclassified=${metadata_unclassified}\n")
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/metroplex-test-metadata.txt" "${metadata_report}")
if(PROJECT_NAME STREQUAL "Metroplex" AND metadata_unreviewed GREATER 0)
    message(FATAL_ERROR "Review new CTest execution requirements in MetroplexTestRequirements.cmake: ${metadata_unreviewed} unclassified tests")
endif()
message(STATUS "CTest metadata audit: ${metadata_count} root tests, ${metadata_unclassified} unclassified; ${CMAKE_CURRENT_BINARY_DIR}/metroplex-test-metadata.txt")
