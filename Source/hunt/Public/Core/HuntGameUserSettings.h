// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameUserSettings.h"
#include "HuntGameUserSettings.generated.h"

/** Project user settings extending UGameUserSettings with persisted input sensitivity and grass distance. */
UCLASS(Config = GameUserSettings)
class HUNT_API UHuntGameUserSettings : public UGameUserSettings
{
	GENERATED_BODY()

public:
	static constexpr float MinMouseSensitivity = 0.10f;
	static constexpr float MaxMouseSensitivity = 4.00f;
	static constexpr float DefaultMouseSensitivity = 1.00f;
	static constexpr float MouseSensitivityStep = 0.05f;

	static constexpr int32 MinGrassDistanceQuality = 0;
	static constexpr int32 MaxGrassDistanceQuality = 4;
	static constexpr int32 DefaultGrassDistanceQuality = 3;

	static float ClampMouseSensitivity(float InValue);
	static int32 ClampGrassDistanceQuality(int32 InQuality);
	static float GetGrassCullDistanceScaleForQuality(int32 InQuality);
	static float GetNaniteMaxPixelsPerEdgeForQuality(int32 InViewDistanceQuality);
	static float GetLumenReflectionMaxRoughnessForQuality(int32 InReflectionQuality);

	/** Returns the active game user settings cast to UHuntGameUserSettings, or nullptr if unavailable. */
	UFUNCTION(BlueprintPure, Category = "Hunt|Settings")
	static UHuntGameUserSettings* GetHuntGameUserSettings();

	/** Returns the mouse look sensitivity multiplier when not aiming (hip-fire). */
	UFUNCTION(BlueprintPure, Category = "Hunt|Settings")
	float GetMouseSensitivity() const { return MouseSensitivity; }

	/** Sets the mouse look sensitivity multiplier when not aiming (hip-fire). */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Settings")
	void SetMouseSensitivity(float InSensitivity);

	/** Returns the mouse look sensitivity multiplier while aiming down sights / through scope. */
	UFUNCTION(BlueprintPure, Category = "Hunt|Settings")
	float GetAimMouseSensitivity() const { return AimMouseSensitivity; }

	/** Sets the mouse look sensitivity multiplier while aiming down sights / through scope. */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Settings")
	void SetAimMouseSensitivity(float InSensitivity);

	/** Returns the grass draw distance preset index (0 = Low .. 4 = Cinematic). */
	UFUNCTION(BlueprintPure, Category = "Hunt|Settings")
	int32 GetGrassDistanceQuality() const { return GrassDistanceQuality; }

	/** Sets the grass draw distance preset index (0 = Low .. 4 = Cinematic). */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Settings")
	void SetGrassDistanceQuality(int32 InQuality);

	/** Returns the grass.CullDistanceScale multiplier corresponding to GrassDistanceQuality. */
	UFUNCTION(BlueprintPure, Category = "Hunt|Settings")
	float GetGrassCullDistanceScale() const;

	/** Pushes GrassDistanceQuality to the live grass.CullDistanceScale CVar. */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Settings")
	void ApplyGrassDistanceScale() const;

	/** Pushes custom non-ECVF_Scalability CVars (grass distance, Nanite edge budget, Lumen reflection roughness). */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Settings")
	void ApplyCustomRenderCVars() const;

	virtual void ApplyNonResolutionSettings() override;
	virtual void SetToDefaults() override;
	virtual void LoadSettings(bool bForceReload = false) override;

protected:
	/** Un-aimed (hip-fire) mouse sensitivity multiplier saved to GameUserSettings.ini. */
	UPROPERTY(Config)
	float MouseSensitivity = DefaultMouseSensitivity;

	/** Aimed (ADS / scope) mouse sensitivity multiplier saved to GameUserSettings.ini. */
	UPROPERTY(Config)
	float AimMouseSensitivity = DefaultMouseSensitivity;

	/** Grass draw distance quality level (0 = 1.0x, 1 = 1.5x, 2 = 2.0x, 3 = 2.5x, 4 = 3.25x). */
	UPROPERTY(Config)
	int32 GrassDistanceQuality = DefaultGrassDistanceQuality;
};
