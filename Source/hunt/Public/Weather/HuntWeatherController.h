// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Weather/HuntWeatherTypes.h"
#include "HuntWeatherController.generated.h"

class UHuntWeatherProfile;

/**
 * Optional level-placeable actor allowing designers to assign a map-specific UHuntWeatherProfile
 * and initial weather/time/wind overrides without modifying UHuntWeatherSubsystem defaults.
 */
UCLASS(Blueprintable, ClassGroup = (Environment))
class HUNT_API AHuntWeatherController : public AActor
{
	GENERATED_BODY()

public:
	AHuntWeatherController();

	virtual void BeginPlay() override;

	/** Optional weather profile asset overriding the default Montana profile on this map. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hunt|Weather")
	TObjectPtr<UHuntWeatherProfile> WeatherProfile;

	/** Override the profile's default starting weather state. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hunt|Weather|Start")
	bool bOverrideStartWeather = false;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hunt|Weather|Start", meta = (EditCondition = "bOverrideStartWeather"))
	EHuntWeatherType StartWeather = EHuntWeatherType::PartlyCloudy;

	/** Override the profile's default starting time of day (hours 0..24). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hunt|Weather|Start")
	bool bOverrideStartTime = false;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hunt|Weather|Start", meta = (EditCondition = "bOverrideStartTime", ClampMin = "0.0", ClampMax = "23.99"))
	float StartTimeOfDayHours = 9.5f;

	/** Override the profile's time progression speed. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hunt|Weather|Start")
	bool bOverrideTimeScale = false;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hunt|Weather|Start", meta = (EditCondition = "bOverrideTimeScale", ClampMin = "0.0", ClampMax = "1440.0"))
	float TimeScaleOverride = 12.0f;

	/** Override whether automatic Markov weather transitions run on this level. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hunt|Weather|Start")
	bool bOverrideDynamicWeather = false;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hunt|Weather|Start", meta = (EditCondition = "bOverrideDynamicWeather"))
	bool bEnableDynamicWeather = true;

	/** Override deterministic weather seed on this level. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hunt|Weather|Start")
	bool bOverrideRandomSeed = false;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hunt|Weather|Start", meta = (EditCondition = "bOverrideRandomSeed"))
	int32 RandomSeedOverride = 406512;

	/** Override initial wind speed and direction (useful for testing or calm indoor maps). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hunt|Weather|Start")
	bool bOverrideWind = false;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hunt|Weather|Start", meta = (EditCondition = "bOverrideWind", ClampMin = "0.0", ClampMax = "40.0"))
	float WindSpeedOverrideMps = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hunt|Weather|Start", meta = (EditCondition = "bOverrideWind", ClampMin = "0.0", ClampMax = "360.0"))
	float WindAzimuthOverrideDeg = 120.0f;

	/** Allow UHuntWeatherSubsystem to drive lights, clouds, fog, Niagara, and audio on this map. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hunt|Weather|Presentation")
	bool bEnableWeatherPresentation = true;

	/** Applies this controller's settings immediately to the active UHuntWeatherSubsystem. */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Weather")
	void ApplyToWeatherSubsystem();
};
