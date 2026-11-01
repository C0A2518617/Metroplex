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

include("${CMAKE_CURRENT_LIST_DIR}/MetroplexTestTimeouts.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/MetroplexTestRequirements.cmake")
