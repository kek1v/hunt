// Copyright Epic Games, Inc. All Rights Reserved.

#include "Core/HuntGameUserSettings.h"
#include "HAL/IConsoleManager.h"
#include "Misc/CommandLine.h"

float UHuntGameUserSettings::ClampMouseSensitivity(float InValue)
{
	const float Clamped = FMath::Clamp(InValue, MinMouseSensitivity, MaxMouseSensitivity);
	return FMath::RoundToFloat(Clamped * 100.0f) / 100.0f;
}

int32 UHuntGameUserSettings::ClampGrassDistanceQuality(int32 InQuality)
{
	return FMath::Clamp(InQuality, MinGrassDistanceQuality, MaxGrassDistanceQuality);
}

float UHuntGameUserSettings::GetGrassCullDistanceScaleForQuality(int32 InQuality)
{
	static constexpr float Scales[5] = { 1.00f, 1.50f, 2.00f, 2.50f, 3.25f };
	return Scales[ClampGrassDistanceQuality(InQuality)];
}

float UHuntGameUserSettings::GetNaniteMaxPixelsPerEdgeForQuality(int32 InViewDistanceQuality)
{
	static constexpr float EdgePixels[5] = { 3.00f, 2.25f, 1.75f, 1.50f, 1.00f };
	return EdgePixels[FMath::Clamp(InViewDistanceQuality, 0, 4)];
}

float UHuntGameUserSettings::GetLumenReflectionMaxRoughnessForQuality(int32 InReflectionQuality)
{
	static constexpr float MaxRoughness[5] = { 0.15f, 0.15f, 0.20f, 0.25f, 0.40f };
	return MaxRoughness[FMath::Clamp(InReflectionQuality, 0, 4)];
}

UHuntGameUserSettings* UHuntGameUserSettings::GetHuntGameUserSettings()
{
	return Cast<UHuntGameUserSettings>(UGameUserSettings::GetGameUserSettings());
}

void UHuntGameUserSettings::SetMouseSensitivity(float InSensitivity)
{
	MouseSensitivity = ClampMouseSensitivity(InSensitivity);
}

void UHuntGameUserSettings::SetAimMouseSensitivity(float InSensitivity)
{
	AimMouseSensitivity = ClampMouseSensitivity(InSensitivity);
}

void UHuntGameUserSettings::SetGrassDistanceQuality(int32 InQuality)
{
	GrassDistanceQuality = ClampGrassDistanceQuality(InQuality);
}

float UHuntGameUserSettings::GetGrassCullDistanceScale() const
{
	return GetGrassCullDistanceScaleForQuality(GrassDistanceQuality);
}

void UHuntGameUserSettings::ApplyGrassDistanceScale() const
{
	if (IConsoleVariable* GrassCullCVar = IConsoleManager::Get().FindConsoleVariable(TEXT("grass.CullDistanceScale")))
	{
		// Use ECVF_SetByGameOverride so user settings override DefaultEngine.ini [SystemSettings]
		// while still allowing interactive console overrides during debugging.
		GrassCullCVar->Set(GetGrassCullDistanceScale(), ECVF_SetByGameOverride);
	}
}

void UHuntGameUserSettings::ApplyCustomRenderCVars() const
{
	ApplyGrassDistanceScale();

	// In PlayMaxFPS mode, view distance and Lumen reflection overrides are managed by the launch script.
	if (FParse::Param(FCommandLine::Get(), TEXT("HuntMaxFPS")))
	{
		return;
	}

	if (IConsoleVariable* NaniteEdgeCVar = IConsoleManager::Get().FindConsoleVariable(TEXT("r.Nanite.MaxPixelsPerEdge")))
	{
		NaniteEdgeCVar->Set(
			GetNaniteMaxPixelsPerEdgeForQuality(ScalabilityQuality.ViewDistanceQuality),
			ECVF_SetByGameOverride);
	}

	if (IConsoleVariable* ReflectionRoughnessCVar = IConsoleManager::Get().FindConsoleVariable(TEXT("r.Lumen.Reflections.MaxRoughnessToTrace")))
	{
		ReflectionRoughnessCVar->Set(
			GetLumenReflectionMaxRoughnessForQuality(ScalabilityQuality.ReflectionQuality),
			ECVF_SetByGameOverride);
	}
}

void UHuntGameUserSettings::ApplyNonResolutionSettings()
{
	Super::ApplyNonResolutionSettings();
	ApplyCustomRenderCVars();
}

void UHuntGameUserSettings::SetToDefaults()
{
	Super::SetToDefaults();
	MouseSensitivity = DefaultMouseSensitivity;
	AimMouseSensitivity = DefaultMouseSensitivity;
	GrassDistanceQuality = DefaultGrassDistanceQuality;
}

void UHuntGameUserSettings::LoadSettings(bool bForceReload)
{
	Super::LoadSettings(bForceReload);
	MouseSensitivity = ClampMouseSensitivity(MouseSensitivity);
	AimMouseSensitivity = ClampMouseSensitivity(AimMouseSensitivity);
	GrassDistanceQuality = ClampGrassDistanceQuality(GrassDistanceQuality);
}
