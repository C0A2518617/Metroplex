# Native Metal building viewer review

These are review-only PNG captures from commit
`09b40cb7ad4f0ee6b12b0754cdadfefc9ef7dbbb`, rendered on an Apple M1 Pro at
960 × 540 using the fixed production `near`/oblique camera records.

| Building | Production asset | Capture wall time | SHA-256 |
| --- | --- | ---: | --- |
| Minamo | slot 46, revision 4 | 452.735 ms | `be6dcf679979ae7433ef4530306ba0973940ad2aab948ab52774a428e0d21166` |
| Gojo | slot 45, revision 4 | 240.348 ms | `b6103af5ff197a90bef203f7086e0ae941ca61b6be9eff47a483f0569e11afe7` |

`capture_ms` is CPU wall-clock time measured inside the capture function. It
starts before Metal device creation and includes production mesh parsing,
image decoding and texture upload, runtime shader/pipeline creation, command
encoding, GPU completion wait, readback and PNG encoding/writing. It excludes
process startup and command-line parsing. It is neither GPU frame time nor an
FPS measurement.

Both files were inspected at their native resolution. The production geometry,
poster/sign textures, roof equipment and ground footprint are present; neither
oblique view is clipped and no missing-texture placeholder is visible. Known
visible limitations are hard aliased silhouette and sign edges (no MSAA/TAA),
flat approximate glass, no shadows or city context, and small authored sign
text becoming difficult to read at this output resolution. Transparent surfaces
are not sorted. These are viewer review captures, not DX12 parity evidence.
