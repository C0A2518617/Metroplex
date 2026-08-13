# MTX v1 Format

`.mtx` is UTF-8, pipe-delimited and intentionally strict.

```text
METROPLEX_MTX|1
building|id|name|archetype|nearMesh|mediumMesh|farMesh|nearDistance|mediumDistance|wallMaterial|roofMaterial|windowMaterial|footprintWidth|footprintDepth|minFloors|maxFloors|commaAttachments|commaTags|author|source|license
```

Exactly one building record is allowed. IDs must be nonzero; archetype must be one of the seven registered values; all three mesh names are required; distance thresholds must increase; dimensions and floors must be positive; referenced materials must exist. Unknown versions, extra records and malformed numeric fields are rejected.

`write_mtx` and `read_mtx` provide round-trip support. The test suite includes valid round-trip, bad header, duplicate registry identity and missing-material rejection paths.
