// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Wildlife/HuntRoeDeerProfile.h"
#include "Wildlife/HuntWildlifeTypes.h"
#include "HuntRoeDeerAIComponent.generated.h"

class AActor;
class AHuntAnimalCharacter;
class UHuntWeatherSubsystem;
class UHuntWaterSubsystem;
class UHuntWildlifeSubsystem;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(
	FHuntOnAnimalAlertLevelChangedSignature,
	EHuntAnimalAlertLevel, NewAlertLevel,
	EHuntAnimalAlertLevel, PreviousAlertLevel);

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(
	FHuntOnAnimalActivityChangedSignature,
	EHuntAnimalActivity, NewActivity,
	EHuntAnimalActivity, PreviousActivity);

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(
	FHuntOnAnimalAlarmBarkSignature,
	const FVector&, BarkLocation,
	const FVector&, ThreatDirection);

/**
 * Biologically grounded wild Roe Deer (Capreolus capreolus) AI brain component.
 * Models crepuscular polyphasic foraging/bedding rhythms, concentrate-selector browsing with
 * periodic vigilance scans, multi-channel perception (olfaction/wind plume, hearing with
 * weather/river masking, panoramic motion-sensitive vision), freeze-and-stare, hoarse alarm
 * barking with social contagion, cover-seeking bounding flight, and post-sprint pause-and-look-back.
 */
UCLASS(ClassGroup = (Hunt), meta = (BlueprintSpawnableComponent))
class HUNT_API UHuntRoeDeerAIComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UHuntRoeDeerAIComponent();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type InEndPlayReason) override;

	/** Fires whenever the deer transitions between Calm, Suspicious, Alert, and Fleeing. */
	UPROPERTY(BlueprintAssignable, Category = "Hunt|Wildlife|AI")
	FHuntOnAnimalAlertLevelChangedSignature OnAlertLevelChanged;

	/** Fires whenever the fine-grained behavioral activity changes. */
	UPROPERTY(BlueprintAssignable, Category = "Hunt|Wildlife|AI")
	FHuntOnAnimalActivityChangedSignature OnActivityChanged;

	/** Fires whenever the roe deer emits an alarm bark warning conspecifics. */
	UPROPERTY(BlueprintAssignable, Category = "Hunt|Wildlife|AI")
	FHuntOnAnimalAlarmBarkSignature OnAlarmBark;

	/** Deterministic simulation step called by AHuntAnimalCharacter or directly from unit tests. */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Wildlife|AI")
	void TickBrain(float InDeltaSeconds);

	/** Resets internal state to calm ecology anchored at InAnchorLocation with deterministic seed. */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Wildlife|AI")
	void ResetToCalmAtLocation(const FVector& InAnchorLocation, int32 InRandomSeed = 0);

	/** Immediately ingests a discrete stimulus (gunshot, near-miss, alarm bark, thunder, splash, etc.). */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Wildlife|AI")
	void ReceiveStimulus(const FHuntWildlifeStimulus& InStimulus);

	/** Immediate shock response hook when a projectile strikes this animal. */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Wildlife|AI")
	void NotifyProjectileHit(const FVector& InHitLocation, const FVector& InShotDirection, AActor* InInstigator = nullptr);

	/** Assigns a custom species behavior profile (falls back to default Roe Deer profile if null). */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Wildlife|AI")
	void SetSpeciesProfile(UHuntRoeDeerProfile* InProfile);

	/** Returns the active species profile (creating a default Roe Deer profile lazily if unset). */
	UFUNCTION(BlueprintPure, Category = "Hunt|Wildlife|AI")
	UHuntRoeDeerProfile* GetSpeciesProfile() const;

	UFUNCTION(BlueprintCallable, Category = "Hunt|Wildlife|AI")
	void SetHomeAnchorLocation(const FVector& InLocation);

	UFUNCTION(BlueprintPure, Category = "Hunt|Wildlife|AI")
	FVector GetHomeAnchorLocation() const { return HomeAnchorLocation; }

	UFUNCTION(BlueprintCallable, Category = "Hunt|Wildlife|AI")
	void SetGroupId(int32 InGroupId) { GroupId = InGroupId; }

	UFUNCTION(BlueprintPure, Category = "Hunt|Wildlife|AI")
	int32 GetGroupId() const { return GroupId; }

	UFUNCTION(BlueprintPure, Category = "Hunt|Wildlife|AI")
	EHuntAnimalAlertLevel GetAlertLevel() const { return AlertLevel; }

	UFUNCTION(BlueprintPure, Category = "Hunt|Wildlife|AI")
	EHuntAnimalActivity GetActivity() const { return Activity; }

	UFUNCTION(BlueprintPure, Category = "Hunt|Wildlife|AI")
	EHuntAnimalGait GetDesiredGait() const { return DesiredGait; }

	UFUNCTION(BlueprintPure, Category = "Hunt|Wildlife|AI")
	bool HasMoveTarget() const { return bHasMoveTarget; }

	UFUNCTION(BlueprintPure, Category = "Hunt|Wildlife|AI")
	FVector GetMoveTarget() const { return CurrentMoveTarget; }

	UFUNCTION(BlueprintPure, Category = "Hunt|Wildlife|AI")
	bool HasDesiredFacingDirection() const { return bHasDesiredFacing; }

	UFUNCTION(BlueprintPure, Category = "Hunt|Wildlife|AI")
	FVector GetDesiredFacingDirection() const { return DesiredFacingDirection; }

	UFUNCTION(BlueprintPure, Category = "Hunt|Wildlife|AI")
	bool HasHeadLookTarget() const { return bHasHeadLookTarget; }

	UFUNCTION(BlueprintPure, Category = "Hunt|Wildlife|AI")
	FVector GetHeadLookTarget() const { return HeadLookTarget; }

	UFUNCTION(BlueprintPure, Category = "Hunt|Wildlife|AI")
	float GetAwareness() const { return PerceivedThreat.Awareness; }

	UFUNCTION(BlueprintPure, Category = "Hunt|Wildlife|AI")
	const FHuntPerceivedThreat& GetPerceivedThreat() const { return PerceivedThreat; }

	UFUNCTION(BlueprintPure, Category = "Hunt|Wildlife|AI")
	const FHuntAnimalNeeds& GetNeeds() const { return Needs; }

	UFUNCTION(BlueprintPure, Category = "Hunt|Wildlife|AI")
	const FHuntAnimalTemperament& GetTemperament() const { return Temperament; }

	UFUNCTION(BlueprintPure, Category = "Hunt|Wildlife|AI")
	bool IsBedding() const { return Activity == EHuntAnimalActivity::Bedding; }

	UFUNCTION(BlueprintPure, Category = "Hunt|Wildlife|AI")
	bool IsSleeping() const { return Activity == EHuntAnimalActivity::Bedding && bIsDeepResting; }

	UFUNCTION(BlueprintPure, Category = "Hunt|Wildlife|AI")
	bool IsDrinking() const { return Activity == EHuntAnimalActivity::Drinking; }

	UFUNCTION(BlueprintPure, Category = "Hunt|Wildlife|AI")
	bool IsVigilantScanning() const
	{
		return Activity == EHuntAnimalActivity::VigilanceScan
			|| Activity == EHuntAnimalActivity::Investigating
			|| Activity == EHuntAnimalActivity::PauseLookBack;
	}

	UFUNCTION(BlueprintPure, Category = "Hunt|Wildlife|AI")
	bool IsBarking() const { return bRecentlyBarked; }

	UFUNCTION(BlueprintPure, Category = "Hunt|Wildlife|AI")
	bool IsChewing() const { return bIsChewingCud; }

	UFUNCTION(BlueprintPure, Category = "Hunt|Wildlife|AI")
	int32 GetAlarmBarksEmittedCount() const { return AlarmBarksEmittedTotal; }

	UFUNCTION(BlueprintPure, Category = "Hunt|Wildlife|AI")
	int32 GetPauseLookBackCount() const { return PauseLookBackCountTotal; }

	/** Forces biological needs (useful for designer scripting and automated tests). */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Wildlife|AI")
	void SetNeedsForTesting(const FHuntAnimalNeeds& InNeeds) { Needs = InNeeds; }

	/** Forces temperament traits (useful for deterministic behavior tests). */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Wildlife|AI")
	void SetTemperamentForTesting(const FHuntAnimalTemperament& InTemperament) { Temperament = InTemperament; }

	/** Exports versioned SaveGame state. */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Wildlife|Save")
	FHuntAnimalAISaveState ExportSaveState() const;

	/** Restores versioned SaveGame state; returns false on unsupported schema version. */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Wildlife|Save")
	bool ImportSaveState(const FHuntAnimalAISaveState& InState);

	/** Formats a human-readable single-line diagnostic summary for logs and ShowDebug. */
	UFUNCTION(BlueprintPure, Category = "Hunt|Wildlife|AI")
	FString BuildDebugSummaryString() const;

#if HUNT_WITH_DEBUG
	/** Draws 3D sensory cones, alert badge, move target, and threat vector in the world. */
	void DrawDebugInfo(UWorld* InWorld, float InDuration = 0.0f) const;
#endif

	/** Designer-assigned Roe Deer species profile (uses built-in wild Roe Deer defaults if unset). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hunt|Wildlife|AI")
	TObjectPtr<UHuntRoeDeerProfile> SpeciesProfile;

	/** Optional family group identifier (2-4 roe deer sharing loose spacing and alert contagion). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hunt|Wildlife|AI")
	int32 GroupId = INDEX_NONE;

	/** Deterministic RNG seed (0 derives a reproducible seed from spawn location). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hunt|Wildlife|AI")
	int32 RandomSeed = 0;

	/** When true, initializes HomeAnchorLocation from the actor's BeginPlay transform. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hunt|Wildlife|AI")
	bool bUseSpawnLocationAsHomeAnchor = true;

	/** Center of this roe deer's philopatric home range (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hunt|Wildlife|AI")
	FVector HomeAnchorLocation = FVector::ZeroVector;

	/** Enables world line traces for visual line-of-sight and terrain/canopy cover probing. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hunt|Wildlife|AI")
	bool bEnableWorldTraces = true;

private:
	void EnsureInitialized();
	void EnsureProfileLoaded() const;
	void GenerateTemperamentFromRng();

	float ComputeSensoryIntervalSeconds() const;
	void UpdateSenses(float InSensoryDeltaSeconds);
	void EvaluateVision(const TArray<AActor*>& InThreats, float& OutBestSignal, FVector& OutLocation, TWeakObjectPtr<AActor>& OutActor) const;
	void EvaluateContinuousHearing(const TArray<AActor*>& InThreats, float& OutBestSignal, FVector& OutLocation, TWeakObjectPtr<AActor>& OutActor) const;
	void EvaluateSocialVisualContagion(float& OutBestSignal, FVector& OutThreatLocation, TWeakObjectPtr<AActor>& OutSourceActor) const;
	void ProcessBufferedStimuli();
	void ApplyStimulusEffect(const FHuntWildlifeStimulus& InStimulus);

	void UpdateNeedsAndMemory(float InDeltaSeconds);
	void UpdateAlertEscalation(float InDeltaSeconds);
	void UpdateBehaviorStateMachine(float InDeltaSeconds);

	void UpdateCalmBehavior(float InDeltaSeconds);
	void UpdateSuspiciousBehavior(float InDeltaSeconds);
	void UpdateAlertBehavior(float InDeltaSeconds);
	void UpdateFleeingBehavior(float InDeltaSeconds);
	void UpdatePauseLookBackBehavior(float InDeltaSeconds);
	void UpdateEvadingBehavior(float InDeltaSeconds);

	void SetAlertLevel(EHuntAnimalAlertLevel InNewLevel);
	void SetActivity(EHuntAnimalActivity InNewActivity);
	void EnterFleeBurst(const FVector& InThreatLocation);
	void EmitAlarmBark();
	void RecordDangerZone(const FVector& InLocation, float InSeverity);

	bool PickNextForageTarget(FVector& OutTarget);
	bool PickBeddingCoverTarget(FVector& OutTarget);
	bool PickWaterAccessTarget(FVector& OutTarget);
	bool PickEscapeTarget(const FVector& InThreatLocation, float InMinDistCm, float InMaxDistCm, FVector& OutTarget);

	float EvaluatePointCoverScore(const FVector& InWorldPoint, bool& OutWalkable) const;
	float EvaluateDangerZonePenalty(const FVector& InWorldPoint) const;
	bool ProjectPointToGround(const FVector& InPoint, FVector& OutGroundedPoint, float& OutSlopeDeg) const;
	bool HasClearLineOfSight(const FVector& InEyeLocation, const FVector& InTargetLocation, const AActor* InTargetActor) const;
	float SampleLocalWeatherCoverAndConditions(float& OutTimeOfDayHours, float& OutRainIntensity, float& OutWindSpeedMps, float& OutShelterFactor) const;
	void CheckMoveStallRecovery(float InDeltaSeconds);

	UPROPERTY(Transient)
	mutable TObjectPtr<UHuntRoeDeerProfile> RuntimeDefaultProfile;

	FRandomStream BrainRng;
	double BrainTimeSeconds = 0.0;
	uint64 LastProcessedStimulusSequenceId = 0;

	EHuntAnimalAlertLevel AlertLevel = EHuntAnimalAlertLevel::Calm;
	EHuntAnimalActivity Activity = EHuntAnimalActivity::Foraging;
	EHuntAnimalGait DesiredGait = EHuntAnimalGait::Stopped;

	FHuntAnimalNeeds Needs;
	FHuntAnimalTemperament Temperament;
	FHuntPerceivedThreat PerceivedThreat;
	TArray<FHuntDangerZoneMemory> DangerZones;

	FVector CurrentMoveTarget = FVector::ZeroVector;
	FVector DesiredFacingDirection = FVector::ForwardVector;
	FVector HeadLookTarget = FVector::ZeroVector;
	FVector FleeStartLocation = FVector::ZeroVector;
	FVector LastProgressCheckLocation = FVector::ZeroVector;

	float SensoryAccumulatedSeconds = 0.0f;
	float StateTimerSeconds = 0.0f;
	float StateDurationSeconds = 5.0f;
	float AlarmBarkCooldown = 0.0f;
	float BarkVisualPulseTimer = 0.0f;
	float FleeTargetBurstDistanceCm = 13000.0f;
	float ProgressCheckTimer = 0.0f;
	float StalledSeconds = 0.0f;
	float ScanSweepPhase = 0.0f;

	int32 RemainingAlarmBarks = 0;
	int32 ConsecutiveForageBites = 0;
	int32 ConsecutiveFleeBursts = 0;
	int32 AlarmBarksEmittedTotal = 0;
	int32 PauseLookBackCountTotal = 0;

	bool bInitialized = false;
	bool bHasMoveTarget = false;
	bool bHasDesiredFacing = false;
	bool bHasHeadLookTarget = false;
	bool bHasKnownWaterSpot = false;
	bool bIsDeepResting = false;
	bool bIsChewingCud = false;
	bool bRecentlyBarked = false;
	bool bWasInCover = false;
	bool bPendingCoverEdgeScan = false;

	FVector KnownWaterLocation = FVector::ZeroVector;
};
