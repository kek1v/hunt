param(
    [ValidateSet('Import','Verify','Guides','Profile','Play','Water','VerifyWater','Highlands','VerifyHighlands')][string]$Action = 'Verify',
    [string]$Engine = "$HOME/Epic Games/UE_5.9/Engine",
    [string]$Map = '/Game/Maps/Montana/L_BullLake_4km'
)
$ErrorActionPreference = 'Stop'
$water = $Action -in @('Water','VerifyWater')
$highlands = $Action -in @('Highlands','VerifyHighlands')
if (($Action -eq 'Play' -or $water -or $highlands) -and -not $PSBoundParameters.ContainsKey('Map')) {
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
$log = "$out/$Action.log"
if ($highlands) {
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
$proc = Start-Process -FilePath $exe -ArgumentList ($base+$Map+$options+' -abslog="'+$log+'"') -WindowStyle Hidden -PassThru
$proc.WaitForExit()
if ($proc.ExitCode -ne 0) { throw "Editor failed ($($proc.ExitCode)), see $log" }
if ($highlands) {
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
