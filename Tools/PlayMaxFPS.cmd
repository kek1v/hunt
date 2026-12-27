@echo off
setlocal
set "Editor=%USERPROFILE%\Epic Games\UE_5.9\Engine\Binaries\Win64\UnrealEditor.exe"
if not exist "%Editor%" set "Editor=%ProgramFiles%\Epic Games\UE_5.9\Engine\Binaries\Win64\UnrealEditor.exe"
if not exist "%Editor%" (
    echo Unreal Editor 5.9 was not found. Check the engine path in %~nx0.
    pause
    exit /b 1
)

rem Override individual CVars for this game session only. Keep the saved quality groups intact.
set "Geometry=r.ViewDistanceScale 0.55,r.StaticMeshLODDistanceScale 3"
set "Shadows=r.Shadow.Virtual.ResolutionLodBiasDirectional 1,r.Shadow.Virtual.ResolutionLodBiasDirectionalMoving 1,r.Shadow.Virtual.SMRT.RayCountDirectional 4"
set "Lighting=r.Lumen.DiffuseIndirect.Allow 0,r.Lumen.Reflections.Allow 0"
rem UE 5.9 editor targets include the write barriers needed for incremental GC.
set "GC=gc.AllowIncrementalReachability 1,gc.IncrementalReachabilityTimeLimit 0.002"
"%Editor%" "%~dp0..\hunt.uproject" -game -HuntMaxFPS -windowed -ResX=1920 -ResY=1080 -NoVSync -NoLiveCoding -ExecCmds="t.MaxFPS 0,%Geometry%,%Shadows%,%Lighting%,%GC%,r.ScreenPercentage 50" %*
