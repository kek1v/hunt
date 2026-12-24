// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "HuntAnimalCharacter.generated.h"

/**
 * Simple behavior mode for wildlife actors during the vertical slice.
 */
UENUM(BlueprintType)
enum class EHuntAnimalBehaviorMode : uint8
{
	Idle,
	PatrolWaypoints,
	RunInPlace
};

/**
 * Base wildlife character with physical collisions, proactive obstacle avoidance,
 * terrain slope alignment, grass/foliage bending registration, and water ripple impulses.
 */
UCLASS()
class HUNT_API AHuntAnimalCharacter : public ACharacter
{
	GENERATED_BODY()

public:
	AHuntAnimalCharacter();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float DeltaSeconds) override;

	UFUNCTION(BlueprintPure, Category = "Hunt|Wildlife")
	EHuntAnimalBehaviorMode GetBehaviorMode() const { return BehaviorMode; }

	UFUNCTION(BlueprintCallable, Category = "Hunt|Wildlife")
	void SetBehaviorMode(EHuntAnimalBehaviorMode NewMode);

	UFUNCTION(BlueprintPure, Category = "Hunt|Wildlife")
	bool IsForceRunInPlace() const { return BehaviorMode == EHuntAnimalBehaviorMode::RunInPlace; }

	UFUNCTION(BlueprintPure, Category = "Hunt|Wildlife")
	bool IsGrazing() const { return bIsGrazing; }

protected:
	/** Active behavior mode (idle, patrolling world waypoints, or running in place). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hunt|Wildlife")
	EHuntAnimalBehaviorMode BehaviorMode = EHuntAnimalBehaviorMode::PatrolWaypoints;

	/** World-space patrol waypoints followed in sequence. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hunt|Wildlife")
	TArray<FVector> PatrolWaypoints;

	/** Loop seamlessly back to waypoint 0 after reaching the final waypoint. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hunt|Wildlife")
	bool bLoopPatrol = true;

	/** Walking speed in cm/s. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hunt|Wildlife", meta = (ClampMin = "10.0"))
	float WalkSpeed = 135.0f;

	/** Running speed in cm/s. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hunt|Wildlife", meta = (ClampMin = "50.0"))
	float RunSpeed = 440.0f;

	/** Distance (cm) at which a patrol waypoint is considered reached. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hunt|Wildlife", meta = (ClampMin = "15.0"))
	float WaypointAcceptanceRadius = 90.0f;

	/** Pause duration (seconds) to graze at each waypoint. 0 keeps walking continuously. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hunt|Wildlife", meta = (ClampMin = "0.0"))
	float WaypointPauseDuration = 0.0f;

	/** Look-ahead distance (cm) for proactive obstacle avoidance traces. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hunt|Wildlife", meta = (ClampMin = "50.0"))
	float ObstacleAvoidanceDistance = 175.0f;

	/** Width multiplier passed to the shared foliage bending MPC. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hunt|Wildlife|Foliage", meta = (ClampMin = "0.1"))
	float GrassBendWidthScale = 1.15f;

	/** Bending strength multiplier passed to the shared foliage bending MPC. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hunt|Wildlife|Foliage", meta = (ClampMin = "0.0"))
	float GrassBendStrength = 1.15f;

	/** Interpolation speed when tilting the mesh to follow terrain slope. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hunt|Wildlife|Grounding", meta = (ClampMin = "0.5"))
	float SlopeAlignInterpSpeed = 6.0f;

	/** Maximum terrain slope tilt angle (degrees) applied to the visual mesh. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hunt|Wildlife|Grounding", meta = (ClampMin = "0.0", ClampMax = "45.0"))
	float MaxSlopeAlignAngle = 28.0f;

	/** Minimum interval (seconds) between water ripple impulses while in water. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hunt|Wildlife|Water", meta = (ClampMin = "0.05"))
	float WaterRippleInterval = 0.28f;

	/** Enables tilting the visual mesh smoothly along local terrain slope. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hunt|Wildlife|Grounding")
	bool bUseSlopeAlignment = true;

private:
	void UpdateBehavior(float DeltaSeconds);
	FVector ComputeAvoidanceDirection(const FVector& DesiredDir) const;
	void UpdateSlopeAlignment(float DeltaSeconds);
	void UpdateWaterInteraction(float DeltaSeconds);

	int32 CurrentWaypointIndex = 0;
	float PauseTimer = 0.0f;
	float WaterRippleCooldown = 0.0f;
	bool bIsGrazing = false;
	FQuat BaseMeshRelativeQuat = FQuat::Identity;
	FQuat SmoothedSlopeTiltQuat = FQuat::Identity;
};
