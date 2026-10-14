# Native Metal building viewer review

These are review-only PNG captures from the native Metal viewer on an Apple M1
Pro. The `before` files are the original 960 × 540 milestone captures. The
canonical files are the corrected 1920 × 1080 captures. Both use the production
`near`/oblique camera direction; the corrected capture fits the unchanged
production bounds with an 8% frame margin.

| Capture | Production asset | Capture wall time | SHA-256 |
| --- | --- | ---: | --- |
| Minamo corrected | slot 46, revision 4 | 469.708 ms | `b0cf6bcf7572eeb7c654e2e6436772d84472e75762532719041c688ddaa9d246` |
| Gojo corrected | slot 45, revision 4 | 263.200 ms | `77af5b8921b928af62047074e444a1493873db580c504cb144f91c6cd268fab3` |
| Minamo before | slot 46, revision 4 | 452.735 ms | `be6dcf679979ae7433ef4530306ba0973940ad2aab948ab52774a428e0d21166` |
| Gojo before | slot 45, revision 4 | 240.348 ms | `b6103af5ff197a90bef203f7086e0ae941ca61b6be9eff47a483f0569e11afe7` |

`capture_ms` is CPU wall-clock time measured inside the capture function. It
starts before Metal device creation and includes production mesh parsing,
image decoding and texture upload, runtime shader/pipeline creation, command
encoding, GPU completion wait, readback and PNG encoding/writing. It excludes
process startup and command-line parsing. It is neither GPU frame time nor an
FPS measurement.

The original viewer treated the game's left-handed asset and camera values as
Metal right-handed coordinates. Its bitmap-only U flip concealed the error for
some posters, while Gojo's generated sign geometry remained horizontally
mirrored. It also rendered clear glazing in the opaque depth-writing pass and
applied its alpha twice while retaining daytime emission, preventing the
Minamo interior proxies from appearing behind the panes. Non-mipmapped textures
caused the fine speckle under minification.

The corrected viewer reflects geometry and camera X together, retains the
production U coordinate, reverses the reflected triangle normal, draws opaque
geometry before tinted clear glazing with depth reads but no depth writes,
disables glazing emission, generates sRGB mipmaps, and uses 4x MSAA. Both final
files were inspected at native resolution: Gojo's asymmetric Japanese signs
read in the production direction, and Minamo's atrium stairs, banners and room
proxies are visible through dark glazing. No missing-texture placeholder or
view clipping is visible.

The remaining deliberate limitations are approximate rather than physically
based glass, no shadows or city context, and unsorted overlapping transparent
surfaces. These are viewer review captures, not DX12 parity evidence.
