// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Weather/HuntWeatherTypes.h"
#include "HuntWeatherProfile.generated.h"

class UMaterialInterface;
class UMaterialParameterCollection;
class UNiagaraSystem;
class USoundBase;

/**
 * Designer-configurable climate, solar astronomy, preset table, and presentation asset registry
 * for UHuntWeatherSubsystem. Populates realistic Montana / Big Hole Valley defaults out of the box.
 */
UCLASS(BlueprintType)
class HUNT_API UHuntWeatherProfile : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	UHuntWeatherProfile();

	/** Populates all 8 Montana Northern Rockies presets and Markov transitions. */
	UFUNCTION(CallInEditor, BlueprintCallable, Category = "Hunt|Weather|Setup")
	void PopulateDefaultMontanaPresets();

	/** Finds a preset entry matching InWeatherType, or nullptr if absent. */
	const FHuntWeatherPresetEntry* FindPreset(EHuntWeatherType InWeatherType) const;

	/** Evaluates base diurnal air temperature (deg C) at InTimeOfDayHours before weather/altitude offsets. */
	UFUNCTION(BlueprintPure, Category = "Hunt|Weather")
	float EvaluateBaseDiurnalTemperatureC(float InTimeOfDayHours) const;

	/** Geographic latitude in degrees North (Big Hole Valley, MT = 45.62 N). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Geography", meta = (ClampMin = "-89.0", ClampMax = "89.0"))
	float LatitudeDegrees = 45.62f;

	/** Day of year [1..365] driving solar declination (265 = late September Montana hunting season). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Geography", meta = (ClampMin = "1", ClampMax = "365"))
	int32 DayOfYear = 265;

	/** World-space yaw offset (degrees) aligning astronomical North with the map's North axis. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Geography", meta = (ClampMin = "-180.0", ClampMax = "180.0"))
	float WorldNorthYawOffsetDeg = -90.0f;

	/** Reference valley floor elevation in world Z cm (Big Hole Valley floor ~84000 cm). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Geography", meta = (Units = "cm"))
	float ElevationDatumZCm = 84000.0f;

	/** Environmental temperature lapse rate in deg C per 1000 m of elevation gain. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Geography", meta = (ClampMin = "0.0", ClampMax = "15.0"))
	float TemperatureLapseRateCPerKm = 6.5f;

	/** Default starting time of day in hours [0..24). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Time", meta = (ClampMin = "0.0", ClampMax = "23.99"))
	float DefaultStartTimeHours = 9.5f;

	/** Ratio of in-game seconds per real second (12 = 1 game day per 2 real hours). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Time", meta = (ClampMin = "0.0", ClampMax = "1440.0"))
	float TimeScale = 12.0f;

	/** Whether in-game time advances automatically on BeginPlay. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Time")
	bool bEnableTimeProgressionByDefault = true;

	/** Default starting weather state when a world starts without an override or save state. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Climate")
	EHuntWeatherType DefaultStartWeather = EHuntWeatherType::PartlyCloudy;

	/** Whether weather automatically transitions along the Markov graph by default. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Climate")
	bool bEnableDynamicWeatherByDefault = true;

	/** Default deterministic RNG seed for weather transitions and gusts. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Climate")
	int32 DefaultRandomSeed = 406512;

	/** Typical pre-dawn low temperature (deg C) at ElevationDatumZCm in Clear/PartlyCloudy weather. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Climate", meta = (ClampMin = "-40.0", ClampMax = "35.0"))
	float BaseNightLowTempC = 3.0f;

	/** Typical mid-afternoon high temperature (deg C) at ElevationDatumZCm in Clear/PartlyCloudy weather. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Climate", meta = (ClampMin = "-30.0", ClampMax = "45.0"))
	float BaseDayHighTempC = 16.0f;

	/** Baseline daylight sun intensity (lux) scaled by preset SunIntensityScale and solar elevation. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Lighting", meta = (ClampMin = "0.5", ClampMax = "25.0"))
	float BaseSunIntensity = 10.5f;

	/** Soft night moonlight directional intensity (lux) when the sun is below the horizon. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Lighting", meta = (ClampMin = "0.0", ClampMax = "4.0"))
	float NightMoonIntensity = 0.24f;

	/** Baseline sky light intensity scaled by preset SkyLightIntensityScale and daylight factor. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Lighting", meta = (ClampMin = "0.1", ClampMax = "5.0"))
	float BaseSkyLightIntensity = 1.32f;

	/** Minimum sky light intensity during deep night so shadows remain readable. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Lighting", meta = (ClampMin = "0.02", ClampMax = "2.0"))
	float NightSkyLightIntensity = 0.28f;

	/** Rate (1/s) at which surfaces become wet at full RainIntensity = 1. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Surface", meta = (ClampMin = "0.0001", ClampMax = "1.0"))
	float WetnessAccumulationRate = 0.012f;

	/** Base drying rate (1/s) in dry weather (boosted by sun, wind, and warm air). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Surface", meta = (ClampMin = "0.0001", ClampMax = "1.0"))
	float WetnessDryingRate = 0.0035f;

	/** Rate (1/s) at which ground snow accumulates at full SnowIntensity = 1. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Surface", meta = (ClampMin = "0.0001", ClampMax = "1.0"))
	float SnowAccumulationRate = 0.006f;

	/** Snow melting rate (1/s) per 10 deg C above freezing when snow is not falling. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Surface", meta = (ClampMin = "0.0001", ClampMax = "1.0"))
	float SnowMeltingRate = 0.004f;

	/** Soft reference to shared weather MPC (defaults to /Game/Environment/Weather/MPC_HuntWeather). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Assets")
	TSoftObjectPtr<UMaterialParameterCollection> WeatherMPC;

	/** Soft reference to Volumetric Cloud material (defaults to /Game/Environment/Atmosphere/MI_MontanaOvercastCloud). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Assets")
	TSoftObjectPtr<UMaterialInterface> CloudMaterial;

	/** Soft reference to twilight/starfield/moon sky dome material (/Game/Environment/Weather/M_HuntSkyDome). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Assets")
	TSoftObjectPtr<UMaterialInterface> SkyDomeMaterial;

	/** Soft reference to camera-following rain Niagara system (/Game/Environment/Weather/NS_HuntRain). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Assets")
	TSoftObjectPtr<UNiagaraSystem> RainNiagaraSystem;

	/** Soft reference to camera-following snow Niagara system (/Game/Environment/Weather/NS_HuntSnow). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Assets")
	TSoftObjectPtr<UNiagaraSystem> SnowNiagaraSystem;

	/** Soft reference to looping calm/moderate wind sound. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Audio")
	TSoftObjectPtr<USoundBase> WindCalmLoopSound;

	/** Soft reference to looping strong/gusty wind sound. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Audio")
	TSoftObjectPtr<USoundBase> WindStrongLoopSound;

	/** Soft reference to looping light rain sound. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Audio")
	TSoftObjectPtr<USoundBase> RainLightLoopSound;

	/** Soft reference to looping heavy rain / storm sound. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Audio")
	TSoftObjectPtr<USoundBase> RainHeavyLoopSound;

	/** Soft references to thunder one-shot variations played after distance-based sound delay. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Audio")
	TArray<TSoftObjectPtr<USoundBase>> ThunderSounds;

	/** Master weather preset table. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Presets")
	TArray<FHuntWeatherPresetEntry> Presets;

#if WITH_EDITOR
	virtual EDataValidationResult IsDataValid(class FDataValidationContext& Context) const override;
#endif
};
