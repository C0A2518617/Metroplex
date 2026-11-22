cmake_minimum_required(VERSION 3.25)

file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" METROPLEX_PRODUCT_VERSION
    LIMIT_COUNT 1)
if(NOT METROPLEX_PRODUCT_VERSION MATCHES "^[0-9]+\\.[0-9]+\\.[0-9]+$")
    message(FATAL_ERROR "VERSION must contain one semantic version such as 0.1.0")
endif()
project(Metroplex VERSION "${METROPLEX_PRODUCT_VERSION}" LANGUAGES CXX)
find_package(Python3 COMPONENTS Interpreter REQUIRED)

if(MSVC)
    # Apply before vendor subdirectories too: /showIncludes uses UTF-8 with
    # this option, matching the single dependency prefix in Ninja's rules.
    add_compile_options(/utf-8)
    # Release packages must run on a clean Windows 11 installation without a
    # separately installed Visual C++ Redistributable.
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

option(METROPLEX_CPU_CONTRACTS_ONLY "Build only platform-independent boundary regression tests" OFF)
option(METROPLEX_ENABLE_TRACY "Enable the pinned Tracy CPU profiling client" OFF)
option(METROPLEX_PROFILE_SYMBOLS "Emit a PDB with line info for the frame loop and renderer (METROPLEX_SAMPLE_PROFILE)" OFF)
option(METROPLEX_ENABLE_DX12_DEBUG_LAYER "Enable the DirectX 12 debug layer in Debug builds" ON)
option(METROPLEX_ENABLE_GPU_VALIDATION "Enable DirectX 12 GPU-based validation" OFF)
option(METROPLEX_DEMO_BUILD "Build with Demo branding and Demo rules enabled" OFF)
option(METROPLEX_ENABLE_WEB_UI "Build the WebView2 player UI and its probe" OFF)
option(METROPLEX_ENABLE_RMLUI_PROTOTYPE "Build the standalone RmlUi construction UI prototype" OFF)
option(METROPLEX_ENABLE_RMLUI_CONSTRUCTION "Use retained RmlUi construction controls inside the game" OFF)
if(METROPLEX_ENABLE_RMLUI_CONSTRUCTION AND NOT METROPLEX_ENABLE_WEB_UI)
    message(FATAL_ERROR "The incremental RmlUi construction port requires METROPLEX_ENABLE_WEB_UI for the remaining HUD")
endif()
option(METROPLEX_ACTOR_ADDRESS_SANITIZER "Instrument the large road-actor CPU stress path with AddressSanitizer" OFF)
option(METROPLEX_ENABLE_SYSTEM_FONTS "Use FreeType and Fontconfig for Linux system-font rasterization when available" ON)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")
if(NOT METROPLEX_CPU_CONTRACTS_ONLY)
    include(cmake/MetroplexRuntimeAssets.cmake)
    if(METROPLEX_ENABLE_RMLUI_PROTOTYPE OR METROPLEX_ENABLE_RMLUI_CONSTRUCTION)
        add_subdirectory(tools/rmlui_probe)
    endif()
    file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/generated")
    # MSVC rejects individual string literals above 16 KiB. Retain the exact
    # source bytes of larger specs in a nul-terminated character array.
    set(METROPLEX_PROCGEN_LARGE_SPECS "${CMAKE_CURRENT_BINARY_DIR}/generated/procgen_large_specs.inc")
    file(WRITE "${METROPLEX_PROCGEN_LARGE_SPECS}" "// Generated large procedural building specifications\n")
    function(metroplex_embedded_spec source symbol output)
        file(READ "${source}" spec_text)
        string(LENGTH "${spec_text}" spec_length)
        if(spec_length GREATER 15000)
            file(READ "${source}" spec_hex HEX)
            string(REPEAT "." 64 line_width)
            string(REGEX REPLACE "(${line_width})" "\\1\n" spec_hex "${spec_hex}")
            string(REGEX REPLACE "([0-9a-f][0-9a-f])" "'\\\\x\\1'," spec_bytes "${spec_hex}")
            file(APPEND "${METROPLEX_PROCGEN_LARGE_SPECS}"
                "constexpr char ${symbol}[] = {\n${spec_bytes}\n'\\0'};\n")
            set(${output} "${symbol}" PARENT_SCOPE)
        else()
            if(spec_text MATCHES "\\)MP_SPEC\"")
                message(FATAL_ERROR "Reserved raw string delimiter in ${source}")
            endif()
            set(${output} "R\"MP_SPEC(${spec_text})MP_SPEC\"" PARENT_SCOPE)
        endif()
    endfunction()
    file(GLOB METROPLEX_PROCGEN_SPECS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/assets_source/buildings/specs/*.json")
    list(SORT METROPLEX_PROCGEN_SPECS)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${METROPLEX_PROCGEN_SPECS})
    set(METROPLEX_PROCGEN_INCLUDE "${CMAKE_CURRENT_BINARY_DIR}/generated/procgen_specs.inc")
    file(WRITE "${METROPLEX_PROCGEN_INCLUDE}" "// Generated from assets_source/buildings/specs/*.json\n")
    foreach(spec_file IN LISTS METROPLEX_PROCGEN_SPECS)
        get_filename_component(spec_id "${spec_file}" NAME_WE)
        string(MAKE_C_IDENTIFIER "current_${spec_id}" spec_symbol)
        metroplex_embedded_spec("${spec_file}" "${spec_symbol}" spec_data)
        file(APPEND "${METROPLEX_PROCGEN_INCLUDE}" "${spec_data},\n")
    endforeach()
    file(GLOB METROPLEX_PROCGEN_ARCHIVED_SPECS CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/assets_source/buildings/specs/archive/*.json")
    list(SORT METROPLEX_PROCGEN_ARCHIVED_SPECS)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${METROPLEX_PROCGEN_ARCHIVED_SPECS})
    set(METROPLEX_PROCGEN_ARCHIVE_INCLUDE "${CMAKE_CURRENT_BINARY_DIR}/generated/procgen_specs_archive.inc")
    file(WRITE "${METROPLEX_PROCGEN_ARCHIVE_INCLUDE}" "// Generated from assets_source/buildings/specs/archive/*.json\n")
    foreach(spec_file IN LISTS METROPLEX_PROCGEN_ARCHIVED_SPECS)
        get_filename_component(spec_id "${spec_file}" NAME_WE)
        string(MAKE_C_IDENTIFIER "archived_${spec_id}" spec_symbol)
        metroplex_embedded_spec("${spec_file}" "${spec_symbol}" spec_data)
        file(APPEND "${METROPLEX_PROCGEN_ARCHIVE_INCLUDE}" "${spec_data},\n")
    endforeach()
    file(GLOB METROPLEX_PROCGEN_ARCHETYPES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/assets_source/buildings/archetypes/*.json")
    list(SORT METROPLEX_PROCGEN_ARCHETYPES)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${METROPLEX_PROCGEN_ARCHETYPES})
    set(METROPLEX_ARCHETYPE_INCLUDE "${CMAKE_CURRENT_BINARY_DIR}/generated/procgen_archetypes.inc")
    file(WRITE "${METROPLEX_ARCHETYPE_INCLUDE}" "// Generated archetypes\n")
    foreach(archetype_file IN LISTS METROPLEX_PROCGEN_ARCHETYPES)
        get_filename_component(archetype_id "${archetype_file}" NAME_WE)
        file(READ "${archetype_file}" archetype_text)
        if(archetype_text MATCHES "\\)MP_SPEC\"")
            message(FATAL_ERROR "Reserved raw string delimiter in ${archetype_file}")
        endif()
        file(APPEND "${METROPLEX_ARCHETYPE_INCLUDE}" "{\"${archetype_id}\", R\"MP_SPEC(${archetype_text})MP_SPEC\"},\n")
    endforeach()
    configure_file(engine/shipping/product_version.h.in
        "${CMAKE_CURRENT_BINARY_DIR}/generated/product_version.h" @ONLY)
endif()

if(MSVC)
    add_compile_options(/W4 /WX /permissive- /EHsc /Zc:__cplusplus /utf-8)
    add_compile_definitions(NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
    add_link_options(/WX)
    string(HEX "${CMAKE_CL_SHOWINCLUDES_PREFIX}" metroplex_include_prefix_hex)
    if(CMAKE_GENERATOR MATCHES "Ninja" AND
        (CMAKE_CL_SHOWINCLUDES_PREFIX MATCHES "^繝" OR
         metroplex_include_prefix_hex MATCHES "^838183823a"))
        # Some Japanese MSVC installations report this UTF-8 prefix to CMake
        # through an ANSI conversion, leaving mojibake in rules.ninja. Correct
        # that detection or a cached CP932 prefix: build.bat uses UTF-8 even
        # when started without the caller's console. Otherwise a successful
        # compile can record zero headers and silently reuse an old class ABI.
        set(CMAKE_CL_SHOWINCLUDES_PREFIX "メモ: インクルード ファイル: ")
    endif()
elseif(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
    add_compile_options(-Wall -Wextra -Wpedantic -Wconversion -Wshadow)
endif()

include(CTest)
include(cmake/MetroplexProfiling.cmake)
include(cmake/MetroplexCpuContracts.cmake)
if(METROPLEX_CPU_CONTRACTS_ONLY)
    if(NOT BUILD_TESTING)
        message(FATAL_ERROR "METROPLEX_CPU_CONTRACTS_ONLY requires BUILD_TESTING=ON")
    endif()
    if(METROPLEX_ENABLE_WEB_UI OR METROPLEX_ENABLE_RMLUI_PROTOTYPE OR METROPLEX_ENABLE_RMLUI_CONSTRUCTION)
        message(FATAL_ERROR "CPU contracts cannot enable Windows/retained UI hosts")
    endif()
    # Stop before platform SDKs, product assets, shaders and engine integration.
    # This is a boundary test configuration, not a Linux game build.
    return()
endif()

include(cmake/MetroplexShaders.cmake)

set(METROPLEX_ENGINE_SOURCES
    engine/assets/office_pair_a.cpp
    engine/assets/office_pair_b.cpp
    engine/assets/medium_office_a.cpp
    engine/assets/medium_office_b.cpp
    engine/assets/medium_office_c.cpp
    engine/assets/high_office_a.cpp
    engine/assets/high_office_b.cpp
    engine/assets/high_office_c.cpp
    engine/assets/industrial_small.cpp
    engine/assets/first4_baseline/industrial_small.cpp
    engine/assets/first4_baseline/photo_house_0.cpp
    engine/assets/first4_pass1/photo_house_0.cpp
    engine/assets/first4_pass1/industrial_small.cpp
    engine/assets/industrial_medium.cpp
    engine/assets/industrial_heavy.cpp
    engine/assets/medium_residences.cpp
    engine/assets/urban_residences.cpp
    engine/assets/court_residences.cpp
    engine/assets/photo_house_0.cpp
    engine/assets/photo_house_2.cpp
    engine/assets/photo_house_36.cpp
    engine/assets/photo_house_3.cpp
    engine/assets/photo_house_3_revision2.cpp
    engine/assets/photo_house_4.cpp
    engine/assets/photo_house_4_revision2.cpp
    engine/assets/daily_shops.cpp
    engine/assets/medium_commercial.cpp
    engine/assets/high_commercial.cpp
    engine/assets/older_neighborhood.cpp
    engine/app/population_city_fixture.cpp
    engine/app/hachiyo_landscape_package.cpp
    engine/app/rail_vertical_slice.cpp
    engine/app/render_benchmark_rail_fixture.cpp
    engine/core/log.cpp
    engine/core/atomic_file.cpp
    engine/core/profiling.cpp
    engine/memory/allocations.cpp
    engine/jobs/job_system.cpp
    engine/assets/runtime_asset.cpp
    engine/assets/material_runtime.cpp
    engine/assets/mtx_asset.cpp
    engine/assets/asset_builder.cpp
    engine/assets/asset_command.cpp
    engine/assets/json_value.h
    engine/assets/growable_buildings.cpp
    engine/assets/procgen/procgen_document.cpp
    engine/assets/procgen/spec_json.cpp
    engine/assets/procgen/generate.cpp
    engine/assets/procgen/night_signage.cpp
    engine/assets/procgen/facade.cpp
    engine/assets/procgen/storefront.cpp
    engine/assets/procgen/signs.cpp
    engine/assets/procgen/roof.cpp
    engine/assets/procgen/attachments.cpp
    engine/assets/procgen/site.cpp
    engine/assets/published_asset_catalog.cpp
    engine/graphics/asset_preview.cpp
    engine/graphics/baked_lod_runtime.cpp
    engine/graphics/wind_hdr_v1.cpp
    engine/graphics/fallback_building_mesh.cpp
    engine/graphics/growable_building_mesh.cpp
    engine/graphics/night_signage_mesh.cpp
    engine/graphics/utility_info_view.cpp
    engine/graphics/rhi/rhi.cpp
    engine/graphics/corridor_render.cpp
    engine/graphics/junction_render.cpp
    engine/graphics/junction_traffic_control.cpp
    engine/graphics/road_render.cpp
    engine/graphics/product_camera.cpp
    engine/graphics/road_activity.cpp
    engine/graphics/actor_geometry_monitor.cpp
    engine/graphics/authored_pedestrian.cpp
    engine/graphics/async_road_activity.cpp
    engine/transport/async_road_network.cpp
    engine/graphics/async_terrain_vegetation.cpp
    engine/graphics/async_zoning_overlay.cpp
    engine/graphics/territory_overlay.cpp
    engine/graphics/async_rail_mesh.cpp
    engine/graphics/async_building_details.cpp
    engine/graphics/async_building_base.cpp
    engine/graphics/async_parcel_dressing.cpp
    engine/graphics/rail_cant.cpp
    engine/graphics/rail_render.cpp
    engine/graphics/rail_station_information.cpp
    engine/graphics/storefront_pedestrians.cpp
    engine/graphics/station_pedestrian_render.cpp
    engine/graphics/road_visuals.cpp
    engine/graphics/civic_facility_render.cpp
    engine/graphics/first4_baseline_civic.cpp
    engine/graphics/first4_pass1_civic.cpp
    engine/graphics/utility_facility_render.cpp
    engine/graphics/area_render.cpp
    engine/graphics/residential_buildings.cpp
    engine/graphics/static_instances.cpp
    engine/graphics/terrain_render.cpp
    engine/graphics/metro_view.cpp
    engine/graphics/japan_night_showcase.cpp
    engine/graphics/pv_city_map.cpp
    engine/terrain/japan_playable_dem.cpp
    engine/terrain/terrain_heightfield.cpp
    engine/terrain/natural_terrain.cpp
    engine/terrain/terrain_blueprint.cpp
    engine/terrain/terrain_blueprint_diagnostics.cpp
    engine/terrain/terrain_world_preview.cpp
    engine/terrain/terrain_footprint.cpp
    engine/terrain/terrain_edit.cpp
    engine/terrain/road_elevation.cpp
    engine/terrain/road_construction.cpp
    engine/terrain/hydrology.cpp
    engine/terrain/water_geography.cpp
    engine/terrain/terrain_diagnostics.cpp
    engine/terrain/terrain_material.cpp
    engine/world/chunk_coords.cpp
    engine/world/chunk_world.cpp
    engine/economy/aggregate_economy.cpp
    engine/economy/household_resilience.cpp
    engine/economy/building_tenants.cpp
    engine/economy/gpu_market.cpp
    engine/economy/private_utility_assets.cpp
    engine/corridor/corridor_definition.cpp
    engine/corridor/corridor_registry.cpp
    engine/corridor/corridor_save.cpp
    engine/corridor/road_builder.cpp
    engine/transport/mobility_demand.cpp
    engine/transport/transport_demand.cpp
    engine/transport/async_transport.cpp
    engine/transport/multimodal_transport.cpp
    engine/transport/goods_flow.cpp
    engine/transport/infrastructure_alignment.cpp
    engine/finance/municipal_finance.cpp
    engine/finance/local_allocation.cpp
    engine/transport/road_geometry.cpp
    engine/transport/road_corridor.cpp
    engine/transport/road_editing.cpp
    engine/transport/road_preview.cpp
    engine/graphics/road_construction_preview.cpp
    engine/transport/road_grid.cpp
    engine/placement/placement_solver.cpp
    engine/transport/road_tool.cpp
    engine/transport/road_network_source.cpp
    engine/transport/road_network.cpp
    engine/transport/regional_transport.cpp
    engine/transport/network_assignment.cpp
    engine/transport/congestion_assignment.cpp
    engine/rail/rail_network.cpp
    engine/rail/rail_taper_path.cpp
    engine/rail/rail_upgrade.cpp
    engine/rail/rail_line_builder.cpp
    engine/rail/rail_vehicle_runtime.cpp
    engine/rail/station_builder.cpp
    engine/rail/train_builder.cpp
    engine/simulation/simulation_utils.cpp
    engine/simulation/population_lod.cpp
    engine/simulation/migration_feedback.cpp
    engine/simulation/population_demography.cpp
    engine/land_use/residential_housing.cpp
    engine/land_use/generalized_land_use.cpp
    engine/land_use/area.cpp
    engine/land_use/land_value.cpp
    engine/civic/civic_services.cpp
    engine/civic/civic_outcomes.cpp
    engine/land_use/zoning.cpp
    engine/land_use/zoning_placement.cpp
    engine/building/building_development.cpp
    engine/building/parcel_building.cpp
    engine/building/private_development_ledger.cpp
    engine/building/zoned_parcel_bridge.cpp
    engine/persistence/world_save.cpp
    engine/persistence/core_simulation_save.cpp
    engine/persistence/building_save.cpp
    engine/graphics/generalized_buildings.cpp
    engine/graphics/parcel_buildings.cpp
    engine/graphics/parcel_life_dressing.cpp
    engine/graphics/building_debris.cpp
    engine/simulation/disasters.cpp
    engine/graphics/terrain_vegetation.cpp
    engine/graphics/near_grass.cpp
    engine/graphics/riparian_dressing.cpp
    engine/power/power_utility.cpp
    engine/water/water_utility.cpp
    engine/utilities/shared_utility_node.cpp
    engine/utilities/road_distribution.cpp
    engine/utilities/starter_utilities.cpp
    engine/utilities/utility_system.cpp
    engine/utilities/telecommunications.cpp
    engine/simulation/city_network_systems.cpp
    engine/persistence/city_systems_save.cpp
    engine/freight/logistics_system.cpp
    engine/regional/regional_system.cpp
    engine/regional/municipal_territory.cpp
    engine/ui/ui_icon.cpp
    engine/ui/player_ui.cpp
    engine/ui/font.cpp
    engine/ui/text_input.cpp
    engine/ui/production_ui.cpp
    engine/statistics/history.cpp
    engine/ui/data_visualization.cpp
    engine/ui/inspection.cpp
    engine/ui/management_ui.cpp
    engine/ui/notification_center.cpp
    engine/ui/advisor_news.cpp
    engine/ui/city_news_desk.cpp
    engine/ui/tutorial.cpp
    engine/game/game_session.cpp
    engine/game/game_session_save.cpp
    engine/audio/audio_runtime.cpp
    engine/audio/audio_system.cpp
    engine/audio/train_motor_audio.cpp
    engine/audio/voicevox_synthesizer.cpp
    engine/shipping/runtime_paths.cpp
    engine/shipping/settings.cpp
    engine/shipping/save_manager.cpp
    engine/shipping/city_save.cpp
    engine/ui/menu.cpp
)

# This object target compiles the simulation with only its domain headers;
# obstacle geometry is supplied through the transport-owned query contract.
add_library(metroplex_station_pedestrian_simulation OBJECT
    engine/rail/station_pedestrian_routes.cpp
    engine/rail/station_pedestrian_runtime.cpp)
target_include_directories(metroplex_station_pedestrian_simulation PRIVATE "${PROJECT_SOURCE_DIR}")
target_compile_features(metroplex_station_pedestrian_simulation PRIVATE cxx_std_20)

# Derived world packages must be rebuilt when any engine recipe or generated
# procedural specification changes. Only package consumers include this header.
file(GLOB_RECURSE METROPLEX_WORLD_PACKAGE_INPUTS CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/engine/*.cpp" "${CMAKE_CURRENT_SOURCE_DIR}/engine/*.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/engine/*.inc"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets_source/buildings/specs/*.json"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets_source/buildings/archetypes/*.json")
list(SORT METROPLEX_WORLD_PACKAGE_INPUTS)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${METROPLEX_WORLD_PACKAGE_INPUTS})
set(METROPLEX_WORLD_PACKAGE_INPUT_HASHES "")
foreach(package_input IN LISTS METROPLEX_WORLD_PACKAGE_INPUTS)
    file(SHA256 "${package_input}" package_input_hash)
    string(APPEND METROPLEX_WORLD_PACKAGE_INPUT_HASHES "${package_input_hash}")
endforeach()
string(SHA256 METROPLEX_WORLD_PACKAGE_FINGERPRINT "${METROPLEX_WORLD_PACKAGE_INPUT_HASHES}")
string(SUBSTRING "${METROPLEX_WORLD_PACKAGE_FINGERPRINT}" 0 16 METROPLEX_WORLD_PACKAGE_FINGERPRINT)
file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/generated")
configure_file(cmake/WorldPackageFingerprint.h.in
    "${CMAKE_CURRENT_BINARY_DIR}/generated/world_package_fingerprint.h" @ONLY)

add_library(metroplex_engine STATIC ${METROPLEX_ENGINE_SOURCES})
target_link_libraries(metroplex_engine PRIVATE metroplex_station_pedestrian_simulation)
target_link_libraries(metroplex_engine PUBLIC metroplex_ui_contracts metroplex_profiling)
foreach(city_system_test IN ITEMS city_network_systems city_systems_save city_systems_runtime telecommunications telecom_facility telecom_power regional_gameplay regional_tax rail_modal_demand parcel_planning parcel_administrative_utility)
    add_executable(metroplex_${city_system_test}_tests tests/${city_system_test}_tests.cpp)
    target_link_libraries(metroplex_${city_system_test}_tests PRIVATE metroplex_engine)
    if(BUILD_TESTING)
        add_test(NAME metroplex_${city_system_test}_tests COMMAND metroplex_${city_system_test}_tests)
        set_tests_properties(metroplex_${city_system_test}_tests PROPERTIES TIMEOUT 60 LABELS "city-systems;regression")
    endif()
endforeach()
# Keep the shared estate construction dependency explicit even when localized
# MSVC /showIncludes output is not decoded by an existing Ninja build tree.
set_source_files_properties(engine/assets/photo_house_3.cpp engine/assets/photo_house_4.cpp
    PROPERTIES OBJECT_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/engine/assets/estate_craft.h")
target_sources(metroplex_engine PRIVATE engine/environment/environment.cpp)
target_sources(metroplex_engine PRIVATE engine/environment/environment_runtime.cpp)
target_include_directories(metroplex_engine PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_CURRENT_BINARY_DIR}/generated")
if(WIN32)
    target_link_libraries(metroplex_engine PUBLIC dwrite)
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND METROPLEX_ENABLE_SYSTEM_FONTS)
    find_package(Freetype QUIET)
    find_package(Fontconfig QUIET)
    if(FREETYPE_FOUND AND Fontconfig_FOUND)
        target_link_libraries(metroplex_engine PRIVATE Freetype::Freetype Fontconfig::Fontconfig)
        target_compile_definitions(metroplex_engine PRIVATE METROPLEX_HAS_FREETYPE_FONT=1)
        message(STATUS "Linux system-font rasterization: FreeType + Fontconfig")
    else()
        message(WARNING "FreeType/Fontconfig development files were not found; Linux text is metric-only. Install the system development packages for visible UI and world lettering, or explicitly disable METROPLEX_ENABLE_SYSTEM_FONTS for headless tools.")
    endif()
endif()

target_compile_definitions(metroplex_engine PUBLIC
    $<$<CONFIG:Debug>:METROPLEX_DEBUG_BUILD=1>
    $<$<BOOL:${METROPLEX_DEMO_BUILD}>:METROPLEX_DEMO_BUILD=1>
    $<$<BOOL:${METROPLEX_ENABLE_TRACY}>:METROPLEX_ENABLE_TRACY=1>
)

if(WIN32)
    add_library(metroplex_dx12 STATIC
        engine/platform/windows/win32_window.cpp
        engine/platform/windows/startup_loading_window.cpp
        engine/platform/windows/xaudio2_backend.cpp
        engine/graphics/dx12/dx12_renderer.cpp
        engine/graphics/dx12/dx12_renderer_textures.cpp
        engine/graphics/dx12/dx12_renderer_ui.cpp
        engine/graphics/dx12/dx12_dlaa.cpp
        engine/graphics/dx12/texture_pool_runtime.cpp
    )
    target_include_directories(metroplex_dx12 PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
    target_link_libraries(metroplex_dx12 PUBLIC metroplex_engine d3d12 dxgi dxguid windowscodecs ole32 imm32 xaudio2)
    set(METROPLEX_DLAA_SDK "${CMAKE_SOURCE_DIR}/build/dependencies/nvidia-dlss" CACHE PATH
        "Optional NVIDIA DLSS SDK directory")
    if(MSVC AND CMAKE_SIZEOF_VOID_P EQUAL 8 AND
       EXISTS "${METROPLEX_DLAA_SDK}/LICENSE.txt" AND
       EXISTS "${METROPLEX_DLAA_SDK}/include/nvsdk_ngx_helpers_d3d.h" AND
       EXISTS "${METROPLEX_DLAA_SDK}/lib/Windows_x86_64/x64/nvsdk_ngx_s.lib" AND
       EXISTS "${METROPLEX_DLAA_SDK}/lib/Windows_x86_64/rel/nvngx_dlss.dll")
        target_include_directories(metroplex_dx12 SYSTEM PRIVATE "${METROPLEX_DLAA_SDK}/include")
        target_compile_definitions(metroplex_dx12 PRIVATE $<$<NOT:$<CONFIG:Debug>>:METROPLEX_HAS_NGX=1>)
        target_link_libraries(metroplex_dx12 PRIVATE
            "$<$<NOT:$<CONFIG:Debug>>:${METROPLEX_DLAA_SDK}/lib/Windows_x86_64/x64/nvsdk_ngx_s.lib>")
        add_custom_command(TARGET metroplex_dx12 POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}"
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                "${METROPLEX_DLAA_SDK}/lib/Windows_x86_64/rel/nvngx_dlss.dll"
                "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/nvngx_dlss.dll"
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                "${METROPLEX_DLAA_SDK}/LICENSE.txt"
                "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/NVIDIA_DLSS_LICENSE.txt"
            VERBATIM)
    endif()
    target_compile_definitions(metroplex_dx12 PUBLIC
        $<$<BOOL:${METROPLEX_ENABLE_DX12_DEBUG_LAYER}>:METROPLEX_ENABLE_DX12_DEBUG_LAYER=1>
        $<$<BOOL:${METROPLEX_ENABLE_GPU_VALIDATION}>:METROPLEX_ENABLE_GPU_VALIDATION=1>
    )

    add_executable(metroplex_audio_probe tools/audio_probe.cpp)
    target_link_libraries(metroplex_audio_probe PRIVATE metroplex_dx12)
    if(BUILD_TESTING)
        add_executable(metroplex_voicevox_runtime_smoke
            tests/voicevox_runtime_smoke.cpp)
        target_link_libraries(metroplex_voicevox_runtime_smoke PRIVATE metroplex_engine)
        add_executable(metroplex_dx12_authored_tiles_smoke
            tests/dx12_authored_tiles_smoke.cpp)
        target_link_libraries(metroplex_dx12_authored_tiles_smoke PRIVATE metroplex_dx12)
    endif()
endif()

if(WIN32 AND METROPLEX_ENABLE_WEB_UI)
    if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
        message(FATAL_ERROR "The WebView2 UI probe currently supports 64-bit Windows builds only")
    endif()

    include(FetchContent)
    set(METROPLEX_WEBVIEW2_SDK_VERSION "1.0.4078.44" CACHE STRING
        "Microsoft.Web.WebView2 NuGet SDK version used by the optional UI probe")
    FetchContent_Declare(metroplex_webview2_sdk
        URL "https://www.nuget.org/api/v2/package/Microsoft.Web.WebView2/${METROPLEX_WEBVIEW2_SDK_VERSION}"
        URL_HASH SHA256=DC4D1D9168DF26B830398303E50210B6E1729F6CE5A7AC69D2C766852F489962
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    )
    FetchContent_MakeAvailable(metroplex_webview2_sdk)

    set(METROPLEX_WEBVIEW2_ARCH "x64")
    if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(ARM64|arm64|aarch64)$")
        set(METROPLEX_WEBVIEW2_ARCH "arm64")
    endif()
    add_library(metroplex_webview2_loader STATIC IMPORTED GLOBAL)
    set_target_properties(metroplex_webview2_loader PROPERTIES
        IMPORTED_LOCATION
            "${metroplex_webview2_sdk_SOURCE_DIR}/build/native/${METROPLEX_WEBVIEW2_ARCH}/WebView2LoaderStatic.lib"
        INTERFACE_INCLUDE_DIRECTORIES
            "${metroplex_webview2_sdk_SOURCE_DIR}/build/native/include"
    )

    add_library(metroplex_web_ui STATIC
        engine/platform/windows/webview2_host.cpp
        engine/platform/windows/ui_screenshot.cpp
    )
    target_include_directories(metroplex_web_ui PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
    target_link_libraries(metroplex_web_ui PUBLIC
        metroplex_engine metroplex_webview2_loader ole32 user32 version windowscodecs)

    add_executable(metroplex_web_ui_probe
        tools/web_ui_probe/main.cpp
        engine/platform/windows/metroplex.manifest
    )
    if(TARGET metroplex_rmlui_probe)
        add_dependencies(metroplex_web_ui_probe metroplex_rmlui_probe)
    endif()
    target_link_libraries(metroplex_web_ui_probe PRIVATE metroplex_web_ui metroplex_dx12)
    set_target_properties(metroplex_web_ui_probe PROPERTIES WIN32_EXECUTABLE TRUE)
    add_custom_command(TARGET metroplex_web_ui_probe POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory
            "$<TARGET_FILE_DIR:metroplex_web_ui_probe>/web_ui"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${metroplex_webview2_sdk_SOURCE_DIR}/LICENSE.txt"
            "$<TARGET_FILE_DIR:metroplex_web_ui_probe>/WebView2-LICENSE.txt"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${metroplex_webview2_sdk_SOURCE_DIR}/NOTICE.txt"
            "$<TARGET_FILE_DIR:metroplex_web_ui_probe>/WebView2-NOTICE.txt"
        VERBATIM
    )
endif()

# Keep the expensive entry-point compilation independent of runtime staging.
# The executable still depends on all required runtime assets before it links.
option(METROPLEX_EXPERIMENTAL_APP_PCH "Experiment with a stable standard-library PCH for the app entry point" OFF)
add_library(metroplex_main_object OBJECT engine/app/main.cpp)
add_executable(metroplex $<TARGET_OBJECTS:metroplex_main_object> engine/app/sampling_profiler.cpp engine/app/build_identity.cpp engine/app/web_ui_mapping.cpp engine/app/fixed_renderer_fixture.cpp engine/graphics/near_grass_worker.cpp engine/graphics/scenery_stream_worker.cpp)
if(MSVC AND METROPLEX_PROFILE_SYMBOLS)
    set_source_files_properties(engine/app/main.cpp engine/graphics/dx12/dx12_renderer.cpp engine/terrain/terrain_heightfield.cpp
        PROPERTIES COMPILE_OPTIONS "/Zi;/FS;/bigobj")
    target_link_options(metroplex PRIVATE /DEBUG /OPT:REF /OPT:ICF)
endif()
if(METROPLEX_ENABLE_RMLUI_CONSTRUCTION)
    target_link_libraries(metroplex PRIVATE metroplex_rmlui_construction)
    target_link_libraries(metroplex_main_object PRIVATE metroplex_rmlui_construction)
    add_dependencies(metroplex metroplex_rmlui_construction_assets)
endif()
include(cmake/MetroplexSteam.cmake)
if(METROPLEX_DEMO_BUILD)
    set(METROPLEX_BUILD_EDITION Demo)
else()
    set(METROPLEX_BUILD_EDITION Full)
endif()
add_custom_target(metroplex_build_identity
    COMMAND "${CMAKE_COMMAND}" "-DROOT=${CMAKE_CURRENT_SOURCE_DIR}"
        "-DOUTPUT=${CMAKE_CURRENT_BINARY_DIR}/generated/build_identity_generated.h"
        "-DEDITION=${METROPLEX_BUILD_EDITION}"
        "-DSTEAM=${METROPLEX_ENABLE_STEAM}"
        "-DWEB_UI=${METROPLEX_ENABLE_WEB_UI}"
        "-DCONFIGURATION=$<CONFIG>"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/scripts/write_build_identity.cmake"
    BYPRODUCTS "${CMAKE_CURRENT_BINARY_DIR}/generated/build_identity_generated.h")
target_link_libraries(metroplex PRIVATE metroplex_steam)
target_link_libraries(metroplex PRIVATE metroplex_engine metroplex_app_contracts)
if(WIN32)
    target_sources(metroplex PRIVATE engine/platform/windows/metroplex.manifest)
    target_link_libraries(metroplex PRIVATE metroplex_dx12)
    set_target_properties(metroplex PROPERTIES WIN32_EXECUTABLE TRUE)
endif()
if(WIN32 AND METROPLEX_ENABLE_WEB_UI)
    target_link_libraries(metroplex PRIVATE metroplex_web_ui)
    target_compile_definitions(metroplex PRIVATE METROPLEX_WEB_UI_AVAILABLE=1)
    target_compile_definitions(metroplex_main_object PRIVATE METROPLEX_WEB_UI_AVAILABLE=1)
    target_link_libraries(metroplex_main_object PRIVATE metroplex_web_ui)
    add_custom_command(TARGET metroplex POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory
            "$<TARGET_FILE_DIR:metroplex>/web_ui"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${metroplex_webview2_sdk_SOURCE_DIR}/LICENSE.txt"
            "$<TARGET_FILE_DIR:metroplex>/WebView2-LICENSE.txt"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${metroplex_webview2_sdk_SOURCE_DIR}/NOTICE.txt"
            "$<TARGET_FILE_DIR:metroplex>/WebView2-NOTICE.txt"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/docs/SUPPORT.md"
            "$<TARGET_FILE_DIR:metroplex>/SUPPORT.md"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/docs/KNOWN_ISSUES.md"
            "$<TARGET_FILE_DIR:metroplex>/KNOWN_ISSUES.md"
        VERBATIM
    )
endif()

add_library(metroplex_benchmark_main_object OBJECT engine/app/main.cpp)
add_executable(metroplex_render_benchmark $<TARGET_OBJECTS:metroplex_benchmark_main_object> engine/app/sampling_profiler.cpp engine/app/build_identity.cpp engine/app/web_ui_mapping.cpp engine/app/fixed_renderer_fixture.cpp engine/graphics/near_grass_worker.cpp engine/graphics/scenery_stream_worker.cpp)
foreach(main_object IN ITEMS metroplex_main_object metroplex_benchmark_main_object)
    target_link_libraries(${main_object} PRIVATE metroplex_engine metroplex_app_contracts)
    if(WIN32)
        target_link_libraries(${main_object} PRIVATE metroplex_dx12)
    endif()
    if(MSVC)
        target_compile_options(${main_object} PRIVATE /bigobj)
    endif()
    if(METROPLEX_EXPERIMENTAL_APP_PCH)
        target_precompile_headers(${main_object} PRIVATE
            <algorithm> <array> <chrono> <cstdint> <filesystem> <memory>
            <optional> <span> <string> <string_view> <unordered_map> <vector>)
    endif()
endforeach()
target_compile_definitions(metroplex_benchmark_main_object PRIVATE METROPLEX_RENDER_BENCHMARK=1)
target_link_libraries(metroplex_render_benchmark PRIVATE metroplex_steam)
foreach(identity_target IN ITEMS metroplex metroplex_render_benchmark)
    if(MSVC)
        target_compile_options(${identity_target} PRIVATE /bigobj)
        # The desktop entry point retains city/render state while synchronous
        # save read-back validation runs. The default 1 MiB stack is exhausted
        # on this path; reserve headroom without committing it all up front.
        target_link_options(${identity_target} PRIVATE /STACK:8388608 /MAP)
    endif()
    add_dependencies(${identity_target} metroplex_build_identity)
    if(WIN32)
        target_link_libraries(${identity_target} PRIVATE psapi shell32)
    endif()
    target_include_directories(${identity_target} PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
endforeach()

target_compile_definitions(metroplex_render_benchmark PRIVATE METROPLEX_RENDER_BENCHMARK=1)
target_link_libraries(metroplex_render_benchmark PRIVATE metroplex_engine metroplex_app_contracts)
if(WIN32)
    target_sources(metroplex_render_benchmark PRIVATE engine/platform/windows/metroplex.manifest)
    target_link_libraries(metroplex_render_benchmark PRIVATE metroplex_dx12)
    set_target_properties(metroplex_render_benchmark PROPERTIES WIN32_EXECUTABLE TRUE)
endif()

# One line per new test: metroplex_add_test(foo) builds tests/foo_tests.cpp against
# the engine and places it in build.bat test-fast. List it in cmake/MetroplexTests.cmake.
function(metroplex_add_test name)
    cmake_parse_arguments(PARSE_ARGV 1 ARG "" "TIMEOUT;LABELS;WORKING_DIRECTORY" "")
    if(NOT ARG_TIMEOUT)
        set(ARG_TIMEOUT 30)
    endif()
    if(NOT ARG_LABELS)
        set(ARG_LABELS "cpu;regression")
    endif()
    add_executable(metroplex_${name}_tests tests/${name}_tests.cpp)
    target_link_libraries(metroplex_${name}_tests PRIVATE metroplex_engine)
    if(ARG_WORKING_DIRECTORY)
        add_test(NAME metroplex_${name}_tests COMMAND metroplex_${name}_tests WORKING_DIRECTORY "${ARG_WORKING_DIRECTORY}")
    else()
        add_test(NAME metroplex_${name}_tests COMMAND metroplex_${name}_tests)
    endif()
    set_tests_properties(metroplex_${name}_tests PROPERTIES TIMEOUT ${ARG_TIMEOUT} LABELS "${ARG_LABELS}")
endfunction()

include(cmake/MetroplexTests.cmake)

# Headless New Game economy lab; see docs/developer_playbook.md.
add_executable(metroplex_growth_lab EXCLUDE_FROM_ALL tools/growth_lab.cpp)
target_link_libraries(metroplex_growth_lab PRIVATE metroplex_engine)

# Explicit developer probe, excluded from product and default builds.
add_executable(metroplex_performance_probe EXCLUDE_FROM_ALL tools/performance_probe.cpp)
target_link_libraries(metroplex_performance_probe PRIVATE metroplex_engine)

add_executable(metroplex_hachiyo_landscape_baker EXCLUDE_FROM_ALL tools/hachiyo_landscape_baker.cpp)
target_link_libraries(metroplex_hachiyo_landscape_baker PRIVATE metroplex_engine)
if(WIN32 AND NOT CMAKE_CROSSCOMPILING)
    set(hachiyo_landscape_package "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/assets/worlds/hachiyo-landscape.mpx")
    set(hachiyo_road_package "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/assets/worlds/hachiyo-roads.mpx")
    set(hachiyo_initial_road_packages
        "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/assets/worlds/hachiyo-roads-near.mpx"
        "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/assets/worlds/hachiyo-roads-medium.mpx")
    add_custom_command(OUTPUT "${hachiyo_landscape_package}" "${hachiyo_road_package}" ${hachiyo_initial_road_packages}
        COMMAND $<TARGET_FILE:metroplex_hachiyo_landscape_baker> "${hachiyo_landscape_package}"
        DEPENDS metroplex_hachiyo_landscape_baker
        COMMENT "Baking the Hachiyo landscape package"
        VERBATIM)
    add_custom_target(metroplex_hachiyo_landscape_package DEPENDS
        "${hachiyo_landscape_package}" "${hachiyo_road_package}" ${hachiyo_initial_road_packages})
    add_dependencies(metroplex metroplex_hachiyo_landscape_package)
    install(FILES "${hachiyo_landscape_package}" "${hachiyo_road_package}" ${hachiyo_initial_road_packages}
        DESTINATION bin/assets/worlds)
    # Exported from the final executable by scripts/bake_hachiyo_world.ps1.
    install(FILES "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/assets/worlds/hachiyo-buildings.mpx"
        "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/assets/worlds/hachiyo-overview-bounds.mpx"
        "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/assets/worlds/hachiyo-initial-details.mpx"
        DESTINATION bin/assets/worlds OPTIONAL)
endif()

foreach(experience_suite progression rail session_recovery interaction input)
    if(experience_suite STREQUAL "session_recovery")
        set(experience_target "metroplex_session_recovery_tests")
        set(experience_source "tests/session_recovery_tests.cpp")
    else()
        set(experience_target "metroplex_${experience_suite}_experience_tests")
        set(experience_source "tests/${experience_suite}_experience_tests.cpp")
    endif()
    add_executable(${experience_target} ${experience_source})
    target_link_libraries(${experience_target} PRIVATE metroplex_engine)
endforeach()
if(WIN32)
    target_link_libraries(metroplex_input_experience_tests PRIVATE metroplex_dx12)
endif()
add_executable(metroplex_tests tests/test_main.cpp)
target_link_libraries(metroplex_tests PRIVATE metroplex_engine)
add_executable(metroplex_async_road_activity_tests tests/async_road_activity_tests.cpp)
target_link_libraries(metroplex_async_road_activity_tests PRIVATE metroplex_engine)
add_executable(metroplex_building_detail_tests tests/building_detail_tests.cpp)
target_link_libraries(metroplex_building_detail_tests PRIVATE metroplex_engine)
# Geometry tests resolve texture slots but never decode image payloads. Keep
# their fixture isolated from runtime assets and independent of LFS/geodata.
set(METROPLEX_BUILDING_DETAIL_FIXTURE "${CMAKE_CURRENT_BINARY_DIR}/fixtures/building_detail")
add_custom_target(metroplex_building_detail_fixture
    COMMAND ${CMAKE_COMMAND}
        "-DMANIFEST=${CMAKE_SOURCE_DIR}/assets_source/textures/buildings/textures.manifest"
        "-DDESTINATION=${METROPLEX_BUILDING_DETAIL_FIXTURE}"
        -P "${CMAKE_SOURCE_DIR}/tests/stage_building_detail_fixture.cmake"
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_SOURCE_DIR}/assets_source/models/houses"
        "${METROPLEX_BUILDING_DETAIL_FIXTURE}/models/houses"
    VERBATIM)
add_dependencies(metroplex_building_detail_tests metroplex_building_detail_fixture)
target_compile_definitions(metroplex_building_detail_tests PRIVATE
    METROPLEX_BUILDING_DETAIL_FIXTURE="${METROPLEX_BUILDING_DETAIL_FIXTURE}")

add_executable(metroplex_central_station_access_tests tests/central_station_access_tests.cpp)
target_link_libraries(metroplex_central_station_access_tests PRIVATE metroplex_engine)
add_test(NAME central_station_access COMMAND metroplex_central_station_access_tests)
add_executable(metroplex_central_station_runtime_tests tests/central_station_runtime_tests.cpp)
target_link_libraries(metroplex_central_station_runtime_tests PRIVATE metroplex_engine)
add_test(NAME central_station_runtime COMMAND metroplex_central_station_runtime_tests)
if(WIN32)
    target_sources(metroplex_tests PRIVATE engine/platform/windows/win32_window.cpp)
    target_link_libraries(metroplex_tests PRIVATE imm32)
    add_executable(metroplex_startup_loading_tests tests/startup_loading_window_tests.cpp
        engine/platform/windows/startup_loading_window.cpp)
    target_link_libraries(metroplex_startup_loading_tests PRIVATE metroplex_engine user32 gdi32)
    add_test(NAME metroplex_startup_loading COMMAND metroplex_startup_loading_tests)
    set_tests_properties(metroplex_startup_loading PROPERTIES TIMEOUT 30 RUN_SERIAL TRUE)
endif()

add_executable(metroplex_asset_station_train_tests tests/asset_station_train_tests.cpp)
target_link_libraries(metroplex_asset_station_train_tests PRIVATE metroplex_engine)

add_executable(metroplex_rail_line_builder_tests tests/rail_line_builder_tests.cpp)
target_link_libraries(metroplex_rail_line_builder_tests PRIVATE metroplex_engine)

add_executable(metroplex_rail_vehicle_runtime_tests tests/rail_vehicle_runtime_tests.cpp)
target_link_libraries(metroplex_rail_vehicle_runtime_tests PRIVATE metroplex_engine)

add_executable(metroplex_system_font_rasterization_tests tests/system_font_rasterization_tests.cpp)
target_link_libraries(metroplex_system_font_rasterization_tests PRIVATE metroplex_engine)
if(WIN32)
    target_compile_definitions(metroplex_system_font_rasterization_tests PRIVATE METROPLEX_TEST_SYSTEM_FONTS=1)
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND METROPLEX_ENABLE_SYSTEM_FONTS AND FREETYPE_FOUND AND Fontconfig_FOUND)
    target_compile_definitions(metroplex_system_font_rasterization_tests PRIVATE
        METROPLEX_TEST_SYSTEM_FONTS=1 METROPLEX_TEST_FREETYPE_FONT=1)
endif()
if(BUILD_TESTING)
    add_test(NAME metroplex_system_font_rasterization_tests COMMAND metroplex_system_font_rasterization_tests)
    set_tests_properties(metroplex_system_font_rasterization_tests PROPERTIES
        TIMEOUT 120 LABELS "ui;graphics;regression")
endif()

add_executable(metroplex_render_benchmark_rail_fixture_tests
    tests/render_benchmark_rail_fixture_tests.cpp)
target_link_libraries(metroplex_render_benchmark_rail_fixture_tests PRIVATE metroplex_engine)

add_executable(metroplex_asset_preview_tests tests/asset_preview_tests.cpp)
target_link_libraries(metroplex_asset_preview_tests PRIVATE metroplex_engine)

add_executable(metroplex_fallback_building_mesh_tests
    tests/fallback_building_mesh_tests.cpp)
target_link_libraries(metroplex_fallback_building_mesh_tests PRIVATE metroplex_engine)

add_executable(metroplex_asset_command_tests tests/asset_command_tests.cpp)
target_link_libraries(metroplex_asset_command_tests PRIVATE metroplex_engine)

add_executable(metroplex_terrain_render_staging_tests tests/terrain_render_staging_tests.cpp)
target_link_libraries(metroplex_terrain_render_staging_tests PRIVATE metroplex_engine)

add_executable(metroplex_japan_playable_dem_tests tests/japan_playable_dem_tests.cpp)
target_link_libraries(metroplex_japan_playable_dem_tests PRIVATE metroplex_engine)
target_compile_definitions(metroplex_japan_playable_dem_tests PRIVATE
    METROPLEX_SOURCE_ROOT="${CMAKE_SOURCE_DIR}")

add_executable(metroplex_benchmark
    tools/benchmark/main.cpp
    tools/benchmark/terrain_blueprint_report.cpp
)
target_link_libraries(metroplex_benchmark PRIVATE metroplex_engine)

add_executable(metroplex_core_benchmark tools/core_simulation_benchmark.cpp)
target_link_libraries(metroplex_core_benchmark PRIVATE metroplex_engine)

add_executable(metroplex_building_benchmark tools/building_benchmark.cpp)
target_link_libraries(metroplex_building_benchmark PRIVATE metroplex_engine)
if(WIN32)
    target_link_libraries(metroplex_benchmark PRIVATE psapi)
endif()

add_executable(metroplex_asset_compiler
    tools/asset_compiler/main.cpp
    tools/asset_compiler/ui_icon_compiler.cpp
)
target_link_libraries(metroplex_asset_compiler PRIVATE metroplex_engine)
if(WIN32)
    target_link_libraries(metroplex_asset_compiler PRIVATE windowscodecs ole32)
endif()

add_executable(metroplex_asset_cli tools/asset_cli/main.cpp)
target_link_libraries(metroplex_asset_cli PRIVATE metroplex_engine)

# Opt-in research probe; it writes only an explicitly supplied experiment directory.
if(TARGET metroplex_dx12)
    add_executable(metroplex_lod_bake_probe tools/lod_bake_probe/main.cpp)
    target_link_libraries(metroplex_lod_bake_probe PRIVATE metroplex_dx12 windowscodecs ole32 psapi)
endif()
add_executable(metroplex_lod_quality_tests tests/lod_quality_tests.cpp)
target_include_directories(metroplex_lod_quality_tests PRIVATE "${CMAKE_SOURCE_DIR}")
add_executable(metroplex_index_storage_tests tests/index_storage_tests.cpp)
target_include_directories(metroplex_index_storage_tests PRIVATE "${CMAKE_SOURCE_DIR}")
if(BUILD_TESTING)
    add_test(NAME metroplex_runtime_asset_pipeline_tests COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/runtime_asset_pipeline_tests.py")
    set_tests_properties(metroplex_runtime_asset_pipeline_tests PROPERTIES ENVIRONMENT "CMAKE_COMMAND=${CMAKE_COMMAND}")
endif()

if(BUILD_TESTING)
    add_test(NAME metroplex_lod_quality_tests COMMAND metroplex_lod_quality_tests)
    add_test(NAME metroplex_index_storage_tests COMMAND metroplex_index_storage_tests)
endif()

add_executable(metroplex_shipping_probe tools/shipping_probe.cpp)
target_link_libraries(metroplex_shipping_probe PRIVATE metroplex_engine)

set(METROPLEX_UI_ICON_SOURCE_ROOT "${CMAKE_SOURCE_DIR}/assets_source/ui/icons")
set(METROPLEX_UI_ICON_MANIFEST "${METROPLEX_UI_ICON_SOURCE_ROOT}/icon_manifest.inc")
file(GLOB_RECURSE METROPLEX_UI_ICON_SVG_SOURCES CONFIGURE_DEPENDS
    "${METROPLEX_UI_ICON_SOURCE_ROOT}/*.svg"
)
set(METROPLEX_UI_ICON_GENERATED_DIR "${CMAKE_BINARY_DIR}/generated/assets/ui/icons")
set(METROPLEX_UI_ICON_GENERATED_ASSET "${METROPLEX_UI_ICON_GENERATED_DIR}/metroplex_ui_icons.masset")
add_custom_command(
    OUTPUT "${METROPLEX_UI_ICON_GENERATED_ASSET}"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${METROPLEX_UI_ICON_GENERATED_DIR}"
    COMMAND $<TARGET_FILE:metroplex_asset_compiler> --compile-ui-icons
        "${METROPLEX_UI_ICON_MANIFEST}"
        "${METROPLEX_UI_ICON_SOURCE_ROOT}"
        "${METROPLEX_UI_ICON_GENERATED_ASSET}"
    DEPENDS metroplex_asset_compiler "${METROPLEX_UI_ICON_MANIFEST}" ${METROPLEX_UI_ICON_SVG_SOURCES}
    COMMENT "Compiling selected Tabler SVGs into the Metroplex UI icon atlas"
    VERBATIM
)
add_custom_target(metroplex_ui_icon_asset ALL DEPENDS "${METROPLEX_UI_ICON_GENERATED_ASSET}")

if(WIN32 AND METROPLEX_ENABLE_WEB_UI)
    set(METROPLEX_WEB_UI_ICON_GENERATED_DIR "${CMAKE_BINARY_DIR}/generated/web_ui/icons")
    set(METROPLEX_WEB_UI_ICON_PNG "${METROPLEX_WEB_UI_ICON_GENERATED_DIR}/metroplex_ui_icons.png")
    set(METROPLEX_WEB_UI_ICON_METADATA "${METROPLEX_WEB_UI_ICON_GENERATED_DIR}/metroplex_ui_icons.js")
    add_custom_command(
        OUTPUT "${METROPLEX_WEB_UI_ICON_PNG}" "${METROPLEX_WEB_UI_ICON_METADATA}"
        COMMAND ${CMAKE_COMMAND} -E make_directory "${METROPLEX_WEB_UI_ICON_GENERATED_DIR}"
        COMMAND $<TARGET_FILE:metroplex_asset_compiler> --export-web-ui-icons
            "${METROPLEX_UI_ICON_GENERATED_ASSET}"
            "${METROPLEX_WEB_UI_ICON_PNG}"
            "${METROPLEX_WEB_UI_ICON_METADATA}"
        DEPENDS metroplex_asset_compiler "${METROPLEX_UI_ICON_GENERATED_ASSET}"
        COMMENT "Exporting the semantic UI icon atlas for WebView2"
        VERBATIM
    )
    add_custom_target(metroplex_web_ui_icon_assets
        DEPENDS "${METROPLEX_WEB_UI_ICON_PNG}" "${METROPLEX_WEB_UI_ICON_METADATA}")

    include(cmake/MetroplexWebUi.cmake)
    metroplex_add_web_ui_bundle()
    metroplex_stage_group(metroplex_web_ui_runtime_files web)
    add_dependencies(metroplex_web_ui_runtime_files metroplex_web_ui_icon_assets metroplex_web_ui_bundle)

    add_dependencies(metroplex metroplex_web_ui_runtime_files)
    add_dependencies(metroplex_web_ui_probe metroplex_web_ui_runtime_files)
endif()

# Stage only runtime-readable assets beside the executables. In particular,
# never copy assets_source/ui wholesale: source SVG/XML is an offline input and
# must not enter the runtime/package tree.
set(METROPLEX_STAGED_ASSET_ROOT "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/assets")
metroplex_stage_group(metroplex_runtime_assets assets)
# Keep required geodata validation incremental and fail closed after changes.
add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/geodata-verified.stamp"
    COMMAND ${CMAKE_COMMAND}
        "-DGEODATA_ROOT=${METROPLEX_STAGED_ASSET_ROOT}/geodata"
        "-DMANIFEST=${CMAKE_SOURCE_DIR}/assets_source/geodata/required_runtime_files.txt"
        -P "${CMAKE_SOURCE_DIR}/scripts/verify_required_geodata.cmake"
    COMMAND ${CMAKE_COMMAND} -E touch "${CMAKE_CURRENT_BINARY_DIR}/geodata-verified.stamp"
    DEPENDS ${metroplex_runtime_assets_OUTPUTS}
        "${CMAKE_SOURCE_DIR}/scripts/verify_required_geodata.cmake"
    VERBATIM)
add_custom_target(metroplex_required_geodata DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/geodata-verified.stamp")
add_dependencies(metroplex_runtime_assets metroplex_required_geodata)
add_dependencies(metroplex metroplex_runtime_assets)
if(WIN32)
    file(GLOB_RECURSE METROPLEX_BC7_SOURCES CONFIGURE_DEPENDS
        "${CMAKE_SOURCE_DIR}/assets_source/textures/buildings/*.png"
        "${CMAKE_SOURCE_DIR}/assets_source/textures/roads/*.png"
        "${CMAKE_SOURCE_DIR}/assets_source/textures/rail/*.png")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
        "${CMAKE_SOURCE_DIR}/assets_source/textures/buildings/textures.manifest")
    file(STRINGS "${CMAKE_SOURCE_DIR}/assets_source/textures/buildings/textures.manifest"
        METROPLEX_BC7_BUILDINGS REGEX "^texture\\|[1-9][0-9]*\\|")
    list(LENGTH METROPLEX_BC7_BUILDINGS METROPLEX_BC7_BUILDING_COUNT)
    math(EXPR METROPLEX_BC7_BUILDING_LAST "${METROPLEX_BC7_BUILDING_COUNT} - 1")
    set(METROPLEX_BC7_OUTPUTS)
    foreach(index RANGE ${METROPLEX_BC7_BUILDING_LAST})
        list(APPEND METROPLEX_BC7_OUTPUTS "${METROPLEX_STAGED_ASSET_ROOT}/textures/bc7/buildings/${index}.dds")
    endforeach()
    foreach(index RANGE 28)
        list(APPEND METROPLEX_BC7_OUTPUTS "${METROPLEX_STAGED_ASSET_ROOT}/textures/bc7/roads/${index}.dds")
    endforeach()
    add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/bc7-compiled.stamp"
        BYPRODUCTS ${METROPLEX_BC7_OUTPUTS}
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/scripts/compile_bc7_textures.py"
            --root "${CMAKE_SOURCE_DIR}"
            --output "${METROPLEX_STAGED_ASSET_ROOT}/textures/bc7"
            --texconv "${CMAKE_SOURCE_DIR}/build/tools/DirectXTex/texconv.exe"
        COMMAND ${CMAKE_COMMAND} -E touch "${CMAKE_CURRENT_BINARY_DIR}/bc7-compiled.stamp"
        DEPENDS ${METROPLEX_BC7_SOURCES}
            "${CMAKE_SOURCE_DIR}/assets_source/textures/buildings/textures.manifest"
            "${CMAKE_SOURCE_DIR}/engine/graphics/dx12/dx12_renderer.cpp"
            "${CMAKE_SOURCE_DIR}/engine/graphics/road_art_contract.h"
            "${CMAKE_SOURCE_DIR}/scripts/compile_bc7_textures.py"
            "${CMAKE_SOURCE_DIR}/scripts/verify_bc7_textures.py"
            "${CMAKE_SOURCE_DIR}/scripts/texture_manifest.py"
        VERBATIM)
    add_custom_target(metroplex_bc7_textures DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/bc7-compiled.stamp")
    add_dependencies(metroplex_bc7_textures metroplex_runtime_assets)
    add_dependencies(metroplex metroplex_bc7_textures)
    add_dependencies(metroplex_render_benchmark metroplex_bc7_textures)
endif()
add_dependencies(metroplex_render_benchmark metroplex_runtime_assets)
add_dependencies(metroplex_tests metroplex_runtime_assets)
add_dependencies(metroplex_asset_station_train_tests metroplex_runtime_assets)
add_dependencies(metroplex_rail_line_builder_tests metroplex_runtime_assets)
add_dependencies(metroplex_rail_vehicle_runtime_tests metroplex_runtime_assets)
add_dependencies(metroplex_render_benchmark_rail_fixture_tests metroplex_runtime_assets)
add_dependencies(metroplex_asset_preview_tests metroplex_runtime_assets)
add_dependencies(metroplex_fallback_building_mesh_tests metroplex_runtime_assets)
add_dependencies(metroplex_asset_command_tests metroplex_runtime_assets)
add_dependencies(metroplex_terrain_render_staging_tests metroplex_runtime_assets)

if(BUILD_TESTING)
    add_test(NAME metroplex_asset_catalog_tests COMMAND metroplex_tests --asset-catalog-only)
    add_test(NAME metroplex_asset_payload_tests COMMAND metroplex_tests --asset-payload-only)
    add_test(NAME metroplex_data_history_tests COMMAND metroplex_tests --data-history-only)
    set_tests_properties(metroplex_asset_payload_tests PROPERTIES LABELS "assets;payload")
    # asset_tests uses shared temporary paths, including in metroplex_tests.
    set_tests_properties(metroplex_asset_catalog_tests metroplex_asset_payload_tests
        PROPERTIES RUN_SERIAL TRUE)
    add_test(NAME metroplex_async_road_activity_tests COMMAND metroplex_async_road_activity_tests)
    add_test(NAME metroplex_persistent_road_activity_work_tests
        COMMAND metroplex_async_road_activity_tests --persistent-separation-only)
    set_tests_properties(metroplex_persistent_road_activity_work_tests PROPERTIES TIMEOUT 60 LABELS "graphics;roads;performance;regression")
    add_test(NAME metroplex_building_detail_tests COMMAND metroplex_building_detail_tests)
    # This test took 45 s alone and exceeded 60 s under concurrent regression.
    set_tests_properties(metroplex_building_detail_tests PROPERTIES TIMEOUT 120 LABELS "graphics;async;regression")
    set_tests_properties(metroplex_async_road_activity_tests PROPERTIES TIMEOUT 60 LABELS "graphics;async;regression")
    add_test(NAME metroplex_tests COMMAND metroplex_tests)
    add_test(NAME metroplex_road_render_cache_tests COMMAND metroplex_tests --road-render-cache-only)
    set_tests_properties(metroplex_road_render_cache_tests PROPERTIES TIMEOUT 60 LABELS "cpu;graphics;road;regression")
    find_program(METROPLEX_NODE_EXECUTABLE NAMES node)
    if(METROPLEX_NODE_EXECUTABLE)
        add_test(NAME metroplex_city_networks_ui_tests
            COMMAND "${METROPLEX_NODE_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/city_networks_ui_tests.cjs")
        add_test(NAME metroplex_regional_network_ui_tests
            COMMAND "${METROPLEX_NODE_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/regional_network_ui_tests.cjs")
        set_tests_properties(metroplex_regional_network_ui_tests PROPERTIES LABELS "web-ui;municipality;regression")
        add_test(NAME metroplex_news_feed_ui
            COMMAND "${METROPLEX_NODE_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/scripts/verify_news_feed_ui.js")
        set_tests_properties(metroplex_news_feed_ui PROPERTIES LABELS "web-ui;news;regression")
        add_test(NAME metroplex_chart_transform_ui
            COMMAND "${METROPLEX_NODE_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/scripts/verify_chart_transform_ui.js")
        set_tests_properties(metroplex_chart_transform_ui PROPERTIES LABELS "web-ui;charts;regression")
        add_test(NAME metroplex_performance_speed_ui
            COMMAND "${METROPLEX_NODE_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/scripts/verify_performance_speed_ui.js")
        set_tests_properties(metroplex_performance_speed_ui PROPERTIES LABELS "web-ui;regression")
        add_test(NAME metroplex_stage1_ui
            COMMAND "${METROPLEX_NODE_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/scripts/verify_stage1_ui.js")
        set_tests_properties(metroplex_stage1_ui PROPERTIES LABELS "web-ui;regression")
    endif()
    add_test(NAME metroplex_ui_icon_asset_verify
        COMMAND $<TARGET_FILE:metroplex_asset_compiler> --verify-ui-icons
            "${METROPLEX_UI_ICON_MANIFEST}"
            "${METROPLEX_UI_ICON_SOURCE_ROOT}"
            "${METROPLEX_UI_ICON_GENERATED_ASSET}"
    )
    set_tests_properties(metroplex_ui_icon_asset_verify PROPERTIES LABELS "assets;ui;determinism")
    add_test(NAME metroplex_asset_station_train_tests COMMAND metroplex_asset_station_train_tests)
    set_tests_properties(metroplex_asset_station_train_tests PROPERTIES LABELS "asset-builder;rail")
    add_test(NAME metroplex_rail_line_builder_tests COMMAND metroplex_rail_line_builder_tests)
    add_test(NAME metroplex_rail_vehicle_runtime_tests COMMAND metroplex_rail_vehicle_runtime_tests)
    add_test(NAME metroplex_render_benchmark_rail_fixture_tests
        COMMAND metroplex_render_benchmark_rail_fixture_tests)
    add_test(NAME metroplex_asset_preview_tests COMMAND metroplex_asset_preview_tests)
    set_tests_properties(metroplex_asset_preview_tests PROPERTIES LABELS "asset-builder;graphics")
    add_test(NAME metroplex_fallback_building_mesh_tests
        COMMAND metroplex_fallback_building_mesh_tests)
    set_tests_properties(metroplex_fallback_building_mesh_tests PROPERTIES
        LABELS "building;graphics;determinism")
    add_test(NAME metroplex_asset_command_tests COMMAND metroplex_asset_command_tests)
    set_tests_properties(metroplex_asset_command_tests PROPERTIES LABELS "asset-builder;cli")
    add_test(NAME metroplex_terrain_render_staging_tests COMMAND metroplex_terrain_render_staging_tests)
    add_test(NAME metroplex_japan_playable_dem_tests COMMAND metroplex_japan_playable_dem_tests)
    set_tests_properties(metroplex_japan_playable_dem_tests PROPERTIES
        LABELS "terrain;geodata;save")
    if(TARGET metroplex_audio_probe)
        add_test(NAME metroplex_audio_contracts
            COMMAND $<TARGET_FILE:metroplex_audio_probe> --contracts-only)
        set_tests_properties(metroplex_audio_contracts PROPERTIES
            TIMEOUT 30 LABELS "audio;regression")
    endif()
    if(TARGET metroplex_voicevox_runtime_smoke)
        add_test(NAME metroplex_voicevox_runtime_smoke
            COMMAND $<TARGET_FILE:metroplex_voicevox_runtime_smoke>
                "${CMAKE_SOURCE_DIR}/assets_source")
        set_tests_properties(metroplex_voicevox_runtime_smoke PROPERTIES
            TIMEOUT 120 LABELS "audio;voicevox;regression")
    endif()
    add_test(NAME metroplex_building_long_smoke COMMAND $<TARGET_FILE:metroplex_building_benchmark> 1000 10000)
    set_tests_properties(metroplex_building_long_smoke PROPERTIES TIMEOUT 90 LABELS "building;long;determinism")
    add_test(NAME metroplex_lifecycle_smoke COMMAND $<TARGET_FILE:metroplex_benchmark> lifecycle 100000 --population 100000 --chunks 64 --ticks 64 --scenario all --json)
    set_tests_properties(metroplex_lifecycle_smoke PROPERTIES TIMEOUT 90 LABELS "lifecycle;determinism")
    add_test(NAME metroplex_fresh_process_save_create COMMAND $<TARGET_FILE:metroplex_shipping_probe> create-demo "${CMAKE_CURRENT_BINARY_DIR}/shipping_probe_demo.mplxsave")
    add_test(NAME metroplex_fresh_process_save_load COMMAND $<TARGET_FILE:metroplex_shipping_probe> validate "${CMAKE_CURRENT_BINARY_DIR}/shipping_probe_demo.mplxsave")
    set_tests_properties(metroplex_fresh_process_save_load PROPERTIES DEPENDS metroplex_fresh_process_save_create LABELS "save;fresh-process")
    add_test(NAME metroplex_demo_transfer_create
        COMMAND $<TARGET_FILE:metroplex_shipping_probe> create-demo-transfer
            "${CMAKE_CURRENT_BINARY_DIR}/demo_transfer_probe.mplxsave")
    set_tests_properties(metroplex_demo_transfer_create PROPERTIES
        FIXTURES_SETUP demo_transfer_save LABELS "demo;save;fresh-process")
    add_test(NAME metroplex_demo_transfer_validate
        COMMAND $<TARGET_FILE:metroplex_shipping_probe> validate-demo-transfer
            "${CMAKE_CURRENT_BINARY_DIR}/demo_transfer_probe.mplxsave")
    set_tests_properties(metroplex_demo_transfer_validate PROPERTIES
        FIXTURES_REQUIRED demo_transfer_save LABELS "demo;save;fresh-process")
    add_test(NAME metroplex_demo_ending_create
        COMMAND $<TARGET_FILE:metroplex_shipping_probe> create-demo-transfer-ending
            "${CMAKE_CURRENT_BINARY_DIR}/demo_ending_probe.mplxsave")
    set_tests_properties(metroplex_demo_ending_create PROPERTIES
        FIXTURES_SETUP demo_ending_save LABELS "demo;save;fresh-process")
    if(TARGET metroplex)
        add_test(NAME metroplex_demo_transfer_executable_validate
            COMMAND $<TARGET_FILE:metroplex>
                "--validate-save=${CMAKE_CURRENT_BINARY_DIR}/demo_transfer_probe.mplxsave")
        set_tests_properties(metroplex_demo_transfer_executable_validate PROPERTIES
            FIXTURES_REQUIRED demo_transfer_save LABELS "demo;save;fresh-process")
    endif()
    add_test(NAME metroplex_utility_node_allocation_probe
        COMMAND $<TARGET_FILE:metroplex_shipping_probe>
            validate-utility-node-allocation "${CMAKE_CURRENT_BINARY_DIR}/utility_node_probe.tmp")
    set_tests_properties(metroplex_utility_node_allocation_probe PROPERTIES
        LABELS "utilities;shipping;regression")
    add_test(NAME metroplex_corridor_save_v2_create COMMAND $<TARGET_FILE:metroplex_shipping_probe> create-corridor "${CMAKE_CURRENT_BINARY_DIR}/corridor_save_v2_probe.mplxsave")
    add_test(NAME metroplex_corridor_save_v2_load COMMAND $<TARGET_FILE:metroplex_shipping_probe> validate-corridor "${CMAKE_CURRENT_BINARY_DIR}/corridor_save_v2_probe.mplxsave")
    set_tests_properties(metroplex_corridor_save_v2_load PROPERTIES DEPENDS metroplex_corridor_save_v2_create LABELS "save;corridor;fresh-process;determinism")
    add_test(NAME metroplex_road_builder_e2e_create COMMAND $<TARGET_FILE:metroplex_shipping_probe> create-road-builder "${CMAKE_CURRENT_BINARY_DIR}/road_builder_e2e_probe.mplxsave")
    add_test(NAME metroplex_road_builder_e2e_load COMMAND $<TARGET_FILE:metroplex_shipping_probe> validate-road-builder "${CMAKE_CURRENT_BINARY_DIR}/road_builder_e2e_probe.mplxsave")
    set_tests_properties(metroplex_road_builder_e2e_load PROPERTIES DEPENDS metroplex_road_builder_e2e_create LABELS "save;corridor;road-builder;fresh-process;e2e")
    foreach(acceptance_difficulty IN ITEMS easy normal hard)
        add_test(NAME metroplex_standard_acceptance_${acceptance_difficulty}_create
            COMMAND $<TARGET_FILE:metroplex_shipping_probe> create-standard-acceptance
                "${CMAKE_CURRENT_BINARY_DIR}/standard_acceptance_${acceptance_difficulty}.mplxsave"
                ${acceptance_difficulty})
        add_test(NAME metroplex_standard_acceptance_${acceptance_difficulty}_load
            COMMAND $<TARGET_FILE:metroplex_shipping_probe> validate-standard-acceptance
                "${CMAKE_CURRENT_BINARY_DIR}/standard_acceptance_${acceptance_difficulty}.mplxsave"
                ${acceptance_difficulty})
        set_tests_properties(metroplex_standard_acceptance_${acceptance_difficulty}_create
            PROPERTIES LABELS "acceptance;standard;new-game;${acceptance_difficulty}")
        set_tests_properties(metroplex_standard_acceptance_${acceptance_difficulty}_load
            PROPERTIES
                DEPENDS metroplex_standard_acceptance_${acceptance_difficulty}_create
                LABELS "acceptance;standard;new-game;save;fresh-process;${acceptance_difficulty}")
    endforeach()
    foreach(experience_suite progression rail interaction input)
        add_test(NAME metroplex_${experience_suite}_experience_tests COMMAND metroplex_${experience_suite}_experience_tests)
        set_tests_properties(metroplex_${experience_suite}_experience_tests PROPERTIES LABELS "experience;regression" TIMEOUT 60)
    endforeach()
    add_test(NAME metroplex_session_recovery_tests COMMAND metroplex_session_recovery_tests)
    set_tests_properties(metroplex_session_recovery_tests PROPERTIES LABELS "experience;save;regression" TIMEOUT 60)
    add_test(NAME metroplex_city_load_safety
        COMMAND $<TARGET_FILE:metroplex_shipping_probe> validate-city-load-safety
            "${CMAKE_CURRENT_BINARY_DIR}/standard_acceptance_normal.mplxsave")
    set_tests_properties(metroplex_city_load_safety PROPERTIES
        DEPENDS metroplex_standard_acceptance_normal_create TIMEOUT 90 LABELS "save;regression;concurrency")
    if(WIN32)
        if(TARGET metroplex_web_ui_probe)
            add_test(NAME metroplex_web_ui_ready_handshake
                COMMAND $<TARGET_FILE:metroplex_web_ui_probe> --self-test)
            set_tests_properties(metroplex_web_ui_ready_handshake PROPERTIES
                TIMEOUT 30 LABELS "web-ui;startup;shipping")
            add_test(NAME metroplex_web_ui_failure_regression
                COMMAND $<TARGET_FILE:metroplex_web_ui_probe> --failure-self-test)
            set_tests_properties(metroplex_web_ui_failure_regression PROPERTIES
                TIMEOUT 35 LABELS "web-ui;startup;regression" RUN_SERIAL TRUE)
        endif()
        add_test(NAME metroplex_title_ui_capture
            COMMAND $<TARGET_FILE:metroplex>
                --ui-screenshot=${CMAKE_CURRENT_BINARY_DIR}/title_ui_capture.png)
        set_tests_properties(metroplex_title_ui_capture PROPERTIES
            TIMEOUT 40 RUN_SERIAL TRUE LABELS "web-ui;startup;shipping;regression"
            ENVIRONMENT "LOCALAPPDATA=${CMAKE_CURRENT_BINARY_DIR}/title_ui_capture_profile")
        add_test(NAME metroplex_startup_cancel_regression
            COMMAND $<TARGET_FILE:metroplex> --play-city=hachiyo --startup-cancel-test)
        set_tests_properties(metroplex_startup_cancel_regression PROPERTIES
            TIMEOUT 45 RUN_SERIAL TRUE LABELS "startup;regression"
            ENVIRONMENT "LOCALAPPDATA=${CMAKE_CURRENT_BINARY_DIR}/startup_cancel_profile")
        if(TARGET metroplex_web_ui_probe)
            add_test(NAME metroplex_web_ui_f2_hud_regression
                COMMAND $<TARGET_FILE:metroplex_web_ui_probe> --hud-self-test)
            set_tests_properties(metroplex_web_ui_f2_hud_regression PROPERTIES
                TIMEOUT 40 LABELS "web-ui;regression;dx12;ui" RUN_SERIAL TRUE)
        endif()
        add_test(NAME metroplex_city_live_restore_roundtrip
            COMMAND $<TARGET_FILE:metroplex>
                --save-self-test-source=${CMAKE_CURRENT_BINARY_DIR}/standard_acceptance_normal.mplxsave
                --flat-terrain)
        add_test(NAME metroplex_utility_distribution_live
            COMMAND $<TARGET_FILE:metroplex> --utility-distribution-self-test --flat-terrain)
        set_tests_properties(metroplex_utility_distribution_live PROPERTIES
            TIMEOUT 40 RUN_SERIAL TRUE LABELS "utilities;new-game;save;regression;dx12"
            ENVIRONMENT "LOCALAPPDATA=${CMAKE_CURRENT_BINARY_DIR}/utility_distribution_profile")
        set_tests_properties(metroplex_city_live_restore_roundtrip PROPERTIES
            DEPENDS metroplex_standard_acceptance_normal_create TIMEOUT 180 RUN_SERIAL TRUE
            ENVIRONMENT "LOCALAPPDATA=${CMAKE_CURRENT_BINARY_DIR}/city_live_restore_profile"
            LABELS "save;regression;dx12;live-restore")
        add_test(NAME metroplex_placed_asset_live_restore
            COMMAND $<TARGET_FILE:metroplex>
                --save-self-test-source=${CMAKE_CURRENT_BINARY_DIR}/standard_acceptance_normal.mplxsave
                --placed-asset-save-test --flat-terrain)
        set_tests_properties(metroplex_placed_asset_live_restore PROPERTIES
            DEPENDS metroplex_standard_acceptance_normal_create TIMEOUT 30 RUN_SERIAL TRUE
            ENVIRONMENT "LOCALAPPDATA=${CMAKE_CURRENT_BINARY_DIR}/placed_asset_live_restore_profile"
            LABELS "save;asset-builder;regression;dx12;live-restore")
        add_test(NAME metroplex_fatal_diagnostic
            COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/scripts/verify_fatal_diagnostic.py"
                --executable $<TARGET_FILE:metroplex>
                --profile "${CMAKE_CURRENT_BINARY_DIR}/fatal_diagnostic_profile")
        set_tests_properties(metroplex_fatal_diagnostic PROPERTIES
            TIMEOUT 45 RUN_SERIAL TRUE LABELS "dx12;failure;shipping;save")
        add_test(NAME metroplex_dx12_smoke COMMAND $<TARGET_FILE:metroplex> --smoke-test --flat-terrain)
        # A shader/root-signature change can trigger about 52 s of cold driver
        # PSO compilation on the acceptance iGPU. Keep functional checks bounded
        # while avoiding contention between independent renderer processes.
        set_tests_properties(metroplex_dx12_smoke PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE LABELS "dx12;smoke"
            ENVIRONMENT "LOCALAPPDATA=${CMAKE_CURRENT_BINARY_DIR}/dx12_smoke_profile")
        add_test(NAME metroplex_dx12_authored_tiles_smoke
            COMMAND $<TARGET_FILE:metroplex_dx12_authored_tiles_smoke>)
        set_tests_properties(metroplex_dx12_authored_tiles_smoke PROPERTIES
            RUN_SERIAL TRUE TIMEOUT 120 LABELS "dx12;smoke;buildings;regression")
        # Two complete renderers can require cold driver PSO compilation.
        # This is a bounded functional test, not a startup latency budget.
    endif()
endif()

metroplex_add_shader_targets()
if(TARGET metroplex_dx12_authored_tiles_smoke AND TARGET metroplex_runtime_shaders)
    add_dependencies(metroplex_dx12_authored_tiles_smoke metroplex_runtime_shaders)
endif()

install(FILES THIRD_PARTY.md DESTINATION bin/licenses)
    install(TARGETS metroplex metroplex_render_benchmark metroplex_tests metroplex_core_simulation_tests metroplex_benchmark metroplex_core_benchmark metroplex_building_benchmark metroplex_asset_compiler metroplex_asset_cli metroplex_shipping_probe
    RUNTIME DESTINATION bin
)

add_executable(metroplex_building_capture_export tools/scripts/building_capture_export.cpp)
target_link_libraries(metroplex_building_capture_export PRIVATE metroplex_engine)

# Shared private-water/sanitation capital must not duplicate industry surplus.
if(BUILD_TESTING)
    add_executable(metroplex_private_utility_capital_tests tests/private_utility_capital_allocation_tests.cpp)
    target_link_libraries(metroplex_private_utility_capital_tests PRIVATE metroplex_engine)
    add_test(NAME metroplex_private_utility_capital_tests COMMAND metroplex_private_utility_capital_tests)
    set_tests_properties(metroplex_private_utility_capital_tests PROPERTIES TIMEOUT 60 LABELS "economy;utilities;regression")
endif()

# Final business signals include measured water losses and waste costs.

# Adoption unit: blocked-redevelopment

# Adoption unit: clearance-cache

# Adoption unit: terrain-lod-extent-ceiling-only

# Opt-in roads/zones acceptance observer; no game state mutation.
if(BUILD_TESTING)
    add_executable(metroplex_roads_zones_gate_tests tests/roads_zones_gate_tests.cpp)
    target_include_directories(metroplex_roads_zones_gate_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    target_compile_features(metroplex_roads_zones_gate_tests PRIVATE cxx_std_20)
    add_test(NAME metroplex_roads_zones_gate_tests COMMAND metroplex_roads_zones_gate_tests)
    set_tests_properties(metroplex_roads_zones_gate_tests PROPERTIES TIMEOUT 10 LABELS "cpu;acceptance;regression")
endif()
# Additive small CPU regression; existing test targets/default suites unchanged.

# Keep current built-ins covered independently of archived review fixtures.
if(BUILD_TESTING)
    add_executable(metroplex_current_building_catalog_tests tests/current_building_catalog_tests.cpp)
    target_link_libraries(metroplex_current_building_catalog_tests PRIVATE metroplex_engine)
    add_test(NAME metroplex_current_building_catalog_tests COMMAND metroplex_current_building_catalog_tests "${CMAKE_SOURCE_DIR}/assets_source")
    # The full 94-asset geometry review can exceed 120 s even when run alone;
    # allow for concurrent CPU regression tests without dropping coverage.
    set_tests_properties(metroplex_current_building_catalog_tests PROPERTIES TIMEOUT 360 LABELS "asset-builder;graphics;regression")
endif()

# Bounded privately financed, physically delivered construction procurement.
if(BUILD_TESTING)
    add_executable(metroplex_private_procurement_bootstrap_tests tests/private_procurement_bootstrap_tests.cpp)
    target_link_libraries(metroplex_private_procurement_bootstrap_tests PRIVATE metroplex_engine)
    add_test(NAME metroplex_private_procurement_bootstrap_tests COMMAND metroplex_private_procurement_bootstrap_tests)
    set_tests_properties(metroplex_private_procurement_bootstrap_tests PROPERTIES TIMEOUT 60 LABELS "economy;building;save;regression")
    target_compile_definitions(metroplex_private_procurement_bootstrap_tests PRIVATE PRIVATE_PROCUREMENT_AVAILABLE=1)
    add_executable(metroplex_private_procurement_world_save_tests tests/private_procurement_world_save_tests.cpp)
    target_link_libraries(metroplex_private_procurement_world_save_tests PRIVATE metroplex_engine)
endif()

if(BUILD_TESTING)
    add_executable(metroplex_new_world_creation_tests tests/new_world_creation_tests.cpp)
    target_include_directories(metroplex_new_world_creation_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    target_compile_features(metroplex_new_world_creation_tests PRIVATE cxx_std_20)
    add_test(NAME metroplex_new_world_creation_tests COMMAND metroplex_new_world_creation_tests)
    set_tests_properties(metroplex_new_world_creation_tests PROPERTIES TIMEOUT 10 LABELS "ui;startup;regression")
endif()

if(METROPLEX_ACTOR_ADDRESS_SANITIZER)
    if(NOT MSVC OR NOT TARGET metroplex_async_road_activity_tests)
        message(FATAL_ERROR "Actor AddressSanitizer requires the MSVC CPU test target")
    endif()
    set_source_files_properties(engine/graphics/road_activity.cpp tests/async_road_activity_tests.cpp
        PROPERTIES COMPILE_OPTIONS "/fsanitize=address;/Zi"
        COMPILE_DEFINITIONS "_DISABLE_VECTOR_ANNOTATION;_DISABLE_STRING_ANNOTATION")
    target_link_options(metroplex_engine INTERFACE /INCREMENTAL:NO /DEBUG)
endif()

if(BUILD_TESTING)
    if(WIN32)
        add_executable(metroplex_dx12_pipeline_cache_tests tests/dx12_pipeline_cache_tests.cpp)
        target_include_directories(metroplex_dx12_pipeline_cache_tests PRIVATE "${CMAKE_SOURCE_DIR}")
        add_test(NAME metroplex_dx12_pipeline_cache_tests COMMAND metroplex_dx12_pipeline_cache_tests)
        set_tests_properties(metroplex_dx12_pipeline_cache_tests
            PROPERTIES TIMEOUT 30 LABELS "cpu;graphics;regression")
    endif()
    if(CMAKE_GENERATOR STREQUAL "Ninja")
    endif()
endif()

# Review execution metadata after every root-directory test registration.

if(BUILD_TESTING)
    add_executable(metroplex_authored_texture_encoding_tests tests/authored_texture_encoding_tests.cpp)
    target_include_directories(metroplex_authored_texture_encoding_tests PRIVATE "${CMAKE_SOURCE_DIR}")
    add_test(NAME metroplex_authored_texture_encoding_tests COMMAND metroplex_authored_texture_encoding_tests)
    set_tests_properties(metroplex_authored_texture_encoding_tests PROPERTIES
        TIMEOUT 30 LABELS "cpu;graphics;materials;regression")
    add_executable(metroplex_texture_pool_cache_tests tests/texture_pool_cache_tests.cpp)
    target_include_directories(metroplex_texture_pool_cache_tests PRIVATE "${CMAKE_SOURCE_DIR}")
    add_test(NAME metroplex_texture_pool_cache_tests COMMAND metroplex_texture_pool_cache_tests)
    set_tests_properties(metroplex_texture_pool_cache_tests PROPERTIES
        TIMEOUT 30 LABELS "cpu;graphics;materials;regression")
endif()

include(cmake/MetroplexTestMetadata.cmake)
