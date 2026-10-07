# File existence is part of slot resolution; image decoding is tested separately.
# These deliberately non-image placeholders must never enter runtime assets.
file(MAKE_DIRECTORY "${DESTINATION}/textures/buildings")
configure_file("${MANIFEST}" "${DESTINATION}/textures/buildings/textures.manifest" COPYONLY)
file(STRINGS "${MANIFEST}" texture_lines REGEX "^texture[|]")
foreach(line IN LISTS texture_lines)
    string(REPLACE "|" ";" fields "${line}")
    list(GET fields 3 relative_path)
    get_filename_component(parent "${DESTINATION}/textures/buildings/${relative_path}" DIRECTORY)
    file(MAKE_DIRECTORY "${parent}")
    file(WRITE "${DESTINATION}/textures/buildings/${relative_path}" "geometry-only texture slot fixture\n")
endforeach()
