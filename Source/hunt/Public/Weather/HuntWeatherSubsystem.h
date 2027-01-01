// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Weather/HuntWeatherTypes.h"
#include "HuntWeatherSubsystem.generated.h"

class AActor;
class ADirectionalLight;
class AExponentialHeightFog;
class AHuntWeatherController;
class ASkyAtmosphere;
class ASkyLight;
class AVolumetricCloud;
class AWindDirectionalSource;
class UAudioComponent;
class UHuntWeatherProfile;
class UMaterialInstanceDynamic;
class UMaterialParameterCollection;
class UNiagaraComponent;
class UPostProcessComponent;
class UStaticMeshComponent;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(
	FHuntOnWeatherTransitionStartedSignature,
	EHuntWeatherType, NewTargetWeather,
	EHuntWeatherType, PreviousWeather,
	float, TransitionDurationSeconds);

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(
	FHuntOnWeatherChangedSignature,
	EHuntWeatherType, NewWeather,
	EHuntWeatherType, PreviousWeather);

DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(
	FHuntOnLightningStrikeSignature,
	const FVector&, StrikeWorldLocation,
	float, Intensity,
	float, ThunderDelaySeconds);

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(
	FHuntOnWeatherTimeHourChangedSignature,
	int32, NewHour,
	int32, DayNumber);

/**
 * Single authoritative world subsystem for weather simulation, time of day, solar arc, wind/gusts,
 * precipitation, lightning/thunder, visual/MPC synchronization, audio beds, and hunting sensory queries.
 */
UCLASS()
class HUNT_API UHuntWeatherSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	static constexpr float SpeedOfSoundMps = 343.0f;

	virtual bool ShouldCreateSubsystem(UObject* InOuter) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;
	virtual void Tick(float InDeltaTime) override;
	virtual TStatId GetStatId() const override;
	virtual bool IsTickable() const override;

	/** Fires when weather begins blending toward a new target condition. */
	UPROPERTY(BlueprintAssignable, Category = "Hunt|Weather")
	FHuntOnWeatherTransitionStartedSignature OnWeatherTransitionStarted;

	/** Fires when a weather transition completes and the new condition becomes active. */
	UPROPERTY(BlueprintAssignable, Category = "Hunt|Weather")
	FHuntOnWeatherChangedSignature OnWeatherChanged;

	/** Fires on each lightning flash with strike coordinates and speed-of-sound thunder delay. */
	UPROPERTY(BlueprintAssignable, Category = "Hunt|Weather")
	FHuntOnLightningStrikeSignature OnLightningStrike;

	/** Fires whenever the integer in-game clock hour rolls forward. */
	UPROPERTY(BlueprintAssignable, Category = "Hunt|Weather")
	FHuntOnWeatherTimeHourChangedSignature OnTimeHourChanged;

	/** Advances deterministic simulation by InDeltaSeconds (also callable directly from unit tests). */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Weather")
	void AdvanceSimulation(float InDeltaSeconds);

	/** Assigns a new weather profile and optionally resets weather/time to profile defaults. */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Weather")
	void SetWeatherProfile(UHuntWeatherProfile* InProfile, bool bInApplyDefaults = true);

	/** Returns the active weather profile (creating a default Montana profile if none was loaded). */
	UFUNCTION(BlueprintPure, Category = "Hunt|Weather")
	UHuntWeatherProfile* GetWeatherProfile() const;

	/** Transitions smoothly (or immediately when InTransitionSeconds <= 0) to InWeatherType. */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Weather")
	void SetWeather(EHuntWeatherType InWeatherType, float InTransitionSeconds = 0.0f);

	/** Enables or disables automatic Markov weather progression. */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Weather")
	void SetDynamicWeatherEnabled(bool bInEnabled);

	/** Returns true when automatic Markov weather transitions are enabled. */
	UFUNCTION(BlueprintPure, Category = "Hunt|Weather")
	bool IsDynamicWeatherEnabled() const { return bDynamicWeatherEnabled; }

	/** Sets the in-game clock hour [0..24) and optionally overrides time scale when InTimeScale >= 0. */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Weather")
	void SetTimeOfDay(float InHours, float InTimeScale = -1.0f);

	/** Returns the current in-game time scale (in-game seconds per real second). */
	UFUNCTION(BlueprintPure, Category = "Hunt|Weather")
	float GetTimeScale() const { return TimeScale; }

	/** Enables or disables automatic time-of-day progression. */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Weather")
	void SetTimeProgressionEnabled(bool bInEnabled);

	/** Returns true when automatic time-of-day progression is enabled. */
	UFUNCTION(BlueprintPure, Category = "Hunt|Weather")
	bool IsTimeProgressionEnabled() const { return bTimeProgressionEnabled; }

	/** Overrides global wind speed (m/s) and optional bearing (degrees). Call ClearWindOverride to resume preset wind. */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Weather")
	void SetWindOverride(float InSpeedMps, float InAzimuthDeg = -1.0f);

	/** Clears any manual wind override and returns to preset-driven wind and gusts. */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Weather")
	void ClearWindOverride();

	/** Returns true when a manual wind override is active. */
	UFUNCTION(BlueprintPure, Category = "Hunt|Weather")
	bool HasWindOverride() const { return bHasWindOverride; }

	/** Returns the configured manual wind speed override (m/s). */
	UFUNCTION(BlueprintPure, Category = "Hunt|Weather")
	float GetWindOverrideSpeedMps() const { return OverrideWindSpeedMps; }

	/** Returns the configured manual wind bearing override (degrees). */
	UFUNCTION(BlueprintPure, Category = "Hunt|Weather")
	float GetWindOverrideAzimuthDeg() const { return OverrideWindAzimuthDeg; }

	/** Applies manual visual overrides (clouds, fog, rain, snow) on top of the active weather preset. */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Weather")
	void SetVisualOverrides(const FHuntWeatherVisualOverrides& InOverrides);

	/** Clears all manual visual overrides and returns to preset-driven visuals. */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Weather")
	void ClearVisualOverrides();

	/** Returns the active manual visual overrides. */
	UFUNCTION(BlueprintPure, Category = "Hunt|Weather")
	const FHuntWeatherVisualOverrides& GetVisualOverrides() const { return VisualOverrides; }

	/** Reseeds the deterministic weather RNG. */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Weather")
	void SetRandomSeed(int32 InSeed);

	/** Triggers an immediate lightning flash and schedules its speed-of-sound thunder roll. */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Weather")
	void TriggerLightningStrike(float InDistanceMeters = -1.0f, float InAzimuthDeg = -1.0f);

	/** Enables or disables scene light/cloud/fog/Niagara/audio synchronization. */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Weather")
	void SetPresentationEnabled(bool bInEnabled);

	/** Re-scans loaded world actors for sun, sky, clouds, fog, and wind sources. */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Weather")
	void RefreshSceneActors();

	/** Applies configuration from a level-placed AHuntWeatherController actor. */
	void RegisterWeatherController(AHuntWeatherController* InController);

	/** Returns the latest global weather snapshot (single source of truth). */
	UFUNCTION(BlueprintPure, Category = "Hunt|Weather")
	const FHuntWeatherSnapshot& GetWeatherSnapshot() const { return CurrentSnapshot; }

	/** Queries location-aware weather (elevation temperature, spatial wind gusts, shelter, sensory factors). */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Weather")
	void QueryWeatherAtLocation(
		const FVector& InWorldLocation,
		FHuntLocalWeatherQueryResult& OutResult,
		bool bInCheckShelter = true) const;

	/** Returns local 3D wind velocity in m/s at InWorldLocation (used by ballistics, scent, and VFX). */
	UFUNCTION(BlueprintPure, Category = "Hunt|Weather")
	FVector GetWindVelocityAtLocationMps(const FVector& InWorldLocation, bool bInIncludeSpatialGusts = true) const;

	/** Returns downwind scent drift vector (m/s) and dispersion half-angle at InWorldLocation. */
	UFUNCTION(BlueprintPure, Category = "Hunt|Weather")
	FVector GetScentDriftVectorAtLocation(const FVector& InWorldLocation, float& OutConeHalfAngleDeg) const;

	/** Returns normalized environmental hearing masking [0..1] at InWorldLocation for wildlife AI. */
	UFUNCTION(BlueprintPure, Category = "Hunt|Weather")
	float GetAmbientNoiseMaskingAtLocation(const FVector& InWorldLocation, bool bInCheckShelter = false) const;

	/** Returns authoritative visual sighting range (meters) at InWorldLocation for wildlife AI. */
	UFUNCTION(BlueprintPure, Category = "Hunt|Weather")
	float GetVisibilityDistanceMetersAtLocation(const FVector& InWorldLocation) const;

	/** Returns precipitation track washout rate (1/s) at InWorldLocation. */
	UFUNCTION(BlueprintPure, Category = "Hunt|Weather")
	float GetTrackWashoutRateAtLocation(const FVector& InWorldLocation, bool bInCheckShelter = false) const;

	/** Returns footstep noise multiplier at InWorldLocation (wet/snowy ground softens footsteps). */
	UFUNCTION(BlueprintPure, Category = "Hunt|Weather")
	float GetFootstepNoiseScaleAtLocation(const FVector& InWorldLocation) const;

	/** Returns cached overhead shelter factor [0..1] around the active player view. */
	UFUNCTION(BlueprintPure, Category = "Hunt|Weather")
	float GetPlayerShelterFactor() const { return CachedPlayerShelterFactor; }

	/** Returns number of pending delayed thunder events currently in flight. */
	UFUNCTION(BlueprintPure, Category = "Hunt|Weather")
	int32 GetPendingThunderCount() const { return PendingThunders.Num(); }

	/** Exports a versioned, SaveGame-compatible snapshot of all simulation state. */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Weather|Save")
	FHuntWeatherSaveState ExportSaveState() const;

	/** Restores simulation state from a versioned FHuntWeatherSaveState; returns false on incompatible schema. */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Weather|Save")
	bool ImportSaveState(const FHuntWeatherSaveState& InState);

	/** Formats a single-line human-readable status summary for logs and debug overlays. */
	UFUNCTION(BlueprintPure, Category = "Hunt|Weather")
	FString BuildDebugSummaryString() const;

private:
	struct FPendingThunderEvent
	{
		FVector StrikeLocation = FVector::ZeroVector;
		float DistanceMeters = 1000.0f;
		float Intensity = 1.0f;
		float RemainingDelaySeconds = 0.0f;
	};

	void EnsureProfileLoaded() const;
	void EnsureMPCsLoaded();
	void ApplyProfileDefaults();
	void ApplyWinchesterRangeCalmDefaults();
	void HandleActorSpawned(AActor* InActor);
	void CacheSceneActorIfRelevant(AActor* InActor);
	void EnsureRuntimePresentationActors();
	void DestroyRuntimePresentationActors();

	void EvaluateSolarArc(float InTimeHours, float& OutElevationDeg, float& OutAzimuthDeg, FVector& OutLightDirection) const;
	void EvaluateMoonArc(float InTimeHours, float& OutElevationDeg, float& OutAzimuthDeg, FVector& OutLightDirection) const;
	void EvaluateBlendedPresets(
		FHuntWeatherVisualSettings& OutVisual,
		FHuntWeatherWindSettings& OutWind,
		FHuntWeatherAtmosphereSettings& OutAtmo) const;
	void SelectNextWeatherTransition();
	void ScheduleNextLightningCountdown(const FHuntWeatherVisualSettings& InVisual);
	float EvaluateLightningFlashEnvelope(float InElapsedSinceStrike) const;
	float MeasureOverheadShelterAtLocation(const FVector& InWorldLocation) const;
	FVector DirectionFromAzimuthDeg(float InAzimuthDeg) const;

	void UpdatePresentation(
		float InDeltaSeconds,
		const FHuntWeatherVisualSettings& InVisual,
		const FVector& InSunLightDirection,
		const FVector& InMoonLightDirection);
	void PushMaterialParameterCollections(const FHuntWeatherVisualSettings& InVisual);
	void UpdatePrecipitationAndAudio(float InDeltaSeconds, const FHuntWeatherVisualSettings& InVisual);

	UPROPERTY(Transient)
	mutable TObjectPtr<UHuntWeatherProfile> ActiveProfile;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialParameterCollection> WeatherMPC;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialParameterCollection> MontanaFogMPC;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialParameterCollection> GrassWindMPC;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialParameterCollection> SpruceWindMPC;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialParameterCollection> FoliageWindMPC;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> CloudMID;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> SkyDomeMID;

	TWeakObjectPtr<AHuntWeatherController> RegisteredController;
	TWeakObjectPtr<ADirectionalLight> CachedSunLight;
	TWeakObjectPtr<ASkyLight> CachedSkyLight;
	TWeakObjectPtr<ASkyAtmosphere> CachedSkyAtmosphere;
	TWeakObjectPtr<AVolumetricCloud> CachedVolumetricCloud;
	TWeakObjectPtr<AExponentialHeightFog> CachedHeightFog;
	TWeakObjectPtr<AWindDirectionalSource> CachedWindSource;

	TWeakObjectPtr<AActor> RuntimeRigActor;
	TWeakObjectPtr<ADirectionalLight> OwnedMoonLight;
	TWeakObjectPtr<AVolumetricCloud> OwnedVolumetricCloud;
	TWeakObjectPtr<AExponentialHeightFog> OwnedHeightFog;
	TWeakObjectPtr<AWindDirectionalSource> OwnedWindSource;

	TWeakObjectPtr<UStaticMeshComponent> RuntimeSkyDomeComponent;
	TWeakObjectPtr<UPostProcessComponent> RuntimePostProcessComponent;
	TWeakObjectPtr<UNiagaraComponent> RainNiagaraComponent;
	TWeakObjectPtr<UNiagaraComponent> SnowNiagaraComponent;
	TWeakObjectPtr<UAudioComponent> WindCalmAudioComponent;
	TWeakObjectPtr<UAudioComponent> WindStrongAudioComponent;
	TWeakObjectPtr<UAudioComponent> RainLightAudioComponent;
	TWeakObjectPtr<UAudioComponent> RainHeavyAudioComponent;

	FDelegateHandle ActorSpawnedDelegateHandle;

	FHuntWeatherSnapshot CurrentSnapshot;
	FRandomStream WeatherRng;
	int32 CurrentSeed = 406512;

	float TimeScale = 12.0f;
	bool bDynamicWeatherEnabled = true;
	bool bTimeProgressionEnabled = true;
	bool bPresentationEnabled = true;
	bool bMPCsAttemptedLoad = false;
	bool bRuntimePresentationInitialized = false;

	bool bHasWindOverride = false;
	float OverrideWindSpeedMps = 0.0f;
	float OverrideWindAzimuthDeg = 120.0f;
	FHuntWeatherVisualOverrides VisualOverrides;

	double SimulationTimeSeconds = 0.0;
	float TransitionElapsedSeconds = 0.0f;
	float TransitionDurationSeconds = 90.0f;
	float RemainingStateDurationSeconds = 360.0f;
	float PrevailingWindAzimuthDeg = 120.0f;
	float NextLightningCountdownSec = 15.0f;
	float TimeSinceLastLightningSec = 100.0f;
	float ActiveLightningIntensity = 0.0f;
	int32 LastBroadcastHour = -1;

	float CachedPlayerShelterFactor = 0.0f;
	float ShelterProbeTimer = 0.0f;

	TArray<FPendingThunderEvent> PendingThunders;
};
