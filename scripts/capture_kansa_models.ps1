param(
    [string]$OutputDirectory = '作業場/3dmodel_kansa',
    [string]$StagingDirectory = 'build/model-kansa-staging',
    [switch]$Rebuild,
    [string]$ReviewCsv = '',
    [switch]$RejectedOnly,
    [switch]$SkipReviewCsv,
    [switch]$Rear,
    [double]$TimeOfDay = 12,
    [string]$Appearance = '',
    [string[]]$ModelNames = @()
)
$ErrorActionPreference = 'Stop'
$repo = Split-Path $PSScriptRoot -Parent
$exe = Join-Path $repo 'build/web-ui-release/bin/metroplex.exe'
if (!(Test-Path -LiteralPath $exe)) { throw 'Build web-ui-release first.' }
$output = Join-Path $repo $OutputDirectory
$staging = Join-Path $repo $StagingDirectory
New-Item -ItemType Directory -Force -Path $output,$staging | Out-Null
Add-Type -AssemblyName System.Drawing

$specimens = [System.Collections.Generic.List[object]]::new()
function Add-Specimen([string]$category,[string]$kind,[int]$index,[string]$slug,[string]$capture='asset',[string]$documentName='') {
    $specimens.Add([pscustomobject]@{Category=$category;Kind=$kind;Index=$index;Slug=$slug;Capture=$capture;DocumentName=$documentName})
}

# The append-only built-in growable catalogue. These names are review labels;
# the numeric prefix remains the unambiguous runtime catalogue index.
$source = Get-Content -LiteralPath (Join-Path $repo 'engine/assets/growable_buildings.cpp') -Raw
$growableNames = [regex]::Matches($source,'\{"([^"]+)", GrowableBuildingUse::') |
    ForEach-Object { $_.Groups[1].Value } | Select-Object -First 58
$growableNames += @('Mitsuba Department Store','Family Restaurant Hoshino','Hikari Camera & Electronics')
$urbanSource = Get-Content -LiteralPath (Join-Path $repo 'engine/assets/urban_block_buildings.h') -Raw
$urbanNames = @([regex]::Matches($urbanSource,'\{"([^"]+)",U::') |
    ForEach-Object { $_.Groups[1].Value })
if ($urbanNames.Count -ne 12) { throw "Expected 12 urban block names, found $($urbanNames.Count)" }
$growableNames += $urbanNames
$metroSource = Get-Content -LiteralPath (Join-Path $repo 'engine/assets/metropolitan_buildings.h') -Raw
$metroNames = @([regex]::Matches($metroSource,'\{"([^"]+)","[A-Z]+",GrowableBuildingUse::') |
    ForEach-Object { $_.Groups[1].Value })
if ($metroNames.Count -ne 8) { throw "Expected 8 metropolitan names, found $($metroNames.Count)" }
$growableNames += $metroNames
if ($growableNames.Count -ne 81) { throw "Expected 81 growable names, found $($growableNames.Count)" }
for ($i=0;$i -lt $growableNames.Count;$i++) {
    $slug = ($growableNames[$i].ToLowerInvariant() -replace '[^a-z0-9]+','_').Trim('_')
    Add-Specimen 'buildings/growable' 'growable' $i ('{0:D2}_{1}' -f $i,$slug) 'asset' $growableNames[$i]
}
for ($i=0;$i -lt 23;$i++) { Add-Specimen 'buildings/fallback' 'fallback' $i ('fallback_archetype_{0:D2}' -f $i) 'fallback' }
$projects=@('coal_power_plant','nuclear_power_plant','mega_solar','wind_turbine','water_pump_station','sewage_pump_station','oil_power_plant','water_tower','sewage_treatment_plant','landfill','waste_incinerator','large_wind_turbine')
for ($i=0;$i -lt $projects.Count;$i++) { Add-Specimen 'facilities/projects' 'project' $i ('{0:D2}_{1}' -f $i,$projects[$i]) }
$utilities=@('water_plant','sewage_plant','oil_power_plant','landfill','waste_incinerator','pocket_park','station_plaza','mega_solar','wind_turbine','large_wind_turbine')
for ($i=0;$i -lt $utilities.Count;$i++) { Add-Specimen 'facilities/runtime_utility' 'utility' $i ('{0:D2}_{1}' -f $i,$utilities[$i]) }
$civics=@('fire','police','healthcare','education')
for ($i=0;$i -lt $civics.Count;$i++) { Add-Specimen 'facilities/civic' 'civic' $i ('{0:D2}_{1}_standard' -f $i,$civics[$i]) }
for ($i=0;$i -lt $civics.Count;$i++) { Add-Specimen 'facilities/civic' 'civic' ($i+4) ('{0:D2}_{1}_major' -f ($i+4),$civics[$i]) }
for ($i=0;$i -lt 4;$i++) { Add-Specimen 'nature/trees' 'tree' $i ('tree_variant_{0:D2}' -f $i) }
for ($i=0;$i -lt 4;$i++) { Add-Specimen 'nature/tree_prototypes' 'tree-prototype' $i ('broadleaf_prototype_{0:D2}' -f $i) }
for ($i=0;$i -lt 6;$i++) { Add-Specimen 'people' 'pedestrian' $i ($(if($i -eq 5){'pedestrian_crowd_scene'}else{'pedestrian_variant_{0:D2}' -f $i})) }
for ($i=0;$i -lt 9;$i++) { Add-Specimen 'people/styles' 'pedestrian-style' $i ('outfit_hair_combination_{0:D2}' -f $i) }
for ($i=0;$i -lt 5;$i++) { Add-Specimen 'vehicles/road' 'road-vehicle' $i ('road_vehicle_variant_{0:D2}' -f $i) }
for ($i=0;$i -lt 3;$i++) { Add-Specimen 'vehicles/train' 'train-car' $i ('commuter_train_variant_{0:D2}' -f $i) }
Add-Specimen 'vehicles/train' 'train-car' 3 'commuter_train_cab_motor_trailer_formation'
$streets=@('japanese_one_lane_road','graded_elevated_rail','fenced_double_rail_road_crossing')
for ($i=0;$i -lt $streets.Count;$i++) { Add-Specimen 'transport/infrastructure' 'streetscape' $i ('{0:D2}_{1}' -f $i,$streets[$i]) }
# Indices 0/3 and 1/4 are intentional duplicate station geometry in the CLI.
for ($i=0;$i -lt 3;$i++) { Add-Specimen 'transport/stations' 'station' $i ('station_variant_{0:D2}' -f $i) }
# Runtime near/detail path is visually meaningful but shares catalogue index 15.
for ($i=0;$i -lt 2;$i++) { Add-Specimen 'buildings/runtime_variants' 'industrial-live' $i ('industrial_live_variant_{0:D2}' -f $i) }
$vehicleStyles=@('kei','sedan','hatchback','wagon','van','truck')
for ($i=0;$i -lt $vehicleStyles.Count;$i++) { Add-Specimen 'vehicles/road_styles' 'vehicle-style' $i ('{0:D2}_{1}' -f $i,$vehicleStyles[$i]) }
$placedProps=@('vending_machine','tree','bench','recycling_bins','flower_bed',
    'driftwood','sand_fence','beach_sign','tetrapod','fishing_boat','boardwalk')
for ($i=0;$i -lt $placedProps.Count;$i++) { Add-Specimen 'props/placed' 'placed-prop' $i ('{0:D2}_{1}' -f $i,$placedProps[$i]) }
$parcelProps=@('block_wall','mesh_fence','carport','bicycle','scooter','mailbox','garbage_net','vending_machine','banner_flag','sandwich_board','traffic_cone','bike_parking','small_bin','pallet','container','drum','yard_fence','bollard','planter','bike_rack','parked_kei','parked_sedan','parked_van','parked_truck','pedestrian','cyclist','residential_gravel','residential_driveway','paved_forecourt','industrial_yard','tree','shrub','air_conditioner','side_cycle_court')
for ($i=0;$i -lt $parcelProps.Count;$i++) { Add-Specimen 'props/parcel_life' 'parcel-prop' $i ('{0:D2}_{1}' -f $i,$parcelProps[$i]) }
$corridors=@('local_street','collector','arterial','highway','japanese_2_lane','japanese_4_lane','japanese_6_lane','japanese_8_lane','japanese_2_lane_marked','japanese_one_lane')
for ($i=0;$i -lt $corridors.Count;$i++) { Add-Specimen 'transport/corridors' 'corridor' $i ('{0:D2}_{1}' -f $i,$corridors[$i]) }
$roadStructures=@('cantilever_bridge_pier','portal_bridge_pier','road_bridge','road_tunnel_portals')
for ($i=0;$i -lt $roadStructures.Count;$i++) { Add-Specimen 'transport/road_structures' 'road-structure' $i ('{0:D2}_{1}' -f $i,$roadStructures[$i]) }
for ($i=0;$i -lt 3;$i++) { Add-Specimen 'nature/forest_lod' 'forest-lod' $i ('mid_cluster_variant_{0:D2}' -f $i) }
for ($i=0;$i -lt 3;$i++) { Add-Specimen 'nature/forest_lod' 'forest-lod' ($i+4) ('far_canopy_variant_{0:D2}' -f $i) }
$railExtra=@('elevated_local_station','elevated_central_station','underground_local_station','underground_central_station','surface_rail_depot')
for ($i=0;$i -lt $railExtra.Count;$i++) { Add-Specimen 'transport/rail_extra' 'rail-extra' $i ('{0:D2}_{1}' -f $i,$railExtra[$i]) }
$riparian=@('reeds_tall','reeds_low_sedge','stone_rounded_cobble','stone_flat_pebble','stone_weathered_tall')
for ($i=0;$i -lt $riparian.Count;$i++) { Add-Specimen 'nature/riparian_props' 'riparian-prop' $i ('{0:D2}_{1}' -f $i,$riparian[$i]) }

$selectedSpecimens = @($specimens)
if ($RejectedOnly) {
    if (!$ReviewCsv) { throw 'RejectedOnly requires an explicit ReviewCsv source.' }
    $reviewSource = if ([IO.Path]::IsPathRooted($ReviewCsv)) { $ReviewCsv } else { Join-Path $repo $ReviewCsv }
    $rejectedNames = @((Import-Csv -LiteralPath $reviewSource) |
        Where-Object { $_.'合否'.Trim().ToLowerInvariant() -eq 'n' } |
        ForEach-Object { $_.'モデル名' })
    $catalogNames = @($specimens | ForEach-Object { $_.Category + '/' + $_.Slug })
    foreach ($name in $rejectedNames) {
        if ($name -notin $catalogNames) { throw "Rejected model is not in the runtime capture catalogue: $name" }
    }
    $selectedSpecimens = @($selectedSpecimens | Where-Object { ($_.Category + '/' + $_.Slug) -in $rejectedNames })
}
if ($ModelNames.Count -gt 0) {
    foreach ($name in $ModelNames) {
        if ($name -notin @($selectedSpecimens | ForEach-Object { $_.Category + '/' + $_.Slug })) {
            throw "Requested model is not in the selected capture catalogue: $name"
        }
    }
    $selectedSpecimens = @($selectedSpecimens | Where-Object { ($_.Category + '/' + $_.Slug) -in $ModelNames })
}

foreach ($item in $selectedSpecimens) {
    $relative = Join-Path $item.Category ($item.Slug + '.png')
    $destination = Join-Path $output $relative
    if (!$Rebuild -and (Test-Path -LiteralPath $destination)) { Write-Output "SKIP $relative"; continue }
    $captureDir = Join-Path $staging ("$($item.Kind)-$($item.Index)")
    New-Item -ItemType Directory -Force -Path $captureDir | Out-Null
    $switch = if ($item.Capture -eq 'fallback') {'--fallback-building-capture'} else {'--asset-utility-capture'}
    $hourText = $TimeOfDay.ToString('0.00',[Globalization.CultureInfo]::InvariantCulture)
    $arguments = @("$switch=`"$captureDir`"","--quality-kind=$($item.Kind)","--quality-index=$($item.Index)","--time-of-day=$hourText",'--quality-audit-fit')
    if ($Appearance) { $arguments += "--quality-appearance=$Appearance" }
    if ($Rear) { $arguments += '--quality-rear' }
    if ($item.Kind -in @('road-vehicle','pedestrian','vehicle-style')) { $arguments += '--flat-terrain' }
    $profile = Join-Path $captureDir 'profile'
    New-Item -ItemType Directory -Force -Path $profile | Out-Null
    $savedLocalAppData = $env:LOCALAPPDATA
    try {
        $env:LOCALAPPDATA = $profile
        $process = Start-Process -FilePath $exe -ArgumentList $arguments -WorkingDirectory $repo `
            -WindowStyle Hidden -PassThru `
            -RedirectStandardOutput (Join-Path $captureDir 'stdout.log') `
            -RedirectStandardError (Join-Path $captureDir 'stderr.log')
    } finally { $env:LOCALAPPDATA = $savedLocalAppData }
    $processHandle = $process.Handle
    $started = Get-Date
    while (-not $process.WaitForExit(10000)) {
        if (((Get-Date) - $started).TotalSeconds -gt 180) {
            $process.Kill()
            $process.WaitForExit()
            throw "Capture timed out: $($item.Kind) $($item.Index) (PID $($process.Id))"
        }
    }
    $process.WaitForExit()
    if ($process.ExitCode -ne 0) { throw "Capture failed: $($item.Kind) $($item.Index) ($($process.ExitCode))" }
    if($item.DocumentName) {
        $runtimeName=((Get-Content -LiteralPath (Join-Path $captureDir 'asset_utility_capture.txt')) |
            Where-Object { $_ -like 'document_name=*' } | Select-Object -First 1) -replace '^document_name=',''
        if($runtimeName -cne $item.DocumentName) {
            throw "Runtime document label mismatch: index $($item.Index), expected '$($item.DocumentName)', got '$runtimeName'"
        }
    }
    $captureImage=Get-ChildItem -LiteralPath $captureDir -File |
        Where-Object { $_.Extension -in @('.png','.bmp') } |
        Sort-Object @{Expression={if($_.Extension -eq '.png'){0}else{1}}} |
        Select-Object -First 1
    if (!$captureImage) { throw "Capture did not emit an image: $($item.Kind) $($item.Index)" }
    New-Item -ItemType Directory -Force -Path (Split-Path $destination -Parent) | Out-Null
    $image=[System.Drawing.Image]::FromFile($captureImage.FullName)
    try { $image.Save($destination,[System.Drawing.Imaging.ImageFormat]::Png) } finally { $image.Dispose() }
    Write-Output "OK $relative"
}

# A rejected-only remake is a new image set, not permission to alter the
# reviewer's verdicts, reinsert deleted rows, or mark our own work as passed.
if ($SkipReviewCsv -or $RejectedOnly -or $ModelNames.Count -gt 0) {
    Write-Output "COMPLETE models=$($selectedSpecimens.Count) review CSV untouched"
    return
}
$csvPath=Join-Path $output 'kansa_result.csv'
$reviewByModel=@{}
if(Test-Path -LiteralPath $csvPath) {
    foreach($existing in (Import-Csv -LiteralPath $csvPath)) {
        $reviewByModel[$existing.'モデル名']=@($existing.'合否',$existing.'備考')
    }
}
$rows=$specimens | ForEach-Object {
    $model=(($_.Category + '/' + $_.Slug) -replace '\\','/')
    $review=$reviewByModel[$model]
    [pscustomobject][ordered]@{
        'モデル名'=$model
        '合否'=if($review){$review[0]}else{''}
        '備考'=if($review){$review[1]}else{''}
    }
}
$csvText=$rows | ConvertTo-Csv -NoTypeInformation
[System.IO.File]::WriteAllLines($csvPath,$csvText,[System.Text.UTF8Encoding]::new($true))
Write-Output "COMPLETE models=$($specimens.Count) csv=$csvPath"
