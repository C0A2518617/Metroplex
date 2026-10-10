# High-density court residences, revision 2

2026-10-09. Authored sources: `engine/assets/court_residences.h/.cpp`.
Start reference: repository HEAD `2586d94`, `docs/make_building.md`,
`docs/estate_refinement.md`, and local Two Tone Townhouse construction conventions.
These are original apartment concepts. No external photograph was inspected or claimed.
Only textures already present in the production building manifest are used.
The final roof/terrace material uses `roof_waterproof_japan_02` at a 4 m repeat,
matching the existing urban waterproof material contract.

| ID / public name | Completed reservation | Floors | Primary reading |
| --- | --- | --- | --- |
| 64 Parkside Long Residence | 28 × 18 m | 8 | Two broad family wings, continuous park balconies, central stair/lift interruption, landscaped pedestrian frontage |
| 65 Station Courtyard Residence | 24 × 24 m | 8 | Quiet tiled exterior, genuine open courtyard, inward balconies, open gate to lobby, rear service rooms |
| 80 Sora Terrace Residence | 24 × 22 m | 11 | White room-sized wings, two differing setbacks, usable terraces, selective glass guards and a central sky slot |

All three are Residential / High / level 3; local +Y is up, +Z is the street,
ground is zero, scale is fixed to 1. The completed reservation includes the
approach, planting, equipment and shelter. ID 64 and 65 need larger reservations
than their old 18 × 11 / 18 × 12 m abstractions to fit family rooms, real circulation
and an open court. ID 80 retains its old 24 × 22 m reservation.

Editor revision is zero. Integration publishes revision 2 while preserving the
old revision 1 UUID/snapshot. Header ownership validates provenance, UUID,
Building type, Residential / High / level 3, scale and reservation/frontage.

## Construction and routes

Room modules have 3.10 m floor spacing. Walls are real end piers, dwelling piers,
bottom/spandrel/head strips. Windows occupy holes in that envelope, with four
45 mm frame members, recessed glazing and selective curtains; no frame is an
opaque plate across an aperture. The lobby has clear glazing without a curtain
blocking the entrance. Balconies have structural decks, supported guards and end
returns. Shared access galleries omit privacy partitions so people can traverse
the entire gallery. Family balconies retain escape-divider geometry.

The stair/lift cores use the same local plan translated along Z:

| ID | Core Z | Core floors | Street approach probe |
| --- | ---: | ---: | --- |
| 64 | -0.35 | 8 | (0, 0.18, 5.00) |
| 65 | -7.10 | 8 | (0, 0.18, 10.35) |
| 80 | -3.70 | 11 | (0, 0.18, 1.90) |

Each storey has two separate 1.13 m-wide nine-tread flights, 0.26 m going,
3.10 / 18 m rise, 110 mm tread thickness, sloping stringers and handrails.
Flight centres are X=0 and X=1.27. For step k=0..8, centres in local core
coordinates are Z=1.98−0.26k and Z=−0.10+0.26k. There is no full slab across
either stair flight. The half landing is (0.635, storey base+1.55, core Z−0.87).
Front full landings extend from core Z+2.10 to core Z+3.99. A 1.25 m bypass
at X=−1.57 connects the front landing with the rear lift lobby. The lift shaft
occupies the rear-right part of the core, clear of both stair flights.

ID 64 has one continuous 5.0 × 2.1 m rear cross-gallery centred at (0, −5.25),
wrapping behind the lift instead of two disconnected bridge strips. Both wing
galleries join it without an end-return barrier; its rear edge has a guard.

The checker `tools/court_residences_clearance.h` clips actual mesh triangles to
each tread/landing walking prism, checks >=2 m headroom, and casts downward
support rays. It also checks the supported main approach and canopy clearance.
These are render-geometry checks, not an accessibility or building-code claim.

For ID 65, the open court is checked over X=−0.8..0.8, Z=1..7 with at least
20 m vertical clearance. The 2.70 m centre walkway continues from the street
under the open gate to the core lobby. Planting stays at X=±2.68. The side
balconies run continuously from Z=−9.5 to +9.5, inside the side wings. Shallow
rear service returns stay behind Z=−9.5 instead of filling those balconies.
Their inward faces have small service windows above the retained gallery end
guards; these are not exterior service doorways. Dwelling doors remain along
the continuous inward galleries.

Each inward dwelling aperture contains a separate 1.0 m oak front door and
1.52 m living window; curtain backing stays behind the window. The core's front
cross-landing spans Z=−3.10..−1.55 and connects both side bridges. It has a
checked 1.0 m-wide route centred at Z=−2.32, clear of the core corner and
wall-mounted mailboxes. Balcony guards open over Z=−4.90..−1.55 at these joins.

For ID 80, circulation galleries start in front of the core at Z=0.30; they do
not pass through the stair or lift. A repeated cross-lobby landing at Z=0.92
joins the core door and both side galleries. Setbacks start at floors 4 and 8
(zero-based). Left front faces are 6.15 / 4.00 / 1.85 m; right faces are
6.15 / 4.50 / 2.85 m. The first balcony rail on each setback level is omitted
so the room opens directly onto the full terrace. Its structural slab, paving
and perimeter guards are continuous. Terraces are checked at X=±6.52,
Z=previous front+0.75, floor Y=0.18+3.10×floor+0.14.
The inner gallery guards open at Z=0.30..1.54 for the cross-lobby route.

Small heat pumps occupy dead wall ends and supported brackets. Roofs have
waterproof beds, parapets, coping and selected vertical rainwater leaders.
Service shelters remain outside principal entrance paths. Side and rear faces
have room-sized punched openings, with quieter entrances on the access sides.

## Budgets and evidence

Isolated MSVC compilation succeeded using the same C++20 compiler and static
runtime as the mandatory `web-ui-release` build. A probe linked the current
authored source to `build/web-ui-release/lib/metroplex_engine.lib`, ran document
validation and compiled the actual production meshes:

| ID | Exact Near vertices | Near objects | Exact Far vertices | Materials |
| --- | ---: | ---: | ---: | ---: |
| 64 | 31,840 | 153 | 4,580 | 13 |
| 65 | 41,080 | 187 | 7,020 | 13 |
| 80 | 44,780 | 391 | 7,708 | 13 |

All actual vertices have minY=0 and remain inside the declared reservations.
The actual-triangle clearance helper passes for all three; besides treads,
landings and entrances it checks the full-width core-gallery connections,
courtyard and terrace probes described above. Far retains floor rhythm, apertures, balcony
silhouettes, entrances, court void and terraces. It uses exposed facade skins
and recessed glazing planes instead of hidden box backs, omits Domestic details,
and retains the major core silhouette. Near domestic detail is classified using
the existing `Domestic ` prefix. Repetition is coalesced into editable arrays;
expanded vertex costs are still counted.

The author inspected 24 CPU images (front, three-quarter, rear, left, right,
roof, street and Far for each model) rendered with production manifest textures,
then refreshed changed views after circulation repairs. Evidence is under
`out/court_residences_probe/`, including meshes, compile logs, per-view PNGs,
texture-evidence JSON and JPEG contact sheets. Transparent glazing uses the
renderer-required exact material name `Architectural clear glazing`.

The root review additionally covers final shared build, Compact/night views,
historical revision hashes, direct placement and native DX12 captures. Those
shared results and hardware GPU/VRAM timings were pending at author handoff;
refer to the shared review record for their final status.
