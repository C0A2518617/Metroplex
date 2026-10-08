# Four photo-directed detached-house replacements

Replaces four older detached-house slots on `codex/systems-visibility-review`.
The selectable catalog remains **82** entries. House44 Two Tone Townhouse and
house81 Charcoal Piloti House are preserved, along with the other 76 untouched
AssetDocuments. This is an exterior asset update; no luxury/economy feature or
new save field is introduced.

The later [individual palette update](photo_detached_palettes.md) publishes
revision 3 with the same geometry and dimensions, retains revision 2 for
existing charcoal buildings, and adds stable per-placement color selection.
The images and geometry validation below document the revision-2 delivery.

|Reference order|Slot / old name|New name|Revision-1 footprint|Revision-2 complete lot|
|---|---|---|---|---|
|IMG_3412.JPG|37 / Compact Hipped House|Broad Charcoal Deck House|5.4 × 6.8 m|9.2 × 13.4 m|
|IMG_3413.WEBP|1 / Cedar Cottage|Raised Entry Charcoal House|4.5 × 6.5 m|6.4 × 10.2 m|
|IMG_3414.JPG|38 / Narrow Mono House|White Loggia Charcoal House|4.2 × 7.4 m|5.8 × 9.4 m|
|IMG_3415.JPG|43 / Roof Terrace House|Lantern Gable House|5.4 × 7.0 m|5.4 × 9.4 m|

The four still used the shared older narrow-house generator at upstream
`2e7cea8046b64e3c5fd823bc7afd8a0ccb542361`; they had not received the individual
house44/81 rebuilds. Their UUIDs are respectively
`41424c6a-47524f57-55cd529a-820e0504`,
`41424c46-47524f57-16003496-820e0504`,
`41424c6b-47524f57-f404cc53-820e0504`, and
`41424c70-47524f57-0b1a2cf0-820e0504`.

## Reference and review limits

The parent inspected all four original photographs and supplied verified visual
descriptions. Two supported image-transfer attempts failed in this executor;
neither this executor nor its model authors personally viewed those originals.
The actual production meshes were rendered and inspected locally. The parent
compared the revised `fab0c31` Near images with the originals and accepted their
photo identities for this iteration. Independent source acceptance remains
with the parent; Windows/DX12 acceptance remains unrun here.

Dimensions, concealed plans, rear/side openings and equipment placement are
authored assumptions. Models depict plausible exterior support, entry paths,
steps, window reveals and drainage for the game; they are not building-code or
structural certification. Unseen internal circulation is not a full interior
model. No decorative vehicle or functional driveway/curb opening is introduced.

## Geometry and identity

- `engine/assets/photo_house_37.h`: broad two-storey stucco, shallow sloping roof,
  two horizontal upstairs windows, large ground sliders, timber deck, recessed
  left entrance, concrete wheel strips and open pedestrian approach.
- `engine/assets/photo_house_1.h`: compact two-storey mono-pitch box, four narrow
  upstairs windows in pairs, raised timber entry and six supported tiled steps,
  canopy rods, stacked condensers and concrete forecourt.
- `engine/assets/photo_house_38.h`: stepped three-storey mass, asymmetric roof,
  single white top window and antenna/dish, deep white-lined balcony, thin dark
  rails, recessed right entrance, gravel and an accessible side bicycle strip.
- `engine/assets/photo_house_43.h`: tall three-storey gable, roof seams and a real
  skylight aperture, three narrow upper panes plus a separate vertical pane,
  middle three-pane window, deep timber entry and warm emissive window material.

Parent photo review widened house1's four upper openings to .64 × 1.65 m and
extended its lower sliding glazing to 2.12 × 1.93 m, from Y=1.22 to 3.15 m.
House38's glazed balcony rear moved back to provide 1.466 m clear floor depth
between the projecting track and guard (1.582 m guard-to-glass), clean white
returns and soffit, and a .81 m upper-front setback. Its Far cores follow these
recesses so they do not conceal glazing. These revisions keep the entry paths,
shared-prop coordinates and occupied lot dimensions unchanged.

All are editable Asset Builder primitives with bounded per-object arrays; no
new image texture, shader or draw pass is required. Doors/windows occupy actual
wall apertures. Roof/weather closures, porch surfaces and overlapping floor
edges were refined after CPU renders exposed accidental black seams.

The geometry delivery published revision **2**; the current palette update is
revision **3**, while editable `AssetDocument.revision` remains **0**, as required
by the existing builder validation contract. UUIDs and slots are unchanged.
`GrowableBuildingCatalog::resolve()` retains the exact four revision-1 and four
revision-2 documents in a separate archive; those historical revisions are not
extra palette or natural-growth entries. Existing saved bindings keep their
original mesh, appearance, scale, offsets and footprint. They are never silently
enlarged to the new lot sizes. Published revision keys distinguish cached content.

## Placement, props and LOD

The new complete sites use scale 1 only. Natural selection rejects smaller
sites and uses the normal fitted occupancy on larger parcels. Direct placement
uses the canonical dimensions above and offset 0. Revision 2 saved the slot as
its seed; revision 3 freezes a per-placement seed as described in the palette update.
Price comes from `direct_building_spec()`'s existing floor-area formula; the
existing Low residential simulation default of two floors remains unchanged,
including for the three-storey exterior silhouettes. No independent UI pricing
or new wealth classification is added.

The paid compact-lot exception verifies revision, UUID, dimensions, scale and
offset during save restoration. Natural parcel minimum area remains unchanged.
Construction proxies and temporary fences for these complete sites stay within
the reservation, and construction stages retain their existing proxy behavior.

`photo_detached_lot.h` uses actual shared `residential_props` geometry:

|Slot|Shared fixtures|
|---|---|
|37|Water, Delivery, Pot, Outlet|
|1|Two Pots, Outlet|
|38|Bicycle, balcony Pot|
|43|Delivery, Pot, Umbrella|

The same fixed plan is used by normal, asynchronous, direct-ghost and gallery
paths. Props are full-sized and only added with the correct fitted dimensions,
finite support coordinates and adequate parcel/clipped-boundary support. The
whole lot is sampled at at most .75 m spacing and each rotated prop envelope at
5 × 5 points. Props are omitted when sampled terrain differs by more than
35 mm from the rigid authored site's placement height; this is conservative
sampled checking, not a continuous engineered slope solution. Existing body
grounding and slope/foundation rejection continue to apply.

Prop additions are atomic under the existing budget. Building slot, support
height, saved seed, LOD, boundary and terrain revision participate in caching.
Near retains fittings and detailed shared props; Compact drops streamed
`Domestic ` details and simplifies props; Far uses each house's explicit
silhouette and omits shared props. The fixed authored vertical scale keeps
doors, floors and wall-mounted equipment aligned.

|Actual production output, vertices|Near including props|Compact including reduced props|Far|
|---|---:|---:|---:|
|37|9,214|1,826|1,160|
|1|9,712|1,428|1,400|
|38|11,266|3,306|1,232|
|43|12,232|2,960|1,484|

The focused regression bounds bodies below 20,000 vertices, Compact below
10,000, shared props below 6,000, and Far below 1,500. These are geometry budgets,
not measured DX12 frame-time claims.

The final LOD review corrected coincident opaque-core/side-wall faces in
house1's distant mesh, retained its stair-rail supports, explicitly preserved
house38's narrow gable infill faces in Compact, and moved its distant roof
closures behind the upper facade. The Near production mesh hashes did not
change during these LOD corrections.

## Reproduction and evidence

Windows acceptance remains **web-ui-release**. Windows/MSVC, WebView2, DXC,
DX12 screenshots and GPU performance were not run in this Linux executor.
`check.bat`, `evaluate*.bat` and local Gemini were not used.

```sh
cmake --preset web-ui-release
cmake --build build/web-ui-release --target metroplex_photo_detached_review -j 4
ctest --test-dir build/web-ui-release --output-on-failure -R '^metroplex_photo_detached_review$'
python3 scripts/review_photo_detached.py --output out/photo-detached/production
```

The Python review requires Blender, Pillow and checked-out existing LFS
textures. It exports actual production Near/Compact/Far meshes and editable
projects, then renders matched front, three-quarter, rear, LOD, lineup,
perspective street views and house43 night views. The renderer is **Blender Cycles CPU**, with production UVs,
albedo and material flags. Night illustrates the encoded emission with warm
light; it does not reproduce DX12 room scheduling, reflections or postprocessing.

The focused review passes all four houses. It verifies 78 unchanged document
hashes and four exact legacy documents against the GCC 14.2 upstream baseline,
editor/runtime roundtrips, selection and real natural binding, direct price and
overlap rejection, save/reload, four rotations, fitted offsets, terrain,
entrance/step clearance, prop bounds, cache invalidation, worker parity and
construction-stage Far behavior. Hash evidence is a same-compiler comparison,
not a separate cross-compiler determinism certification.

The final aggregate has **164 passed, 13 failed, 1 not run** out of 178 tests.
Untouched upstream has **163 passed, 13 failed, 1 not run** out of 177 tests in
the same environment. The failed/not-run test names and statuses match exactly;
there are no new aggregate failures. The four outdated current-catalog
expectations now exercise revision 2 and retain their original geometry checks
against the archived revision-1 documents. Both CPU-target builds succeeded
(160 current executables, 159 baseline). The default aggregate build cannot
compile `metroplex` or `metroplex_render_benchmark` here because their shared
application source includes `Windows.h`; the baseline fails identically.
These results do not substitute for native Windows acceptance.

Final images and aggregate test evidence are stored under
`docs/visual-reviews/photo-detached-2026-10-08/`. Review-image-only ordinary Git
exceptions are exact paths in `.gitattributes`; all game asset LFS rules remain.
Library preview saving failed in this executor; Git paths are the delivery route.
