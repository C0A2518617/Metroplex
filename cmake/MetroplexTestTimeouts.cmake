include_guard(GLOBAL)

# Measured execution limits for tests registered without TIMEOUT.
# Generated from the 2026-10-29 full CTest runs (serial and -j 6 on a
# 12-core / 14 GB machine): TIMEOUT = max(30 s, 3 x the slower observed
# run, rounded up to 10 s). A limit never overrides one set at
# registration; a test absent from this list keeps no limit and stays out
# of the fast planner until it is measured or reviewed.
set(metroplex_measured_test_timeouts
    central_station_access 40
    central_station_runtime 30
    metroplex_achievement_tests 30
    metroplex_asset_catalog_tests 30
    metroplex_asset_command_tests 30
    metroplex_asset_payload_tests 30
    metroplex_asset_preview_tests 90
    metroplex_asset_station_train_tests 30
    metroplex_baked_lod_runtime_tests 30
    metroplex_building_debris_tests 30
    metroplex_building_placement_tests 30
    metroplex_business_cycle_news_tests 30
    metroplex_chart_transform_ui 30
    metroplex_chiba_road_fixture_tests 30
    metroplex_city_networks_ui_tests 30
    metroplex_city_news_desk_tests 30
    metroplex_color_space_tests 30
    metroplex_core_simulation_tests 30
    metroplex_corridor_save_v2_create 30
    metroplex_corridor_save_v2_load 30
    metroplex_data_history_tests 30
    metroplex_demo_ending_create 30
    metroplex_demo_transfer_create 30
    metroplex_demo_transfer_executable_validate 30
    metroplex_demo_transfer_validate 30
    metroplex_direct_construction_tests 30
    metroplex_disaster_tests 30
    metroplex_economy_extensions_tests 30
    metroplex_environment_tests 30
    metroplex_fallback_building_mesh_tests 30
    metroplex_finance_arrears_tests 30
    metroplex_fresh_process_save_create 30
    metroplex_fresh_process_save_load 30
    metroplex_index_storage_tests 30
    metroplex_interchange_access_tests 30
    metroplex_japan_playable_dem_tests 30
    metroplex_junction_traffic_control_tests 30
    metroplex_local_road_traffic_tests 230
    metroplex_lod_quality_tests 30
    metroplex_mesh_visibility_tests 30
    metroplex_music_player_tests 30
    metroplex_new200k_city_tests 30
    metroplex_new200k_parking_access_tests 30
    metroplex_news_feed_ui 30
    metroplex_nuclear_facility_tests 30
    metroplex_performance_speed_ui 30
    metroplex_performance_statistics_tests 30
    metroplex_population_city_fixture_tests 120
    metroplex_population_demography_tests 30
    metroplex_population_utility_cadence_tests 30
    metroplex_product_service_snapshot_tests 30
    metroplex_pv_city_map_tests 30
    metroplex_rail_line_builder_tests 30
    metroplex_rail_upgrade_tests 30
    metroplex_rail_vehicle_runtime_tests 30
    metroplex_render_benchmark_rail_fixture_tests 30
    metroplex_road_builder_e2e_create 30
    metroplex_road_builder_e2e_load 30
    metroplex_road_distribution_tests 30
    metroplex_road_driveway_access_tests 30
    metroplex_road_earthwork_transition_tests 30
    metroplex_road_upgrade_tests 30
    metroplex_runtime_asset_pipeline_tests 40
    metroplex_sparse_hydrology_tests 30
    metroplex_stage1_ui 30
    metroplex_standard_acceptance_easy_create 30
    metroplex_standard_acceptance_easy_load 30
    metroplex_standard_acceptance_hard_create 30
    metroplex_standard_acceptance_hard_load 30
    metroplex_standard_acceptance_normal_create 30
    metroplex_standard_acceptance_normal_load 30
    metroplex_statistics_consistency_tests 30
    metroplex_steam_runtime_tests 30
    metroplex_steam_standalone_tests 30
    metroplex_terrain_blueprint_tests 70
    metroplex_terrain_cutout_geometry_tests 30
    metroplex_terrain_footprint_tests 30
    metroplex_terrain_render_staging_tests 30
    metroplex_tests 1350
    metroplex_train_announcements_tests 30
    metroplex_ui_icon_asset_verify 30
    metroplex_upload_delta_tests 30
    metroplex_utility_node_allocation_probe 30
    metroplex_vegetation_visibility_tests 30
    metroplex_visual_inspector_tests 30
    metroplex_water_source_accounting_tests 30
    metroplex_water_streaming_tests 90
    metroplex_world_save_building_bytes_tests 30
)
list(LENGTH metroplex_measured_test_timeouts metroplex_measured_count)
math(EXPR metroplex_measured_last "${metroplex_measured_count} - 1")
foreach(index RANGE 0 ${metroplex_measured_last} 2)
    math(EXPR value_index "${index} + 1")
    list(GET metroplex_measured_test_timeouts ${index} test_name)
    list(GET metroplex_measured_test_timeouts ${value_index} test_timeout)
    if(TEST "${test_name}")
        get_property(existing_timeout TEST "${test_name}" PROPERTY TIMEOUT)
        if(NOT existing_timeout)
            set_property(TEST "${test_name}" PROPERTY TIMEOUT "${test_timeout}")
        endif()
    endif()
endforeach()
