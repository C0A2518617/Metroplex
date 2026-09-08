# AI task: create a Metroplex model

Create one production candidate as a `*.commands.json` file in `commands/`.
Treat `AGENTS.md`, `schemas/asset-commands.schema.json`, and
`styles/japanese-urban-models.md` as the authoring contract. Begin from the
closest file in `templates/`; do not edit a generated `.massetproj`,
`.mplxasset`, OBJ, MTL, report, or build output.

Before authoring, record this brief in your working notes:

- asset name and type
- gameplay role and growable use/density/level when applicable
- footprint width/depth and road frontage
- reference era, location, and distinguishing Japanese visual cues
- normal gameplay viewing distance
- reused texture names and provenance
- geometry and material budget

Build the silhouette and road frontage first. Add repeated detail with arrays.
Keep local `+Z` facing the road and the lowest intended ground contact at
`Y = 0`. Use existing manifest texture names. Do not invent a texture filename.

Run the following loop until it passes without unexplained warnings:

```sh
python3 workbench.py validate commands/<asset>.commands.json
python3 workbench.py preview commands/<asset>.commands.json
python3 workbench.py catalog commands
```

Open `viewer/index.html`, load the generated OBJ, and inspect every acceptance
view from the style guide. On Windows, also run:

```bat
.\model-workbench.ps1 pipeline commands\<asset>.commands.json --native
```

Report the source file, footprint, object/material/instance/triangle counts,
textures, remaining warnings, and native validation result. A model is not ready
for Metroplex integration until the Windows native pipeline succeeds.
