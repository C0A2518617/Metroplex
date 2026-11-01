# Execution requirements per test. A test without an entry just stays out of
# build.bat test-fast; prefer metroplex_add_test(... ), which labels it cpu.

# Requirements: cpu
foreach(test_name IN ITEMS
    central_station_access
    central_station_runtime
    metroplex_asset_command_tests
    metroplex_async_rail_mesh_tests
    metroplex_async_road_network_tests
    metroplex_async_terrain_vegetation_tests
    metroplex_async_transport_tests
    metroplex_async_zoning_overlay_tests
    metroplex_audio_contracts
    metroplex_building_base_tests
    metroplex_building_debris_tests
    metroplex_building_detail_tests
    metroplex_building_long_smoke
    metroplex_building_pick_index_tests
    metroplex_building_placement_tests
    metroplex_business_cycle_news_tests
    metroplex_chiba_road_fixture_tests
    metroplex_city_derived_work_tests
    metroplex_city_network_systems_tests
    metroplex_city_news_desk_tests
    metroplex_city_systems_runtime_tests
    metroplex_city_systems_save_tests
    metroplex_direct_construction_tests
    metroplex_disaster_tests
    metroplex_economy_extensions_tests
    metroplex_environment_tests
    metroplex_fallback_building_mesh_tests
    metroplex_finance_arrears_tests
    metroplex_gridlock_safety_tests
    metroplex_growth_economy_tests
    metroplex_hachiyo_fixture_tests
    metroplex_index_storage_tests
    metroplex_information_view_tests
    metroplex_input_experience_tests
    metroplex_interaction_experience_tests
    metroplex_interchange_access_tests
    metroplex_japan_playable_dem_tests
    metroplex_junction_traffic_control_tests
    metroplex_local_road_traffic_tests
    metroplex_lod_quality_tests
    metroplex_mesh_visibility_tests
    metroplex_music_player_tests
    metroplex_natural_terrain_tests
    metroplex_new200k_city_tests
    metroplex_new200k_parking_access_tests
    metroplex_newworld_shoreline_tests
    metroplex_nuclear_facility_tests
    metroplex_parcel_administrative_utility_tests
    metroplex_parcel_dressing_worker_tests
    metroplex_parcel_planning_tests
    metroplex_performance_statistics_tests
    metroplex_population_city_fixture_tests
    metroplex_population_demography_tests
    metroplex_population_utility_cadence_tests
    metroplex_private_utility_capital_tests
    metroplex_product_service_snapshot_tests
    metroplex_rail_experience_tests
    metroplex_rail_line_builder_tests
    metroplex_rail_modal_demand_tests
    metroplex_rail_station_extension_tests
    metroplex_rail_upgrade_tests
    metroplex_rail_vehicle_runtime_tests
    metroplex_regional_gameplay_tests
    metroplex_regional_tax_tests
    metroplex_render_benchmark_rail_fixture_tests
    metroplex_resource_profitability_tests
    metroplex_road_distribution_tests
    metroplex_road_driveway_access_tests
    metroplex_road_earthwork_transition_tests
    metroplex_road_ray_bounds_tests
    metroplex_road_statistics_tests
    metroplex_road_upgrade_tests
    metroplex_sparse_hydrology_tests
    metroplex_station_approach_tests
    metroplex_station_boundary_tests
    metroplex_station_equipment_tests
    metroplex_station_extension_preview_tests
    metroplex_station_information_tests
    metroplex_station_module_integration_tests
    metroplex_station_module_tests
    metroplex_station_paid_access_tests
    metroplex_station_pedestrian_integration_tests
    metroplex_station_pedestrian_routes_tests
    metroplex_station_pedestrian_runtime_tests
    metroplex_station_site_reservation_tests
    metroplex_statistics_consistency_tests
    metroplex_steam_runtime_tests
    metroplex_steam_standalone_tests
    metroplex_telecom_facility_tests
    metroplex_telecom_power_tests
    metroplex_telecommunications_tests
    metroplex_terrain_blueprint_tests
    metroplex_terrain_cutout_geometry_tests
    metroplex_terrain_footprint_tests
    metroplex_terrain_render_staging_tests
    metroplex_train_announcements_tests
    metroplex_train_formation_clearance_tests
    metroplex_train_selection_tests
    metroplex_ui_simulation_contract_tests
    metroplex_upload_delta_tests
    metroplex_utility_coverage_cache_tests
    metroplex_vegetation_visibility_tests
    metroplex_visual_inspector_tests
    metroplex_water_source_accounting_tests
    metroplex_water_streaming_tests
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
    metroplex_baked_lod_runtime_tests
    metroplex_building_catalog_compatibility_tests
    metroplex_color_space_tests
    metroplex_core_simulation_tests
    metroplex_growable_physical_bounds_tests
    metroplex_lifecycle_smoke
    metroplex_logging_tests
    metroplex_persistent_road_activity_work_tests
    metroplex_progression_experience_tests
    metroplex_pv_city_map_tests
    metroplex_save_recovery_tests
    metroplex_session_recovery_tests
    metroplex_station_civic_save_tests
    metroplex_world_save_building_bytes_tests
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
