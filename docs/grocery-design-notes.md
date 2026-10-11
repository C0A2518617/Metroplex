# Corner Grocery revision 2 — compact produce shop

2026-10-11. `engine/assets/grocery_rebuild.h` is a separate replacement builder for ID 8;
legacy `greengrocer.h` is untouched. The original UUID, Corner Grocery name,
Commercial / Low / level 1 use and 4.5 × 6.0m plot remain. New geometry is fixed at
scale 1, with revision selection and legacy save handling owned by the catalog.
This is an authored shop, not a surveyed real building. Generated photographic
patches describe produce and interior stock; they are not documentary references.

The shell sits left of the plot to leave a paved right service passage. Its side
windows use actual partitioned openings, separate frames and recessed clear glass.
Triangular gable endpoints meet the wall and roof underside. Roof slopes, ridge,
fascias, gutters and a connected left downpipe replace the old ridge/side-wall
cracks visible in the earlier production images. A continuous paved floor has top
Y=.12m. There are no separate coincident threshold or stall floor faces.

The front stays open beneath a raised shutter. Main passage x=[-.55,.55],
z=[-1.5,2.9] has at least 2.25m headroom above that floor. Right exterior passage
x=[1.49,2.19], z=[-2.6,2.8] is .70m clear. The rear service opening is genuinely
partitioned around a closed leaf: removing only that leaf leaves clear sweep
x=[.055,.845], z=[-2.25,-1.85], floor .12m, headroom 1.95m. The closed leaf is
intentional, not a traversable open door.

Six asymmetric timber trays rise through three levels. Each includes grounded
legs, a deck, butt-joined crate rims, inclined bearers and bearing blocks. Six
produce categories use 22 square photographic patches confined to angled top faces. Near adds a small
number of true-scale tomatoes (.07m), citrus (.065m), potatoes (.095 × .065 × .12m),
carrots (.21m), cabbage (.20m) and greens. These parts use the exact `Grocery loose `
name prefix so production Compact/detail partitioning can remove them; Far retains
all six stock categories and 22 patches, trays, supports, prices and the cashier. Sparse geometric
specimens provide silhouette without thousands of repeated vegetables.

A grounded cashier counter has a register and a supported mechanical weighing
scale. A left rear shelf has a local photographic stock backing; the second
interior patch sits only on the opaque right rear window pier, facing inside.
Both day/night interior materials use the shared grocery helper and protected
material families. Shop sign and price cards remain Japanese graphic textures;
price materials have unique names. The Aoba sign retains a true 4:1 aspect ratio.
Three restrained wall/roof/canvas palettes protect glazing, goods, Japanese signs,
fixtures and lighting. Distant documents copy the already-resolved source materials.

The awning is carried by wall cantilevers. Its hem was raised to bottom Y=2.40m
before the first integrated review so it clears the prescribed aisle sweep. Ceiling
pendant fixings touch the ceiling underside Y=2.94m. The rear condenser has a
floor-supported plinth, bearing feet, cabinet and a wall supply connection. Shared
Cleaning placement is delegated to the production prop planner at
(-1.735,.1075,-.78), yaw 180 degrees: bristle bottoms meet Y=.12 and both retaining
clips reach the left wall inner face X=-1.84. It occupies the free bay between the
rear shelf and display stands, outside the shopping aisle.

## Verification status

Initial source geometry and support corrections were supplied to integration and
QA. Production compile, triangle clearance/support tests, actual pixel review and
final recapture are recorded by the integration owner after this initial design
stage. A source description alone does not establish render correctness. Linux CPU
images do not establish Windows/DX12 behavior or whole-city GPU performance.

Initial author syntax check passed (`g++ -std=c++20 -I. -fsyntax-only` of the
standalone grocery document generator). QA's independent box-face audit found
front-post/side-wall strips and two fixture contact planes; these were corrected
with butt joints or explicit face offsets. The repeated audit reported 172 boxes
and zero candidate groups (`/tmp/grocery-geometry-audit/audit-fixed.json`). This
check excludes sloped/curved faces and is supplementary to production triangle
checks and pixel review, not a replacement for them.

First integrated pixel review inspected all four 1000px CPU probes in
`out/grocery-first-probe/grocery-8-{entry,three-quarter,other-oblique,rear}-cpu.png`.
It revealed a black ridge-end rectangle: the ridge cap and sloped fascia ended on
the same front/rear Z planes with overlapping faces. The cap now projects 1cm
past those faces. The review also showed oversized, horizontally stretched citrus.
Square atlas sources now occupy square supported local patches: citrus 3×2,
carrots/tomatoes/potatoes 2×2, and greens/cabbage 2×1. Each patch sits directly on
the continuous inclined timber backing; no UV/material changes or detached cards
are used. The citrus patch is .248m square, producing approximately 5–7cm fruit
rather than mapping the complete source image over a 1m tray. This adds 22 simple
boxes in every LOD, retaining all stock groups and asymmetry with bounded cost.
The changed header passed the standalone C++ syntax check. Recapture is required
to confirm these pixel-driven fixes.
