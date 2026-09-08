# Metroplex Model Workbench

This folder is a portable authoring kit for AI-assisted Metroplex low-poly
models. It keeps Asset Commands JSON as source, validates the same important
limits on Windows and macOS, exports an OBJ/MTL preview without DirectX, and can
hand the source to Metroplex's authoritative Asset CLI when that executable is
available.

The folder may be copied by itself to another computer. Its bundled texture
catalog validates texture names without copying the game's texture images. If a
Metroplex checkout is present two directories above the workbench, source image
existence and textured MTL references are checked automatically. You can also
point `--asset-root` at another checkout's `assets_source` directory.

The portable preview intentionally does not replace the game renderer. Final
acceptance still uses the mandatory Windows `web-ui-release` build because its
texture array, alpha mask, shader, grounding, and LOD behavior are authoritative.

## Start

Windows:

```bat
cd tools-external\model-workbench
powershell -ExecutionPolicy Bypass -File bootstrap.ps1
.\model-workbench.ps1 doctor
.\model-workbench.ps1 new --template japanese-lowrise-office --name "大町駅前ビル" --slug omachi-ekimae-building
.\model-workbench.ps1 preview commands\omachi-ekimae-building.commands.json --open
```

macOS or Linux:

```sh
cd tools-external/model-workbench
./bootstrap.sh
python3 workbench.py doctor
python3 workbench.py new --template japanese-lowrise-office --name '大町駅前ビル' --slug omachi-ekimae-building
python3 workbench.py preview commands/omachi-ekimae-building.commands.json --open
```

If the folder was copied directly from a Windows working tree and macOS reports
`bad interpreter: /bin/sh^M`, normalize the copied launchers once:

```sh
sed -i '' $'s/\r$//' bootstrap.sh model-workbench.sh
chmod +x bootstrap.sh model-workbench.sh
./bootstrap.sh
```

The checked-in `.gitattributes` keeps shell and Python sources on LF for future
Git checkouts.

After bootstrap, `./model-workbench.sh` is a shorter equivalent on macOS and
Linux. Fill `templates/model-brief.md` before asking an AI to produce a model.

`new` copies a valid starter and assigns a UUID. `preview --open` validates the
source, exports `previews/<slug>.obj` plus its MTL file and a self-contained HTML
preview, then opens that preview in the default browser. Drag rotates the model
and the wheel zooms it. The OBJ can also be opened in Blender or loaded manually
into the dependency-free `viewer/index.html`.

The workbench does not call a paid model-generation API by itself. Codex or
another coding agent can work directly in this folder using
`prompts/create-model.md`; keeping generation separate from the validator makes
the same checks usable offline and avoids binding source assets to one vendor.

On Windows, build Metroplex first with `build.bat build`. Then add `--native`:

```bat
.\model-workbench.ps1 pipeline commands\omachi-ekimae-building.commands.json --native
```

This invokes `build/web-ui-release/bin/metroplex_asset_cli.exe`, writes the
editable project to `build/projects/`, validates it against `assets_source`, and
publishes an immutable runtime revision below `build/published/`. Set
`METROPLEX_ASSET_CLI` when the CLI lives elsewhere.

Use `model-workbench.ps1` from PowerShell. The BAT wrapper remains available for
`cmd.exe` and also works for previewing existing files.

## Commands

```text
doctor                         Check Python, paths, textures, and native CLI
new                            Create a command batch from a starter template
validate FILE                  Validate and print/write a machine-readable report
preview FILE [--open]          Export OBJ/MTL/HTML and optionally open the viewer
pipeline FILE [--native]       Validate, preview, and optionally build natively
catalog [DIRECTORY]            Summarize all command batches into one JSON report
selftest                       Run the bundled unit tests
```

`doctor` and `pipeline` accept `--metroplex-root`; validation-oriented commands
accept `--asset-root`. By default the tool resolves the repository two
directories above itself. The validator uses only Python's standard library and
rejects duplicate JSON keys, non-finite numbers, unknown fields, unsafe paths,
invalid material references, excessive arrays, and final documents outside
current engine hard limits. It also emits stricter production warnings for
underground geometry, lot overflow, excessive complexity, missing provenance,
and blank model content.

The schema in `schemas/asset-commands.schema.json` is useful for editor and AI
tooling. Runtime validation remains the authority. An AI working in this folder
automatically receives the local `AGENTS.md` rules. Use
`prompts/create-model.md` as the repeatable production task and
`styles/japanese-urban-models.md` for visual review.

## Source and generated files

Commit `commands/`, `templates/`, `schemas/`, `styles/`, `prompts/`, and
deliberate documentation.
`projects/`, `previews/`, `reports/`, and `build/` are generated and ignored.
To move an accepted model into Metroplex, copy its command source to an
appropriate directory below `examples/asset_builder` and regenerate the
`.massetproj` through the authoritative CLI.

`catalogs/building-textures.json` is a portable snapshot of the authoritative
texture manifest. Refresh it when that manifest changes; native validation still
uses the live manifest and files, so a stale snapshot cannot publish an invalid
asset.
