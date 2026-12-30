@echo off
setlocal
set "Editor=%USERPROFILE%\Epic Games\UE_5.9\Engine\Binaries\Win64\UnrealEditor.exe"
if not exist "%Editor%" set "Editor=%ProgramFiles%\Epic Games\UE_5.9\Engine\Binaries\Win64\UnrealEditor.exe"
if not exist "%Editor%" (
    echo Unreal Editor 5.9 was not found. Check the engine path in %~nx0.
    pause
    exit /b 1
)

rem Ensure the editor build is up to date before loading L_LocomotionGym with AHuntObstacleCourse.
for %%E in ("%Editor%") do set "Engine=%%~dpE..\.."
for %%P in ("%~dp0..\hunt.uproject") do set "Project=%%~fP"
call "%Engine%\Build\BatchFiles\Build.bat" huntEditor Win64 Development "-Project=%Project%" -WaitMutex -NoHotReloadFromIDE -MaxParallelActions=4
if errorlevel 1 (
    echo Close the hunt editor before rebuilding the game. Check the log above for errors.
    pause
    exit /b 1
)
"%Editor%" "%Project%" /Game/Maps/Gym/L_LocomotionGym -game -windowed -ResX=1600 -ResY=900 -NoLiveCoding -ini:EditorPerProjectUserSettings:[/Script/ModelContextProtocol.ModelContextProtocolSettings]:bAutoStartServer=False %*
