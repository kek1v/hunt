// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Wildlife/HuntWildlifeTypes.h"
#include "HuntRoeDeerProfile.generated.h"

class USoundBase;

/**
 * Gait speed, acceleration, and terrain limits for a wildlife species.
 */
USTRUCT(BlueprintType)
struct HUNT_API FHuntWildlifeLocomotionConfig
{
	GENERATED_BODY()

	/** Slow browsing/foraging walk speed (cm/s). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Locomotion", meta = (ClampMin = "20.0", Units = "cm/s"))
	float BrowseWalkSpeed = 95.0f;

	/** Purposeful relaxed travel walk speed (cm/s). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Locomotion", meta = (ClampMin = "40.0", Units = "cm/s"))
	float WalkSpeed = 148.0f;

	/** Brisk evasive trot speed (cm/s). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Locomotion", meta = (ClampMin = "80.0", Units = "cm/s"))
	float TrotSpeed = 295.0f;

	/** Explosive bounding flight speed (cm/s; wild roe deer sprint ~20-26 km/h in woodland bursts). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Locomotion", meta = (ClampMin = "150.0", Units = "cm/s"))
	float FleeSpeed = 620.0f;

	/** Yaw rotation rate while browsing or walking (deg/s). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Locomotion", meta = (ClampMin = "30.0"))
	float WalkTurnRateDegPerSec = 155.0f;

	/** Agile yaw rotation rate while trotting or weaving through timber during flight (deg/s). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Locomotion", meta = (ClampMin = "60.0"))
	float FleeTurnRateDegPerSec = 275.0f;

	/** Stationary body turn speed when orienting toward a threat or looking back (deg/s). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Locomotion", meta = (ClampMin = "30.0"))
	float StationaryTurnRateDegPerSec = 165.0f;

	/** Maximum terrain slope angle (deg) considered comfortably traversable during calm movement. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Locomotion", meta = (ClampMin = "10.0", ClampMax = "55.0"))
	float MaxCalmSlopeDeg = 32.0f;

	/** Maximum terrain slope angle (deg) accepted during emergency flight. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Locomotion", meta = (ClampMin = "15.0", ClampMax = "60.0"))
	float MaxFleeSlopeDeg = 44.0f;

	/** Maximum water depth (cm) avoided during calm travel unless specifically drinking at the edge. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Locomotion", meta = (ClampMin = "10.0", Units = "cm"))
	float AvoidWaterDepthCm = 48.0f;
};

/**
 * Vision parameters modeling panoramic dichromatic ungulate sight with high motion sensitivity.
 */
USTRUCT(BlueprintType)
struct HUNT_API FHuntWildlifeVisionConfig
{
	GENERATED_BODY()

	/** Baseline clear-daylight visual detection distance against an upright moving human (meters). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vision", meta = (ClampMin = "15.0", ClampMax = "500.0"))
	float BaseVisionRangeMeters = 125.0f;

	/** Binocular forward half-angle (degrees) with full visual acuity. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vision", meta = (ClampMin = "10.0", ClampMax = "80.0"))
	float BinocularHalfAngleDeg = 34.0f;

	/** Panoramic peripheral half-angle (degrees; 145 deg = 290 deg total FOV, leaving a ~70 deg rear blind spot). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vision", meta = (ClampMin = "45.0", ClampMax = "175.0"))
	float PeripheralHalfAngleDeg = 145.0f;

	/** Visual acuity weight in peripheral monocular vision relative to binocular center [0..1]. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vision", meta = (ClampMin = "0.1", ClampMax = "1.0"))
	float PeripheralAcuityScale = 0.58f;

	/** Eye height above actor capsule center for line-of-sight traces (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vision", meta = (ClampMin = "10.0", Units = "cm"))
	float EyeHeightAboveCenterCm = 42.0f;

	/** Visibility multiplier for a completely motionless target (roe deer struggle to pick out still shapes). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vision", meta = (ClampMin = "0.05", ClampMax = "1.0"))
	float StationaryTargetMultiplier = 0.30f;

	/** Visibility multiplier for a sprinting target (rapid motion stands out sharply to ungulate eyes). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vision", meta = (ClampMin = "1.0", ClampMax = "3.5"))
	float SprintingTargetMultiplier = 2.15f;

	/** Silhouette visibility multiplier when the target is crouched [0..1]. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vision", meta = (ClampMin = "0.15", ClampMax = "1.0"))
	float CrouchedSilhouetteMultiplier = 0.56f;

	/** Effective visual range multiplier while head is down grazing or drinking [0..1]. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vision", meta = (ClampMin = "0.1", ClampMax = "1.0"))
	float GrazingPostureRangeScale = 0.55f;

	/** Effective visual range multiplier while bedded/resting in cover [0..1]. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vision", meta = (ClampMin = "0.1", ClampMax = "1.0"))
	float BeddingPostureRangeScale = 0.45f;

	/** Visual range multiplier during deep night relative to full daylight (ungulates have tapetum lucidum). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vision", meta = (ClampMin = "0.15", ClampMax = "1.0"))
	float NightVisionRangeScale = 0.52f;

	/** Maximum awareness gain per second at full visual signal strength. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vision", meta = (ClampMin = "0.05"))
	float MaxAwarenessGainPerSec = 0.85f;
};

/**
 * Hearing parameters integrating footstep gaits, gunshots, weather noise masking, and river masking.
 */
USTRUCT(BlueprintType)
struct HUNT_API FHuntWildlifeHearingConfig
{
	GENERATED_BODY()

	/** Baseline calm-air hearing distance for a normal upright human walk step (meters). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hearing", meta = (ClampMin = "10.0", ClampMax = "300.0"))
	float WalkFootstepHearingRangeMeters = 62.0f;

	/** Hearing distance for slow quiet/stalking steps on dry ground (meters). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hearing", meta = (ClampMin = "5.0", ClampMax = "150.0"))
	float QuietWalkHearingRangeMeters = 24.0f;

	/** Hearing distance for crouched movement on dry ground (meters). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hearing", meta = (ClampMin = "5.0", ClampMax = "150.0"))
	float CrouchedHearingRangeMeters = 28.0f;

	/** Hearing distance for sprinting footsteps or splashing (meters). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hearing", meta = (ClampMin = "20.0", ClampMax = "400.0"))
	float SprintHearingRangeMeters = 135.0f;

	/** Maximum hearing distance for an unsuppressed rifle gunshot (meters). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hearing", meta = (ClampMin = "100.0", ClampMax = "2500.0"))
	float GunshotHearingRangeMeters = 800.0f;

	/** Strength of weather ambient noise masking (rain/wind) reducing effective hearing range [0..0.9]. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hearing", meta = (ClampMin = "0.0", ClampMax = "0.9"))
	float WeatherNoiseMaskingWeight = 0.68f;

	/** Strength of nearby river/waterfall noise masking reducing effective hearing range [0..0.9]. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hearing", meta = (ClampMin = "0.0", ClampMax = "0.9"))
	float RiverNoiseMaskingWeight = 0.55f;

	/** Maximum awareness gain per second from continuous audible movement. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hearing", meta = (ClampMin = "0.05"))
	float MaxAwarenessGainPerSec = 0.72f;
};

/**
 * Olfaction parameters modeling wind-borne downwind scent plumes and calm-air diffusion.
 */
USTRUCT(BlueprintType)
struct HUNT_API FHuntWildlifeOlfactionConfig
{
	GENERATED_BODY()

	/** Peak downwind scent detection range in steady optimal breeze (meters). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Olfaction", meta = (ClampMin = "20.0", ClampMax = "400.0"))
	float MaxDownwindScentRangeMeters = 160.0f;

	/** Omnidirectional scent diffusion radius in near-calm wind (< 0.5 m/s) (meters). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Olfaction", meta = (ClampMin = "5.0", ClampMax = "80.0"))
	float CalmAirScentRadiusMeters = 22.0f;

	/** Wind speed (m/s) at which downwind scent transport reaches peak distance. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Olfaction", meta = (ClampMin = "0.5", ClampMax = "15.0"))
	float OptimalWindSpeedMps = 4.2f;

	/** High wind speed (m/s) above which turbulence disperses scent faster, gently shortening range. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Olfaction", meta = (ClampMin = "3.0", ClampMax = "30.0"))
	float HighDispersionWindSpeedMps = 13.0f;

	/** How strongly active rain washes airborne scent down [0..0.9]. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Olfaction", meta = (ClampMin = "0.0", ClampMax = "0.9"))
	float RainWashoutWeight = 0.55f;

	/** How long lingering hunter scent trail packets remain detectable (seconds). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Olfaction", meta = (ClampMin = "5.0", ClampMax = "240.0"))
	float ScentTrailLifetimeSeconds = 50.0f;

	/** Fast awareness gain per second on confirmed human scent (roe deer trust their nose immediately). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Olfaction", meta = (ClampMin = "0.2"))
	float MaxAwarenessGainPerSec = 1.45f;

	/** Scent intensity threshold above which the threat is treated as confirmed human scent (skips curiosity). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Olfaction", meta = (ClampMin = "0.05", ClampMax = "1.0"))
	float ConfirmedScentThreshold = 0.32f;
};

/**
 * Polyphasic crepuscular circadian schedule and calm foraging/bedding rhythms for Capreolus capreolus.
 */
USTRUCT(BlueprintType)
struct HUNT_API FHuntWildlifeScheduleConfig
{
	GENERATED_BODY()

	/** Center hour [0..24) of dawn foraging peak (e.g., 6.5 = 06:30). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Schedule", meta = (ClampMin = "0.0", ClampMax = "23.99"))
	float DawnPeakHour = 6.5f;

	/** Center hour [0..24) of dusk foraging peak (e.g., 19.25 = 19:15). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Schedule", meta = (ClampMin = "0.0", ClampMax = "23.99"))
	float DuskPeakHour = 19.25f;

	/** Width (standard deviation in hours) of dawn and dusk activity windows. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Schedule", meta = (ClampMin = "0.5", ClampMax = "5.0"))
	float CrepuscularWindowWidthHours = 2.1f;

	/** Minimum duration of a single head-down browsing/grazing pause (seconds). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Schedule", meta = (ClampMin = "1.0"))
	float ForageBiteMinSeconds = 3.5f;

	/** Maximum duration of a single head-down browsing/grazing pause (seconds). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Schedule", meta = (ClampMin = "2.0"))
	float ForageBiteMaxSeconds = 9.0f;

	/** Minimum duration of a relaxed head-up vigilance scan between foraging bites (seconds). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Schedule", meta = (ClampMin = "0.8"))
	float VigilanceScanMinSeconds = 2.2f;

	/** Maximum duration of a relaxed head-up vigilance scan between foraging bites (seconds). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Schedule", meta = (ClampMin = "1.5"))
	float VigilanceScanMaxSeconds = 5.2f;

	/** Step distance range (cm) for short stop-start browsing steps between patches. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Schedule", meta = (ClampMin = "150.0", Units = "cm"))
	float BrowseStepMinCm = 420.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Schedule", meta = (ClampMin = "300.0", Units = "cm"))
	float BrowseStepMaxCm = 1450.0f;

	/** Bedding / rumination bout duration range in real seconds. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Schedule", meta = (ClampMin = "10.0"))
	float BeddingMinSeconds = 35.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Schedule", meta = (ClampMin = "20.0"))
	float BeddingMaxSeconds = 95.0f;

	/** Drinking bout duration range in seconds at water edge. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Schedule", meta = (ClampMin = "2.0"))
	float DrinkingMinSeconds = 5.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Schedule", meta = (ClampMin = "4.0"))
	float DrinkingMaxSeconds = 10.5f;

	/** Rain/storm intensity threshold above which deer strongly prefer sheltered cover and bedding. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Schedule", meta = (ClampMin = "0.1", ClampMax = "1.0"))
	float StormShelterRainThreshold = 0.55f;
};

/**
 * Roe deer defensive ethology: freeze-and-stare, alarm barking, bounding flight, cover look-back, and social contagion.
 */
USTRUCT(BlueprintType)
struct HUNT_API FHuntWildlifeEthologyConfig
{
	GENERATED_BODY()

	/** Awareness level triggering Suspicious freeze-and-stare [0..1]. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Threat", meta = (ClampMin = "0.05", ClampMax = "0.95"))
	float SuspiciousThreshold = 0.26f;

	/** Awareness level triggering Alert / alarm barking [0..1]. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Threat", meta = (ClampMin = "0.15", ClampMax = "0.98"))
	float AlertThreshold = 0.60f;

	/** Awareness level triggering immediate bounding flight [0..1]. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Threat", meta = (ClampMin = "0.40", ClampMax = "1.0"))
	float FleeThreshold = 0.90f;

	/** Rate per second at which awareness decays when no threat cues are active. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Threat", meta = (ClampMin = "0.01"))
	float AwarenessDecayPerSec = 0.085f;

	/** Rate per second at which long-term post-scare wariness decays. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Threat", meta = (ClampMin = "0.0005"))
	float WarinessDecayPerSec = 0.004f;

	/** Duration of rigid freeze-and-stare evaluation when first suspicious (seconds). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Threat", meta = (ClampMin = "1.0"))
	float FreezeStareMinSeconds = 2.6f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Threat", meta = (ClampMin = "2.0"))
	float FreezeStareMaxSeconds = 5.4f;

	/** Number of hoarse alarm barks emitted during an Alert bout before deciding to flee or disengage. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AlarmBark", meta = (ClampMin = "1", ClampMax = "8"))
	int32 AlarmBarkMinCount = 2;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AlarmBark", meta = (ClampMin = "1", ClampMax = "10"))
	int32 AlarmBarkMaxCount = 4;

	/** Pause between repeated alarm barks (seconds). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AlarmBark", meta = (ClampMin = "0.5"))
	float AlarmBarkIntervalSeconds = 2.1f;

	/** Distance over which an alarm bark warns other roe deer (cm; ~220 m in wild woodland). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AlarmBark", meta = (ClampMin = "3000.0", Units = "cm"))
	float AlarmBarkBroadcastRangeCm = 22000.0f;

	/** Initial bounding flight burst distance before the roe deer pauses in cover to look back (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Flight", meta = (ClampMin = "3000.0", Units = "cm"))
	float FleeBurstMinDistanceCm = 9500.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Flight", meta = (ClampMin = "5000.0", Units = "cm"))
	float FleeBurstMaxDistanceCm = 19500.0f;

	/** Duration of the signature roe deer pause-and-look-back check after a flight burst (seconds). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Flight", meta = (ClampMin = "1.0"))
	float PauseLookBackMinSeconds = 2.2f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Flight", meta = (ClampMin = "1.5"))
	float PauseLookBackMaxSeconds = 4.5f;

	/** Distance to continue cautiously relocating (trot/walk) after look-back confirms no immediate pursuit (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Flight", meta = (ClampMin = "2000.0", Units = "cm"))
	float EvadeRelocateDistanceCm = 8500.0f;

	/** Radius (cm) around a gunshot or scare site remembered as a temporary danger zone. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Memory", meta = (ClampMin = "3000.0", Units = "cm"))
	float DangerZoneRadiusCm = 16000.0f;

	/** Lifetime (seconds) of a remembered danger zone. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Memory", meta = (ClampMin = "30.0"))
	float DangerZoneDurationSeconds = 300.0f;

	/** Visual range (cm) within which seeing another roe deer flee immediately triggers social alarm. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Social", meta = (ClampMin = "1500.0", Units = "cm"))
	float SocialVisualContagionRangeCm = 8500.0f;

	/** Preferred loose spacing range (cm) between members of a small roe deer family group (2-4 deer). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Social", meta = (ClampMin = "250.0", Units = "cm"))
	float GroupSpacingMinCm = 700.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Social", meta = (ClampMin = "600.0", Units = "cm"))
	float GroupSpacingMaxCm = 2400.0f;
};

/**
 * Designer-tunable species behavior profile calibrated by default for wild Roe Deer (Capreolus capreolus).
 * Works out of the box when created transiently in C++ or authored as a Data Asset (DA_HuntSpecies_RoeDeer).
 */
UCLASS(BlueprintType)
class HUNT_API UHuntRoeDeerProfile : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	UHuntRoeDeerProfile();

	/** Restores biologically calibrated wild roe deer (Capreolus capreolus) defaults. */
	UFUNCTION(CallInEditor, BlueprintCallable, Category = "Hunt|Wildlife|Setup")
	void PopulateDefaultRoeDeerSettings();

	/** Evaluates crepuscular foraging activity bias [0..1] at InTimeOfDayHours (peaks at dawn & dusk). */
	UFUNCTION(BlueprintPure, Category = "Hunt|Wildlife|Schedule")
	float EvaluateCrepuscularActivityFactor(float InTimeOfDayHours) const;

	/** Evaluates natural bedding/rumination preference [0..1] at InTimeOfDayHours (peaks midday & deep night). */
	UFUNCTION(BlueprintPure, Category = "Hunt|Wildlife|Schedule")
	float EvaluateBeddingPreference(float InTimeOfDayHours, float InRainIntensity, float InWindSpeedMps) const;

	/** Returns target ground speed (cm/s) for the requested gait. */
	UFUNCTION(BlueprintPure, Category = "Hunt|Wildlife|Locomotion")
	float GetSpeedForGait(EHuntAnimalGait InGait) const;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Species")
	FName SpeciesId = FName(TEXT("RoeDeer"));

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Species")
	FText DisplayName;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Locomotion")
	FHuntWildlifeLocomotionConfig Locomotion;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Senses")
	FHuntWildlifeVisionConfig Vision;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Senses")
	FHuntWildlifeHearingConfig Hearing;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Senses")
	FHuntWildlifeOlfactionConfig Olfaction;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Schedule")
	FHuntWildlifeScheduleConfig Schedule;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ethology")
	FHuntWildlifeEthologyConfig Ethology;

	/** Optional sound played when the roe deer emits its characteristic hoarse alarm bark. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Audio")
	TObjectPtr<USoundBase> AlarmBarkSound;

#if WITH_EDITOR
	virtual EDataValidationResult IsDataValid(FDataValidationContext& Context) const override;
#endif
};
