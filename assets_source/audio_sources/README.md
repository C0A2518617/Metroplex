# Imported audio sources

This directory retains imported source files for audit and possible future
replacement work. Runtime ambience is generated into `assets_source/audio`;
the original imports are not copied into release packages. Release sound
effects are instead synthesized by `scripts/generate_project_sfx.py` and do not
derive from files under `sfx`.

Before using an imported file in a public build, record its author/source and
distribution rights. Some files contain an embedded `My Recording` artist tag,
but embedded tags are not treated as a complete license record.

The current source and shipping review is recorded in `PROVENANCE.md`.
