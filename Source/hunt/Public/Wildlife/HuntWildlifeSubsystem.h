// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Wildlife/HuntRoeDeerProfile.h"
#include "Wildlife/HuntWildlifeTypes.h"
#include "HuntWildlifeSubsystem.generated.h"

class AActor;
class AHuntAnimalCharacter;

/**
 * World-level wildlife ecology, sensory stimulus bus, scent trail tracker, and social group hub.
 * Coordinates roe deer perception with weather (wind/scent/visibility/noise/lightning), water,
 * player locomotion, and weapon acoustics without per-tick actor searches.
 */
UCLASS()
class HUNT_API UHuntWildlifeSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	static constexpr int32 MaxActiveStimuli = 128;
	static constexpr int32 MaxScentTrailNodes = 96;
	static constexpr double StimulusRetentionSeconds = 4.5;

	virtual bool ShouldCreateSubsystem(UObject* InOuter) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;
	virtual void Tick(float InDeltaTime) override;
	virtual TStatId GetStatId() const override;
	virtual bool IsTickable() const override;

	/** Advances deterministic wildlife world state (stimuli pruning, scent trails, player noise). */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Wildlife|AI")
	void AdvanceSimulation(float InDeltaSeconds);

	/** Registers a wildlife character with the subsystem (called automatically in BeginPlay). */
	void RegisterAnimal(AHuntAnimalCharacter* InAnimal);

	/** Unregisters a wildlife character (called automatically in EndPlay). */
	void UnregisterAnimal(AHuntAnimalCharacter* InAnimal);

	/** Registers an explicit threat actor (primarily for tests or non-player hunters). */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Wildlife|AI")
	void RegisterThreatActor(AActor* InThreatActor);

	/** Unregisters an explicit threat actor. */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Wildlife|AI")
	void UnregisterThreatActor(AActor* InThreatActor);

	/** Allocates a fresh unique social group id for spawning small roe deer family groups. */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Wildlife|AI")
	int32 AllocateGroupId();

	/** Publishes a discrete sensory stimulus (gunshot, footstep, splash, alarm bark, thunder, etc.). */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Wildlife|AI")
	void EmitStimulus(const FHuntWildlifeStimulus& InStimulus);

	/** Convenience helper to emit a discrete acoustic or shock stimulus. */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Wildlife|AI")
	void EmitSimpleStimulus(
		const FVector& InWorldLocation,
		EHuntStimulusKind InKind,
		float InIntensity,
		float InMaxRangeCm,
		AActor* InSourceActor = nullptr,
		FVector InDirection = FVector::ZeroVector,
		int32 InSourceGroupId = -1);

	/** Checks a ballistic flight segment against nearby wildlife to emit supersonic near-miss startle stimuli. */
	void NotifyBulletTrajectorySegment(const FVector& InSegmentStartCm, const FVector& InSegmentEndCm, AActor* InInstigator);

	/** Evaluates combined scent intensity [0..1] at InReceiverLocation from live threats and wind-drifted scent trails. */
	float SampleScentAtLocation(
		const FVector& InReceiverLocation,
		const FHuntWildlifeOlfactionConfig& InConfig,
		FVector& OutScentOriginLocation,
		TWeakObjectPtr<AActor>& OutSourceActor) const;

	/** Evaluates scent intensity [0..1] from a single source point at InSourceLocation toward InReceiverLocation. */
	float EvaluateSingleScentSource(
		const FVector& InSourceLocation,
		const FVector& InReceiverLocation,
		float InBaseStrength,
		const FHuntWildlifeOlfactionConfig& InConfig) const;

	/** Gathers all active live threat actors (player pawn + explicitly registered threats). */
	void GetActiveThreatActors(TArray<AActor*>& OutThreats) const;

	/** Gathers active stimuli emitted after InLastProcessedSequenceId within InMaxRangeCm of InLocation. */
	void QueryStimuliNearLocation(
		const FVector& InLocation,
		float InMaxRangeCm,
		uint64 InLastProcessedSequenceId,
		TArray<FHuntWildlifeStimulus>& OutStimuli) const;

	/** Gathers live registered animals matching InGroupId (excluding InExcludeActor). */
	void GetGroupMembers(int32 InGroupId, TArray<AHuntAnimalCharacter*>& OutMembers, const AActor* InExcludeActor = nullptr) const;

	/** Gathers all live registered animals within InRadiusCm of InLocation (excluding InExcludeActor). */
	void GetAnimalsInRadius(
		const FVector& InLocation,
		float InRadiusCm,
		TArray<AHuntAnimalCharacter*>& OutAnimals,
		const AActor* InExcludeActor = nullptr) const;

	/** Returns the nearest registered animal to InLocation and its distance in cm. */
	AHuntAnimalCharacter* FindNearestAnimal(const FVector& InLocation, float& OutDistanceCm) const;

	/** Returns total count of currently valid registered wildlife characters. */
	UFUNCTION(BlueprintPure, Category = "Hunt|Wildlife|AI")
	int32 GetRegisteredAnimalCount() const;

	/** Returns current simulation clock used for stimuli and scent timestamps. */
	UFUNCTION(BlueprintPure, Category = "Hunt|Wildlife|AI")
	double GetSimulationTimeSeconds() const { return SimulationTimeSeconds; }

	/** Returns read-only view of lingering scent trail nodes (for debug drawing and tests). */
	const TArray<FHuntScentTrailNode>& GetScentTrailNodes() const { return ScentTrailNodes; }

	/** Spawns one or more wild roe deer ahead of the active player (or at InOriginLocation). */
	int32 SpawnWildRoeDeerGroup(int32 InCount, float InDistanceMeters, const FVector* InOriginOverride = nullptr);

	/** Formats a compact status summary of nearest wildlife for ShowDebug and diagnostics. */
	UFUNCTION(BlueprintPure, Category = "Hunt|Wildlife|AI")
	FString BuildDebugSummaryString(const FVector& InReferenceLocation) const;

private:
	UFUNCTION()
	void HandleWeatherLightningStrike(const FVector& InStrikeWorldLocation, float InIntensity, float InThunderDelaySeconds);

	void UpdatePlayerAcousticsAndScent(float InDeltaSeconds);
	void PruneExpiredData();
	void PushUrgentStimulusImmediate(const FHuntWildlifeStimulus& InStimulus);
	bool IsUrgentStimulusKind(EHuntStimulusKind InKind) const;
	void DrawDebugWorldOverlay() const;

	TArray<TWeakObjectPtr<AHuntAnimalCharacter>> RegisteredAnimals;
	TArray<TWeakObjectPtr<AActor>> ExplicitThreatActors;
	TArray<FHuntWildlifeStimulus> ActiveStimuli;
	TArray<FHuntScentTrailNode> ScentTrailNodes;

	TMap<TWeakObjectPtr<AActor>, FVector> LastScentDropLocations;
	TMap<TWeakObjectPtr<AActor>, double> LastScentDropTimes;

	double SimulationTimeSeconds = 0.0;
	uint64 NextStimulusSequenceId = 1;
	float PlayerAcousticTimer = 0.0f;
	float ScentSampleTimer = 0.0f;
	int32 NextGroupId = 1;
	bool bBoundToWeatherLightning = false;
	bool bWasPlayerInAir = false;
};
