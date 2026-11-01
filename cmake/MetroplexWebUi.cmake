# Shared by the product build and the isolated incremental-build regression.
function(metroplex_add_web_ui_bundle)
    find_program(METROPLEX_NPM_EXECUTABLE NAMES npm.cmd npm REQUIRED)
    get_filename_component(METROPLEX_NPM_DIRECTORY "${METROPLEX_NPM_EXECUTABLE}" DIRECTORY)
    # npm scripts may invoke npm/node again; retain the discovered toolchain
    # even when CMake was launched from a shell without it on PATH.
    set(METROPLEX_NPM_COMMAND ${CMAKE_COMMAND} -E env --modify
        "PATH=path_list_prepend:${METROPLEX_NPM_DIRECTORY}" -- "${METROPLEX_NPM_EXECUTABLE}")
    set(METROPLEX_WEB_UI_SOURCE_DIR "${PROJECT_SOURCE_DIR}/workplace/ui")
    set(METROPLEX_WEB_UI_BUNDLE_DIR "${CMAKE_BINARY_DIR}/generated/web_ui/app")
    set(METROPLEX_WEB_UI_NPM_STAMP "${CMAKE_BINARY_DIR}/generated/web_ui/npm.stamp")
    set(METROPLEX_WEB_UI_CHECK_STAMP "${CMAKE_BINARY_DIR}/generated/web_ui/check.stamp")
    option(METROPLEX_WEB_UI_RUN_TESTS "Run complete Vitest suite during UI builds" ON)
    if(METROPLEX_WEB_UI_RUN_TESTS)
        set(METROPLEX_WEB_UI_CHECK_COMMAND check)
    else()
        set(METROPLEX_WEB_UI_CHECK_COMMAND check:types)
    endif()
    set(METROPLEX_WEB_UI_BUNDLE_JS "${METROPLEX_WEB_UI_BUNDLE_DIR}/metroplex-ui.js")
    set(METROPLEX_WEB_UI_BUNDLE_CSS "${METROPLEX_WEB_UI_BUNDLE_DIR}/metroplex-ui.css")
    file(GLOB_RECURSE METROPLEX_WEB_UI_SOURCES CONFIGURE_DEPENDS
        "${METROPLEX_WEB_UI_SOURCE_DIR}/src/*.ts"
        "${METROPLEX_WEB_UI_SOURCE_DIR}/src/*.tsx"
        "${METROPLEX_WEB_UI_SOURCE_DIR}/src/*.css")
    # The cross-surface command contract inspects every legacy script. Track
    # membership as well as edits so additions/removals cannot reuse a check.
    set(METROPLEX_WEB_UI_LEGACY_TEST_INPUTS)
    if(METROPLEX_WEB_UI_RUN_TESTS)
        file(GLOB METROPLEX_WEB_UI_LEGACY_TEST_INPUTS CONFIGURE_DEPENDS
            "${PROJECT_SOURCE_DIR}/workplace/legacy/*.js")
    endif()
    # Ninja notices new inputs, but removing a globbed source also has to
    # invalidate the successful check. file(GENERATE) preserves mtime on no-op
    # configure runs and changes it only when the source membership changes.
    set(METROPLEX_WEB_UI_SOURCE_LIST "${CMAKE_BINARY_DIR}/generated/web_ui/source-inputs.txt")
    file(GENERATE OUTPUT "${METROPLEX_WEB_UI_SOURCE_LIST}"
        CONTENT "${METROPLEX_WEB_UI_SOURCES};${METROPLEX_WEB_UI_LEGACY_TEST_INPUTS}\n")
    set(METROPLEX_WEB_UI_BUNDLE_SOURCE_LIST "${CMAKE_BINARY_DIR}/generated/web_ui/bundle-inputs.txt")
    file(GENERATE OUTPUT "${METROPLEX_WEB_UI_BUNDLE_SOURCE_LIST}"
        CONTENT "${METROPLEX_WEB_UI_SOURCES}\n")
    # External inputs: keep aligned with package.json node --check commands and
    # filesystem contracts in src/**/*.test.*. Avoid broad native-source globs.
    set(METROPLEX_WEB_UI_TYPE_INPUTS
        "${PROJECT_SOURCE_DIR}/workplace/runtime.js"
        "${PROJECT_SOURCE_DIR}/workplace/legacy/adviser-portraits.js"
        "${PROJECT_SOURCE_DIR}/workplace/legacy/player-hud.js"
        "${PROJECT_SOURCE_DIR}/workplace/legacy/app.js"
        "${PROJECT_SOURCE_DIR}/workplace/legacy/visual-inspector.js"
        "${PROJECT_SOURCE_DIR}/workplace/legacy/music-player.js"
        "${PROJECT_SOURCE_DIR}/workplace/legacy/disasters.js"
        "${PROJECT_SOURCE_DIR}/workplace/legacy/infrastructure-plans.js"
        "${PROJECT_SOURCE_DIR}/workplace/legacy/municipal-land.js"
        "${PROJECT_SOURCE_DIR}/workplace/legacy/industry-report.js"
        "${PROJECT_SOURCE_DIR}/workplace/legacy/city-networks.js"
        "${PROJECT_SOURCE_DIR}/workplace/legacy/regional-network.js"
        "${PROJECT_SOURCE_DIR}/workplace/legacy/asset-builder.js"
    )
    file(GLOB METROPLEX_APP_MAIN_PARTS CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/engine/app/main_parts/*.inc")
    set(METROPLEX_WEB_UI_TEST_INPUTS
        ${METROPLEX_APP_MAIN_PARTS}
        "${PROJECT_SOURCE_DIR}/workplace/localization.js"
        "${PROJECT_SOURCE_DIR}/workplace/legacy/material-theme.js"
        "${PROJECT_SOURCE_DIR}/workplace/final.html"
        "${PROJECT_SOURCE_DIR}/workplace/styles/legacy.css"
        "${PROJECT_SOURCE_DIR}/workplace/icons/build-thumbnails/Power.png"
        "${PROJECT_SOURCE_DIR}/engine/app/main.cpp"
        "${PROJECT_SOURCE_DIR}/engine/app/web_ui_mapping.cpp"
        "${PROJECT_SOURCE_DIR}/engine/ui/web_message_contract.cpp"
        "${PROJECT_SOURCE_DIR}/engine/ui/rml_construction.cpp"
        "${PROJECT_SOURCE_DIR}/engine/ui/tutorial.cpp"
        "${PROJECT_SOURCE_DIR}/engine/game/game_session.cpp"
    )
    set(METROPLEX_WEB_UI_CHECK_INPUTS ${METROPLEX_WEB_UI_TYPE_INPUTS})
    if(METROPLEX_WEB_UI_RUN_TESTS)
        list(APPEND METROPLEX_WEB_UI_CHECK_INPUTS ${METROPLEX_WEB_UI_TEST_INPUTS}
            ${METROPLEX_WEB_UI_LEGACY_TEST_INPUTS})
    endif()
    add_custom_command(
        OUTPUT "${METROPLEX_WEB_UI_NPM_STAMP}"
        COMMAND ${METROPLEX_NPM_COMMAND} ci --ignore-scripts --no-audit --no-fund
        COMMAND ${CMAKE_COMMAND} -E touch "${METROPLEX_WEB_UI_NPM_STAMP}"
        WORKING_DIRECTORY "${METROPLEX_WEB_UI_SOURCE_DIR}"
        DEPENDS
            "${METROPLEX_WEB_UI_SOURCE_DIR}/package.json"
            "${METROPLEX_WEB_UI_SOURCE_DIR}/package-lock.json"
        COMMENT "Installing locked Metroplex Web UI build dependencies"
        VERBATIM
    )
    add_custom_command(
        OUTPUT "${METROPLEX_WEB_UI_CHECK_STAMP}"
        COMMAND ${METROPLEX_NPM_COMMAND} run ${METROPLEX_WEB_UI_CHECK_COMMAND}
        COMMAND ${CMAKE_COMMAND} -E touch "${METROPLEX_WEB_UI_CHECK_STAMP}"
        WORKING_DIRECTORY "${METROPLEX_WEB_UI_SOURCE_DIR}"
        DEPENDS "${METROPLEX_WEB_UI_NPM_STAMP}" ${METROPLEX_WEB_UI_SOURCES}
            ${METROPLEX_WEB_UI_CHECK_INPUTS}
            "${METROPLEX_WEB_UI_SOURCE_LIST}"
            "${CMAKE_CURRENT_FUNCTION_LIST_FILE}"
            "${METROPLEX_WEB_UI_SOURCE_DIR}/tsconfig.json"
            "${METROPLEX_WEB_UI_SOURCE_DIR}/vite.config.ts"
        COMMENT "Type-checking and testing the modular Metroplex Web UI"
        VERBATIM
    )
    add_custom_command(
        OUTPUT "${METROPLEX_WEB_UI_BUNDLE_JS}" "${METROPLEX_WEB_UI_BUNDLE_CSS}"
        COMMAND ${CMAKE_COMMAND} -E make_directory "${METROPLEX_WEB_UI_BUNDLE_DIR}"
        COMMAND ${METROPLEX_NPM_COMMAND} run build -- --outDir "${METROPLEX_WEB_UI_BUNDLE_DIR}"
        WORKING_DIRECTORY "${METROPLEX_WEB_UI_SOURCE_DIR}"
        DEPENDS "${METROPLEX_WEB_UI_NPM_STAMP}" ${METROPLEX_WEB_UI_SOURCES}
            "${METROPLEX_WEB_UI_BUNDLE_SOURCE_LIST}"
            "${PROJECT_SOURCE_DIR}/workplace/legacy/pro-camera.js"
            "${METROPLEX_WEB_UI_SOURCE_DIR}/vite.config.ts"
        COMMENT "Bundling the modular Metroplex Web UI"
        VERBATIM
    )
    add_custom_target(metroplex_web_ui_bundle
        DEPENDS "${METROPLEX_WEB_UI_CHECK_STAMP}"
            "${METROPLEX_WEB_UI_BUNDLE_JS}" "${METROPLEX_WEB_UI_BUNDLE_CSS}")
    # Runtime staging expands these paths from scripts/runtime_assets.json.
    foreach(variable IN ITEMS METROPLEX_WEB_UI_BUNDLE_DIR
            METROPLEX_WEB_UI_BUNDLE_JS METROPLEX_WEB_UI_BUNDLE_CSS)
        set(${variable} "${${variable}}" PARENT_SCOPE)
    endforeach()
endfunction()
