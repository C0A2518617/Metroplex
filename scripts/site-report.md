# Site generation report

After rebuilding `metroplex_asset_cli` and `metroplex_procgen_building_tests` with the project's `web-ui-release` configuration, run from the repository root in PowerShell:

```powershell
New-Item -ItemType Directory -Force out/ground | Out-Null
$specFiles = @(Get-ChildItem assets_source/buildings/specs -Filter *.json | Sort-Object Name | ForEach-Object { $_.FullName })
& build/web-ui-release/bin/metroplex_asset_cli.exe spec --site-report=out/ground/site-report.jsonl @specFiles > out/ground/spec-validation.json
if ($LASTEXITCODE -eq 0) { python3 -I scripts/summarize_site_diag.py out/ground/site-report.jsonl > out/ground/site-report-summary.txt }
```

This selects all 181 spec files; the CLI generates every resolved shape variant (currently 757). Check the exit status and validation JSON before interpreting a report: a failed run can leave a partial JSONL file. Shape variants, not specs or population-weighted city instances, are the denominator.

Each JSONL row contains the requested spec dimensions, `site.kind`, resolved boundary (null when the boundary decision was never reached), early-return reason, front gap (null without a main mass), prefix-based `site_objects`, `lot_plate`, and total document objects. `site_objects` counts document objects after removing LOD/condition tags and the `C detail` prefix; it does not count array instances and is not a fence detector. `fence` records whether a boundary run actually emitted objects and is used for the fence statistics. `gate` is the requested gate mode; `gate_x` is the resolved opening center. `parking` and `carport` are decisions, not guarantees of emitted objects. `budget_omissions` lists operations skipped for object budget, and `surfaces` lists generated facade surfaces with width, depth, array count and footprint / lot area; overlaps are not subtracted. `lot_plate` denotes the gravel plate; landscaped commercial/office sites use tile on the same plate and therefore report false. Surface and fence records describe the generated document, not mesh visibility or runtime rendering.

`instance_count` sums array instances over the whole document, and `hedge_leaf_instances` reports the subset used by near hedge cards. Both include all LOD and condition variants rather than only those visible at once. `hedge_cores` and `hedge_crowns` count the clean-condition objects for checking that each emitted core has a crown.
