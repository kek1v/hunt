// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "HuntAnimalAnimInstance.generated.h"

class AHuntAnimalCharacter;

/**
 * Shared animation instance base class for Hunt quadruped wildlife (roe deer, etc.).
 * Exposes smoothed locomotion and turning variables consumed by Animation Blueprint state machines.
 */
UCLASS()
class HUNT_API UHuntAnimalAnimInstance : public UAnimInstance
{
	GENERATED_BODY()

public:
	virtual void NativeInitializeAnimation() override;
	virtual void NativeUpdateAnimation(float DeltaSeconds) override;

protected:
	/** Reference walking speed (cm/s) matching play rate 1.0 for the walk cycle. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Wildlife|Animation", meta = (ClampMin = "10.0"))
	float WalkReferenceSpeed = 135.0f;

	/** Reference running speed (cm/s) matching play rate 1.0 for the run cycle. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Wildlife|Animation", meta = (ClampMin = "50.0"))
	float RunReferenceSpeed = 440.0f;

	/** Current smoothed horizontal movement speed in cm/s. */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Wildlife|Animation")
	float GroundSpeed = 0.0f;

	/** Smoothed yaw turn rate in deg/s (positive = right, negative = left). */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Wildlife|Animation")
	float TurnRate = 0.0f;

	/** True while walking or running. */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Wildlife|Animation")
	bool bIsMoving = false;

	/** True while running (either fast locomotion or RunInPlace mode). */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Wildlife|Animation")
	bool bIsRunning = false;

	/** True while noticeably turning left at walking pace. */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Wildlife|Animation")
	bool bIsTurningLeft = false;

	/** True while noticeably turning right at walking pace. */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Wildlife|Animation")
	bool bIsTurningRight = false;

	/** True while paused to graze at a waypoint. */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Wildlife|Animation")
	bool bIsGrazing = false;

	/** True when owner is configured to run in place. */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Wildlife|Animation")
	bool bForceRunInPlace = false;

	/** Play rate multiplier for walk cycle to minimize foot sliding. */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Wildlife|Animation")
	float WalkPlayRate = 1.0f;

	/** Play rate multiplier for run cycle. */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Wildlife|Animation")
	float RunPlayRate = 1.0f;

private:
	TWeakObjectPtr<AHuntAnimalCharacter> CachedAnimalOwner;
	float PreviousYaw = 0.0f;
	bool bHasPreviousYaw = false;
};
