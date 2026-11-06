# Execution requirements per test. A test without an entry just stays out of
# build.bat test-fast; prefer metroplex_add_test(... ), which labels it cpu.

# Requirements: cpu
foreach(test_name IN ITEMS
    central_station_access
    central_station_runtime
    metroplex_asset_command_tests
    metroplex_audio_contracts
    metroplex_building_detail_tests
    metroplex_building_long_smoke
    metroplex_city_network_systems_tests
    metroplex_city_systems_runtime_tests
    metroplex_city_systems_save_tests
    metroplex_fallback_building_mesh_tests
    metroplex_index_storage_tests
    metroplex_input_experience_tests
    metroplex_interaction_experience_tests
    metroplex_japan_playable_dem_tests
    metroplex_lod_quality_tests
    metroplex_parcel_administrative_utility_tests
    metroplex_parcel_planning_tests
    metroplex_private_utility_capital_tests
    metroplex_rail_experience_tests
    metroplex_rail_line_builder_tests
    metroplex_rail_modal_demand_tests
    metroplex_rail_vehicle_runtime_tests
    metroplex_regional_gameplay_tests
    metroplex_regional_tax_tests
    metroplex_render_benchmark_rail_fixture_tests
    metroplex_steam_runtime_tests
    metroplex_steam_standalone_tests
    metroplex_telecom_facility_tests
    metroplex_telecom_power_tests
    metroplex_telecommunications_tests
    metroplex_terrain_render_staging_tests
)
    if(TEST "${test_name}")
        set_property(TEST "${test_name}" APPEND PROPERTY LABELS "cpu")
    endif()
endforeach()

# Requirements: cpu;assets
foreach(test_name IN ITEMS
    metroplex_current_building_catalog_tests
)
    if(TEST "${test_name}")
        set_property(TEST "${test_name}" APPEND PROPERTY LABELS "cpu;assets")
    endif()
endforeach()

# Requirements: cpu;assets;filesystem
foreach(test_name IN ITEMS
    metroplex_asset_catalog_tests
    metroplex_asset_payload_tests
    metroplex_asset_preview_tests
    metroplex_data_history_tests
    metroplex_tests
    metroplex_ui_icon_asset_verify
)
    if(TEST "${test_name}")
        set_property(TEST "${test_name}" APPEND PROPERTY LABELS "cpu;assets;filesystem")
    endif()
endforeach()

# Requirements: cpu;assets;native-runtime
foreach(test_name IN ITEMS
    metroplex_voicevox_runtime_smoke
)
    if(TEST "${test_name}")
        set_property(TEST "${test_name}" APPEND PROPERTY LABELS "cpu;assets;native-runtime")
    endif()
endforeach()

# Requirements: cpu;filesystem
foreach(test_name IN ITEMS
    metroplex_achievement_tests
    metroplex_asset_station_train_tests
    metroplex_async_road_activity_tests
    metroplex_lifecycle_smoke
    metroplex_persistent_road_activity_work_tests
    metroplex_progression_experience_tests
    metroplex_session_recovery_tests
)
    if(TEST "${test_name}")
        set_property(TEST "${test_name}" APPEND PROPERTY LABELS "cpu;filesystem")
    endif()
endforeach()

# Requirements: cpu;filesystem;fresh-process
foreach(test_name IN ITEMS
    metroplex_city_load_safety
    metroplex_corridor_save_v2_create
    metroplex_corridor_save_v2_load
    metroplex_demo_ending_create
    metroplex_demo_transfer_create
    metroplex_demo_transfer_validate
    metroplex_fresh_process_save_create
    metroplex_fresh_process_save_load
    metroplex_road_builder_e2e_create
    metroplex_road_builder_e2e_load
    metroplex_standard_acceptance_easy_create
    metroplex_standard_acceptance_easy_load
    metroplex_standard_acceptance_hard_create
    metroplex_standard_acceptance_hard_load
    metroplex_standard_acceptance_normal_create
    metroplex_standard_acceptance_normal_load
    metroplex_utility_node_allocation_probe
)
    if(TEST "${test_name}")
        set_property(TEST "${test_name}" APPEND PROPERTY LABELS "cpu;filesystem;fresh-process")
    endif()
endforeach()

# Requirements: cpu;filesystem;tooling
foreach(test_name IN ITEMS
    metroplex_runtime_asset_pipeline_tests
)
    if(TEST "${test_name}")
        set_property(TEST "${test_name}" APPEND PROPERTY LABELS "cpu;filesystem;tooling")
    endif()
endforeach()

# Requirements: cpu;system-fonts
foreach(test_name IN ITEMS
    metroplex_system_font_rasterization_tests
)
    if(TEST "${test_name}")
        set_property(TEST "${test_name}" APPEND PROPERTY LABELS "cpu;system-fonts")
    endif()
endforeach()

# Requirements: cpu;tooling
foreach(test_name IN ITEMS
    metroplex_chart_transform_ui
    metroplex_city_networks_ui_tests
    metroplex_news_feed_ui
    metroplex_performance_speed_ui
    metroplex_regional_network_ui_tests
    metroplex_stage1_ui
)
    if(TEST "${test_name}")
        set_property(TEST "${test_name}" APPEND PROPERTY LABELS "cpu;tooling")
    endif()
endforeach()

# Requirements: desktop;filesystem
foreach(test_name IN ITEMS
    metroplex_startup_loading
)
    if(TEST "${test_name}")
        set_property(TEST "${test_name}" APPEND PROPERTY LABELS "desktop;filesystem")
    endif()
endforeach()

# Requirements: desktop;webview2;filesystem
foreach(test_name IN ITEMS
    metroplex_web_ui_failure_regression
    metroplex_web_ui_ready_handshake
)
    if(TEST "${test_name}")
        set_property(TEST "${test_name}" APPEND PROPERTY LABELS "desktop;webview2;filesystem")
    endif()
endforeach()

# Requirements: gpu;desktop;runtime-assets;filesystem
foreach(test_name IN ITEMS
    metroplex_demo_transfer_executable_validate # engine/app/main.cpp
    metroplex_startup_cancel_regression # engine/app/main.cpp
    metroplex_title_ui_capture # engine/app/main.cpp
)
    if(TEST "${test_name}")
        set_property(TEST "${test_name}" APPEND PROPERTY LABELS "gpu;desktop;runtime-assets;filesystem")
    endif()
endforeach()
