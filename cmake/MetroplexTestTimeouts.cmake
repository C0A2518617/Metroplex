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
    metroplex_cafe_refinement_review 30
    metroplex_chart_transform_ui 30
    metroplex_chiba_road_fixture_tests 30
    metroplex_city_networks_ui_tests 30
    metroplex_city_news_desk_tests 30
    metroplex_civic_facility_render_tests 30
    metroplex_color_space_tests 30
    metroplex_commercial_graphic_material_tests 30
    metroplex_commuter_body_geometry_tests 30
    metroplex_core_simulation_tests 30
    metroplex_corridor_save_v2_create 30
    metroplex_corridor_save_v2_load 30
    metroplex_daily_shop_10 30
    metroplex_daily_shop_56 30
    metroplex_daily_shop_59 30
    metroplex_daily_shop_66 30
    metroplex_daily_shop_67 30
    metroplex_daily_shop_82 30
    metroplex_daily_shop_91 30
    metroplex_daily_shop_92 30
    metroplex_daily_shop_93 30
    metroplex_data_history_tests 30
    metroplex_demo_ending_create 30
    metroplex_demo_transfer_create 30
    metroplex_demo_transfer_executable_validate 30
    metroplex_demo_transfer_validate 30
    metroplex_direct_construction_tests 30
    metroplex_disaster_tests 30
    metroplex_disaster_water_mesh_tests 30
    metroplex_economy_extensions_tests 30
    metroplex_environment_tests 30
    metroplex_environment_visual_tests 30
    metroplex_fallback_building_mesh_tests 30
    metroplex_finance_arrears_tests 30
    metroplex_forest_lod_tests 30
    metroplex_fresh_process_save_create 30
    metroplex_fresh_process_save_load 30
    metroplex_gojo_polish_review 30
    metroplex_grocery_market_finish_review 190
    metroplex_grocery_material_contract_tests 30
    metroplex_grocery_material_tests 30
    metroplex_grocery_merchandising_review 160
    metroplex_grocery_operations_review 90
    metroplex_grocery_review 30
    metroplex_grocery_wear_review 160
    metroplex_high_commercial_13 30
    metroplex_high_commercial_14 30
    metroplex_high_commercial_32 30
    metroplex_high_commercial_33 30
    metroplex_high_commercial_45 30
    metroplex_high_commercial_46 30
    metroplex_high_commercial_60 30
    metroplex_high_commercial_69 30
    metroplex_high_commercial_74 30
    metroplex_high_commercial_76 30
    metroplex_high_commercial_coplanar_audit 30
    metroplex_high_office_review 130
    metroplex_index_storage_tests 30
    metroplex_industrial_rebuild_review 60
    metroplex_interchange_access_tests 30
    metroplex_japan_playable_dem_tests 30
    metroplex_japanese_road_sign_tests 30
    metroplex_junction_signal_display_tests 30
    metroplex_junction_traffic_control_tests 30
    metroplex_kawara_house_review 30
    metroplex_local_road_traffic_tests 230
    metroplex_lod_quality_image_tests 30
    metroplex_lod_quality_tests 30
    metroplex_low_office_review 30
    metroplex_maintenance_cover_tests 30
    metroplex_medium_commercial_11 30
    metroplex_medium_commercial_12 30
    metroplex_medium_commercial_39 30
    metroplex_medium_commercial_41 30
    metroplex_medium_commercial_49 30
    metroplex_medium_commercial_50 30
    metroplex_medium_commercial_53 30
    metroplex_medium_commercial_58 30
    metroplex_medium_commercial_68 30
    metroplex_medium_commercial_73 30
    metroplex_medium_commercial_75 30
    metroplex_medium_office_review 110
    metroplex_mesh_visibility_tests 30
    metroplex_minamo_polish_review 30
    metroplex_music_player_tests 30
    metroplex_new200k_city_tests 30
    metroplex_new200k_parking_access_tests 30
    metroplex_new_photo_houses_review 30
    metroplex_news_feed_ui 30
    metroplex_nuclear_facility_tests 30
    metroplex_older_neighborhood_review 30
    metroplex_parcel_life_dressing_tests 70
    metroplex_parcel_material_classification_tests 30
    metroplex_performance_speed_ui 30
    metroplex_performance_statistics_tests 30
    metroplex_photo_detached_review 30
    metroplex_photo_palette_review 30
    metroplex_piloti_house_review 30
    metroplex_population_city_fixture_tests 120
    metroplex_population_demography_tests 30
    metroplex_population_utility_cadence_tests 30
    metroplex_product_geometry_tests 30
    metroplex_product_service_snapshot_tests 30
    metroplex_pv_city_map_tests 30
    metroplex_rail_cant_tests 30
    metroplex_rail_line_builder_tests 30
    metroplex_rail_upgrade_tests 30
    metroplex_rail_vehicle_runtime_tests 30
    metroplex_render_benchmark_rail_fixture_tests 30
    metroplex_residential_props_tests 30
    metroplex_residential_rebuild_review 80
    metroplex_retail_operations_tests 30
    metroplex_retail_surface_wear_tests 30
    metroplex_riparian_dressing_tests 30
    metroplex_riparian_props_tests 30
    metroplex_road_builder_e2e_create 30
    metroplex_road_builder_e2e_load 30
    metroplex_road_distribution_tests 30
    metroplex_road_driveway_access_tests 30
    metroplex_road_earthwork_transition_tests 30
    metroplex_road_surface_offset_tests 30
    metroplex_road_upgrade_tests 30
    metroplex_rooftop_equipment_tests 30
    metroplex_runtime_asset_pipeline_tests 40
    metroplex_sparse_hydrology_tests 30
    metroplex_stage1_ui 30
    metroplex_staged_building_geometry_tests 30
    metroplex_standard_acceptance_easy_create 30
    metroplex_standard_acceptance_easy_load 30
    metroplex_standard_acceptance_hard_create 30
    metroplex_standard_acceptance_hard_load 30
    metroplex_standard_acceptance_normal_create 30
    metroplex_standard_acceptance_normal_load 30
    metroplex_statistics_consistency_tests 30
    metroplex_steam_runtime_tests 30
    metroplex_steam_standalone_tests 30
    metroplex_storefront_pedestrian_tests 950
    metroplex_tenant_appearance_tests 30
    metroplex_terrain_blueprint_tests 70
    metroplex_terrain_cutout_geometry_tests 30
    metroplex_terrain_footprint_tests 30
    metroplex_terrain_render_staging_tests 30
    metroplex_terrain_rocks_tests 30
    metroplex_tests 1350
    metroplex_townhouse_lot_review 30
    metroplex_townhouse_theme_review 30
    metroplex_train_announcements_tests 30
    metroplex_ui_icon_asset_verify 30
    metroplex_upload_delta_tests 30
    metroplex_utility_facility_render_tests 30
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
