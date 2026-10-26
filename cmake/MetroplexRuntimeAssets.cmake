# Shared staging/package contract. File outputs make no-op builds cheap and
# CONFIGURE_DEPENDS notices additions/removals within each source tree.
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${PROJECT_SOURCE_DIR}/scripts/runtime_assets.json")
function(metroplex_stage_group target group)
    file(READ "${PROJECT_SOURCE_DIR}/scripts/runtime_assets.json" manifest)
    string(JSON count LENGTH "${manifest}" entries)
    math(EXPR last "${count} - 1")
    set(outputs)
    foreach(index RANGE ${last})
        string(JSON entry_group GET "${manifest}" entries ${index} group)
        if(NOT entry_group STREQUAL group)
            continue()
        endif()
        string(JSON source GET "${manifest}" entries ${index} source)
        string(JSON destination GET "${manifest}" entries ${index} destination)
        string(JSON kind GET "${manifest}" entries ${index} kind)
        string(CONFIGURE "${source}" source @ONLY)
        if(NOT IS_ABSOLUTE "${source}")
            set(source "${PROJECT_SOURCE_DIR}/${source}")
        endif()
        if(kind STREQUAL "tree")
            if(NOT IS_DIRECTORY "${source}")
                message(FATAL_ERROR "Missing runtime source tree: ${source}")
            endif()
            file(GLOB_RECURSE files CONFIGURE_DEPENDS LIST_DIRECTORIES false "${source}/*")
        else()
            set(files "${source}")
        endif()
        foreach(input IN LISTS files)
            set(output "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/${destination}")
            if(kind STREQUAL "tree")
                file(RELATIVE_PATH relative "${source}" "${input}")
                string(APPEND output "/${relative}")
            endif()
            get_filename_component(parent "${output}" DIRECTORY)
            add_custom_command(OUTPUT "${output}"
                COMMAND ${CMAKE_COMMAND} -E make_directory "${parent}"
                COMMAND ${CMAKE_COMMAND} -E copy_if_different "${input}" "${output}"
                # If contents match after a source touch, don't repeat the rule.
                COMMAND ${CMAKE_COMMAND} -E touch "${output}"
                DEPENDS "${input}" "${PROJECT_SOURCE_DIR}/scripts/runtime_assets.json"
                VERBATIM)
            list(APPEND outputs "${output}")
        endforeach()
    endforeach()
    add_custom_target(${target} DEPENDS ${outputs})
    set(${target}_OUTPUTS "${outputs}" PARENT_SCOPE)
endfunction()
