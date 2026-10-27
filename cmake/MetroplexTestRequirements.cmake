# Explicit reviewed execution requirements for the root CTest registrations.
# CPU means no graphics device; it does not mean fast or asset-free.
# Review basis: target sources below + CMake link boundaries. metroplex_engine
# contains CPU geometry/rasterization; device creation lives in metroplex_dx12.
# Product/probe/window entry points are classified separately, including scripts
# that launch the product. No default classification is applied to new tests.
# Existing timeouts, fixtures, commands and serial scheduling remain unchanged.

# Requirements: cpu
foreach(test_name IN ITEMS
    central_station_access # tests/central_station_access_tests.cpp
    central_station_runtime # tests/central_station_runtime_tests.cpp
    metroplex_asset_command_tests # tests/asset_command_tests.cpp
    metroplex_async_rail_mesh_tests # tests/async_rail_mesh_tests.cpp
    metroplex_async_road_network_tests # tests/async_road_network_tests.cpp
    metroplex_async_terrain_vegetation_tests # tests/async_terrain_vegetation_tests.cpp
    metroplex_async_transport_tests # tests/async_transport_tests.cpp
    metroplex_async_zoning_overlay_tests # tests/async_zoning_overlay_tests.cpp
    metroplex_audio_contracts # tools/audio_probe.cpp
    metroplex_building_base_tests # tests/building_base_tests.cpp
    metroplex_building_debris_tests # tests/building_debris_tests.cpp
    metroplex_building_detail_tests # tests/building_detail_tests.cpp
    metroplex_building_long_smoke # tools/building_benchmark.cpp
    metroplex_building_pick_index_tests # tests/building_pick_index_tests.cpp
    metroplex_building_placement_tests # tests/building_placement_tests.cpp
    metroplex_business_cycle_news_tests # tests/business_cycle_news_tests.cpp
    metroplex_chiba_road_fixture_tests # tests/chiba_road_fixture_tests.cpp
    metroplex_citizen_appearance_tests # tests/citizen_appearance_tests.cpp
    metroplex_city_derived_work_tests # tests/city_derived_work_tests.cpp
    metroplex_city_network_systems_tests # tests/city_network_systems_tests.cpp
    metroplex_city_news_desk_tests # tests/city_news_desk_tests.cpp
    metroplex_city_systems_runtime_tests # tests/city_systems_runtime_tests.cpp
    metroplex_city_systems_save_tests # tests/city_systems_save_tests.cpp
    metroplex_civic_facility_render_tests # tests/civic_facility_render_tests.cpp
    metroplex_commuter_body_geometry_tests # tests/commuter_body_geometry_tests.cpp
    metroplex_direct_construction_tests # tests/direct_construction_tests.cpp
    metroplex_disaster_tests # tests/disaster_tests.cpp
    metroplex_disaster_water_mesh_tests # tests/disaster_water_mesh_tests.cpp
    metroplex_economy_extensions_tests # tests/economy_extensions_tests.cpp
    metroplex_environment_tests # tests/environment_tests.cpp
    metroplex_environment_visual_tests # tests/environment_visual_tests.cpp
    metroplex_fallback_building_mesh_tests # tests/fallback_building_mesh_tests.cpp
    metroplex_finance_arrears_tests # tests/finance_arrears_tests.cpp
    metroplex_fire_smoke_visual_tests # tests/fire_smoke_visual_tests.cpp
    metroplex_forest_lod_tests # tests/forest_lod_tests.cpp
    metroplex_gridlock_safety_tests # tests/gridlock_safety_tests.cpp
    metroplex_growth_economy_tests # tests/growth_economy_tests.cpp
    metroplex_hachiyo_fixture_tests # tests/hachiyo_fixture_tests.cpp
    metroplex_hachiyo_shoreline_continuity_tests # tests/hachiyo_shoreline_continuity_tests.cpp
    metroplex_high_commercial_coplanar_audit # tools/high_commercial_coplanar_audit.cpp
    metroplex_index_storage_tests # tests/index_storage_tests.cpp
    metroplex_information_view_tests # tests/information_view_tests.cpp
    metroplex_input_experience_tests # tests/input_experience_tests.cpp
    metroplex_interaction_experience_tests # tests/interaction_experience_tests.cpp
    metroplex_interchange_access_tests # tests/interchange_access_tests.cpp
    metroplex_japan_playable_dem_tests # tests/japan_playable_dem_tests.cpp
    metroplex_japanese_road_sign_tests # tests/japanese_road_sign_tests.cpp
    metroplex_junction_signal_display_tests # tests/junction_signal_display_tests.cpp
    metroplex_junction_traffic_control_tests # tests/junction_traffic_control_tests.cpp
    metroplex_junction_walkway_clearance_tests # tests/junction_walkway_clearance_tests.cpp
    metroplex_kansa_building_rebuild_tests # tests/kansa_building_rebuild_tests.cpp
    metroplex_local_road_traffic_tests # tests/local_road_traffic_tests.cpp
    metroplex_lod_geometry_continuity_tests # tests/lod_geometry_continuity_tests.cpp
    metroplex_lod_quality_tests # tests/lod_quality_tests.cpp
    metroplex_maintenance_cover_tests # tests/maintenance_cover_tests.cpp
    metroplex_mesh_visibility_tests # tests/mesh_visibility_tests.cpp
    metroplex_metropolitan_building_tests # tests/metropolitan_building_tests.cpp
    metroplex_music_player_tests # tests/music_player_tests.cpp
    metroplex_natural_terrain_tests # tests/natural_terrain_tests.cpp
    metroplex_near_grass_surface_mask_tests # tests/near_grass_surface_mask_tests.cpp
    metroplex_near_grass_tests # tests/near_grass_tests.cpp
    metroplex_new200k_city_tests # tests/new200k_city_tests.cpp
    metroplex_new200k_parking_access_tests # tests/new200k_parking_access_tests.cpp
    metroplex_newworld_shoreline_tests # tests/newworld_shoreline_tests.cpp
    metroplex_nuclear_facility_tests # tests/nuclear_facility_tests.cpp
    metroplex_parcel_administrative_utility_tests # tests/parcel_administrative_utility_tests.cpp
    metroplex_parcel_dressing_worker_tests # tests/parcel_dressing_worker_tests.cpp
    metroplex_parcel_material_classification_tests # tests/parcel_material_classification_tests.cpp
    metroplex_parcel_planning_tests # tests/parcel_planning_tests.cpp
    metroplex_performance_statistics_tests # tests/performance_statistics_tests.cpp
    metroplex_population_city_fixture_tests # tests/population_city_fixture_tests.cpp
    metroplex_population_demography_tests # tests/population_demography_tests.cpp
    metroplex_population_utility_cadence_tests # tests/population_utility_cadence_tests.cpp
    metroplex_private_utility_capital_tests # tests/private_utility_capital_allocation_tests.cpp
    metroplex_product_geometry_tests # tests/product_geometry_tests.cpp
    metroplex_product_service_snapshot_tests # tests/product_service_snapshot_tests.cpp
    metroplex_rail_cant_tests # tests/rail_cant_tests.cpp
    metroplex_rail_experience_tests # tests/rail_experience_tests.cpp
    metroplex_rail_line_builder_tests # tests/rail_line_builder_tests.cpp
    metroplex_rail_modal_demand_tests # tests/rail_modal_demand_tests.cpp
    metroplex_rail_station_extension_tests # tests/rail_station_extension_tests.cpp
    metroplex_rail_upgrade_tests # tests/rail_upgrade_tests.cpp
    metroplex_rail_vehicle_runtime_tests # tests/rail_vehicle_runtime_tests.cpp
    metroplex_regional_gameplay_tests # tests/regional_gameplay_tests.cpp
    metroplex_regional_tax_tests # tests/regional_tax_tests.cpp
    metroplex_render_benchmark_rail_fixture_tests # tests/render_benchmark_rail_fixture_tests.cpp
    metroplex_resource_profitability_tests # tests/resource_profitability_tests.cpp
    metroplex_retail_operations_tests # tests/retail_operations_tests.cpp
    metroplex_retail_surface_wear_tests # tests/retail_surface_wear_tests.cpp
    metroplex_riparian_dressing_tests # tests/riparian_dressing_tests.cpp
    metroplex_riparian_props_tests # tests/riparian_props_tests.cpp
    metroplex_road_distribution_tests # tests/road_distribution_tests.cpp
    metroplex_road_driveway_access_tests # tests/road_driveway_access_tests.cpp
    metroplex_road_earthwork_transition_tests # tests/road_earthwork_transition_tests.cpp
    metroplex_road_ray_bounds_tests # tests/road_ray_bounds_tests.cpp
    metroplex_road_statistics_tests # tests/road_statistics_tests.cpp
    metroplex_road_surface_offset_tests # tests/road_surface_offset_tests.cpp
    metroplex_road_upgrade_tests # tests/road_upgrade_tests.cpp
    metroplex_rooftop_equipment_tests # tests/rooftop_equipment_tests.cpp
    metroplex_sparse_hydrology_tests # tests/sparse_hydrology_tests.cpp
    metroplex_staged_building_geometry_tests # tests/staged_building_geometry_tests.cpp
    metroplex_station_approach_tests # tests/station_approach_tests.cpp
    metroplex_station_boarding_geometry_tests # tests/station_boarding_geometry_tests.cpp
    metroplex_station_boarding_marks_tests # tests/station_boarding_marks_tests.cpp
    metroplex_station_boundary_tests # tests/station_boundary_tests.cpp
    metroplex_station_catenary_detail_tests # tests/station_catenary_detail_tests.cpp
    metroplex_station_equipment_clearance_tests # tests/station_equipment_clearance_tests.cpp
    metroplex_station_equipment_tests # tests/station_equipment_tests.cpp
    metroplex_station_expansion_geometry_tests # tests/station_expansion_geometry_tests.cpp
    metroplex_station_extension_preview_tests # tests/station_extension_preview_tests.cpp
    metroplex_station_information_tests # tests/station_information_tests.cpp
    metroplex_station_mesh_allocation_tests # tests/station_mesh_allocation_tests.cpp
    metroplex_station_module_geometry_tests # tests/station_module_geometry_tests.cpp
    metroplex_station_module_integration_tests # tests/station_module_integration_tests.cpp
    metroplex_station_module_tests # tests/station_module_tests.cpp
    metroplex_station_paid_access_tests # tests/station_paid_access_tests.cpp
    metroplex_station_pedestrian_geometry_tests # tests/station_pedestrian_geometry_tests.cpp
    metroplex_station_pedestrian_integration_tests # tests/station_pedestrian_integration_tests.cpp
    metroplex_station_pedestrian_render_tests # tests/station_pedestrian_render_tests.cpp
    metroplex_station_pedestrian_routes_tests # tests/station_pedestrian_routes_tests.cpp
    metroplex_station_pedestrian_runtime_tests # tests/station_pedestrian_runtime_tests.cpp
    metroplex_station_photo_details_tests # tests/station_photo_details_tests.cpp
    metroplex_station_polish_geometry_tests # tests/station_polish_geometry_tests.cpp
    metroplex_station_site_reservation_tests # tests/station_site_reservation_tests.cpp
    metroplex_station_static_equipment_tests # tests/station_static_equipment_tests.cpp
    metroplex_station_steel_detail_tests # tests/station_steel_detail_tests.cpp
    metroplex_statistics_consistency_tests # tests/statistics_consistency_tests.cpp
    metroplex_steam_runtime_tests # tests/steam_runtime_tests.cpp
    metroplex_steam_standalone_tests # tests/steam_runtime_tests.cpp,engine/platform/steam/steam_runtime.cpp
    metroplex_street_lighting_colour_tests # tests/street_lighting_colour_tests.cpp
    metroplex_telecom_facility_tests # tests/telecom_facility_tests.cpp
    metroplex_telecom_power_tests # tests/telecom_power_tests.cpp
    metroplex_telecommunications_tests # tests/telecommunications_tests.cpp
    metroplex_tenant_appearance_tests # tests/tenant_appearance_tests.cpp
    metroplex_terrain_blueprint_tests # tests/terrain_blueprint_tests.cpp
    metroplex_terrain_cutout_geometry_tests # tests/terrain_cutout_geometry_tests.cpp
    metroplex_terrain_footprint_tests # tests/terrain_footprint_tests.cpp
    metroplex_terrain_render_staging_tests # tests/terrain_render_staging_tests.cpp
    metroplex_terrain_rocks_tests # tests/terrain_rocks_tests.cpp
    metroplex_train_announcements_tests # tests/train_announcements_tests.cpp
    metroplex_train_formation_clearance_tests # tests/train_formation_clearance_tests.cpp
    metroplex_train_selection_tests # tests/train_selection_tests.cpp
    metroplex_ui_simulation_contract_tests # tests/ui_simulation_contract_tests.cpp
    metroplex_upload_delta_tests # tests/upload_delta_tests.cpp
    metroplex_utility_coverage_cache_tests # tests/utility_coverage_cache_tests.cpp
    metroplex_utility_facility_render_tests # tests/utility_facility_render_tests.cpp
    metroplex_vegetation_visibility_tests # tests/vegetation_visibility_tests.cpp
    metroplex_vehicle_headlights_tests # tests/vehicle_headlights_tests.cpp
    metroplex_visual_inspector_tests # tests/visual_inspector_tests.cpp
    metroplex_water_source_accounting_tests # tests/water_source_accounting_tests.cpp
    metroplex_water_streaming_tests # tests/water_streaming_tests.cpp
    metroplex_world_visual_geometry_tests # tests/world_visual_geometry_tests.cpp
)
    if(TEST "${test_name}")
        set_property(TEST "${test_name}" APPEND PROPERTY LABELS "cpu")
    endif()
endforeach()

# Requirements: cpu;assets
foreach(test_name IN ITEMS
    metroplex_commercial_graphic_material_tests # tests/commercial_graphic_material_tests.cpp
    metroplex_current_building_catalog_tests # tests/current_building_catalog_tests.cpp
    metroplex_grocery_material_tests # tests/grocery_material_tests.cpp
)
    if(TEST "${test_name}")
        set_property(TEST "${test_name}" APPEND PROPERTY LABELS "cpu;assets")
    endif()
endforeach()

# Requirements: cpu;assets;filesystem
foreach(test_name IN ITEMS
    metroplex_asset_catalog_tests # tests/test_main.cpp,engine/platform/windows/win32_window.cpp
    metroplex_asset_payload_tests # tests/test_main.cpp,engine/platform/windows/win32_window.cpp
    metroplex_asset_preview_tests # tests/asset_preview_tests.cpp
    metroplex_cafe_refinement_review # tools/cafe_refinement_review.cpp
    metroplex_daily_shop_10 # tools/daily_shop_review.cpp
    metroplex_daily_shop_56 # tools/daily_shop_review.cpp
    metroplex_daily_shop_59 # tools/daily_shop_review.cpp
    metroplex_daily_shop_66 # tools/daily_shop_review.cpp
    metroplex_daily_shop_67 # tools/daily_shop_review.cpp
    metroplex_daily_shop_82 # tools/daily_shop_review.cpp
    metroplex_daily_shop_91 # tools/daily_shop_review.cpp
    metroplex_daily_shop_92 # tools/daily_shop_review.cpp
    metroplex_daily_shop_93 # tools/daily_shop_review.cpp
    metroplex_data_history_tests # tests/test_main.cpp,engine/platform/windows/win32_window.cpp
    metroplex_gojo_polish_review # tools/gojo_polish_review.cpp
    metroplex_grocery_market_finish_review # tools/grocery_operations_review.cpp
    metroplex_grocery_merchandising_review # tools/grocery_operations_review.cpp
    metroplex_grocery_operations_review # tools/grocery_operations_review.cpp
    metroplex_grocery_review # tools/grocery_review.cpp
    metroplex_grocery_wear_review # tools/grocery_operations_review.cpp
    metroplex_high_commercial_13 # tools/high_commercial_review.cpp
    metroplex_high_commercial_14 # tools/high_commercial_review.cpp
    metroplex_high_commercial_32 # tools/high_commercial_review.cpp
    metroplex_high_commercial_33 # tools/high_commercial_review.cpp
    metroplex_high_commercial_45 # tools/high_commercial_review.cpp
    metroplex_high_commercial_46 # tools/high_commercial_review.cpp
    metroplex_high_commercial_60 # tools/high_commercial_review.cpp
    metroplex_high_commercial_69 # tools/high_commercial_review.cpp
    metroplex_high_commercial_74 # tools/high_commercial_review.cpp
    metroplex_high_commercial_76 # tools/high_commercial_review.cpp
    metroplex_high_office_review # tools/high_office_review.cpp
    metroplex_industrial_rebuild_review # tools/industrial_rebuild_review.cpp
    metroplex_kawara_house_review # tools/kawara_house_review.cpp
    metroplex_low_office_review # tools/low_office_review.cpp
    metroplex_medium_commercial_11 # tools/medium_commercial_review.cpp
    metroplex_medium_commercial_12 # tools/medium_commercial_review.cpp
    metroplex_medium_commercial_39 # tools/medium_commercial_review.cpp
    metroplex_medium_commercial_41 # tools/medium_commercial_review.cpp
    metroplex_medium_commercial_49 # tools/medium_commercial_review.cpp
    metroplex_medium_commercial_50 # tools/medium_commercial_review.cpp
    metroplex_medium_commercial_53 # tools/medium_commercial_review.cpp
    metroplex_medium_commercial_58 # tools/medium_commercial_review.cpp
    metroplex_medium_commercial_68 # tools/medium_commercial_review.cpp
    metroplex_medium_commercial_73 # tools/medium_commercial_review.cpp
    metroplex_medium_commercial_75 # tools/medium_commercial_review.cpp
    metroplex_medium_office_review # tools/medium_office_review.cpp
    metroplex_minamo_polish_review # tools/minamo_polish_review.cpp
    metroplex_new_photo_houses_review # tools/new_photo_houses_review.cpp
    metroplex_older_neighborhood_review # tools/older_neighborhood_review.cpp
    metroplex_photo_detached_review # tools/photo_detached_review.cpp
    metroplex_photo_palette_review # tools/photo_palette_review.cpp
    metroplex_piloti_house_review # tools/piloti_house_review.cpp
    metroplex_residential_props_tests # tests/residential_props_tests.cpp
    metroplex_residential_rebuild_review # tools/residential_rebuild_review.cpp
    metroplex_storefront_pedestrian_tests # tests/storefront_pedestrian_tests.cpp
    metroplex_tests # tests/test_main.cpp,engine/platform/windows/win32_window.cpp
    metroplex_townhouse_lot_review # tools/townhouse_lot_review.cpp
    metroplex_townhouse_theme_review # tools/townhouse_theme_review.cpp
    metroplex_ui_icon_asset_verify # tools/asset_compiler/main.cpp,tools/asset_compiler/ui_icon_compiler.cpp
)
    if(TEST "${test_name}")
        set_property(TEST "${test_name}" APPEND PROPERTY LABELS "cpu;assets;filesystem")
    endif()
endforeach()

# Requirements: cpu;assets;native-runtime
foreach(test_name IN ITEMS
    metroplex_voicevox_runtime_smoke # tests/voicevox_runtime_smoke.cpp
)
    if(TEST "${test_name}")
        set_property(TEST "${test_name}" APPEND PROPERTY LABELS "cpu;assets;native-runtime")
    endif()
endforeach()

# Requirements: cpu;filesystem
foreach(test_name IN ITEMS
    metroplex_achievement_tests # tests/achievement_tests.cpp
    metroplex_asset_station_train_tests # tests/asset_station_train_tests.cpp
    metroplex_async_road_activity_tests # tests/async_road_activity_tests.cpp
    metroplex_baked_lod_runtime_tests # tests/baked_lod_runtime_tests.cpp
    metroplex_building_catalog_compatibility_tests # tests/building_catalog_compatibility_tests.cpp
    metroplex_color_space_tests # tests/color_space_tests.cpp
    metroplex_core_simulation_tests # tests/core_simulation_tests.cpp
    metroplex_growable_physical_bounds_tests # tests/growable_physical_bounds_tests.cpp
    metroplex_lifecycle_smoke # tools/benchmark/main.cpp,tools/benchmark/terrain_blueprint_report.cpp
    metroplex_logging_tests # tests/logging_tests.cpp
    metroplex_parcel_life_dressing_tests # tests/parcel_life_dressing_tests.cpp
    metroplex_persistent_road_activity_work_tests # tests/async_road_activity_tests.cpp
    metroplex_progression_experience_tests # tests/progression_experience_tests.cpp
    metroplex_pv_city_map_tests # tests/pv_city_map_tests.cpp
    metroplex_road_junction_wire_work_tests # tests/road_junction_wire_work_tests.cpp
    metroplex_save_recovery_tests # tests/save_recovery_tests.cpp
    metroplex_session_recovery_tests # tests/session_recovery_tests.cpp
    metroplex_station_civic_save_tests # tests/station_civic_save_tests.cpp
    metroplex_station_photo_material_tests # tests/station_photo_material_tests.cpp
    metroplex_world_save_building_bytes_tests # tests/world_save_building_bytes_tests.cpp
)
    if(TEST "${test_name}")
        set_property(TEST "${test_name}" APPEND PROPERTY LABELS "cpu;filesystem")
    endif()
endforeach()

# Requirements: cpu;filesystem;fresh-process
foreach(test_name IN ITEMS
    metroplex_city_load_safety # tools/shipping_probe.cpp
    metroplex_corridor_save_v2_create # tools/shipping_probe.cpp
    metroplex_corridor_save_v2_load # tools/shipping_probe.cpp
    metroplex_demo_ending_create # tools/shipping_probe.cpp
    metroplex_demo_transfer_create # tools/shipping_probe.cpp
    metroplex_demo_transfer_validate # tools/shipping_probe.cpp
    metroplex_fresh_process_save_create # tools/shipping_probe.cpp
    metroplex_fresh_process_save_load # tools/shipping_probe.cpp
    metroplex_road_builder_e2e_create # tools/shipping_probe.cpp
    metroplex_road_builder_e2e_load # tools/shipping_probe.cpp
    metroplex_standard_acceptance_easy_create # tools/shipping_probe.cpp
    metroplex_standard_acceptance_easy_load # tools/shipping_probe.cpp
    metroplex_standard_acceptance_hard_create # tools/shipping_probe.cpp
    metroplex_standard_acceptance_hard_load # tools/shipping_probe.cpp
    metroplex_standard_acceptance_normal_create # tools/shipping_probe.cpp
    metroplex_standard_acceptance_normal_load # tools/shipping_probe.cpp
    metroplex_utility_node_allocation_probe # tools/shipping_probe.cpp
)
    if(TEST "${test_name}")
        set_property(TEST "${test_name}" APPEND PROPERTY LABELS "cpu;filesystem;fresh-process")
    endif()
endforeach()

# Requirements: cpu;filesystem;tooling
foreach(test_name IN ITEMS
    metroplex_runtime_asset_pipeline_tests # tests/runtime_asset_pipeline_tests.py
)
    if(TEST "${test_name}")
        set_property(TEST "${test_name}" APPEND PROPERTY LABELS "cpu;filesystem;tooling")
    endif()
endforeach()

# Requirements: cpu;system-fonts
foreach(test_name IN ITEMS
    metroplex_system_font_rasterization_tests # tests/system_font_rasterization_tests.cpp
)
    if(TEST "${test_name}")
        set_property(TEST "${test_name}" APPEND PROPERTY LABELS "cpu;system-fonts")
    endif()
endforeach()

# Requirements: cpu;tooling
foreach(test_name IN ITEMS
    metroplex_chart_transform_ui # scripts/verify_chart_transform_ui.js
    metroplex_city_networks_ui_tests # tests/city_networks_ui_tests.cjs
    metroplex_grocery_material_contract_tests # tests/grocery_material_contract_tests.py
    metroplex_lod_quality_image_tests # tests/lod_quality_image_tests.py
    metroplex_news_feed_ui # scripts/verify_news_feed_ui.js
    metroplex_performance_speed_ui # scripts/verify_performance_speed_ui.js
    metroplex_stage1_ui # scripts/verify_stage1_ui.js
)
    if(TEST "${test_name}")
        set_property(TEST "${test_name}" APPEND PROPERTY LABELS "cpu;tooling")
    endif()
endforeach()

# Requirements: desktop;filesystem
foreach(test_name IN ITEMS
    metroplex_startup_loading # tests/startup_loading_window_tests.cpp,engine/platform/windows/startup_loading_window.cpp
)
    if(TEST "${test_name}")
        set_property(TEST "${test_name}" APPEND PROPERTY LABELS "desktop;filesystem")
    endif()
endforeach()

# Requirements: desktop;webview2;filesystem
foreach(test_name IN ITEMS
    metroplex_web_ui_failure_regression # tools/web_ui_probe/main.cpp
    metroplex_web_ui_ready_handshake # tools/web_ui_probe/main.cpp
)
    if(TEST "${test_name}")
        set_property(TEST "${test_name}" APPEND PROPERTY LABELS "desktop;webview2;filesystem")
    endif()
endforeach()

# Requirements: gpu;desktop;runtime-assets;filesystem
foreach(test_name IN ITEMS
    metroplex_photo_cursor_focus # scripts/verify_photo_cursor_focus.py launches the real game
    metroplex_demo_countdown_ui_capture # engine/app/main.cpp
    metroplex_demo_ending_ui_capture # engine/app/main.cpp
    metroplex_demo_transfer_executable_validate # engine/app/main.cpp
    metroplex_hachiyo_loading_regression # engine/app/main.cpp
    metroplex_shinkyo_startup_regression # engine/app/main.cpp
    metroplex_startup_cancel_regression # engine/app/main.cpp
    metroplex_title_ui_capture # engine/app/main.cpp
)
    if(TEST "${test_name}")
        set_property(TEST "${test_name}" APPEND PROPERTY LABELS "gpu;desktop;runtime-assets;filesystem")
    endif()
endforeach()
