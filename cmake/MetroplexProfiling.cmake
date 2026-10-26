include_guard(GLOBAL)

# Consumers link this interface PUBLIC so all instrumented translation units
# use the same Tracy configuration and the final executable links the client.
add_library(metroplex_profiling INTERFACE)

if(NOT METROPLEX_ENABLE_TRACY)
    return()
endif()

include(FetchContent)

function(metroplex_add_tracy_client)
    # Keep dependency options local to this function. The upstream CMake 3.13
    # policy honors these normal variables without changing user cache values.
    set(TRACY_ENABLE ON)
    set(TRACY_STATIC ON)
    set(TRACY_Fortran OFF)
    set(CMAKE_DISABLE_FIND_PACKAGE_rocprofiler-sdk TRUE)
    set(TRACY_ON_DEMAND ON)
    set(TRACY_ONLY_LOCALHOST ON)
    set(TRACY_NO_BROADCAST ON)
    set(TRACY_NO_CALLSTACK ON)
    set(TRACY_NO_SAMPLING ON)
    set(TRACY_NO_SYSTEM_TRACING ON)
    set(TRACY_NO_CONTEXT_SWITCH ON)
    set(TRACY_NO_VSYNC_CAPTURE ON)
    set(TRACY_NO_FRAME_IMAGE ON)
    set(TRACY_NO_CRASH_HANDLER ON)
    FetchContent_Declare(metroplex_tracy
        URL https://codeload.github.com/wolfpld/tracy/tar.gz/refs/tags/v0.14.1
        URL_HASH SHA256=bf4af567e9c7524d07f3caa745fad02fb33bd5694f11910750382d1efbb251c1
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    )
    FetchContent_MakeAvailable(metroplex_tracy)

    # Do not apply Metroplex's first-party warning policy to the vendor client.
    get_target_property(tracy_compile_options TracyClient COMPILE_OPTIONS)
    if(tracy_compile_options)
        list(REMOVE_ITEM tracy_compile_options
            /W4 /WX -Wall -Wextra -Wpedantic -Wconversion -Wshadow)
        set_property(TARGET TracyClient PROPERTY COMPILE_OPTIONS "${tracy_compile_options}")
    endif()
    configure_file("${metroplex_tracy_SOURCE_DIR}/LICENSE"
        "${CMAKE_BINARY_DIR}/tracy-LICENSE.txt" COPYONLY)
endfunction()

metroplex_add_tracy_client()
target_link_libraries(metroplex_profiling INTERFACE Tracy::TracyClient)
target_compile_definitions(metroplex_profiling INTERFACE METROPLEX_TRACY_AVAILABLE=1)
message(STATUS "Tracy CPU profiling: v0.14.1, on demand, localhost only")
