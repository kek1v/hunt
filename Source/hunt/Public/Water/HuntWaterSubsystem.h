// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "HuntWaterSubsystem.generated.h"

class AHuntWaterBody;

/**
 * Snapshot result of querying water volume state at a world-space point.
 */
USTRUCT(BlueprintType)
struct HUNT_API FHuntWaterQueryResult
{
	GENERATED_BODY()

	/** True when the queried point lies horizontally inside a water body and above its floor cutoff. */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Water")
	bool bInWater = false;

	/** Animated water surface height in world Z (cm). */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Water")
	float SurfaceHeightZ = 0.0f;

	/** Positive immersion depth below the water surface in cm (0 when above surface). */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Water")
	float ImmersionDepth = 0.0f;

	/** World-space river or drift current velocity in cm/s. */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Water")
	FVector FlowVelocity = FVector::ZeroVector;

	/** Normalized cross-channel factor: 0 at bank edge, 1 at channel center. */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Water")
	float ChannelCenterFactor = 1.0f;

	/** Weak reference to the winning water body at this point. */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Water")
	TWeakObjectPtr<AHuntWaterBody> WaterBody;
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
 * World-level registry and query hub for lakes, flowing rivers, and frame wave disturbers.
 * Avoids GetAllActorsOfClass calls in gameplay ticks.
 */
UCLASS()
class HUNT_API UHuntWaterSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	void RegisterWaterBody(AHuntWaterBody* InWaterBody);
	void UnregisterWaterBody(AHuntWaterBody* InWaterBody);

	/** Queries the highest overlapping water body at InWorldLocation. Returns true if inside a water footprint. */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Water")
	bool QueryWaterAtLocation(const FVector& InWorldLocation, FHuntWaterQueryResult& OutResult) const;

	/** Queues a wave disturber for the GPU shallow-water simulator to consume this frame. */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Water")
	void SubmitWaterDisturber(const FHuntWaterDisturber& InDisturber);

	/** Moves all queued disturbers into OutDisturbers and clears the queue for the next frame. */
	void ConsumeFrameDisturbers(TArray<FHuntWaterDisturber>& OutDisturbers);

	UFUNCTION(BlueprintPure, Category = "Hunt|Water")
	int32 GetRegisteredWaterBodyCount() const;

private:
	mutable TArray<TWeakObjectPtr<AHuntWaterBody>> RegisteredWaterBodies;
	TArray<FHuntWaterDisturber> PendingDisturbers;
};
