# Older neighborhood building review

Two entries appended to the existing 82. Slot82 is **Teal Tile Shutter House**
(Commercial / Low / level1); slot83 is **Ochre Workshop House**
(Residential / Low / level1). Both publish revision1 and retain scale1.
Parent photo QA corrections give slot83 a front gable with a front-to-back ridge,
and slot82 darker blue-green tiles with continuous side grout.
Residential-looking upper floors and the workshop-looking bay are decorative
under these single game classifications.

- [Front and three-quarter contact sheet](older-buildings-parent-qa.jpg):
  **786,566 bytes**, suitable for the GitHub connector's sub-1MB base64 read.
- [Front, three-quarter and rear](older-buildings-review.jpg).
- [Compact and Far LOD](older-buildings-lod.jpg).
- [Matched-scale modern/older comparison](older-modern-street.jpg): slots37/82/83/43.
- Editable projects: [82](house-82.massetproj) and [83](house-83.massetproj).

All images use actual production geometry, rendered in **Blender Cycles CPU**.
Individual full-resolution PNGs are included. These are not native DX12 captures.
The executor used parent-verified descriptions after two supported transfer
attempts per original failed; it did not view the original photos. Parent source
comparison and native Windows/MSVC/WebView2/DXC acceptance remain outstanding.

`focused-final.log` records the dedicated production checks, including all 82
unchanged document hashes. `canonical-mesh-verification.json` proves all 12
exported meshes and four native documents match the rendered input byte for byte.
`preview-evidence.json` records image/project/mesh SHA-256 values and palette seeds.

The final Linux aggregate has **166 passed, 13 failed, one not run** out of 180.
Baseline `6b07324` has 165 passed, the exact same 13 failed names and the same
not-run case out of 179. `test-comparison.json` and both full CTest logs/XML retain
the evidence. The suite is not fully green. The 162 CPU executable targets built;
the Windows-facing app and render benchmark were excluded on Linux.

Full-view Library copy: `libfile_04b149e405588191abf74258187fb34e`, version1,
file `file_000000004d9c82099f2f5a2a67c689bd`. Metadata is in `library-review.json`.
Reproduction, fitting/support policy and authored assumptions are documented in
[the building guide](../../older_neighborhood_buildings.md).
