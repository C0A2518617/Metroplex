# Built-in Growable Buildings

The built-in authored-growable set contains 43 deterministic low-poly
`AssetDocument` revisions. Assets use the existing Box composition with a
small, deterministic set of 8-sided Cylinder stair/core accents on selected
medium/high variants. Low residential lots rotate between gable, hip, and
mono-pitch roof silhouettes; same-material ridge/high-edge caps and paired eave
fascias keep those roofs legible after store-image downsampling, while selected
homes add a projecting ground-floor shopfront. Low commercial and office blocks
use a non-emissive wall body, bounded daytime-glazing bays and a shallow roof
coping instead of stretching a window photograph over the entire building face.
Industrial lots use near-footprint production halls and rotate between three
silhouette families: raised sawtooth roof bays, a long-span corrugated hall,
and a monitor/clerestory roof. Selected variants expose a larger process tank,
loading annex, and exhaust stack so the industrial skyline is legible from
above. Their roofs stay in zinc, blue-gray, and pale-gray ranges rather than
using the residential roof palette. Selected commercial and office variants
add a shallow setback terrace.
High-density residential, commercial, and office masses retain a dark window
plane as an accent but use a bright concrete or tile secondary wall on the
other planes and crowns, so the aerial silhouette reads as structured rather
than as a collection of black slabs.
Every asset uses the shipped building texture manifest, has a stable UUID/revision,
and passes the same validation and preview compiler as an Asset Builder project.

| Use | Low / level 1 | Medium / level 2 | High / level 3 |
| --- | --- | --- | --- |
| Residential | Maple Detached; Cedar Cottage; Canal Row House; Machiya Shop House; Compact Hipped House; Narrow Mono House | Sakura Walkup; Riverside Flats; Garden Court; Alley Court Flats | Metro Residence; Skyline Apartments; Terrace Residence; Twin Court |
| Commercial | Corner Grocery; Neighborhood Cafe; Market Arcade | Central Shops; Station Mall; Corner Passage; Terrace Exchange | Commerce Plaza; Grand Department; Railway Galleria; Civic Market Tower |
| Industrial | Repair Workshop; Light Fabrication; Local Warehouse | Assembly Works; Freight Processing | Metro Foundry; Automated Plant |
| Office | Startup Studio; Civic Accountants; Design House | Metro Business Center; Harbor Offices; Crescent Tech; Split Atrium Offices | Metroplex Tower; Aurora Corporate; Civic Step Offices; Gateway Twin Offices |

The metadata footprint is the visible building envelope; the parcel supplies
the complete lot, yard, and setback contract. Selection admits an asset only
when its authored minimum scale fits both site dimensions, including the
scaled road frontage. This lets a 13 metre station/CBD parcel use every high
density silhouette without crossing its authoritative parcel boundary.
Selection remains deterministic for a building variation seed.

The authored composition stays within the six-material contract and the
ten-object gallery budget (arrayed sawtooth roof bays count as instances,
not additional object definitions). Roof, hall, and equipment changes are
geometric silhouette changes; they do not rely on color-only variants or
replace the selective cylindrical stair/core accents.

Built-ins are the guaranteed fallback authored set. User-published schema-v4/v5
Building revisions with enabled growable metadata are appended to the same
catalog and participate in selection for newly developed or redeveloped
buildings. If no authored revision fits, the older procedural building catalog
is used.

The release also stages one Asset Builder-authored revision beside the built-in
set: `瓦屋根の二階建て民家` (residential, low, level 1, Japan theme, 10 x 11 m).
It is loaded from `assets/published` before the user's published directory, so
the normal catalog contains 44 shipped growables while the 43 procedural
definitions remain independently testable. The command JSON is the authoring
source; the packaged `.mplxasset` is its immutable runtime revision.
