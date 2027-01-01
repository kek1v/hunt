@echo off
setlocal
set "Editor=%USERPROFILE%\Epic Games\UE_5.9\Engine\Binaries\Win64\UnrealEditor.exe"
if not exist "%Editor%" set "Editor=%ProgramFiles%\Epic Games\UE_5.9\Engine\Binaries\Win64\UnrealEditor.exe"
if not exist "%Editor%" (
    echo Unreal Editor 5.9 was not found. Check the engine path in %~nx0.
    pause
    exit /b 1
)

rem Ensure the C++ game module is up to date before launching standalone game mode.
for %%E in ("%Editor%") do set "Engine=%%~dpE..\.."
for %%P in ("%~dp0..\hunt.uproject") do set "Project=%%~fP"
call "%Engine%\Build\BatchFiles\Build.bat" huntEditor Win64 Development "-Project=%Project%" -WaitMutex -NoHotReloadFromIDE -MaxParallelActions=4
if errorlevel 1 (
    echo Close the hunt editor before rebuilding the game. Check the log above for errors.
    pause
    exit /b 1
)

rem Launch the project default map (L_BigHole_32km) in standalone -game mode using saved display/upscaling settings (override with -fullscreen/-windowed/-ResX/-ResY).
"%Editor%" "%Project%" -game -NoLiveCoding -ini:EditorPerProjectUserSettings:[/Script/ModelContextProtocol.ModelContextProtocolSettings]:bAutoStartServer=False %*
