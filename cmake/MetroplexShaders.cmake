function(metroplex_add_shader_targets)
    if(NOT WIN32)
        return()
    endif()

    find_program(METROPLEX_DXC_EXECUTABLE NAMES dxc
        PATHS
            "$ENV{WindowsSdkDir}bin/10.0.26100.0/x64"
            "$ENV{WindowsSdkDir}bin/10.0.22621.0/x64"
            "C:/Program Files (x86)/Windows Kits/10/bin/10.0.26100.0/x64"
            "C:/Program Files (x86)/Windows Kits/10/bin/10.0.22621.0/x64"
    )

    set(SHADER_OUTPUT_DIR "${CMAKE_BINARY_DIR}/generated/shaders")
    file(MAKE_DIRECTORY "${SHADER_OUTPUT_DIR}")
    if(METROPLEX_DXC_EXECUTABLE)
        add_custom_command(OUTPUT "${SHADER_OUTPUT_DIR}/road_visibility_cs.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T cs_6_0 -E main
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/road_visibility.hlsl" -Fo "${SHADER_OUTPUT_DIR}/road_visibility_cs.cso"
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/road_visibility.hlsl" VERBATIM)
        add_custom_command(OUTPUT "${SHADER_OUTPUT_DIR}/road_compact_cs.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T cs_6_0 -E compact
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/road_visibility.hlsl" -Fo "${SHADER_OUTPUT_DIR}/road_compact_cs.cso"
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/road_visibility.hlsl" VERBATIM)
        add_custom_command(OUTPUT "${SHADER_OUTPUT_DIR}/cloud_noise_cs.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T cs_6_0 -E main
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/cloud_noise.hlsl" -Fo "${SHADER_OUTPUT_DIR}/cloud_noise_cs.cso"
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/cloud_noise.hlsl" VERBATIM)
        # Separate VERSION1 pair. Legacy basic shader targets stay unchanged.
        file(GLOB WIND_HDR_SHADER_DEPENDENCIES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/*.h" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/*.hlsli")
        add_custom_command(OUTPUT "${SHADER_OUTPUT_DIR}/wind_hdr_v1_vs.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T vs_6_0 -E main
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/wind_hdr_v1.hlsl" -Fo "${SHADER_OUTPUT_DIR}/wind_hdr_v1_vs.cso"
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/wind_hdr_v1.hlsl" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/basic.hlsl" ${WIND_HDR_SHADER_DEPENDENCIES}
            VERBATIM)
        add_custom_command(OUTPUT "${SHADER_OUTPUT_DIR}/wind_hdr_v1_ps.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T ps_6_0 -E authoredOpaquePS
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/wind_hdr_v1.hlsl" -Fo "${SHADER_OUTPUT_DIR}/wind_hdr_v1_ps.cso"
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/wind_hdr_v1.hlsl" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/basic.hlsl" ${WIND_HDR_SHADER_DEPENDENCIES}
            VERBATIM)
        add_custom_target(metroplex_wind_hdr_v1_shaders DEPENDS "${SHADER_OUTPUT_DIR}/wind_hdr_v1_vs.cso" "${SHADER_OUTPUT_DIR}/wind_hdr_v1_ps.cso")
        add_custom_command(OUTPUT "${SHADER_OUTPUT_DIR}/terrain_shadow_ps.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T ps_6_0 -E terrainShadowPS
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/terrain.hlsl"
                -Fo "${SHADER_OUTPUT_DIR}/terrain_shadow_ps.cso"
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/terrain.hlsl"
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/terrain_material_field.hlsli"
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/woodland_ecology.h"
                
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/paddy_fields.h""${CMAKE_CURRENT_SOURCE_DIR}/engine/graphics/terrain_visualization.h"
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/atmosphere.h"
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/cinematic.hlsli" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/terrain_surface_contract.h" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/terrain_review_options.hlsli" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/scene_lighting.hlsli"
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/sun_shadow.hlsli"
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/shadow_filter.h"
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/information_view.hlsli"
            VERBATIM)
        add_custom_target(metroplex_terrain_shadow_shader DEPENDS "${SHADER_OUTPUT_DIR}/terrain_shadow_ps.cso")
        add_custom_command(OUTPUT "${SHADER_OUTPUT_DIR}/foliage_depth_ps.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T ps_6_0 -E foliageDepthPS
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/basic.hlsl" -Fo "${SHADER_OUTPUT_DIR}/foliage_depth_ps.cso"
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/basic.hlsl"
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/building_interior.hlsli" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/building_weathering.hlsli"
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/station_material.h" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/station_lighting.h" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/reference_house_lighting.hlsli" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/reference_cafe_lighting.hlsli" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/reference_workshop_lighting.hlsli" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/industrial_interior_lighting.hlsli"
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/combustion_effects.h"
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/road_actor_layout.h"
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/junction_signal_phase.h"
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/maintenance_cover_material.h"
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/atmosphere.h"
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/cinematic.hlsli" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/terrain_surface_contract.h" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/terrain_review_options.hlsli" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/scene_lighting.hlsli"
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/sun_shadow.hlsli"
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/shadow_filter.h"
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/information_view.hlsli"
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/vehicle_material.h"
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/parcel_material.h"
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/glazing_optics.h"
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/retail_operations.h"
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/minamo_operations.h"
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/minamo_lighting.hlsli"
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/retail_surface_wear.h"
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/vegetation_lod.h"
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/vegetation_terrain_normal.h"
            VERBATIM)
        add_custom_target(metroplex_foliage_shaders DEPENDS "${SHADER_OUTPUT_DIR}/foliage_depth_ps.cso")
        foreach(PHOTO_PASS IN ITEMS prepare bokeh)
            if(PHOTO_PASS STREQUAL "prepare")
                set(PHOTO_ENTRY photoPreparePS)
            else()
                set(PHOTO_ENTRY photoBokehPS)
            endif()
            add_custom_command(OUTPUT "${SHADER_OUTPUT_DIR}/photo_${PHOTO_PASS}_ps.cso"
                COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T ps_6_0 -E ${PHOTO_ENTRY}
                    "${CMAKE_CURRENT_SOURCE_DIR}/shaders/post_process.hlsl"
                    -Fo "${SHADER_OUTPUT_DIR}/photo_${PHOTO_PASS}_ps.cso"
                DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/vehicle_headlights.hlsli" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/post_process.hlsl"
                    "${CMAKE_CURRENT_SOURCE_DIR}/shaders/cinematic.hlsli" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/terrain_surface_contract.h" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/terrain_review_options.hlsli" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/scene_lighting.hlsli"
                    "${CMAKE_CURRENT_SOURCE_DIR}/shaders/display_transfer.h"
                    "${CMAKE_CURRENT_SOURCE_DIR}/shaders/atmosphere.h"
                VERBATIM)
        endforeach()
        add_custom_target(metroplex_photo_shaders DEPENDS
            "${SHADER_OUTPUT_DIR}/photo_prepare_ps.cso"
            "${SHADER_OUTPUT_DIR}/photo_bokeh_ps.cso")
        # Isolated single-toolbar GPU glass prototype; legacy shader rules stay unchanged.
        foreach(NATIVE_GLASS_PASS IN ITEMS blur composite)
            if(NATIVE_GLASS_PASS STREQUAL "blur")
                set(NATIVE_GLASS_ENTRY NativeGlassBlurPS)
            else()
                set(NATIVE_GLASS_ENTRY NativeGlassCompositePS)
            endif()
            add_custom_command(OUTPUT "${SHADER_OUTPUT_DIR}/native_glass_${NATIVE_GLASS_PASS}_ps.cso"
                COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T ps_6_0 -E ${NATIVE_GLASS_ENTRY}
                    "${CMAKE_CURRENT_SOURCE_DIR}/shaders/native_glass.hlsl"
                    -Fo "${SHADER_OUTPUT_DIR}/native_glass_${NATIVE_GLASS_PASS}_ps.cso"
                DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/native_glass.hlsl"
                VERBATIM)
        endforeach()
        add_custom_target(metroplex_native_glass_shaders DEPENDS
            "${SHADER_OUTPUT_DIR}/native_glass_blur_ps.cso"
            "${SHADER_OUTPUT_DIR}/native_glass_composite_ps.cso")
        add_custom_command(OUTPUT "${SHADER_OUTPUT_DIR}/road_actor_instanced_vs.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T vs_6_0 -E actorInstancedVS
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/basic.hlsl"
                -Fo "${SHADER_OUTPUT_DIR}/road_actor_instanced_vs.cso"
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/basic.hlsl"
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/building_interior.hlsli" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/building_weathering.hlsli"
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/station_material.h" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/station_lighting.h" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/reference_house_lighting.hlsli" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/reference_cafe_lighting.hlsli" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/reference_workshop_lighting.hlsli" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/industrial_interior_lighting.hlsli"
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/combustion_effects.h"
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/road_actor_layout.h"
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/vegetation_terrain_normal.h"
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/junction_signal_phase.h"
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/maintenance_cover_material.h"
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/vehicle_material.h"
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/parcel_material.h"
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/glazing_optics.h"
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/retail_operations.h"
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/minamo_operations.h"
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/minamo_lighting.hlsli"
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/retail_surface_wear.h"
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/sun_shadow.hlsli"
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/shadow_filter.h"
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/cinematic.hlsli" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/terrain_surface_contract.h" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/terrain_review_options.hlsli" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/scene_lighting.hlsli"
            VERBATIM)
        add_custom_command(OUTPUT "${SHADER_OUTPUT_DIR}/tile_dictionary_vs.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T vs_6_0 -E tileDictionaryVS
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/basic.hlsl" -Fo "${SHADER_OUTPUT_DIR}/tile_dictionary_vs.cso"
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/basic.hlsl" ${WIND_HDR_SHADER_DEPENDENCIES}
            VERBATIM)
        add_custom_target(metroplex_tile_dictionary_shader ALL DEPENDS "${SHADER_OUTPUT_DIR}/tile_dictionary_vs.cso")
        add_custom_command(OUTPUT "${SHADER_OUTPUT_DIR}/tile_shared_shape_vs.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T vs_6_0 -E tileSharedShapeVS
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/basic.hlsl" -Fo "${SHADER_OUTPUT_DIR}/tile_shared_shape_vs.cso"
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/basic.hlsl" ${WIND_HDR_SHADER_DEPENDENCIES}
            VERBATIM)
        add_custom_target(metroplex_tile_shared_shape_shader ALL DEPENDS "${SHADER_OUTPUT_DIR}/tile_shared_shape_vs.cso")
        add_custom_target(metroplex_actor_instance_shader ALL DEPENDS
            "${SHADER_OUTPUT_DIR}/road_actor_instanced_vs.cso")
        # Resolve quoted shader includes transitively. Each input is also a
        # configure dependency so a changed include list refreshes the graph.
        function(metroplex_shader_inputs result source)
            set(pending "${source}")
            set(found)
            while(pending)
                list(POP_FRONT pending current)
                cmake_path(ABSOLUTE_PATH current NORMALIZE)
                if(current IN_LIST found)
                    continue()
                endif()
                if(NOT EXISTS "${current}")
                    message(FATAL_ERROR "Missing shader include: ${current}")
                endif()
                list(APPEND found "${current}")
                set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${current}")
                file(STRINGS "${current}" includes REGEX "^[ 	]*#[ 	]*include[ 	]+\"")
                get_filename_component(directory "${current}" DIRECTORY)
                foreach(line IN LISTS includes)
                    string(REGEX MATCH "#[ 	]*include[ 	]+\"([^\"]+)\"" match "${line}")
                    if(match)
                        list(APPEND pending "${directory}/${CMAKE_MATCH_1}")
                    endif()
                endforeach()
            endwhile()
            set(${result} "${found}" PARENT_SCOPE)
        endfunction()
        metroplex_shader_inputs(shader_inputs "${CMAKE_CURRENT_SOURCE_DIR}/shaders/basic.hlsl")
        add_custom_command(OUTPUT "${SHADER_OUTPUT_DIR}/basic_vs.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T vs_6_0 -E main "${CMAKE_CURRENT_SOURCE_DIR}/shaders/basic.hlsl" -Fo "${SHADER_OUTPUT_DIR}/basic_vs.cso"
            DEPENDS ${shader_inputs} VERBATIM)
        metroplex_shader_inputs(shader_inputs "${CMAKE_CURRENT_SOURCE_DIR}/shaders/basic.hlsl")
        add_custom_command(OUTPUT "${SHADER_OUTPUT_DIR}/road_actor_vs.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T vs_6_0 -E actorInterpolatedVS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/basic.hlsl" -Fo "${SHADER_OUTPUT_DIR}/road_actor_vs.cso"
            DEPENDS ${shader_inputs} VERBATIM)
        metroplex_shader_inputs(shader_inputs "${CMAKE_CURRENT_SOURCE_DIR}/shaders/basic.hlsl")
        add_custom_command(OUTPUT "${SHADER_OUTPUT_DIR}/foliage_instanced_vs.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T vs_6_0 -E foliageInstancedVS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/basic.hlsl" -Fo "${SHADER_OUTPUT_DIR}/foliage_instanced_vs.cso"
            DEPENDS ${shader_inputs} VERBATIM)
        metroplex_shader_inputs(shader_inputs "${CMAKE_CURRENT_SOURCE_DIR}/shaders/basic.hlsl")
        add_custom_command(OUTPUT "${SHADER_OUTPUT_DIR}/foliage_billboard_vs.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T vs_6_0 -E foliageBillboardVS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/basic.hlsl" -Fo "${SHADER_OUTPUT_DIR}/foliage_billboard_vs.cso"
            DEPENDS ${shader_inputs} VERBATIM)
        metroplex_shader_inputs(shader_inputs "${CMAKE_CURRENT_SOURCE_DIR}/shaders/basic.hlsl")
        add_custom_command(OUTPUT "${SHADER_OUTPUT_DIR}/foliage_prepass_ps.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T ps_6_0 -E foliagePrepassPS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/basic.hlsl" -Fo "${SHADER_OUTPUT_DIR}/foliage_prepass_ps.cso"
            DEPENDS ${shader_inputs} VERBATIM)
        add_custom_command(OUTPUT "${SHADER_OUTPUT_DIR}/foliage_transition_ps.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T ps_6_0 -E foliageTransitionPS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/basic.hlsl" -Fo "${SHADER_OUTPUT_DIR}/foliage_transition_ps.cso"
            DEPENDS ${shader_inputs} VERBATIM)
        add_custom_command(OUTPUT "${SHADER_OUTPUT_DIR}/foliage_billboard_ps.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T ps_6_0 -E foliageBillboardPS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/basic.hlsl" -Fo "${SHADER_OUTPUT_DIR}/foliage_billboard_ps.cso"
            DEPENDS ${shader_inputs} VERBATIM)
        add_custom_target(metroplex_foliage_billboard_shader DEPENDS "${SHADER_OUTPUT_DIR}/foliage_billboard_ps.cso")
        metroplex_shader_inputs(shader_inputs "${CMAKE_CURRENT_SOURCE_DIR}/shaders/basic.hlsl")
        add_custom_command(OUTPUT "${SHADER_OUTPUT_DIR}/basic_ps.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T ps_6_0 -E mainPS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/basic.hlsl" -Fo "${SHADER_OUTPUT_DIR}/basic_ps.cso"
            DEPENDS ${shader_inputs} VERBATIM)
        add_custom_command(OUTPUT "${SHADER_OUTPUT_DIR}/overview_road_ps.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T ps_6_0 -E overviewRoadPS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/basic.hlsl" -Fo "${SHADER_OUTPUT_DIR}/overview_road_ps.cso"
            DEPENDS ${shader_inputs} VERBATIM)
        add_custom_command(OUTPUT "${SHADER_OUTPUT_DIR}/water_ps.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T ps_6_0 -E waterPS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/basic.hlsl" -Fo "${SHADER_OUTPUT_DIR}/water_ps.cso"
            DEPENDS ${shader_inputs} VERBATIM)
        add_custom_target(metroplex_overview_road_shader DEPENDS "${SHADER_OUTPUT_DIR}/overview_road_ps.cso" "${SHADER_OUTPUT_DIR}/water_ps.cso")
        metroplex_shader_inputs(shader_inputs "${CMAKE_CURRENT_SOURCE_DIR}/shaders/basic.hlsl")
        add_custom_command(OUTPUT "${SHADER_OUTPUT_DIR}/authored_opaque_ps.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T ps_6_0 -E authoredOpaquePS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/basic.hlsl" -Fo "${SHADER_OUTPUT_DIR}/authored_opaque_ps.cso"
            DEPENDS ${shader_inputs} VERBATIM)
        add_custom_command(OUTPUT "${SHADER_OUTPUT_DIR}/authored_opaque_light_ps.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T ps_6_0 -D METROPLEX_AUTHORED_LIGHT=1 -E authoredOpaqueLightPS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/basic.hlsl" -Fo "${SHADER_OUTPUT_DIR}/authored_opaque_light_ps.cso"
            DEPENDS ${shader_inputs} VERBATIM)
        add_custom_command(OUTPUT "${SHADER_OUTPUT_DIR}/aerial_authored_light_ps.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T ps_6_0 -D METROPLEX_AUTHORED_LIGHT=1 -E aerialAuthoredOpaqueLightPS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/basic.hlsl" -Fo "${SHADER_OUTPUT_DIR}/aerial_authored_light_ps.cso"
            DEPENDS ${shader_inputs} VERBATIM)
        add_custom_command(OUTPUT "${SHADER_OUTPUT_DIR}/aerial_building_detail_ps.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T ps_6_0 -D METROPLEX_AUTHORED_LIGHT=1 -E aerialBuildingDetailPS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/basic.hlsl" -Fo "${SHADER_OUTPUT_DIR}/aerial_building_detail_ps.cso"
            DEPENDS ${shader_inputs} VERBATIM)
        add_custom_target(metroplex_authored_light_shaders DEPENDS
            "${SHADER_OUTPUT_DIR}/authored_opaque_light_ps.cso" "${SHADER_OUTPUT_DIR}/aerial_authored_light_ps.cso"
            "${SHADER_OUTPUT_DIR}/aerial_building_detail_ps.cso")
        metroplex_shader_inputs(authored_prepass_inputs "${CMAKE_CURRENT_SOURCE_DIR}/shaders/authored_prepass_ps.hlsl")
        add_custom_command(OUTPUT "${SHADER_OUTPUT_DIR}/authored_prepass_ps.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T ps_6_0 -E authoredPrepassPS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/authored_prepass_ps.hlsl" -Fo "${SHADER_OUTPUT_DIR}/authored_prepass_ps.cso"
            DEPENDS ${authored_prepass_inputs} VERBATIM)
        add_custom_command(OUTPUT "${SHADER_OUTPUT_DIR}/aerial_authored_prepass_ps.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T ps_6_0 -E aerialAuthoredPrepassPS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/authored_prepass_ps.hlsl" -Fo "${SHADER_OUTPUT_DIR}/aerial_authored_prepass_ps.cso"
            DEPENDS ${authored_prepass_inputs} VERBATIM)
        add_custom_command(OUTPUT "${SHADER_OUTPUT_DIR}/authored_after_prepass_ps.cso" "${SHADER_OUTPUT_DIR}/aerial_authored_after_prepass_ps.cso"
            "${SHADER_OUTPUT_DIR}/authored_light_after_prepass_ps.cso" "${SHADER_OUTPUT_DIR}/aerial_authored_light_after_prepass_ps.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T ps_6_0 -E authoredAfterPrepassPS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/basic.hlsl" -Fo "${SHADER_OUTPUT_DIR}/authored_after_prepass_ps.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T ps_6_0 -E aerialAuthoredAfterPrepassPS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/basic.hlsl" -Fo "${SHADER_OUTPUT_DIR}/aerial_authored_after_prepass_ps.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T ps_6_0 -D METROPLEX_AUTHORED_LIGHT=1 -E authoredAfterPrepassPS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/basic.hlsl" -Fo "${SHADER_OUTPUT_DIR}/authored_light_after_prepass_ps.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T ps_6_0 -D METROPLEX_AUTHORED_LIGHT=1 -E aerialAuthoredAfterPrepassPS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/basic.hlsl" -Fo "${SHADER_OUTPUT_DIR}/aerial_authored_light_after_prepass_ps.cso"
            DEPENDS ${shader_inputs} VERBATIM)
        add_custom_target(metroplex_authored_prepass_shaders DEPENDS
            "${SHADER_OUTPUT_DIR}/authored_prepass_ps.cso" "${SHADER_OUTPUT_DIR}/aerial_authored_prepass_ps.cso"
            "${SHADER_OUTPUT_DIR}/authored_after_prepass_ps.cso" "${SHADER_OUTPUT_DIR}/aerial_authored_after_prepass_ps.cso"
            "${SHADER_OUTPUT_DIR}/authored_light_after_prepass_ps.cso" "${SHADER_OUTPUT_DIR}/aerial_authored_light_after_prepass_ps.cso")
        metroplex_shader_inputs(shader_inputs "${CMAKE_CURRENT_SOURCE_DIR}/shaders/basic.hlsl")
        add_custom_command(OUTPUT "${SHADER_OUTPUT_DIR}/opaque_overlay_ps.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T ps_6_0 -E opaqueOverlayPS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/basic.hlsl" -Fo "${SHADER_OUTPUT_DIR}/opaque_overlay_ps.cso"
            DEPENDS ${shader_inputs} VERBATIM)
        metroplex_shader_inputs(shader_inputs "${CMAKE_CURRENT_SOURCE_DIR}/shaders/basic.hlsl")
        add_custom_command(OUTPUT "${SHADER_OUTPUT_DIR}/opaque_overlay_depth_ps.cso" "${SHADER_OUTPUT_DIR}/stock_actor_depth_ps.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T ps_6_0 -E opaqueOverlayDepthPS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/basic.hlsl" -Fo "${SHADER_OUTPUT_DIR}/opaque_overlay_depth_ps.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T ps_6_0 -E stockActorDepthPS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/basic.hlsl" -Fo "${SHADER_OUTPUT_DIR}/stock_actor_depth_ps.cso"
            DEPENDS ${shader_inputs} VERBATIM)
        add_custom_command(OUTPUT
            "${SHADER_OUTPUT_DIR}/building_detail_prepass_ps.cso"
            "${SHADER_OUTPUT_DIR}/building_detail_after_prepass_ps.cso"
            "${SHADER_OUTPUT_DIR}/building_detail_light_after_prepass_ps.cso"
            "${SHADER_OUTPUT_DIR}/aerial_building_detail_prepass_ps.cso"
            "${SHADER_OUTPUT_DIR}/aerial_building_detail_after_prepass_ps.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T ps_6_0 -E buildingDetailPrepassPS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/basic.hlsl" -Fo "${SHADER_OUTPUT_DIR}/building_detail_prepass_ps.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T ps_6_0 -E buildingDetailAfterPrepassPS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/basic.hlsl" -Fo "${SHADER_OUTPUT_DIR}/building_detail_after_prepass_ps.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T ps_6_0 -D METROPLEX_AUTHORED_LIGHT=1 -E buildingDetailAfterPrepassPS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/basic.hlsl" -Fo "${SHADER_OUTPUT_DIR}/building_detail_light_after_prepass_ps.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T ps_6_0 -D METROPLEX_AUTHORED_LIGHT=1 -E aerialBuildingDetailPrepassPS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/basic.hlsl" -Fo "${SHADER_OUTPUT_DIR}/aerial_building_detail_prepass_ps.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T ps_6_0 -D METROPLEX_AUTHORED_LIGHT=1 -E aerialBuildingDetailAfterPrepassPS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/basic.hlsl" -Fo "${SHADER_OUTPUT_DIR}/aerial_building_detail_after_prepass_ps.cso"
            DEPENDS ${shader_inputs} VERBATIM)
        metroplex_shader_inputs(shader_inputs "${CMAKE_CURRENT_SOURCE_DIR}/shaders/basic.hlsl")
        add_custom_command(OUTPUT "${SHADER_OUTPUT_DIR}/transparent_overlay_ps.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T ps_6_0 -E transparentOverlayPS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/basic.hlsl" -Fo "${SHADER_OUTPUT_DIR}/transparent_overlay_ps.cso"
            DEPENDS ${shader_inputs} VERBATIM)
        metroplex_shader_inputs(shader_inputs "${CMAKE_CURRENT_SOURCE_DIR}/shaders/basic.hlsl")
        add_custom_command(OUTPUT "${SHADER_OUTPUT_DIR}/authored_glazing_ps.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T ps_6_0 -D METROPLEX_COLOURED_GLAZING=1 -E authoredGlazingPS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/basic.hlsl" -Fo "${SHADER_OUTPUT_DIR}/authored_glazing_ps.cso"
            DEPENDS ${shader_inputs} VERBATIM)
        metroplex_shader_inputs(shader_inputs "${CMAKE_CURRENT_SOURCE_DIR}/shaders/basic.hlsl")
        add_custom_command(OUTPUT "${SHADER_OUTPUT_DIR}/authored_glazing_photo_ps.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T ps_6_0 -D METROPLEX_COLOURED_GLAZING=1 -D METROPLEX_GLASS_SCENE_REFLECTION=1 -E authoredGlazingPS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/basic.hlsl" -Fo "${SHADER_OUTPUT_DIR}/authored_glazing_photo_ps.cso"
            DEPENDS ${shader_inputs} VERBATIM)
        metroplex_shader_inputs(shader_inputs "${CMAKE_CURRENT_SOURCE_DIR}/shaders/building.hlsl")
        add_custom_command(OUTPUT "${SHADER_OUTPUT_DIR}/building_vs.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T vs_6_0 -E main "${CMAKE_CURRENT_SOURCE_DIR}/shaders/building.hlsl" -Fo "${SHADER_OUTPUT_DIR}/building_vs.cso"
            DEPENDS ${shader_inputs} VERBATIM)
        metroplex_shader_inputs(shader_inputs "${CMAKE_CURRENT_SOURCE_DIR}/shaders/building.hlsl")
        add_custom_command(OUTPUT "${SHADER_OUTPUT_DIR}/building_ps.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T ps_6_0 -E mainPS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/building.hlsl" -Fo "${SHADER_OUTPUT_DIR}/building_ps.cso"
            DEPENDS ${shader_inputs} VERBATIM)
        metroplex_shader_inputs(shader_inputs "${CMAKE_CURRENT_SOURCE_DIR}/shaders/ui.hlsl")
        add_custom_command(OUTPUT "${SHADER_OUTPUT_DIR}/ui_vs.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T vs_6_0 -E main "${CMAKE_CURRENT_SOURCE_DIR}/shaders/ui.hlsl" -Fo "${SHADER_OUTPUT_DIR}/ui_vs.cso"
            DEPENDS ${shader_inputs} VERBATIM)
        metroplex_shader_inputs(shader_inputs "${CMAKE_CURRENT_SOURCE_DIR}/shaders/ui.hlsl")
        add_custom_command(OUTPUT "${SHADER_OUTPUT_DIR}/ui_ps.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T ps_6_0 -E mainPS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/ui.hlsl" -Fo "${SHADER_OUTPUT_DIR}/ui_ps.cso"
            DEPENDS ${shader_inputs} VERBATIM)
        metroplex_shader_inputs(shader_inputs "${CMAKE_CURRENT_SOURCE_DIR}/shaders/terrain.hlsl")
        add_custom_command(OUTPUT "${SHADER_OUTPUT_DIR}/terrain_vs.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T vs_6_0 -E main "${CMAKE_CURRENT_SOURCE_DIR}/shaders/terrain.hlsl" -Fo "${SHADER_OUTPUT_DIR}/terrain_vs.cso"
            DEPENDS ${shader_inputs} VERBATIM)
        metroplex_shader_inputs(shader_inputs "${CMAKE_CURRENT_SOURCE_DIR}/shaders/terrain.hlsl")
        add_custom_command(OUTPUT "${SHADER_OUTPUT_DIR}/terrain_ps.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T ps_6_0 -E mainPS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/terrain.hlsl" -Fo "${SHADER_OUTPUT_DIR}/terrain_ps.cso"
            DEPENDS ${shader_inputs} VERBATIM)
        metroplex_shader_inputs(shader_inputs "${CMAKE_CURRENT_SOURCE_DIR}/shaders/post_process.hlsl")
        add_custom_command(OUTPUT "${SHADER_OUTPUT_DIR}/post_process_vs.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T vs_6_0 -E mainVS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/post_process.hlsl" -Fo "${SHADER_OUTPUT_DIR}/post_process_vs.cso"
            DEPENDS ${shader_inputs} VERBATIM)
        metroplex_shader_inputs(shader_inputs "${CMAKE_CURRENT_SOURCE_DIR}/shaders/post_process.hlsl")
        add_custom_command(OUTPUT "${SHADER_OUTPUT_DIR}/ssao_ps.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T ps_6_0 -E ssaoPS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/post_process.hlsl" -Fo "${SHADER_OUTPUT_DIR}/ssao_ps.cso"
            DEPENDS ${shader_inputs} VERBATIM)
        metroplex_shader_inputs(shader_inputs "${CMAKE_CURRENT_SOURCE_DIR}/shaders/post_process.hlsl")
        add_custom_command(OUTPUT "${SHADER_OUTPUT_DIR}/temporal_ps.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T ps_6_0 -E temporalResolvePS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/post_process.hlsl" -Fo "${SHADER_OUTPUT_DIR}/temporal_ps.cso"
            DEPENDS ${shader_inputs} VERBATIM)
        add_custom_command(OUTPUT "${SHADER_OUTPUT_DIR}/dlaa_inputs_ps.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T ps_6_0 -E dlaaInputsPS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/post_process.hlsl" -Fo "${SHADER_OUTPUT_DIR}/dlaa_inputs_ps.cso"
            DEPENDS ${shader_inputs} VERBATIM)
        metroplex_shader_inputs(shader_inputs "${CMAKE_CURRENT_SOURCE_DIR}/shaders/post_process.hlsl")
        add_custom_command(OUTPUT "${SHADER_OUTPUT_DIR}/bloom_extract_ps.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T ps_6_0 -E bloomExtractPS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/post_process.hlsl" -Fo "${SHADER_OUTPUT_DIR}/bloom_extract_ps.cso"
            DEPENDS ${shader_inputs} VERBATIM)
        metroplex_shader_inputs(shader_inputs "${CMAKE_CURRENT_SOURCE_DIR}/shaders/post_process.hlsl")
        add_custom_command(OUTPUT "${SHADER_OUTPUT_DIR}/bloom_downsample_ps.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T ps_6_0 -E bloomDownsamplePS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/post_process.hlsl" -Fo "${SHADER_OUTPUT_DIR}/bloom_downsample_ps.cso"
            DEPENDS ${shader_inputs} VERBATIM)
        metroplex_shader_inputs(shader_inputs "${CMAKE_CURRENT_SOURCE_DIR}/shaders/post_process.hlsl")
        add_custom_command(OUTPUT "${SHADER_OUTPUT_DIR}/tone_map_ps.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T ps_6_0 -E toneMapPS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/post_process.hlsl" -Fo "${SHADER_OUTPUT_DIR}/tone_map_ps.cso"
            DEPENDS ${shader_inputs} VERBATIM)
        add_custom_target(metroplex_shaders ALL DEPENDS "${SHADER_OUTPUT_DIR}/basic_vs.cso" "${SHADER_OUTPUT_DIR}/road_actor_vs.cso" "${SHADER_OUTPUT_DIR}/foliage_instanced_vs.cso" "${SHADER_OUTPUT_DIR}/foliage_billboard_vs.cso" "${SHADER_OUTPUT_DIR}/foliage_transition_ps.cso" "${SHADER_OUTPUT_DIR}/foliage_prepass_ps.cso" "${SHADER_OUTPUT_DIR}/basic_ps.cso" "${SHADER_OUTPUT_DIR}/authored_opaque_ps.cso" "${SHADER_OUTPUT_DIR}/opaque_overlay_ps.cso" "${SHADER_OUTPUT_DIR}/opaque_overlay_depth_ps.cso" "${SHADER_OUTPUT_DIR}/transparent_overlay_ps.cso" "${SHADER_OUTPUT_DIR}/authored_glazing_ps.cso" "${SHADER_OUTPUT_DIR}/authored_glazing_photo_ps.cso" "${SHADER_OUTPUT_DIR}/terrain_vs.cso" "${SHADER_OUTPUT_DIR}/terrain_ps.cso" "${SHADER_OUTPUT_DIR}/post_process_vs.cso" "${SHADER_OUTPUT_DIR}/ssao_ps.cso" "${SHADER_OUTPUT_DIR}/temporal_ps.cso" "${SHADER_OUTPUT_DIR}/dlaa_inputs_ps.cso" "${SHADER_OUTPUT_DIR}/bloom_extract_ps.cso" "${SHADER_OUTPUT_DIR}/bloom_downsample_ps.cso" "${SHADER_OUTPUT_DIR}/tone_map_ps.cso")
        add_dependencies(metroplex_shaders metroplex_authored_prepass_shaders)
        add_dependencies(metroplex_shaders metroplex_authored_light_shaders)
        add_dependencies(metroplex_shaders metroplex_overview_road_shader)
        add_dependencies(metroplex_shaders metroplex_foliage_billboard_shader)
        # Keep runtime shader copies synchronized even when only an HLSL file
        # changes.  A POST_BUILD hook does not run when the executable itself
        # is up to date, which left stale shaders in bin/ after a shader-only
        # rebuild and made the portable package differ from generated output.
        add_custom_command(OUTPUT "${SHADER_OUTPUT_DIR}/aerial_authored_ps.cso" "${SHADER_OUTPUT_DIR}/aerial_glass_ps.cso" "${SHADER_OUTPUT_DIR}/aerial_actor_ps.cso" "${SHADER_OUTPUT_DIR}/aerial_actor_transparent_ps.cso" "${SHADER_OUTPUT_DIR}/aerial_actor_vs.cso" "${SHADER_OUTPUT_DIR}/aerial_vehicle_coverage_ps.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T ps_6_0 -E aerialAuthoredOpaquePS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/basic.hlsl" -Fo "${SHADER_OUTPUT_DIR}/aerial_authored_ps.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T ps_6_0 -E aerialAuthoredGlazingPS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/basic.hlsl" -Fo "${SHADER_OUTPUT_DIR}/aerial_glass_ps.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T ps_6_0 -E aerialActorOpaquePS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/basic.hlsl" -Fo "${SHADER_OUTPUT_DIR}/aerial_actor_ps.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T ps_6_0 -E aerialVehicleCoveragePS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/basic.hlsl" -Fo "${SHADER_OUTPUT_DIR}/aerial_vehicle_coverage_ps.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T ps_6_0 -E aerialActorTransparentPS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/basic.hlsl" -Fo "${SHADER_OUTPUT_DIR}/aerial_actor_transparent_ps.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T vs_6_0 -E aerialActorInstancedVS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/basic.hlsl" -Fo "${SHADER_OUTPUT_DIR}/aerial_actor_vs.cso"
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/basic.hlsl" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/aerial_authored.hlsli" ${WIND_HDR_SHADER_DEPENDENCIES}
            VERBATIM)
        add_custom_target(metroplex_aerial_shaders ALL DEPENDS "${SHADER_OUTPUT_DIR}/aerial_authored_ps.cso" "${SHADER_OUTPUT_DIR}/aerial_glass_ps.cso" "${SHADER_OUTPUT_DIR}/aerial_actor_ps.cso" "${SHADER_OUTPUT_DIR}/aerial_actor_transparent_ps.cso" "${SHADER_OUTPUT_DIR}/aerial_actor_vs.cso" "${SHADER_OUTPUT_DIR}/aerial_vehicle_coverage_ps.cso")
        # Perspective temporal resolve is compiled separately from the generic path.
        metroplex_shader_inputs(temporal_perspective_inputs "${CMAKE_CURRENT_SOURCE_DIR}/shaders/post_process.hlsl")
        add_custom_command(OUTPUT "${SHADER_OUTPUT_DIR}/temporal_perspective_ps.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T ps_6_0
                -D METROPLEX_PERSPECTIVE_POST=1 -E temporalResolvePS
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/post_process.hlsl"
                -Fo "${SHADER_OUTPUT_DIR}/temporal_perspective_ps.cso"
            DEPENDS ${temporal_perspective_inputs} VERBATIM)
        metroplex_shader_inputs(normal_composite_inputs "${CMAKE_CURRENT_SOURCE_DIR}/shaders/post_process.hlsl")
        foreach(stage IN ITEMS vs ps)
            if(stage STREQUAL "vs")
                set(lake_entry lakeReflectionVS)
            else()
                set(lake_entry lakeReflectionPS)
            endif()
            add_custom_command(OUTPUT "${SHADER_OUTPUT_DIR}/lake_reflection_${stage}.cso"
                COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T ${stage}_6_0 -E ${lake_entry}
                    "${CMAKE_CURRENT_SOURCE_DIR}/shaders/post_process.hlsl"
                    -Fo "${SHADER_OUTPUT_DIR}/lake_reflection_${stage}.cso"
                DEPENDS ${normal_composite_inputs} VERBATIM)
        endforeach()
        add_custom_command(OUTPUT "${SHADER_OUTPUT_DIR}/tone_map_normal_ps.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T ps_6_0
                -D METROPLEX_NORMAL_COMPOSITE=1 -E toneMapPS
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/post_process.hlsl"
                -Fo "${SHADER_OUTPUT_DIR}/tone_map_normal_ps.cso"
            DEPENDS ${normal_composite_inputs} VERBATIM)
        # The specialized normal terrain pixel shader is optional at runtime;
        # the generic terrain shader remains the fallback.
        metroplex_shader_inputs(terrain_normal_inputs "${CMAKE_CURRENT_SOURCE_DIR}/shaders/terrain.hlsl")
        add_custom_command(OUTPUT "${SHADER_OUTPUT_DIR}/terrain_normal_ps.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T ps_6_0
                -D METROPLEX_SPECIALIZED_NORMAL_TERRAIN=1 -E mainPS
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/terrain.hlsl"
                -Fo "${SHADER_OUTPUT_DIR}/terrain_normal_ps.cso"
            DEPENDS ${terrain_normal_inputs} VERBATIM)
        # Optional small noise-prefix experiment; generic terrain remains available.
        add_custom_command(OUTPUT "${SHADER_OUTPUT_DIR}/terrain_small_noise_prefix_ps.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T ps_6_0
                -D METROPLEX_SPECIALIZED_NORMAL_TERRAIN=1 -D METROPLEX_SMALL_NOISE_PREFIX=1 -E mainPS
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/terrain.hlsl"
                -Fo "${SHADER_OUTPUT_DIR}/terrain_small_noise_prefix_ps.cso"
            DEPENDS ${terrain_normal_inputs} VERBATIM)
        metroplex_shader_inputs(small_noise_inputs "${CMAKE_CURRENT_SOURCE_DIR}/shaders/terrain_small_noise_generate.hlsl")
        foreach(stage IN ITEMS vs ps)
            if(stage STREQUAL "vs")
                set(noise_entry noiseGenerateVS)
            else()
                set(noise_entry noiseGeneratePS)
            endif()
            add_custom_command(OUTPUT "${SHADER_OUTPUT_DIR}/terrain_small_noise_generate_${stage}.cso"
                COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T ${stage}_6_0 -E ${noise_entry}
                    "${CMAKE_CURRENT_SOURCE_DIR}/shaders/terrain_small_noise_generate.hlsl"
                    -Fo "${SHADER_OUTPUT_DIR}/terrain_small_noise_generate_${stage}.cso"
                DEPENDS ${small_noise_inputs} VERBATIM)
        endforeach()
        foreach(material_mode IN ITEMS read write)
            string(TOUPPER "${material_mode}" material_define)
            if(material_mode STREQUAL "write")
                set(material_entry terrainMaterialWritePS)
            else()
                set(material_entry mainPS)
            endif()
            add_custom_command(OUTPUT "${SHADER_OUTPUT_DIR}/terrain_material_${material_mode}_ps.cso"
                COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T ps_6_0
                    -D METROPLEX_SPECIALIZED_NORMAL_TERRAIN=1
                    -D METROPLEX_TERRAIN_MATERIAL_${material_define}=1 -E ${material_entry}
                    "${CMAKE_CURRENT_SOURCE_DIR}/shaders/terrain.hlsl"
                    -Fo "${SHADER_OUTPUT_DIR}/terrain_material_${material_mode}_ps.cso"
                DEPENDS ${terrain_normal_inputs} VERBATIM)
        endforeach()
        # Ground-air LUT and composite variants retain the generic post path.
        metroplex_shader_inputs(ground_air_inputs "${CMAKE_CURRENT_SOURCE_DIR}/shaders/post_process.hlsl")
        add_custom_command(OUTPUT "${SHADER_OUTPUT_DIR}/ground_air_lut_ps.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T ps_6_0 -E groundAirLutPS
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/post_process.hlsl"
                -Fo "${SHADER_OUTPUT_DIR}/ground_air_lut_ps.cso"
            DEPENDS ${ground_air_inputs} VERBATIM)
        add_custom_command(OUTPUT "${SHADER_OUTPUT_DIR}/tone_map_ground_air_ps.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T ps_6_0
                -D METROPLEX_NORMAL_COMPOSITE=1 -D METROPLEX_GROUND_AIR_LUT=1 -E toneMapPS
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/post_process.hlsl"
                -Fo "${SHADER_OUTPUT_DIR}/tone_map_ground_air_ps.cso"
            DEPENDS ${ground_air_inputs} VERBATIM)
        # Same-frame reduced-resolution cloud volume. Existing full-resolution
        # shaders remain available if the optional target or PSOs are unavailable.
        add_custom_command(OUTPUT "${SHADER_OUTPUT_DIR}/cloud_volume_lut_ps.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T ps_6_0 -E cloudVolumeLutPS
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/post_process.hlsl"
                -Fo "${SHADER_OUTPUT_DIR}/cloud_volume_lut_ps.cso"
            DEPENDS ${ground_air_inputs} VERBATIM)
        foreach(cloud_mode IN ITEMS generic normal ground_air photo)
            set(cloud_defines -D METROPLEX_CLOUD_VOLUME_LUT=1)
            set(cloud_entry toneMapPS)
            if(cloud_mode STREQUAL "generic")
                set(cloud_output tone_map_cloud_ps.cso)
            elseif(cloud_mode STREQUAL "normal")
                set(cloud_output tone_map_normal_cloud_ps.cso)
                list(APPEND cloud_defines -D METROPLEX_NORMAL_COMPOSITE=1)
            elseif(cloud_mode STREQUAL "ground_air")
                set(cloud_output tone_map_ground_air_cloud_ps.cso)
                list(APPEND cloud_defines -D METROPLEX_NORMAL_COMPOSITE=1 -D METROPLEX_GROUND_AIR_LUT=1)
            else()
                set(cloud_output photo_prepare_cloud_ps.cso)
                set(cloud_entry photoPreparePS)
            endif()
            add_custom_command(OUTPUT "${SHADER_OUTPUT_DIR}/${cloud_output}"
                COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T ps_6_0 ${cloud_defines} -E ${cloud_entry}
                    "${CMAKE_CURRENT_SOURCE_DIR}/shaders/post_process.hlsl"
                    -Fo "${SHADER_OUTPUT_DIR}/${cloud_output}"
                DEPENDS ${ground_air_inputs} VERBATIM)
        endforeach()
        # Virtual material V2 remains optional at runtime.
        metroplex_shader_inputs(terrain_virtual_inputs "${CMAKE_CURRENT_SOURCE_DIR}/shaders/terrain_virtual_material.hlsl")
        foreach(virtual_mode IN ITEMS bake_vs bake_ps fullscreen_vs resident_ps resident_mip_ps)
            if(virtual_mode STREQUAL "bake_vs")
                set(virtual_entry virtualBakeVS)
                set(virtual_profile vs_6_0)
            elseif(virtual_mode STREQUAL "bake_ps")
                set(virtual_entry virtualBakePS)
                set(virtual_profile ps_6_0)
            elseif(virtual_mode STREQUAL "resident_ps")
                set(virtual_entry virtualReadPS)
                set(virtual_profile ps_6_0)
            elseif(virtual_mode STREQUAL "resident_mip_ps")
                set(virtual_entry virtualMipPS)
                set(virtual_profile ps_6_0)
            else()
                set(virtual_entry virtualFullscreenVS)
                set(virtual_profile vs_6_0)
            endif()
            set(virtual_defines -D METROPLEX_SPECIALIZED_NORMAL_TERRAIN=1)
            if(virtual_mode MATCHES "^bake_")
                list(APPEND virtual_defines -D METROPLEX_TERRAIN_MATERIAL_WRITE=1)
            endif()
            if(virtual_mode MATCHES "^resident_")
                list(APPEND virtual_defines -D METROPLEX_VIRTUAL_MATERIAL_RESIDENT=1)
            endif()
            add_custom_command(OUTPUT "${SHADER_OUTPUT_DIR}/terrain_virtual_${virtual_mode}.cso"
                COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T ${virtual_profile} ${virtual_defines} -E ${virtual_entry}
                    "${CMAKE_CURRENT_SOURCE_DIR}/shaders/terrain_virtual_material.hlsl"
                    -Fo "${SHADER_OUTPUT_DIR}/terrain_virtual_${virtual_mode}.cso"
                DEPENDS ${terrain_virtual_inputs} VERBATIM)
        endforeach()
        # Packed-normal variants share the regular bake/fullscreen VS outputs.
        foreach(packed_mode IN ITEMS bake_ps resident_ps resident_mip_ps)
            set(packed_defines -D METROPLEX_SPECIALIZED_NORMAL_TERRAIN=1 -D METROPLEX_VIRTUAL_PACKED_NORMAL=1)
            if(packed_mode STREQUAL "bake_ps")
                set(packed_entry virtualBakePS)
                list(APPEND packed_defines -D METROPLEX_TERRAIN_MATERIAL_WRITE=1)
            elseif(packed_mode STREQUAL "resident_ps")
                set(packed_entry virtualReadPS)
                list(APPEND packed_defines -D METROPLEX_VIRTUAL_MATERIAL_RESIDENT=1)
            else()
                set(packed_entry virtualMipPS)
                list(APPEND packed_defines -D METROPLEX_VIRTUAL_MATERIAL_RESIDENT=1)
            endif()
            add_custom_command(OUTPUT "${SHADER_OUTPUT_DIR}/terrain_virtual_packed_${packed_mode}.cso"
                COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T ps_6_0 ${packed_defines} -E ${packed_entry}
                    "${CMAKE_CURRENT_SOURCE_DIR}/shaders/terrain_virtual_material.hlsl"
                    -Fo "${SHADER_OUTPUT_DIR}/terrain_virtual_packed_${packed_mode}.cso"
                DEPENDS ${terrain_virtual_inputs} VERBATIM)
        endforeach()
        # Compact eight-byte variants share the regular bake/fullscreen VS outputs.
        foreach(compact_mode IN ITEMS bake_ps resident_ps resident_mip_ps)
            set(compact_defines -D METROPLEX_SPECIALIZED_NORMAL_TERRAIN=1 -D METROPLEX_VIRTUAL_COMPACT=1)
            if(compact_mode STREQUAL "bake_ps")
                set(compact_entry virtualBakePS)
                list(APPEND compact_defines -D METROPLEX_TERRAIN_MATERIAL_WRITE=1)
            elseif(compact_mode STREQUAL "resident_ps")
                set(compact_entry virtualReadPS)
                list(APPEND compact_defines -D METROPLEX_VIRTUAL_MATERIAL_RESIDENT=1)
            else()
                set(compact_entry virtualMipPS)
                list(APPEND compact_defines -D METROPLEX_VIRTUAL_MATERIAL_RESIDENT=1)
            endif()
            add_custom_command(OUTPUT "${SHADER_OUTPUT_DIR}/terrain_virtual_compact_${compact_mode}.cso"
                COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T ps_6_0 ${compact_defines} -E ${compact_entry}
                    "${CMAKE_CURRENT_SOURCE_DIR}/shaders/terrain_virtual_material.hlsl"
                    -Fo "${SHADER_OUTPUT_DIR}/terrain_virtual_compact_${compact_mode}.cso"
                DEPENDS ${terrain_virtual_inputs} VERBATIM)
        endforeach()
        # Optional raster depth-copy experiment; normal rendering can fall back
        # if these staged files are absent or unusable.
        foreach(stage IN ITEMS vs ps)
            if(stage STREQUAL "vs")
                set(entry shadowDepthCopyVS)
            else()
                set(entry shadowDepthCopyPS)
            endif()
            add_custom_command(OUTPUT "${SHADER_OUTPUT_DIR}/shadow_depth_copy_${stage}.cso"
                COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T ${stage}_6_0 -E ${entry}
                    "${CMAKE_CURRENT_SOURCE_DIR}/shaders/shadow_depth_copy.hlsl"
                    -Fo "${SHADER_OUTPUT_DIR}/shadow_depth_copy_${stage}.cso"
                DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/shadow_depth_copy.hlsl"
                VERBATIM)
        endforeach()
        # Missing or stale runtime copies are repaired without unconditional copies.
        set(runtime_shader_outputs)
        foreach(shader IN ITEMS
            road_visibility_cs.cso
            road_compact_cs.cso
            cloud_noise_cs.cso
            lake_reflection_vs.cso
            lake_reflection_ps.cso
            cloud_volume_lut_ps.cso
            tone_map_cloud_ps.cso
            tone_map_normal_cloud_ps.cso
            tone_map_ground_air_cloud_ps.cso
            photo_prepare_cloud_ps.cso
            terrain_virtual_compact_bake_ps.cso
            terrain_virtual_compact_resident_ps.cso
            terrain_virtual_compact_resident_mip_ps.cso
            terrain_small_noise_prefix_ps.cso
            terrain_small_noise_generate_vs.cso
            terrain_small_noise_generate_ps.cso
            terrain_virtual_packed_bake_ps.cso
            terrain_virtual_packed_resident_ps.cso
            terrain_virtual_packed_resident_mip_ps.cso
            terrain_virtual_bake_vs.cso
            terrain_virtual_bake_ps.cso
            terrain_virtual_fullscreen_vs.cso
            terrain_virtual_resident_ps.cso
            terrain_virtual_resident_mip_ps.cso
            ground_air_lut_ps.cso
            tone_map_ground_air_ps.cso
            temporal_perspective_ps.cso
            tone_map_normal_ps.cso
            terrain_normal_ps.cso
            terrain_material_read_ps.cso
            terrain_material_write_ps.cso
            shadow_depth_copy_vs.cso
            shadow_depth_copy_ps.cso
            terrain_shadow_ps.cso
            foliage_depth_ps.cso
            photo_prepare_ps.cso
            photo_bokeh_ps.cso
            basic_vs.cso
            road_actor_vs.cso
            road_actor_instanced_vs.cso
            foliage_instanced_vs.cso
            foliage_billboard_vs.cso
            foliage_billboard_ps.cso
            foliage_transition_ps.cso
            foliage_prepass_ps.cso
            basic_ps.cso
            water_ps.cso
            overview_road_ps.cso
            authored_opaque_ps.cso
            authored_opaque_light_ps.cso
            aerial_authored_light_ps.cso
            aerial_building_detail_ps.cso
            authored_prepass_ps.cso
            aerial_authored_prepass_ps.cso
            authored_after_prepass_ps.cso
            aerial_authored_after_prepass_ps.cso
            authored_light_after_prepass_ps.cso
            aerial_authored_light_after_prepass_ps.cso
            opaque_overlay_ps.cso
            opaque_overlay_depth_ps.cso
            stock_actor_depth_ps.cso
            building_detail_prepass_ps.cso
            building_detail_after_prepass_ps.cso
            building_detail_light_after_prepass_ps.cso
            aerial_building_detail_prepass_ps.cso
            aerial_building_detail_after_prepass_ps.cso
            transparent_overlay_ps.cso
            authored_glazing_ps.cso
            authored_glazing_photo_ps.cso
            building_vs.cso
            building_ps.cso
            ui_vs.cso
            ui_ps.cso
            terrain_vs.cso
            terrain_ps.cso
            post_process_vs.cso
            ssao_ps.cso
            temporal_ps.cso
            dlaa_inputs_ps.cso
            bloom_extract_ps.cso
            bloom_downsample_ps.cso
            tone_map_ps.cso
            native_glass_blur_ps.cso
            native_glass_composite_ps.cso
            wind_hdr_v1_vs.cso
            wind_hdr_v1_ps.cso
            tile_dictionary_vs.cso
            tile_shared_shape_vs.cso
            aerial_authored_ps.cso
            aerial_glass_ps.cso
            aerial_actor_ps.cso
            aerial_vehicle_coverage_ps.cso
            aerial_actor_vs.cso
            aerial_actor_transparent_ps.cso
        )
            set(output "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/shaders/${shader}")
            add_custom_command(OUTPUT "${output}"
                COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/shaders"
                COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${SHADER_OUTPUT_DIR}/${shader}" "${output}"
                COMMAND "${CMAKE_COMMAND}" -E touch "${output}"
                DEPENDS "${SHADER_OUTPUT_DIR}/${shader}" VERBATIM)
            list(APPEND runtime_shader_outputs "${output}")
        endforeach()
        add_custom_target(metroplex_runtime_shaders ALL DEPENDS ${runtime_shader_outputs})
        add_dependencies(metroplex_shaders metroplex_terrain_shadow_shader)
        add_dependencies(metroplex metroplex_runtime_shaders)
        add_dependencies(metroplex_render_benchmark metroplex_runtime_shaders)
        message(STATUS "DXC: ${METROPLEX_DXC_EXECUTABLE}")
    else()
        add_custom_target(metroplex_shaders ALL
            COMMAND "${CMAKE_COMMAND}" -E echo "DXC was not found; shader compilation skipped"
        )
        message(WARNING "DXC was not found; shader compilation will be skipped")
    endif()
endfunction()
