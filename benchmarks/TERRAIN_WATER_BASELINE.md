# Terrain / Water baseline

Run each fixture with a fixed seed for deterministic comparison:

| Fixture | Command |
|---|---|
| Flat | `metroplex_benchmark terrain 1000000 --fixture flat --json` |
| Rolling Hills | `metroplex_benchmark terrain 1000000 --fixture rolling --json` |
| Mountainous | `metroplex_benchmark terrain 1000000 --fixture mountainous --json` |
| Coastal | `metroplex_benchmark terrain 1000000 --fixture coastal --json` |
| River Valley | `metroplex_benchmark terrain 1000000 --fixture river-valley --json` |

The JSON includes water cells/bodies/area, buildable fraction, maximum slope, page generation/mesh, streaming, road elevation, quantization error, and the deterministic state hash.
