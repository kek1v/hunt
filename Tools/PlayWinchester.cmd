@echo off
setlocal
set "Editor=%USERPROFILE%\Epic Games\UE_5.9\Engine\Binaries\Win64\UnrealEditor.exe"
if not exist "%Editor%" set "Editor=%ProgramFiles%\Epic Games\UE_5.9\Engine\Binaries\Win64\UnrealEditor.exe"
if not exist "%Editor%" (
    echo Unreal Editor 5.9 was not found. Check the engine path in %~nx0.
    pause
    exit /b 1
)

rem Use the engine test map and leave the main editor and its MCP server alone.
"%Editor%" "%~dp0..\hunt.uproject" /Engine/Maps/Templates/Template_Default?game=/Game/Core/BP_HuntGameMode.BP_HuntGameMode_C -game -windowed -ResX=1280 -ResY=720 -NoLiveCoding -ini:EditorPerProjectUserSettings:[/Script/ModelContextProtocol.ModelContextProtocolSettings]:bAutoStartServer=False
