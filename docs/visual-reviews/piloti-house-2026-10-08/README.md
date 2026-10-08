# Charcoal Piloti House — CPU mesh review

![Production mesh views](piloti-house-review.jpg)

[Front](piloti-front-cpu.png) · [Three-quarter](piloti-three-quarter-cpu.png) ·
[Rear](piloti-rear-cpu.png) · [Empty garage](piloti-garage-cpu.png) ·
[Stair cutaway](piloti-stair-cutaway-cpu.png) ·
[Compact](piloti-compact-cpu.png) · [Far](piloti-far-cpu.png) ·
[Boundary-height review](piloti-boundary-review.jpg) ·
[Side profile](piloti-wall-profile-cpu.png) · [Rear services](piloti-rear-services-cpu.png) ·
[Editable Asset Builder project](charcoal-piloti-house.massetproj)

These are Blender Cycles **CPU** renders of the actual production mesh, shared
household props and existing albedo textures. They are not DX12 captures.
The tall van uses production style 4 at original scale and is review-only.
The empty garage view shows the usable bay and separate pedestrian path.
The stair cutaway isolates actual stair and landing components; the omitted
outer walls, roof and front floors are deliberate. The revised thin treads
and sloping supports pass 51 swept-area headroom checks (minimum 2.78 m).
The upper loggia has 1.7175 m standing depth, a dark ceiling/back-wall recess
and a smaller recessed shutter box. Original review cameras are unchanged.

The approved boundary variant retains the 0.55 m road end, steps through
0.725 m, and reaches 0.90 m at the rear (all above the 0.08 m site slab).
The condenser is raised 0.90 m on wall brackets and shifted 0.40 m left to
keep the existing meter accessible. Its grille clears the rear wall by
0.155 m; heater and meter positions remain unchanged. Entrance widths
and lot bounds pass the geometry checks. Far and stair-cutaway exports are
byte-identical to the previous review, so those two renders are retained.

The parent inspected original IMG_3403.webp and supplied visual direction.
This workspace did not receive the original image bytes. Dimensions, rear
layout and concealed stairs are authored assumptions, not measured evidence.
Parent comparison against the original is still required.

See [implementation, dimensions, LOD and validation](../../piloti_house.md).
Reproduce with `python3 scripts/review_piloti_house.py` after building the review
executable and checking out its referenced LFS textures. `preview-evidence.json`
records the actual exported-mesh and rendered-image hashes.

Library batch saving failed before preparation with a network error; no Library
IDs were created. These exact review files use the user-authorized ordinary Git
exceptions for review sharing. Runtime textures and game-asset LFS rules are unchanged.
