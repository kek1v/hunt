param(
    [ValidateSet('Import','Verify','Guides','Profile','Play','Water','VerifyWater','Highlands','VerifyHighlands','Forest','VerifyForest','Timber','Vistas','VerifyVistas','Falls','VerifyFalls','Rivers','VerifyRivers','Canyons','VerifyCanyons','MontanaForest','VerifyMontanaForest','BurnScar','VerifyBurnScar')][string]$Action = 'Verify',
    [string]$Engine = "$HOME/Epic Games/UE_5.9/Engine",
    [string]$Map = '/Game/Maps/Montana/L_BullLake_4km'
)
$ErrorActionPreference = 'Stop'
$water = $Action -in @('Water','VerifyWater')
$highlands = $Action -in @('Highlands','VerifyHighlands')
$forest = $Action -in @('Forest','VerifyForest','Timber')
$vistas = $Action -in @('Vistas','VerifyVistas')
$falls = $Action -in @('Falls','VerifyFalls')
$rivers = $Action -in @('Rivers','VerifyRivers')
$canyons = $Action -in @('Canyons','VerifyCanyons')
$mforest = $Action -in @('MontanaForest','VerifyMontanaForest')
$burnscar = $Action -in @('BurnScar','VerifyBurnScar')
if (($Action -eq 'Play' -or $water -or $highlands -or $forest -or $vistas -or $falls -or $rivers -or $canyons -or $mforest -or $burnscar) -and -not $PSBoundParameters.ContainsKey('Map')) {
    $Map = '/Game/Maps/Montana/L_BigHole_32km'
}
if ($Map -notmatch '^/Game/Maps/Montana/L_[a-zA-Z0-9_]+$') { throw 'Invalid map path' }
$root = (Resolve-Path "$PSScriptRoot/../..").Path
$exe = (Resolve-Path "$Engine/Binaries/Win64/UnrealEditor.exe").Path
$project = (Resolve-Path "$root/hunt.uproject").Path
$valley = $Map -eq '/Game/Maps/Montana/L_BigHole_32km'
if ($valley -and $Action -in @('Profile','Guides')) { throw 'Pilot-only action' }
if ($water -and -not $valley) { throw 'Water bake requires L_BigHole_32km' }
if ($highlands -and -not $valley) { throw 'Highlands requires L_BigHole_32km' }
if ($forest -and -not $valley) { throw 'Forest requires L_BigHole_32km' }
if ($vistas -and -not $valley) { throw 'Vistas requires L_BigHole_32km' }
if ($falls -and -not $valley) { throw 'Falls requires L_BigHole_32km' }
if ($rivers -and -not $valley) { throw 'Rivers requires L_BigHole_32km' }
if ($canyons -and -not $valley) { throw 'Canyons requires L_BigHole_32km' }
if ($mforest -and -not $valley) { throw 'MontanaForest requires L_BigHole_32km' }
if ($burnscar -and -not $valley) { throw 'BurnScar requires L_BigHole_32km' }
if ($Action -eq 'Vistas') {
    # Detect a locked atlas before saving any external actor packages.
    $atlas = "$root/Content/Environment/Montana/T_BigHoleBiomes.uasset"
    $handle = [System.IO.File]::Open($atlas, 'Open', 'ReadWrite', 'None')
    $handle.Dispose()
}
$env:HUNT_REGION = if ($valley) { 'Valley' } else { 'BullLake' }
$out = "$root/Saved/Montana/$env:HUNT_REGION"
$env:HUNT_TERRAIN_MAP = $Map
$env:HUNT_TERRAIN_VERIFY = [int]($Action -in @('Verify','Guides'))
$env:HUNT_TERRAIN_GUIDES = [int]($Action -eq 'Guides')
$base = '"'+$project+'" '
if ($Action -eq 'Play') {
    Start-Process -FilePath $exe -ArgumentList ($base+$Map+' -game -NoLiveCoding -windowed -ResX=2560 -ResY=1600') -WindowStyle Normal
    return
}
$options = ' -RenderOffscreen -NoSaveConfig -NoSound -NoLiveCoding -NoSplash -unattended -NoSourceControl -ModelContextProtocolPort=8334'
if ($valley) {
    # Only load the actors requested by the script, even if the editor last showed all 1024 km².
    $options += ' -ini:EditorPerProjectUserSettings:[/Script/Engine.WorldPartitionEditorPerProjectUserSettings]:bDisableLoadingOfLastLoadedRegions=True'
}
$log = "$out/$Action.log"
if ($burnscar) {
    $env:HUNT_BURN_SCAR_VERIFY = [int]($Action -eq 'VerifyBurnScar')
    $options += ' -ExecutePythonScript="'+$PSScriptRoot+'/import_burn_scar.py"'
} elseif ($mforest) {
    $env:HUNT_MONTANA_FOREST_VERIFY = [int]($Action -eq 'VerifyMontanaForest')
    $options += ' -ExecutePythonScript="'+$PSScriptRoot+'/import_montana_forest.py"'
} elseif ($canyons) {
    $env:HUNT_CANYONS_VERIFY = [int]($Action -eq 'VerifyCanyons')
    $options += ' -ExecutePythonScript="'+$PSScriptRoot+'/import_canyons.py"'
} elseif ($rivers) {
    $env:HUNT_RIVERS_VERIFY = [int]($Action -eq 'VerifyRivers')
    $options += ' -ExecutePythonScript="'+$PSScriptRoot+'/import_rivers.py"'
} elseif ($falls) {
    $env:HUNT_FALLS_VERIFY = [int]($Action -eq 'VerifyFalls')
    $options += ' -ExecutePythonScript="'+$PSScriptRoot+'/import_falls.py"'
} elseif ($vistas) {
    $env:HUNT_VISTAS_VERIFY = [int]($Action -eq 'VerifyVistas')
    $options += ' -ExecutePythonScript="'+$PSScriptRoot+'/import_vistas.py"'
} elseif ($forest) {
    $env:HUNT_FOREST_VERIFY = [int]($Action -eq 'VerifyForest')
    if ($Action -eq 'Timber') {
        & "$root/Saved/MontanaGIS/Scripts/python.exe" "$PSScriptRoot/timber.py"
        if ($LASTEXITCODE -ne 0) { throw 'Could not derive timber data' }
        $options += ' -nullrhi -HuntTimber'
    }
    $options += ' -ExecutePythonScript="'+$PSScriptRoot+'/import_forest.py"'
} elseif ($highlands) {
    $env:HUNT_VERIFY_HIGHLANDS = [int]($Action -eq 'VerifyHighlands')
    $options += ' -ExecutePythonScript="'+$PSScriptRoot+'/import_highlands.py"'
} elseif ($water) {
    $env:HUNT_WATER_VERIFY = [int]($Action -eq 'VerifyWater')
    $options += ' -ExecutePythonScript="'+$PSScriptRoot+'/import_water.py"'
} elseif ($Action -eq 'Profile') {
    $route = '340:Shot,400:Input.+key W,1040:Input.-key W,1080:EnableCheats,1090:Fly,1100:BugItGo -161000 -48000 63000 -24 13 0,1210:Shot,1820:BugItGo 151000 148000 97500 -27 -136 0,1960:Shot,2510:BugItGo -50000 160000 58000 -23 -45 0,2660:Shot'
    $options += ' -game -windowed -ResX=2560 -ResY=1600 -ForceRes -NoVSync -NoScreenMessages -csvGpuStats -csvCategories=WorldPartition -csvCaptureFrames=3140 -ExitAfterCsvProfiling -ExecCmds="t.MaxFPS 0,r.ScreenPercentage 66.667" -csvExecCmds="'+$route+'"'
} else {
    if ($Action -eq 'Import') { $Map = '/Engine/Maps/Entry' }
    $options += ' -ExecutePythonScript="'+$PSScriptRoot+'/import_ue.py"'
}
$batch = 0
do {
    $batch++
    if ($batch -gt 14) { throw 'Batch import did not finish within limit' }
    if ($batch -gt 1) { $log = "$out/$Action-$batch.log" }
    $range = if ($Action -eq 'Timber') { " -TimberBatch=$batch" } elseif ($Action -eq 'MontanaForest') { " -MontanaForestBatch=$batch" } elseif ($Action -eq 'BurnScar') { " -BurnScarBatch=$batch" } else { '' }
    $proc = Start-Process -FilePath $exe -ArgumentList ($base+$Map+$options+$range+' -abslog="'+$log+'"') -WindowStyle Hidden -PassThru
    $proc.WaitForExit()
    if ($proc.ExitCode -ne 0) { throw "Editor failed ($($proc.ExitCode)), see $log" }
    if ($forest -and -not (Select-String -LiteralPath $log -SimpleMatch 'FOREST: SUCCESS')) { throw "See $log" }
    if ($mforest -and -not (Select-String -LiteralPath $log -Pattern '\[MontanaForest\] (APPLY|VERIFY) SUCCESS')) { throw "See $log" }
    if ($burnscar -and -not (Select-String -LiteralPath $log -Pattern '\[BurnScar\] (APPLY|VERIFY) SUCCESS')) { throw "See $log" }
} while (($Action -in @('Forest','Timber') -and (Select-String -LiteralPath $log -SimpleMatch 'FOREST: MORE')) -or ($Action -eq 'MontanaForest' -and (Select-String -LiteralPath $log -SimpleMatch '[MontanaForest] MORE')) -or ($Action -eq 'BurnScar' -and (Select-String -LiteralPath $log -SimpleMatch '[BurnScar] MORE')))
if ($burnscar) {
    Select-String -LiteralPath $log -Pattern '\[BurnScar\]'
} elseif ($mforest) {
    Select-String -LiteralPath $log -Pattern '\[MontanaForest\]'
} elseif ($canyons) {
    if (-not (Select-String -LiteralPath $log -Pattern '\[Canyons\] (APPLY|VERIFY) SUCCESS')) { throw "See $log" }
    Select-String -LiteralPath $log -Pattern '\[Canyons\]'
} elseif ($rivers) {
    if (-not (Select-String -LiteralPath $log -Pattern '\[Rivers\] (APPLY|VERIFY) SUCCESS')) { throw "See $log" }
} elseif ($falls) {
    if (-not (Select-String -LiteralPath $log -SimpleMatch 'FALLS SUCCESS')) { throw "See $log" }
} elseif ($vistas) {
    if (-not (Select-String -LiteralPath $log -SimpleMatch 'VISTA SUCCESS')) { throw "See $log" }
} elseif ($forest) {
    Select-String -LiteralPath $log -SimpleMatch 'FOREST:'
} elseif ($highlands) {
    if (-not (Select-String -LiteralPath $log -SimpleMatch '[Relief] SUCCESS')) { throw "See $log" }
} elseif ($water) {
    if (-not (Select-String -LiteralPath $log -SimpleMatch '[Rivers] SUCCESS')) { throw "See $log" }
} elseif ($Action -ne 'Profile') {
    if (-not (Select-String -LiteralPath $log -SimpleMatch '[Terrain] SUCCESS')) { throw "See $log" }
    $raw = if ($Action -eq 'Import') { 'roundtrip.r16' } else { 'reload.r16' }
    if ($valley) {
        & "$root/Saved/MontanaGIS/Scripts/python.exe" "$PSScriptRoot/valley.py" --check "$out/$raw"
    } else {
        & "$root/Saved/MontanaGIS/Scripts/python.exe" "$PSScriptRoot/terrain.py" check --roundtrip "$out/$raw"
    }
    if ($LASTEXITCODE -ne 0) { throw 'Height comparison failed' }
} else {
    if (-not (Select-String -LiteralPath $log -SimpleMatch 'taken with size: 2560 x 1600')) { throw 'Incorrect benchmark resolution' }
    Select-String -LiteralPath $log -Pattern 'Capture Ended|Tracing Screenshot'
    & "$root/Saved/MontanaGIS/Scripts/python.exe" "$PSScriptRoot/profile.py"
    if ($LASTEXITCODE -ne 0) { throw 'Invalid profile' }
}
