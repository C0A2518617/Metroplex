# Two Tone Townhouse — six wall/roof themes

![CPU comparison of the actual built-in 44 mesh](townhouse-six-themes.png)

This corrected comparison includes the **actual standing-seam roof** coating,
not merely the attic siding in the legacy material named `Roof`. Its seams,
fascia and entrance canopy share that dedicated coating. Upper/lower wall
identity remains distinct. Shared metal trim, foundation, glazing, foliage,
equipment and lights retain authored materials. The prior walls-only comparison
from `0fcc6b8` is superseded.

- Rendered source: `b4cbb0602c4a4abd18fe7bb91b843b3769be65c0`.
- PNG: 1800 × 1520, 2,212,276 bytes.
- SHA-256: `270f5d1641c4386b5dc29024558b1b8890bb9d276cc5e2e4c5d1bbe2a3a20949`.
- Each production mesh: 5,640 vertices / 2,678 triangles.
- Blender 4.3.2 Cycles CPU, 32 samples, seed 44; all six use identical
  daytime lighting, camera and framing. All five required textures were recovered.

## Color assumptions and limits

Paint values are linear RGB. Blender loads albedo images as sRGB and decodes
once, then multiplies texture × paint in linear space. The DX12 authored-building
path likewise samples an sRGB texture SRV and multiplies by the vertex tint
(`dx12_renderer.cpp`, `basic.hlsl`). There is no extra gamma decode of paint or
textures in this preview. Both painted walls use the pale refined siding texture;
the original dark charcoal albedo is not multiplied under the new brown/green
paint. Roof coatings are untextured.

The preview uses Standard / None, exposure 0, gamma 1, and the sRGB display.
The world background is linear RGB (0.65, 0.72, 0.80), strength 0.65; sun energy
is 2. This cool ambient light and the restrained authored colors influence the
visible palette. CPU execution itself is not a color defect.

This is **not a native DX12 screenshot**. Cycles Principled BSDF and its default
dielectric reflection differ from the game; only roughness is copied from the
encoded surface response. Native analytic glazing, window schedules/emission,
relief, mip stabilization, atmosphere and post-processing are not reproduced.
No output recoloring or color-pipeline correction was applied after the audit.

## Validation and reproduction

Linux GCC 14.2 Release targets built and CTest passed 3/3:

- `metroplex_townhouse_theme_review`
- `metroplex_product_geometry_tests`
- `metroplex_asset_preview_tests`

The focused test verifies six actual roof coatings on elevated full/compact
mesh vertices, protected colors/flags in full/compact/detail modes, stable
selection for 2,048 seeds, serialization and bounded wall-only microvariation.
No full Windows build, DX12/GPU validation or Debug build is claimed.

```sh
cmake --preset release
cmake --build build/release --target metroplex_townhouse_theme_review metroplex_product_geometry_tests metroplex_asset_preview_tests -j 4
ctest --test-dir build/release -R 'metroplex_(townhouse_theme_review|product_geometry_tests|asset_preview_tests)$' --output-on-failure
python3 scripts/review_townhouse_themes.py --output /tmp/townhouse-themes-corrected --fetch-textures
```

The user explicitly approved an ordinary-Git exception for this exact review
PNG after artifact delivery and LFS object verification were blocked. The root
`.gitattributes` exception names this single file; all other images and game
textures retain their existing LFS rules. No credentials or global Git settings
were changed.
