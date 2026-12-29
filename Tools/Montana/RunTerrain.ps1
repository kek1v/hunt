param(
    [ValidateSet('Import','Verify','Guides','Profile','Play','Water','VerifyWater','Highlands','VerifyHighlands','Forest','VerifyForest','Vistas','VerifyVistas','Falls','VerifyFalls')][string]$Action = 'Verify',
    [string]$Engine = "$HOME/Epic Games/UE_5.9/Engine",
    [string]$Map = '/Game/Maps/Montana/L_BullLake_4km'
)
$ErrorActionPreference = 'Stop'
$water = $Action -in @('Water','VerifyWater')
$highlands = $Action -in @('Highlands','VerifyHighlands')
$forest = $Action -in @('Forest','VerifyForest')
$vistas = $Action -in @('Vistas','VerifyVistas')
$falls = $Action -in @('Falls','VerifyFalls')
if (($Action -eq 'Play' -or $water -or $highlands -or $forest -or $vistas -or $falls) -and -not $PSBoundParameters.ContainsKey('Map')) {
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
if ($falls) {
    $env:HUNT_FALLS_VERIFY = [int]($Action -eq 'VerifyFalls')
    $options += ' -ExecutePythonScript="'+$PSScriptRoot+'/import_falls.py"'
} elseif ($vistas) {
    $env:HUNT_VISTAS_VERIFY = [int]($Action -eq 'VerifyVistas')
    $options += ' -ExecutePythonScript="'+$PSScriptRoot+'/import_vistas.py"'
} elseif ($forest) {
    $env:HUNT_FOREST_VERIFY = [int]($Action -eq 'VerifyForest')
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
    if ($batch -gt 8) { throw 'Forest import did not finish within 1024 cells' }
    if ($batch -gt 1) { $log = "$out/Forest-$batch.log" }
    $proc = Start-Process -FilePath $exe -ArgumentList ($base+$Map+$options+' -abslog="'+$log+'"') -WindowStyle Hidden -PassThru
    $proc.WaitForExit()
    if ($proc.ExitCode -ne 0) { throw "Editor failed ($($proc.ExitCode)), see $log" }
    if ($forest -and -not (Select-String -LiteralPath $log -SimpleMatch 'FOREST: SUCCESS')) { throw "See $log" }
} while ($Action -eq 'Forest' -and (Select-String -LiteralPath $log -SimpleMatch 'FOREST: MORE'))
if ($falls) {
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
