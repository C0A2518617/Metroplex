# Runtime asset format

Runtime assets are little-endian binary files with this fixed header:

| Field | Size | Meaning |
| --- | ---: | --- |
| magic | 4 bytes | `MPLX` |
| version | 2 bytes | format version, currently `1` |
| type | 2 bytes | generic, texture, mesh, definition, or map |
| payload size | 8 bytes | exact payload byte count |

The current asset compiler copies source bytes into the payload and validates the file by reading it back. Future converters can add type-specific payload schemas while retaining the version gate. Source files stay under `assets_source/`; runtime files and build cache are separate.
