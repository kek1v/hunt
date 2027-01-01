// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "HuntWaterSubsystem.generated.h"

class AActor;
class AHuntWaterBody;
class AShallowWaterRiver;
class UBakedShallowWaterSimulationComponent;
class UHuntRiverHydrologyProfile;
class UMaterialParameterCollection;
class UWaterBodyComponent;

/**
 * Snapshot result of querying the single authoritative river/lake flow field at a world-space point.
 * Visuals, player/animal movement, buoyancy, audio, tracks, and impact hooks all consume this struct.
 */
USTRUCT(BlueprintType)
struct HUNT_API FHuntWaterQueryResult
{
	GENERATED_BODY()

	/** True when the queried point lies horizontally inside a water body and above its floor cutoff. */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Water")
	bool bInWater = false;

	/** True when values came directly from a baked Shallow Water River simulation grid. */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Water")
	bool bFromBakedShallowWater = false;

	/** Animated water surface height in world Z (cm). */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Water")
	float SurfaceHeightZ = 0.0f;

	/** Riverbed or lakebed height in world Z (cm). */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Water")
	float BedHeightZ = 0.0f;

	/** Total water column depth from surface to bed in cm. */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Water")
	float WaterColumnDepth = 0.0f;

	/** Positive immersion depth below the water surface at the queried Z in cm (0 when above surface). */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Water")
	float ImmersionDepth = 0.0f;

	/** Water surface normal in world space. */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Water")
	FVector SurfaceNormal = FVector::UpVector;

	/** Depth-profiled world-space water velocity at the queried point in cm/s. */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Water")
	FVector FlowVelocity = FVector::ZeroVector;

	/** Surface-level world-space water velocity in cm/s (maximum vertical profile speed). */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Water")
	FVector SurfaceFlowVelocity = FVector::ZeroVector;

	/** Magnitude of FlowVelocity in meters per second (m/s). */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Water")
	float FlowSpeedMetersPerSec = 0.0f;

	/** Normalized cross-channel factor: 0 at bank edge, 1 at channel center/thalweg. */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Water")
	float ChannelCenterFactor = 1.0f;

	/** Normalized riffle intensity [0..1]: 0 = calm deep pool, 1 = fast shallow riffle. */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Water")
	float RiffleFactor = 0.0f;

	/** Normalized turbulence / air-entrainment / foam intensity [0..1]. */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Water")
	float Turbulence = 0.0f;

	/** Normalized recirculation / vorticity strength behind boulders and bends [0..1]. */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Water")
	float EddyFactor = 0.0f;

	/** Normalized acoustic energy [0..1] for river audio and wildlife noise masking. */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Water")
	float AmbientNoiseLevel = 0.0f;

	/** Rate (1/s) at which footprints/tracks fade inside this water point. */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Water")
	float TrackWashoutRate = 0.0f;

	/** Weak reference to the legacy analytic water body, if it produced this result. */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Water")
	TWeakObjectPtr<AHuntWaterBody> WaterBody;

	/** Weak reference to the official UE Water body component, if it produced this result. */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Water")
	TWeakObjectPtr<UWaterBodyComponent> OfficialWaterBody;
};

/**
 * Single world-space wave impulse submitted by players, animals, or floating debris.
 */
USTRUCT(BlueprintType)
struct HUNT_API FHuntWaterDisturber
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, Category = "Hunt|Water")
	FVector WorldLocation = FVector::ZeroVector;

	/** Effective impulse radius in world cm. */
	UPROPERTY(BlueprintReadWrite, Category = "Hunt|Water")
	float Radius = 55.0f;

	/** Signed impulse amplitude (negative depresses surface before outward ring expansion). */
	UPROPERTY(BlueprintReadWrite, Category = "Hunt|Water")
	float Strength = 1.0f;
};

/**
 * World-level single authoritative flow-field hub for rivers, lakes, dynamic ripples,
 * audio/AI masking hooks, and track washout rates.
 * Designed for large maps and World Partition streaming (no per-tick GetAllActorsOfClass).
 */
UCLASS()
class HUNT_API UHuntWaterSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;

	void RegisterWaterBody(AHuntWaterBody* InWaterBody);
	void UnregisterWaterBody(AHuntWaterBody* InWaterBody);

	/** Registers a baked shallow-water simulation component (safe for streamed/spawned river domains). */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Water")
	void RegisterBakedShallowWaterComponent(UBakedShallowWaterSimulationComponent* InBakedComponent);

	/** Re-scans currently loaded actors for baked shallow-water simulation domains and clears polygon caches. */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Water")
	void RefreshWaterSources();

	/** Overrides the hydrology profile driving vertical velocity profiling, riffles, noise, and track washout. */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Water")
	void SetHydrologyProfile(UHuntRiverHydrologyProfile* InProfile);

	/** Returns the active hydrology profile (lazily creating a default instance if unset). */
	UFUNCTION(BlueprintPure, Category = "Hunt|Water")
	UHuntRiverHydrologyProfile* GetHydrologyProfile() const;

	/** Primary single-source-of-truth query returning flow, depth, eddies, turbulence, noise, and washout. */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Water")
	bool QueryFlowFieldAtLocation(const FVector& InWorldLocation, FHuntWaterQueryResult& OutResult) const;

	/** Backwards-compatible alias forwarding directly to QueryFlowFieldAtLocation. */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Water")
	bool QueryWaterAtLocation(const FVector& InWorldLocation, FHuntWaterQueryResult& OutResult) const;

	/** Routes a splash/footstep/projectile impact into the local near-player ShallowWaterSubsystem and disturber queue. */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Water")
	void RegisterWaterImpact(const FVector& InWorldLocation, const FVector& InImpactVelocity, float InImpactRadius = 45.0f);

	/** Returns normalized river ambient noise [0..1] for procedural audio and AI hearing masking. */
	UFUNCTION(BlueprintPure, Category = "Hunt|Water")
	float GetRiverAmbientNoiseAtLocation(const FVector& InWorldLocation) const;

	/** Returns track washout rate (1/s) at InWorldLocation driven by depth and current speed. */
	UFUNCTION(BlueprintPure, Category = "Hunt|Water")
	float GetTrackWashoutRateAtLocation(const FVector& InWorldLocation) const;

	/** Queues a wave disturber for legacy consumers if present. */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Water")
	void SubmitWaterDisturber(const FHuntWaterDisturber& InDisturber);

	/** Moves all queued disturbers into OutDisturbers and clears the queue for the next frame. */
	void ConsumeFrameDisturbers(TArray<FHuntWaterDisturber>& OutDisturbers);

	UFUNCTION(BlueprintPure, Category = "Hunt|Water")
	int32 GetRegisteredWaterBodyCount() const;

	UFUNCTION(BlueprintPure, Category = "Hunt|Water")
	int32 GetBakedDomainCount() const;

#if WITH_EDITOR
	/** Switches an AShallowWaterRiver into LiveSim mode, rebuilds its Niagara solver, and re-registers it. */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Water|Editor")
	static bool ResetAndSimulateShallowWaterRiver(AShallowWaterRiver* InRiverActor);

	/** Bakes an AShallowWaterRiver into textures + sparse CPU grid and switches to WaterComponentWithBakedSim. */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Water|Editor")
	static bool BakeShallowWaterRiver(AShallowWaterRiver* InRiverActor);

	/** Returns true when any water body linked to InRiverActor has valid baked shallow-water CPU grid data. */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Water|Editor")
	static bool HasValidBakedShallowWaterData(const AShallowWaterRiver* InRiverActor, FIntPoint& OutNumCells, FVector2D& OutWorldSize);
#endif

private:
	struct FCachedBakedSimDomain
	{
		TWeakObjectPtr<UBakedShallowWaterSimulationComponent> Component;
		FBox2D WorldBoundsXY = FBox2D(ForceInit);
		float ApproxCellSizeCm = 50.0f;
	};

	struct FCachedLakeContour
	{
		TArray<FVector2D> PointsXY;
		FBox2D BoundsXY = FBox2D(ForceInit);
		int32 CachedSplinePointCount = 0;
		float CachedSplineLength = 0.0f;
	};

	void HandleActorSpawned(AActor* InActor);
	void HandleWaterBodyAdded(UWaterBodyComponent* InWaterBodyComponent);
#if WITH_EDITOR
	void HandleWorldCleanup(UWorld* InWorld, bool bSessionEnded, bool bCleanupResources);
#endif
	void CacheBakedComponent(UBakedShallowWaterSimulationComponent* InBakedComponent);
	void EnsureDefaultHydrologyProfile() const;

	bool SampleBakedDomains(const FVector& InWorldLocation, const UHuntRiverHydrologyProfile& InProfile, FHuntWaterQueryResult& OutResult, float& OutEdgeWeight) const;
	bool SampleOfficialWaterBodies(const FVector& InWorldLocation, const UHuntRiverHydrologyProfile& InProfile, FHuntWaterQueryResult& OutResult) const;
	bool SampleLegacyWaterBodies(const FVector& InWorldLocation, FHuntWaterQueryResult& OutResult) const;

	bool IsPointInsideLakeContour(const UWaterBodyComponent* InWaterBodyComp, const FVector& InWorldLocation, float& OutDistToEdge) const;
	void FinalizeDerivedMetrics(const FVector& InWorldLocation, const UHuntRiverHydrologyProfile& InProfile, FHuntWaterQueryResult& InOutResult) const;

	mutable TArray<TWeakObjectPtr<AHuntWaterBody>> RegisteredWaterBodies;
	mutable TArray<FCachedBakedSimDomain> CachedBakedSimDomains;
	mutable TMap<TWeakObjectPtr<const UWaterBodyComponent>, FCachedLakeContour> CachedLakeContours;

	UPROPERTY(Transient)
	mutable TObjectPtr<UHuntRiverHydrologyProfile> HydrologyProfile;

	// Only grid rivers use the analytic impact rings. The material ages them without a CPU tick.
	UPROPERTY(Transient)
	TObjectPtr<UMaterialParameterCollection> RiverImpactMPC;
	int32 NextRiverImpact = 0;

	TArray<FHuntWaterDisturber> PendingDisturbers;
	FDelegateHandle ActorSpawnedDelegateHandle;
	FDelegateHandle WaterBodyAddedDelegateHandle;
#if WITH_EDITOR
	FDelegateHandle WorldCleanupDelegateHandle;
#endif
};
