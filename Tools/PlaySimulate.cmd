@echo off
setlocal
set "Editor=%USERPROFILE%\Epic Games\UE_5.9\Engine\Binaries\Win64\UnrealEditor.exe"
if not exist "%Editor%" set "Editor=%ProgramFiles%\Epic Games\UE_5.9\Engine\Binaries\Win64\UnrealEditor.exe"
if not exist "%Editor%" (
    echo Unreal Editor 5.9 was not found. Check the engine path in %~nx0.
    pause
    exit /b 1
)

rem Ensure the C++ editor module is up to date before opening the editor into Simulate (Alt+S).
for %%E in ("%Editor%") do set "Engine=%%~dpE..\.."
for %%P in ("%~dp0..\hunt.uproject") do set "Project=%%~fP"
for %%S in ("%~dp0PlaySimulate.py") do set "Script=%%~fS"
call "%Engine%\Build\BatchFiles\Build.bat" huntEditor Win64 Development "-Project=%Project%" -WaitMutex -NoHotReloadFromIDE -MaxParallelActions=4
if errorlevel 1 (
    echo Close the hunt editor before rebuilding the game. Check the log above for errors.
    pause
    exit /b 1
)

rem Launch the Editor on the project startup map (or a map passed via args) and start Simulate In Editor (Alt+S).
"%Editor%" "%Project%" -ExecutePythonScript="%Script%" %*
