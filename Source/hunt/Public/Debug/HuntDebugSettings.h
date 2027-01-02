// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "HuntDebugSettings.generated.h"

/**
 * Project-wide diagnostic settings exposed under Project Settings -> Game -> Hunt Debug.
 * Runtime debug overlays and verbose input traces are automatically disabled when HUNT_WITH_DEBUG == 0 (Shipping).
 */
UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "Hunt Debug"))
class HUNT_API UHuntDebugSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UHuntDebugSettings();

	/** Show extra locomotion & stance telemetry when 'ShowDebug' is active on AHuntCharacter. */
	UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category = "Locomotion")
	bool bShowCharacterLocomotionDebug = true;

	/** Emit verbose log entries to LogHuntInput when discrete input actions (Jump, Crouch, QuietWalk) trigger. */
	UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category = "Input")
	bool bLogDiscreteInputActions = false;

	/** Show authoritative weather, wind, temperature, and visibility telemetry during 'ShowDebug'. */
	UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category = "Weather")
	bool bShowWeatherDebug = true;

	/** Show wildlife AI status telemetry during 'ShowDebug' (set CVar hunt.Debug.AI=2 for 3D sensory cones). */
	UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category = "Wildlife")
	bool bShowWildlifeAIDebug = true;

	/** Returns true when character locomotion debug telemetry is enabled via CVar or DeveloperSettings. */
	static bool IsLocomotionDebugEnabled();

	/** Returns true when discrete input actions should be logged for diagnostics. */
	static bool ShouldLogDiscreteInput();

	/** Returns true when weather debug telemetry is enabled via CVar or DeveloperSettings. */
	static bool IsWeatherDebugEnabled();

	/** Returns true when wildlife AI ShowDebug telemetry is enabled via CVar or DeveloperSettings. */
	static bool IsWildlifeAIDebugEnabled();

	/** Returns wildlife AI debug verbosity (0 = off, 1 = ShowDebug text, 2 = 3D world cones/targets/scent). */
	static int32 GetWildlifeAIDebugLevel();
};
