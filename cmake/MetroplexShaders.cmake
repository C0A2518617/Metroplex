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
                "${CMAKE_CURRENT_SOURCE_DIR}/engine/graphics/terrain_visualization.h"
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/atmosphere.h"
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/cinematic.hlsli" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/scene_lighting.hlsli"
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/sun_shadow.hlsli"
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/information_view.hlsli"
            VERBATIM)
        add_custom_target(metroplex_terrain_shadow_shader DEPENDS "${SHADER_OUTPUT_DIR}/terrain_shadow_ps.cso")
        add_custom_command(OUTPUT "${SHADER_OUTPUT_DIR}/foliage_depth_ps.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T ps_6_0 -E foliageDepthPS
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/basic.hlsl" -Fo "${SHADER_OUTPUT_DIR}/foliage_depth_ps.cso"
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/basic.hlsl"
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/station_material.h" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/station_lighting.h" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/reference_house_lighting.hlsli" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/reference_cafe_lighting.hlsli" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/reference_workshop_lighting.hlsli" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/industrial_interior_lighting.hlsli"
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/combustion_effects.h"
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/road_actor_layout.h"
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/junction_signal_phase.h"
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/maintenance_cover_material.h"
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/atmosphere.h"
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/cinematic.hlsli" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/scene_lighting.hlsli"
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/sun_shadow.hlsli"
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/information_view.hlsli"
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/vehicle_material.h"
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/parcel_material.h"
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/glazing_optics.h"
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/retail_operations.h"
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/minamo_operations.h"
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/minamo_lighting.hlsli"
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/retail_surface_wear.h"
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/vegetation_lod.h"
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
                    "${CMAKE_CURRENT_SOURCE_DIR}/shaders/cinematic.hlsli" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/scene_lighting.hlsli"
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
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/station_material.h" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/station_lighting.h" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/reference_house_lighting.hlsli" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/reference_cafe_lighting.hlsli" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/reference_workshop_lighting.hlsli" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/industrial_interior_lighting.hlsli"
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/combustion_effects.h"
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/road_actor_layout.h"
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
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/cinematic.hlsli" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/scene_lighting.hlsli"
            VERBATIM)
        add_custom_command(OUTPUT "${SHADER_OUTPUT_DIR}/tile_dictionary_vs.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T vs_6_0 -E tileDictionaryVS
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/basic.hlsl" -Fo "${SHADER_OUTPUT_DIR}/tile_dictionary_vs.cso"
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/basic.hlsl" ${WIND_HDR_SHADER_DEPENDENCIES}
            VERBATIM)
        add_custom_target(metroplex_tile_dictionary_shader ALL DEPENDS "${SHADER_OUTPUT_DIR}/tile_dictionary_vs.cso")
        add_custom_command(TARGET metroplex_tile_dictionary_shader POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:metroplex>/shaders"
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${SHADER_OUTPUT_DIR}/tile_dictionary_vs.cso" "$<TARGET_FILE_DIR:metroplex>/shaders/tile_dictionary_vs.cso"
            VERBATIM)
        add_custom_command(OUTPUT "${SHADER_OUTPUT_DIR}/tile_shared_shape_vs.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T vs_6_0 -E tileSharedShapeVS
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/basic.hlsl" -Fo "${SHADER_OUTPUT_DIR}/tile_shared_shape_vs.cso"
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/basic.hlsl" ${WIND_HDR_SHADER_DEPENDENCIES}
            VERBATIM)
        add_custom_target(metroplex_tile_shared_shape_shader ALL DEPENDS "${SHADER_OUTPUT_DIR}/tile_shared_shape_vs.cso")
        add_custom_command(TARGET metroplex_tile_shared_shape_shader POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:metroplex>/shaders"
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${SHADER_OUTPUT_DIR}/tile_shared_shape_vs.cso" "$<TARGET_FILE_DIR:metroplex>/shaders/tile_shared_shape_vs.cso"
            VERBATIM)
        add_custom_target(metroplex_actor_instance_shader ALL DEPENDS
            "${SHADER_OUTPUT_DIR}/road_actor_instanced_vs.cso")
        add_custom_command(OUTPUT "${SHADER_OUTPUT_DIR}/basic_vs.cso" "${SHADER_OUTPUT_DIR}/road_actor_vs.cso" "${SHADER_OUTPUT_DIR}/foliage_instanced_vs.cso" "${SHADER_OUTPUT_DIR}/foliage_transition_ps.cso" "${SHADER_OUTPUT_DIR}/basic_ps.cso" "${SHADER_OUTPUT_DIR}/authored_opaque_ps.cso" "${SHADER_OUTPUT_DIR}/opaque_overlay_ps.cso" "${SHADER_OUTPUT_DIR}/opaque_overlay_depth_ps.cso" "${SHADER_OUTPUT_DIR}/transparent_overlay_ps.cso" "${SHADER_OUTPUT_DIR}/authored_glazing_ps.cso" "${SHADER_OUTPUT_DIR}/authored_glazing_photo_ps.cso" "${SHADER_OUTPUT_DIR}/building_vs.cso" "${SHADER_OUTPUT_DIR}/building_ps.cso" "${SHADER_OUTPUT_DIR}/ui_vs.cso" "${SHADER_OUTPUT_DIR}/ui_ps.cso" "${SHADER_OUTPUT_DIR}/terrain_vs.cso" "${SHADER_OUTPUT_DIR}/terrain_ps.cso" "${SHADER_OUTPUT_DIR}/post_process_vs.cso" "${SHADER_OUTPUT_DIR}/ssao_ps.cso" "${SHADER_OUTPUT_DIR}/temporal_ps.cso" "${SHADER_OUTPUT_DIR}/bloom_extract_ps.cso" "${SHADER_OUTPUT_DIR}/bloom_downsample_ps.cso" "${SHADER_OUTPUT_DIR}/tone_map_ps.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T vs_6_0 -E main "${CMAKE_CURRENT_SOURCE_DIR}/shaders/basic.hlsl" -Fo "${SHADER_OUTPUT_DIR}/basic_vs.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T vs_6_0 -E actorInterpolatedVS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/basic.hlsl" -Fo "${SHADER_OUTPUT_DIR}/road_actor_vs.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T vs_6_0 -E foliageInstancedVS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/basic.hlsl" -Fo "${SHADER_OUTPUT_DIR}/foliage_instanced_vs.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T ps_6_0 -E foliageTransitionPS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/basic.hlsl" -Fo "${SHADER_OUTPUT_DIR}/foliage_transition_ps.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T ps_6_0 -E mainPS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/basic.hlsl" -Fo "${SHADER_OUTPUT_DIR}/basic_ps.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T ps_6_0 -E authoredOpaquePS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/basic.hlsl" -Fo "${SHADER_OUTPUT_DIR}/authored_opaque_ps.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T ps_6_0 -E opaqueOverlayPS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/basic.hlsl" -Fo "${SHADER_OUTPUT_DIR}/opaque_overlay_ps.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T ps_6_0 -E opaqueOverlayDepthPS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/basic.hlsl" -Fo "${SHADER_OUTPUT_DIR}/opaque_overlay_depth_ps.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T ps_6_0 -E transparentOverlayPS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/basic.hlsl" -Fo "${SHADER_OUTPUT_DIR}/transparent_overlay_ps.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T ps_6_0 -D METROPLEX_COLOURED_GLAZING=1 -E authoredGlazingPS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/basic.hlsl" -Fo "${SHADER_OUTPUT_DIR}/authored_glazing_ps.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T ps_6_0 -D METROPLEX_COLOURED_GLAZING=1 -D METROPLEX_GLASS_SCENE_REFLECTION=1 -E authoredGlazingPS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/basic.hlsl" -Fo "${SHADER_OUTPUT_DIR}/authored_glazing_photo_ps.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T vs_6_0 -E main "${CMAKE_CURRENT_SOURCE_DIR}/shaders/building.hlsl" -Fo "${SHADER_OUTPUT_DIR}/building_vs.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T ps_6_0 -E mainPS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/building.hlsl" -Fo "${SHADER_OUTPUT_DIR}/building_ps.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T vs_6_0 -E main "${CMAKE_CURRENT_SOURCE_DIR}/shaders/ui.hlsl" -Fo "${SHADER_OUTPUT_DIR}/ui_vs.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T ps_6_0 -E mainPS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/ui.hlsl" -Fo "${SHADER_OUTPUT_DIR}/ui_ps.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T vs_6_0 -E main "${CMAKE_CURRENT_SOURCE_DIR}/shaders/terrain.hlsl" -Fo "${SHADER_OUTPUT_DIR}/terrain_vs.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T ps_6_0 -E mainPS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/terrain.hlsl" -Fo "${SHADER_OUTPUT_DIR}/terrain_ps.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T vs_6_0 -E mainVS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/post_process.hlsl" -Fo "${SHADER_OUTPUT_DIR}/post_process_vs.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T ps_6_0 -E ssaoPS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/post_process.hlsl" -Fo "${SHADER_OUTPUT_DIR}/ssao_ps.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T ps_6_0 -E temporalResolvePS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/post_process.hlsl" -Fo "${SHADER_OUTPUT_DIR}/temporal_ps.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T ps_6_0 -E bloomExtractPS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/post_process.hlsl" -Fo "${SHADER_OUTPUT_DIR}/bloom_extract_ps.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T ps_6_0 -E bloomDownsamplePS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/post_process.hlsl" -Fo "${SHADER_OUTPUT_DIR}/bloom_downsample_ps.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T ps_6_0 -E toneMapPS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/post_process.hlsl" -Fo "${SHADER_OUTPUT_DIR}/tone_map_ps.cso"
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/basic.hlsl"
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/station_material.h" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/station_lighting.h" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/reference_house_lighting.hlsli" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/reference_cafe_lighting.hlsli" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/reference_workshop_lighting.hlsli" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/industrial_interior_lighting.hlsli" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/vehicle_headlights.hlsli" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/building.hlsl" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/ui.hlsl" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/terrain.hlsl" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/post_process.hlsl" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/display_transfer.h" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/cinematic.hlsli" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/scene_lighting.hlsli" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/vehicle_material.h"
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/combustion_effects.h"
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/road_actor_layout.h"
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/junction_signal_phase.h"
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/maintenance_cover_material.h"
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/terrain_material_field.hlsli"
                "${CMAKE_CURRENT_SOURCE_DIR}/engine/graphics/terrain_visualization.h"
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/atmosphere.h"
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/parcel_material.h"
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/glazing_optics.h"
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/retail_operations.h"
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/minamo_operations.h"
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/minamo_lighting.hlsli"
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/retail_surface_wear.h"
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/vegetation_lod.h"
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/sun_shadow.hlsli"
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/aerial_authored.hlsli"
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/information_view.hlsli"
            VERBATIM
        )
        add_custom_target(metroplex_shaders ALL DEPENDS "${SHADER_OUTPUT_DIR}/basic_vs.cso" "${SHADER_OUTPUT_DIR}/road_actor_vs.cso" "${SHADER_OUTPUT_DIR}/foliage_instanced_vs.cso" "${SHADER_OUTPUT_DIR}/foliage_transition_ps.cso" "${SHADER_OUTPUT_DIR}/basic_ps.cso" "${SHADER_OUTPUT_DIR}/authored_opaque_ps.cso" "${SHADER_OUTPUT_DIR}/opaque_overlay_ps.cso" "${SHADER_OUTPUT_DIR}/opaque_overlay_depth_ps.cso" "${SHADER_OUTPUT_DIR}/transparent_overlay_ps.cso" "${SHADER_OUTPUT_DIR}/authored_glazing_ps.cso" "${SHADER_OUTPUT_DIR}/authored_glazing_photo_ps.cso" "${SHADER_OUTPUT_DIR}/terrain_vs.cso" "${SHADER_OUTPUT_DIR}/terrain_ps.cso" "${SHADER_OUTPUT_DIR}/post_process_vs.cso" "${SHADER_OUTPUT_DIR}/ssao_ps.cso" "${SHADER_OUTPUT_DIR}/temporal_ps.cso" "${SHADER_OUTPUT_DIR}/bloom_extract_ps.cso" "${SHADER_OUTPUT_DIR}/bloom_downsample_ps.cso" "${SHADER_OUTPUT_DIR}/tone_map_ps.cso")
        # Keep runtime shader copies synchronized even when only an HLSL file
        # changes.  A POST_BUILD hook does not run when the executable itself
        # is up to date, which left stale shaders in bin/ after a shader-only
        # rebuild and made the portable package differ from generated output.
        add_custom_target(metroplex_runtime_shaders ALL
            COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:metroplex>/shaders"
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${SHADER_OUTPUT_DIR}/terrain_shadow_ps.cso" "$<TARGET_FILE_DIR:metroplex>/shaders/terrain_shadow_ps.cso"
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${SHADER_OUTPUT_DIR}/foliage_depth_ps.cso" "$<TARGET_FILE_DIR:metroplex>/shaders/foliage_depth_ps.cso"
            COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:metroplex>/shaders"
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${SHADER_OUTPUT_DIR}/photo_prepare_ps.cso" "$<TARGET_FILE_DIR:metroplex>/shaders/photo_prepare_ps.cso"
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${SHADER_OUTPUT_DIR}/photo_bokeh_ps.cso" "$<TARGET_FILE_DIR:metroplex>/shaders/photo_bokeh_ps.cso"
            COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:metroplex>/shaders"
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${SHADER_OUTPUT_DIR}/basic_vs.cso" "$<TARGET_FILE_DIR:metroplex>/shaders/basic_vs.cso"
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${SHADER_OUTPUT_DIR}/road_actor_vs.cso" "$<TARGET_FILE_DIR:metroplex>/shaders/road_actor_vs.cso"
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${SHADER_OUTPUT_DIR}/road_actor_instanced_vs.cso" "$<TARGET_FILE_DIR:metroplex>/shaders/road_actor_instanced_vs.cso"
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${SHADER_OUTPUT_DIR}/foliage_instanced_vs.cso" "$<TARGET_FILE_DIR:metroplex>/shaders/foliage_instanced_vs.cso"
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${SHADER_OUTPUT_DIR}/foliage_transition_ps.cso" "$<TARGET_FILE_DIR:metroplex>/shaders/foliage_transition_ps.cso"
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${SHADER_OUTPUT_DIR}/basic_ps.cso" "$<TARGET_FILE_DIR:metroplex>/shaders/basic_ps.cso"
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${SHADER_OUTPUT_DIR}/authored_opaque_ps.cso" "$<TARGET_FILE_DIR:metroplex>/shaders/authored_opaque_ps.cso"
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${SHADER_OUTPUT_DIR}/opaque_overlay_ps.cso" "$<TARGET_FILE_DIR:metroplex>/shaders/opaque_overlay_ps.cso"
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${SHADER_OUTPUT_DIR}/opaque_overlay_depth_ps.cso" "$<TARGET_FILE_DIR:metroplex>/shaders/opaque_overlay_depth_ps.cso"
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${SHADER_OUTPUT_DIR}/transparent_overlay_ps.cso" "$<TARGET_FILE_DIR:metroplex>/shaders/transparent_overlay_ps.cso"
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${SHADER_OUTPUT_DIR}/authored_glazing_ps.cso" "$<TARGET_FILE_DIR:metroplex>/shaders/authored_glazing_ps.cso"
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${SHADER_OUTPUT_DIR}/authored_glazing_photo_ps.cso" "$<TARGET_FILE_DIR:metroplex>/shaders/authored_glazing_photo_ps.cso"
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${SHADER_OUTPUT_DIR}/building_vs.cso" "$<TARGET_FILE_DIR:metroplex>/shaders/building_vs.cso"
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${SHADER_OUTPUT_DIR}/building_ps.cso" "$<TARGET_FILE_DIR:metroplex>/shaders/building_ps.cso"
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${SHADER_OUTPUT_DIR}/ui_vs.cso" "$<TARGET_FILE_DIR:metroplex>/shaders/ui_vs.cso"
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${SHADER_OUTPUT_DIR}/ui_ps.cso" "$<TARGET_FILE_DIR:metroplex>/shaders/ui_ps.cso"
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${SHADER_OUTPUT_DIR}/terrain_vs.cso" "$<TARGET_FILE_DIR:metroplex>/shaders/terrain_vs.cso"
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${SHADER_OUTPUT_DIR}/terrain_ps.cso" "$<TARGET_FILE_DIR:metroplex>/shaders/terrain_ps.cso"
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${SHADER_OUTPUT_DIR}/post_process_vs.cso" "$<TARGET_FILE_DIR:metroplex>/shaders/post_process_vs.cso"
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${SHADER_OUTPUT_DIR}/ssao_ps.cso" "$<TARGET_FILE_DIR:metroplex>/shaders/ssao_ps.cso"
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${SHADER_OUTPUT_DIR}/temporal_ps.cso" "$<TARGET_FILE_DIR:metroplex>/shaders/temporal_ps.cso"
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${SHADER_OUTPUT_DIR}/bloom_extract_ps.cso" "$<TARGET_FILE_DIR:metroplex>/shaders/bloom_extract_ps.cso"
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${SHADER_OUTPUT_DIR}/bloom_downsample_ps.cso" "$<TARGET_FILE_DIR:metroplex>/shaders/bloom_downsample_ps.cso"
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${SHADER_OUTPUT_DIR}/tone_map_ps.cso" "$<TARGET_FILE_DIR:metroplex>/shaders/tone_map_ps.cso"
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${SHADER_OUTPUT_DIR}/native_glass_blur_ps.cso" "$<TARGET_FILE_DIR:metroplex>/shaders/native_glass_blur_ps.cso"
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${SHADER_OUTPUT_DIR}/native_glass_composite_ps.cso" "$<TARGET_FILE_DIR:metroplex>/shaders/native_glass_composite_ps.cso"
            DEPENDS metroplex_shaders metroplex_photo_shaders metroplex_foliage_shaders metroplex_native_glass_shaders
            VERBATIM
        )
        add_custom_command(TARGET metroplex_wind_hdr_v1_shaders POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:metroplex>/shaders"
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${SHADER_OUTPUT_DIR}/wind_hdr_v1_vs.cso" "$<TARGET_FILE_DIR:metroplex>/shaders/wind_hdr_v1_vs.cso"
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${SHADER_OUTPUT_DIR}/wind_hdr_v1_ps.cso" "$<TARGET_FILE_DIR:metroplex>/shaders/wind_hdr_v1_ps.cso" VERBATIM)
        add_custom_command(OUTPUT "${SHADER_OUTPUT_DIR}/aerial_authored_ps.cso" "${SHADER_OUTPUT_DIR}/aerial_glass_ps.cso" "${SHADER_OUTPUT_DIR}/aerial_actor_ps.cso" "${SHADER_OUTPUT_DIR}/aerial_actor_transparent_ps.cso" "${SHADER_OUTPUT_DIR}/aerial_actor_vs.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T ps_6_0 -E aerialAuthoredOpaquePS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/basic.hlsl" -Fo "${SHADER_OUTPUT_DIR}/aerial_authored_ps.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T ps_6_0 -E aerialAuthoredGlazingPS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/basic.hlsl" -Fo "${SHADER_OUTPUT_DIR}/aerial_glass_ps.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T ps_6_0 -E aerialActorOpaquePS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/basic.hlsl" -Fo "${SHADER_OUTPUT_DIR}/aerial_actor_ps.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T ps_6_0 -E aerialActorTransparentPS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/basic.hlsl" -Fo "${SHADER_OUTPUT_DIR}/aerial_actor_transparent_ps.cso"
            COMMAND "${METROPLEX_DXC_EXECUTABLE}" -T vs_6_0 -E aerialActorInstancedVS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/basic.hlsl" -Fo "${SHADER_OUTPUT_DIR}/aerial_actor_vs.cso"
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/basic.hlsl" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/aerial_authored.hlsli" ${WIND_HDR_SHADER_DEPENDENCIES}
            VERBATIM)
        add_custom_target(metroplex_aerial_shaders ALL DEPENDS "${SHADER_OUTPUT_DIR}/aerial_authored_ps.cso" "${SHADER_OUTPUT_DIR}/aerial_glass_ps.cso" "${SHADER_OUTPUT_DIR}/aerial_actor_ps.cso" "${SHADER_OUTPUT_DIR}/aerial_actor_transparent_ps.cso" "${SHADER_OUTPUT_DIR}/aerial_actor_vs.cso")
        add_custom_command(TARGET metroplex_aerial_shaders POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:metroplex>/shaders"
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${SHADER_OUTPUT_DIR}/aerial_authored_ps.cso" "$<TARGET_FILE_DIR:metroplex>/shaders/aerial_authored_ps.cso"
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${SHADER_OUTPUT_DIR}/aerial_glass_ps.cso" "$<TARGET_FILE_DIR:metroplex>/shaders/aerial_glass_ps.cso"
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${SHADER_OUTPUT_DIR}/aerial_actor_ps.cso" "$<TARGET_FILE_DIR:metroplex>/shaders/aerial_actor_ps.cso"
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${SHADER_OUTPUT_DIR}/aerial_actor_vs.cso" "$<TARGET_FILE_DIR:metroplex>/shaders/aerial_actor_vs.cso"
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${SHADER_OUTPUT_DIR}/aerial_actor_transparent_ps.cso" "$<TARGET_FILE_DIR:metroplex>/shaders/aerial_actor_transparent_ps.cso" VERBATIM)
        add_dependencies(metroplex_runtime_shaders metroplex_aerial_shaders)
        add_dependencies(metroplex_runtime_shaders metroplex_wind_hdr_v1_shaders)
        add_dependencies(metroplex_runtime_shaders metroplex_actor_instance_shader)
        add_dependencies(metroplex_runtime_shaders metroplex_tile_dictionary_shader metroplex_tile_shared_shape_shader)
        add_dependencies(metroplex_shaders metroplex_terrain_shadow_shader)
        add_dependencies(metroplex metroplex_runtime_shaders)
        message(STATUS "DXC: ${METROPLEX_DXC_EXECUTABLE}")
    else()
        add_custom_target(metroplex_shaders ALL
            COMMAND "${CMAKE_COMMAND}" -E echo "DXC was not found; shader compilation skipped"
        )
        message(WARNING "DXC was not found; shader compilation will be skipped")
    endif()
endfunction()
