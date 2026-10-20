# House contract matrix result

**Building detail remains HOLD.** Both native diagnostic runs completed; diagnostic exit0 is not a test-suite PASS.

The failing green-box assertion is a model/revision mismatch, not a same-color roof false positive. Current galleries show0 matching vertices for all10 houses in both rawHEAD and current engines. All20 current/legacy body previews also show0 matching vertices, and full/base/detail parity holds for every document in each run.

| Slot | Legacy → current model | HEAD/current revision | Legacy/current old boundary labels | Appearance count legacy/current |
| --- | --- | --- | --- | --- |
| 0 | Maple Detached -> Shirakabe Kawara House | 2/4 | 4/0 | 0/0 |
| 1 | Cedar Cottage -> Raised Entry Charcoal House | 3/4 | 4/0 | 0/3 |
| 2 | Canal Row House -> Colonnade Wave Villa | 2/6 | 4/0 | 0/0 |
| 36 | Machiya Shop House -> Ochre Louver House | 2/3 | 4/0 | 0/0 |
| 37 | Compact Hipped House -> Broad Charcoal Deck House | 3/4 | 4/0 | 0/4 |
| 38 | Narrow Mono House -> White Loggia Charcoal House | 3/5 | 4/0 | 0/3 |
| 43 | Roof Terrace House -> Lantern Gable House | 3/4 | 4/0 | 0/3 |
| 44 | Two Tone Townhouse -> Two Tone Townhouse | 1/2 | 0/0 | 12/12 |
| 3 | Sakura Walkup -> Modern Eaves Court Villa | 3/5 | 0/0 | 5/0 |
| 4 | Riverside Flats -> Yamate Tile Gate Estate | 3/4 | 0/0 | 5/0 |

The seven original narrow-lot houses retain exactly4 named wall/coping objects in revision1. Current photo replacements use their own complete site layouts. Townhouse44 already explicitly removes those4 barriers in committed revision1; its0 count is an open-frontage contract, not a missing boundary.

Slots3/4 changed from ordinary medium residential buildings to complete photo-owned sites. Their current gallery exits the generic dressing route before green planter generation. The old test still expects16 vertices there, causing v4 to fail on both engines.

The original8/16 negative cases are recoverable without any new production API:

| Saved binding | Seed | Observed HEAD/current | Expected |
| --- | --- | --- | --- |
| Slot3 revision1 | 1 | 16/16 | 16 |
| Slot3 revision1 | 4294967297 | 8/8 | 8 |
| Slot4 revision1 | 1 | 16/16 | 16 |
| Slot4 revision1 | 4294967297 | 8/8 | 8 |

Every saved-binding restore/build succeeds with empty errors. All10 legacy diagnostic document blocks match exactly across engines. Current palette/material layouts differ by typology and revision; do not impose common glass/frame slot numbers or3-variant requirements on these houses. The JSON records each palette ID, override slot, material semantic and geometry assignment.

A coherent test-only repair is feasible: retain current-gallery exact0 with explicit site-ownership checks, preserve exact8/16 on the four archived normal-binding cases, retain legacy boundary4/44-zero contracts, and keep the whole current-catalog mesh/sign/cache/async checks. The original0/8/16 intent survives across the appropriate public paths. Do not import the rejected shared-only historical-gallery argument.

The owner subsequently authorized the coherent test-only v5 candidate (`building_detail_tests-v5.cpp`, `V5-JUSTIFICATION.json`). It remains uncompiled by this reviewer. Before publication, independently review that combined fixture proposal and pass the complete detail suite on both engine configurations. Core/props publication can proceed independently.

Evidence: `fixture-validation/house-contract-matrix-063420/{head,current}-diagnostic.log` and `RESULTS.json`. Hashes and full per-model results are pinned in `HOUSE-MATRIX-RESULT.json`. No shared edits, compilation or GPU execution by this reviewer.
