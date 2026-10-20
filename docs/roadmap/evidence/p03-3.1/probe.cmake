# Include only from the parent's isolated CMake overlay after metroplex_engine exists.
# This file does not configure or run anything by itself and is not a repo candidate.
add_executable(metroplex_p03_audit_probe "${CMAKE_CURRENT_LIST_DIR}/probe.cpp")
target_link_libraries(metroplex_p03_audit_probe PRIVATE metroplex_engine)
target_compile_features(metroplex_p03_audit_probe PRIVATE cxx_std_20)
if(BUILD_TESTING)
    add_test(NAME metroplex_p03_audit_probe COMMAND metroplex_p03_audit_probe)
    set_tests_properties(metroplex_p03_audit_probe PROPERTIES TIMEOUT 120 LABELS "diagnostic;cpu;props" RUN_SERIAL TRUE)
endif()
