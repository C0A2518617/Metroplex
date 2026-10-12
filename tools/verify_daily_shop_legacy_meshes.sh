#!/usr/bin/env bash
# GCC14 Linux reference comparison; run from repository root after building engine.
set -euo pipefail
review_baseline=ba3a507529f65d9a2c2de74f77b1e4e755c27e22
review_work=$(mktemp -d /tmp/metroplex-legacy-mesh.XXXXXX)
review_lib=build/web-ui-release/lib/libmetroplex_engine.a
# Override only the two modified legacy-generator translation units, retaining
# unchanged support code from the locally built engine library.
git show "$review_baseline:engine/assets/growable_buildings.cpp" > "$review_work/catalog.cpp"
git show "$review_baseline:engine/graphics/asset_preview.cpp" > "$review_work/preview.cpp"
g++ -std=c++20 -O2 -I. -c "$review_work/catalog.cpp" -o "$review_work/catalog.o"
g++ -std=c++20 -O2 -I. -c "$review_work/preview.cpp" -o "$review_work/preview.o"
g++ -std=c++20 -O2 -I. tools/daily_shop_legacy_mesh_hashes.cpp "$review_work/catalog.o" "$review_work/preview.o" "$review_lib" -lpthread -o "$review_work/old"
g++ -std=c++20 -O2 -I. tools/daily_shop_legacy_mesh_hashes.cpp "$review_lib" -lpthread -o "$review_work/new"
"$review_work/old" > "$review_work/old.txt"
"$review_work/new" > "$review_work/new.txt"
diff -u "$review_work/old.txt" "$review_work/new.txt"
printf '170 archived Near meshes match; evidence: %s\n' "$review_work"
