# City Visual Production Phase 1

This phase moves the playable population fixture from a uniform block grid to
a district-readable Japanese metropolitan scene. The fixed `--benchmark-city`
fixture remains unchanged so historical performance comparisons stay valid;
`--play-city` uses the new production fixture.

## Audit outcome

The previous playable fixture placed one 9 by 9 metre parcel in every cell of
a 32 by 32 grid. Uses repeated on a ten-building cadence and every fifth
building was high-rise. It had no represented parks, schools, parking lots,
yards, vacant land, river reserve, subcentre, or redevelopment stage. The
authored building set was low-cost but heavily box-based, facade/roof services
were sparse, and local streets lacked several Japanese roadside cues.

Phase 1 corrects those causes rather than adding an uncorrelated prop cloud:

- station front, CBD, subcentre, residential, industrial, and suburban
  districts drive use, height, parcel frontage, density, and development stage;
- parks, greenways, river and rail reserves, schools, parking, industrial yards,
  and vacant lots remove building candidates and receive distinct low-cost meshes;
- a continuous east-west right of way, gentle rail alignment, and three generic
  stations make the station-front district an actual transport-formed centre;
- high-rises are confined to urban centres and remain a minority;
- deterministic variation breaks long footprint runs and introduces selected
  curved alignments while preserving a legible road hierarchy;
- building, rooftop, roadside, and parcel-edge props use category-specific
  probability instead of uniform placement.

## Production ownership

| Team | Owned output |
| --- | --- |
| Buildings | Selective cylindrical stair/core volumes in the built-in growable set |
| Road / Infrastructure | Walking bands, stop markings, curve mirrors, utility poles and ground equipment |
| Building Props | AC, meters, tanks, pipes, stacks, antennae, masts and service accents |
| Street / Life Props | Residential, commercial, industrial and office parcel-edge life vocabulary |
| Vegetation / Landscape / Special | District blueprint, open-space/rail reservation and landscape mesh |

The ownership boundary is intentional. Roof and facade equipment belongs to
the building mesh, parcel-edge objects belong to life dressing, and objects
inside reserved non-building parcels belong to the landscape mesh.

## Shared asset contract

- World unit: one metre. Ground plane is X/Z and Y is up.
- Origin/pivot: procedural props are authored from their ground contact; built-in
  `AssetDocument` objects retain their existing document pivot contract.
- Axis/rotation: parcel-local geometry is rotated by `ParcelFootprint::rotation`.
- Naming: existing `res/com/ind/off` growable naming and runtime type names are
  retained; this phase does not introduce a second asset namespace.
- Materials: built-in growables retain the existing six-material document
  limit. Runtime dressing uses opaque vertex colour and zero road/material
  shader metadata, with no new texture allocation.
- Textures: existing building texture manifests remain authoritative. No new
  texture names, PBR channels, transparency, or emission contract is added.
- LOD: road furniture follows Near/Medium/Far generation rules. Parcel life is
  Close/Block only through the authored-building draw band. Metropolitan views
  consume the existing aggregated structure silhouettes and omit small props.
- Collision: decorative props and landscape dressing have no collision.
  Authoritative parcel, road, and building footprints remain unchanged.
- Export: built-in growables continue to use validated AssetDocument schema v5.
  Runtime dressing is derived mesh data and is not a new export format.

## Geometry and batching budget

| Family | Geometry policy | Material/texture policy | Instance/LOD policy |
| --- | --- | --- | --- |
| Built-in curved cores | One optional 8-sided cylinder, about 32 vertices / 48 indices added | Existing document materials | Deterministic asset reuse; preserve authored fallback |
| Building services | Usually under 100 vertices / 300 indices per dressed building | Existing vertex-colour/material path | Usage and seed correlated; omitted with the building detail band |
| Roadside equipment | Boxes plus 6-10 sided cylinders | Existing road stream, no new texture | Near/Medium only where legible; Far omitted |
| Parcel life | Per-parcel hard vertex/index/prop budget, plus a city-wide authored mesh cap | Opaque vertex colour, no texture | Close/Block only; seed and land-use correlated |
| Open-space landscape | 250,000 vertices / 500,000 indices hard build cap | Thirteen opaque palette colours, no texture | One deterministic shared mesh; overview meaning comes primarily from reserved gaps |
| Rail axis | Six authored surface approach edges plus three generic stations; station topology expands through the existing RailNetwork contract | Existing rail materials and generic station recipe | Normal rail renderer/overview; no duplicate fixture renderer |

The combined authored mesh keeps the existing 1.2 million vertex / 3.6 million
index integration ceiling. Fine props preserve silhouette and colour at close
range but are never promoted into metropolitan geometry.

## Growth semantics

Every buildable parcel carries `DevelopmentStage`, renewal priority, planned
floor count, initial capacity weight, and future capacity weight. The 50K
fixture uses initial weights to distribute residents and jobs without flattening
the height hierarchy. Growth and renewal parcels therefore provide a stable
input for a later 50K-to-150K redevelopment pass: future growth should replace
or intensify selected parcels, not merely append more buildings. Open space is
kept outside parcel formation so population growth cannot silently fill every
reserved site.

## Verification

All production validation uses the `web-ui-release` preset:

```powershell
build.bat test
verify_head.bat quick
verify_head.bat visual
scripts\benchmark_city_50000.bat --no-pause
```

The playable gate checks population and employment conservation, all four
authored land uses, district/open-space diversity, minority high-rises, curved
roads, a connected three-station rail axis, non-empty building/landscape/life
geometry, hard geometry limits, and a positive rendered frame rate. Visual review is separate at overview and close
range: the overview is judged by district and density structure; close range is
judged by ground floors, services, road furniture, vegetation, and contact with
the terrain.
