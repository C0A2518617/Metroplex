# Built-in Growable Buildings

The first authored-growable set contains 30 deterministic low-poly
`AssetDocument` revisions. Every asset uses Box composition and the shipped
building texture manifest, has a stable UUID/revision, and passes the same
validation and preview compiler as an Asset Builder project.

| Use | Low / level 1 | Medium / level 2 | High / level 3 |
| --- | --- | --- | --- |
| Residential | Maple Detached; Cedar Cottage; Canal Row House | Sakura Walkup; Riverside Flats; Garden Court | Metro Residence; Skyline Apartments |
| Commercial | Corner Grocery; Neighborhood Cafe; Market Arcade | Central Shops; Station Mall | Commerce Plaza; Grand Department |
| Industrial | Repair Workshop; Light Fabrication; Local Warehouse | Assembly Works; Freight Processing | Metro Foundry; Automated Plant |
| Office | Startup Studio; Civic Accountants; Design House | Metro Business Center; Harbor Offices; Crescent Tech | Metroplex Tower; Aurora Corporate |

The metadata footprint is the complete lot contract, including yard/setback,
not only the visible building mass. Current built-ins target the 7×9 metre lot
family used by the first runtime parcel slice. A 7.5 metre frontage variant is
available only when a wider parcel fits; otherwise the selector chooses one of
the 7 metre candidates. Selection is deterministic for a building variation
seed.

Built-ins are the guaranteed fallback authored set. User-published schema-v4/v5
Building revisions with enabled growable metadata are appended to the same
catalog and participate in selection for newly developed or redeveloped
buildings. If no authored revision fits, the older procedural building catalog
is used.
