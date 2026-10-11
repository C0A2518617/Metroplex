# Grocery operations geometry audit

2026-10-11. Supplementary author checks of the revision-3 procedural document.
The integrated production harness is authoritative for current renderer metadata,
LOD policies, lifecycle behavior and full triangle-clearance verification.

## State-filtered box audit

`open.json`, `closing.json`, and `closed.json` were produced by serializing the
actual new document after filtering conditional object roles for each state.
Open retains OpenOnly and Trading; Closing retains Trading and Stored; Closed
retains ClosedOnly and Stored. Static fixtures remain in every state. This does
not interpret shader visibility or prove native rendering of those conditions.

The audit tests same-normal, same-plane faces of axis-aligned or quarter-turn
boxes, including array instances. Plane tolerance is 0.1mm. Positive-area overlap
is sampled at nine locations 2mm outside the face; other opaque boxes exclude
locally hidden contacts. Sloped/curved geometry and full camera visibility are
outside this test. Results: Open 184 boxes, Closing 170, Closed 136; zero candidate
groups in each. One sign-arm/housing top-face overlap found in the first run was
fixed before these recorded results.

## Actual triangulated contact probe

`contact-results.json` records a separate Near geometry probe. It builds each new
operations fixture and the original front timber posts with the baseline
production `build_asset_preview_mesh` implementation, and generates the shared
Cleaning prop with its real `residential_props::Builder`. The baseline library
cannot load the expanded current texture manifest: it reports the old building
texture slice limit. Therefore the temporary probe clears material texture paths
before triangulating fixtures. It does not alter object positions, dimensions,
rotations, array counts or the shared prop geometry. This permits geometric
contact checks; it cannot validate current textures, UV metadata, conditional
roles or native shading. The integrated current-library harness covers those.

Both shutter guide tracks contact the original posts on nine actual-triangle
sample points per side. Their contact faces have positive area 0.09m² each
(2.25m high × 0.04m deep), at X=-1.84 and X=1.34. These are face contacts, not
merely touching corner lines. All 336 stored-crate and folded-stand triangles
have AABBs disjoint from the complete actual shared Cleaning mesh AABB,
[-1.84,.12,-.9245] to [-1.655,1.2975,-.60]. This conservative disjointness proves
no intersection with that prop; it does not establish all other scene contacts.

`source-sha256.json` hashes the authored sources, baseline triangulator/library,
and temporary audit/probe sources used for these checks. Only JSON and this
method record are archived here. Executables and mesh dumps are not committed.
These checks are not Windows/DX12, OpenGL or any native GPU state proof, and do
not replace state-specific production images and the production harness.

Final circuit update: front sales lamps and the right ceiling lamp use role7
(Open emission1, Closing0, Closed0), while the rear task lamp and left ceiling
lamp retain role5 (1/.5/0). Both roles remain physically visible in all states.
All three state-filtered audits were regenerated with zero candidates. Removing
role-name tags before comparing serialized documents confirms identical geometry
and materials; hashes are in `sales-circuit-verification.json`. The earlier
format-only verification remains a historical checkpoint.

Final night-pixel correction: the painted shop sign material is externally lit
and has emission0, replacing its overbright .65 self-emission. Supported sign-wash
fixtures retain their emission and sales circuit. This changes one material name
and emission value only; fixture positions, geometry and state visibility remain
unchanged. Current production tests and night recapture must validate the change.
