// Copyright Epic Games, Inc. All Rights Reserved.

#include "Debug/HuntDebugSettings.h"
#include "HAL/IConsoleManager.h"

#if HUNT_WITH_DEBUG
namespace HuntDebugCVars
{
	static TAutoConsoleVariable<int32> CVarShowLocomotionDebug(
		TEXT("hunt.Debug.Locomotion"),
		-1,
		TEXT("Override character locomotion ShowDebug telemetry (-1 = use HuntDebugSettings, 0 = off, 1 = on)."),
		ECVF_Cheat);

	static TAutoConsoleVariable<int32> CVarLogDiscreteInput(
		TEXT("hunt.Debug.LogInput"),
		-1,
		TEXT("Override discrete Enhanced Input diagnostic logging (-1 = use HuntDebugSettings, 0 = off, 1 = on)."),
		ECVF_Cheat);

	static TAutoConsoleVariable<int32> CVarShowWeatherDebug(
		TEXT("hunt.Debug.Weather"),
		-1,
		TEXT("Override weather ShowDebug telemetry (-1 = use HuntDebugSettings, 0 = off, 1 = on)."),
		ECVF_Cheat);

	static TAutoConsoleVariable<int32> CVarShowWildlifeAIDebug(
		TEXT("hunt.Debug.AI"),
		-1,
		TEXT("Override wildlife AI debug verbosity (-1 = use HuntDebugSettings, 0 = off, 1 = ShowDebug text, 2 = 3D world cones & scent)."),
		ECVF_Cheat);
}
#endif

UHuntDebugSettings::UHuntDebugSettings()
{
	CategoryName = TEXT("Game");
	SectionName = TEXT("HuntDebug");
}

bool UHuntDebugSettings::IsLocomotionDebugEnabled()
{
#if HUNT_WITH_DEBUG
	const int32 CVarValue = HuntDebugCVars::CVarShowLocomotionDebug.GetValueOnGameThread();
	if (CVarValue >= 0)
	{
		return CVarValue > 0;
	}

	const UHuntDebugSettings* Settings = GetDefault<UHuntDebugSettings>();
	return Settings && Settings->bShowCharacterLocomotionDebug;
#else
	return false;
#endif
}

bool UHuntDebugSettings::ShouldLogDiscreteInput()
{
#if HUNT_WITH_DEBUG
	const int32 CVarValue = HuntDebugCVars::CVarLogDiscreteInput.GetValueOnGameThread();
	if (CVarValue >= 0)
	{
		return CVarValue > 0;
	}

	const UHuntDebugSettings* Settings = GetDefault<UHuntDebugSettings>();
	return Settings && Settings->bLogDiscreteInputActions;
#else
	return false;
#endif
}

bool UHuntDebugSettings::IsWeatherDebugEnabled()
{
#if HUNT_WITH_DEBUG
	const int32 CVarValue = HuntDebugCVars::CVarShowWeatherDebug.GetValueOnGameThread();
	if (CVarValue >= 0)
	{
		return CVarValue > 0;
	}

	const UHuntDebugSettings* Settings = GetDefault<UHuntDebugSettings>();
	return Settings && Settings->bShowWeatherDebug;
#else
	return false;
#endif
}

bool UHuntDebugSettings::IsWildlifeAIDebugEnabled()
{
	return GetWildlifeAIDebugLevel() > 0;
}

int32 UHuntDebugSettings::GetWildlifeAIDebugLevel()
{
#if HUNT_WITH_DEBUG
	const int32 CVarValue = HuntDebugCVars::CVarShowWildlifeAIDebug.GetValueOnGameThread();
	if (CVarValue >= 0)
	{
		return CVarValue;
	}

	const UHuntDebugSettings* Settings = GetDefault<UHuntDebugSettings>();
	return (Settings && Settings->bShowWildlifeAIDebug) ? 1 : 0;
#else
	return 0;
#endif
}
