if(NOT WIN32)
    message(FATAL_ERROR "The RmlUi prototype currently uses the Win32 / DirectX 12 backend")
endif()

# Keep vendor warnings separate from Metroplex's /WX policy. These dependencies
# and generated backend are confined to this optional, standalone executable.
set_property(DIRECTORY PROPERTY COMPILE_OPTIONS "")
include(FetchContent)
set(BUILD_SHARED_LIBS OFF)
set(FT_DISABLE_ZLIB ON CACHE BOOL "" FORCE)
set(FT_DISABLE_BZIP2 ON CACHE BOOL "" FORCE)
set(FT_DISABLE_PNG ON CACHE BOOL "" FORCE)
set(FT_DISABLE_HARFBUZZ ON CACHE BOOL "" FORCE)
set(FT_DISABLE_BROTLI ON CACHE BOOL "" FORCE)
FetchContent_Declare(metroplex_probe_freetype
    URL https://codeload.github.com/freetype/freetype/zip/534ad3456055ee1f65ecde3bcf22a656a31514d1
    URL_HASH SHA256=FA3BE35DCD192C98C29531ECEA16AD4CBC24B4D24694F52DB905C83FCC0E3FA5
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_MakeAvailable(metroplex_probe_freetype)
if(NOT TARGET Freetype::Freetype)
    add_library(Freetype::Freetype ALIAS freetype)
endif()
set(RMLUI_SAMPLES OFF CACHE BOOL "" FORCE)
set(RMLUI_TESTS OFF)
set(RMLUI_SHELL OFF)
set(RMLUI_COMPILER_OPTIONS OFF CACHE BOOL "" FORCE)
FetchContent_Declare(metroplex_probe_rmlui
    URL https://codeload.github.com/mikke89/RmlUi/zip/ba95ffe8bfb6370efb2cdcca927eaad4710c5413
    URL_HASH SHA256=ED3162EF67D24B7D91557D710B3734433CFC2A8659C55B4D68A11DE38B178487
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_MakeAvailable(metroplex_probe_rmlui)

# Use the unmodified upstream renderer and Win32 input/IME implementation, with
# a tiny backend adaptation selecting our PNG/JPEG loader instead of TGA.
set(probe_backends "${metroplex_probe_rmlui_SOURCE_DIR}/Backends")
file(READ "${probe_backends}/RmlUi_Backend_Win32_DX12.cpp" probe_backend_source)
string(REPLACE "\"RmlUi_Renderer_DX12.h\"" "\"probe_renderer.h\"" probe_backend_source "${probe_backend_source}")
string(REPLACE "RenderInterface_DX12" "ProbeRenderer" probe_backend_source "${probe_backend_source}")
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/probe_backend.cpp" "${probe_backend_source}")
add_library(metroplex_rmlui_backend STATIC
    "${CMAKE_CURRENT_BINARY_DIR}/probe_backend.cpp"
    "${probe_backends}/RmlUi_Platform_Win32.cpp"
    "${probe_backends}/RmlUi_Renderer_DX12.cpp"
    probe_renderer.cpp)
target_include_directories(metroplex_rmlui_backend PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}" "${probe_backends}")
target_compile_definitions(metroplex_rmlui_backend PUBLIC NOMINMAX WIN32_LEAN_AND_MEAN= UNICODE= _UNICODE=
    PRIVATE RMLUI_RENDER_BACKEND_FIELD_MSAA_SAMPLE_COUNT=1)
target_link_libraries(metroplex_rmlui_backend PUBLIC RmlUi::Core d3d12 dxgi d3dcompiler windowscodecs ole32 imm32)
if(MSVC)
    target_compile_options(metroplex_rmlui_backend PRIVATE /W0 /utf-8 /EHsc)
endif()
add_executable(metroplex_rmlui_probe WIN32 main.cpp
    "${PROJECT_SOURCE_DIR}/engine/platform/windows/metroplex.manifest")
target_link_libraries(metroplex_rmlui_probe PRIVATE metroplex_rmlui_backend)
if(MSVC)
    target_compile_options(metroplex_rmlui_probe PRIVATE /W4 /WX /utf-8 /EHsc)
endif()
add_custom_target(metroplex_rmlui_probe_assets
    COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/rmlui_probe"
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/assets" "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/rmlui_probe"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${PROJECT_SOURCE_DIR}/workplace/bg.jpg" "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/rmlui_probe/city.jpg"
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${PROJECT_SOURCE_DIR}/workplace/icons/build-thumbnails" "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/rmlui_probe/thumbnails"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${metroplex_probe_rmlui_SOURCE_DIR}/LICENSE.txt" "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/rmlui_probe/RmlUi-LICENSE.txt"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${metroplex_probe_freetype_SOURCE_DIR}/docs/FTL.TXT" "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/rmlui_probe/FreeType-LICENSE.txt"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${probe_backends}/RmlUi_DirectX/LICENSE.txt" "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/rmlui_probe/DirectX-backend-LICENSE.txt"
    VERBATIM)
add_dependencies(metroplex_rmlui_probe metroplex_rmlui_probe_assets)

if(METROPLEX_ENABLE_RMLUI_CONSTRUCTION)
    add_library(metroplex_rmlui_construction STATIC
        "${PROJECT_SOURCE_DIR}/engine/ui/rml_construction_art.cpp"
        "${PROJECT_SOURCE_DIR}/engine/ui/rml_construction.cpp"
        "${PROJECT_SOURCE_DIR}/engine/ui/rml_mesh_renderer.cpp")
    target_include_directories(metroplex_rmlui_construction PUBLIC "${PROJECT_SOURCE_DIR}")
    target_compile_definitions(metroplex_rmlui_construction PUBLIC METROPLEX_RMLUI_CONSTRUCTION_AVAILABLE
        PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
    target_link_libraries(metroplex_rmlui_construction PRIVATE metroplex_engine windowscodecs ole32 PUBLIC RmlUi::Core)
    if(MSVC)
        target_compile_options(metroplex_rmlui_construction PRIVATE /W4 /WX /utf-8 /EHsc)
    endif()
    add_custom_target(metroplex_rmlui_construction_assets
        COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/rml_construction"
        COMMAND ${CMAKE_COMMAND} -E copy_directory "${PROJECT_SOURCE_DIR}/engine/ui/rml_assets" "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/rml_construction"
        COMMAND ${CMAKE_COMMAND} -E copy_directory "${PROJECT_SOURCE_DIR}/workplace/icons/build-thumbnails" "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/rml_construction/thumbnails"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${metroplex_probe_rmlui_SOURCE_DIR}/LICENSE.txt" "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/rml_construction/RmlUi-LICENSE.txt"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${metroplex_probe_freetype_SOURCE_DIR}/docs/FTL.TXT" "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/rml_construction/FreeType-LICENSE.txt"
        VERBATIM)
    add_executable(metroplex_rmlui_capture capture.cpp)
    target_include_directories(metroplex_rmlui_capture PRIVATE "${PROJECT_BINARY_DIR}/generated")
    target_compile_definitions(metroplex_rmlui_capture PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
    target_link_libraries(metroplex_rmlui_capture PRIVATE metroplex_rmlui_construction windowscodecs ole32)
    add_dependencies(metroplex_rmlui_capture metroplex_rmlui_construction_assets)
    if(MSVC)
        target_compile_options(metroplex_rmlui_capture PRIVATE /W4 /WX /utf-8 /EHsc)
    endif()
endif()
