# Four detached-house production mesh review

Reference order is **37, 1, 38, 43**. These are replacements for existing slots,
with published revision 2 and exact revision-1 archives for saved buildings.
See [implementation and compatibility notes](../../photo_detached_houses.md).

- [Matched front / three-quarter / rear sheet](four-houses-review.jpg)
- [Lineup](four-houses-lineup-cpu.jpg)
- [Low perspective street comparison](four-houses-street.jpg)
- [Compact and Far comparison](four-houses-lod.jpg)
- [House43 night](house-43-night-cpu.png)

Individual full-size front, three-quarter, rear and street PNGs use
`house-{37,1,38,43}-{view}-cpu.png` filenames. Review images use exact ordinary-Git
exceptions; game assets retain their existing LFS rules.

All images render exported **actual production meshes** using **Blender Cycles
CPU** and existing production albedo/UV/material flags. They are not Windows
or DX12 captures. The night image illustrates the encoded window emission;
the game's room scheduling, reflections and postprocessing were not reproduced.

The parent viewed the original photographs. Two supported reference-transfer
attempts failed here, so this executor used the parent's verified descriptions
and did not personally view the originals. The parent accepted the revised
`fab0c31` photo identities for this iteration; final independent source
acceptance remains with the parent. Unseen rear elevations, dimensions
and internal layouts are authored assumptions, as documented in the asset
provenance. Library preview saving also failed; these Git paths are the delivery
route.

`preview-evidence.json` records production mesh and individual image SHA-256
hashes. `validation.json` and the accompanying logs record focused checks and
the aggregate comparison against untouched upstream commit
`2e7cea8046b64e3c5fd823bc7afd8a0ccb542361` in the same Linux/GCC environment.
