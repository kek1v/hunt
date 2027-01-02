// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "Wildlife/HuntWildlifeTypes.h"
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

	/** Current wildlife threat alert tier for alert/tense posture blending. */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Wildlife|AI")
	EHuntAnimalAlertLevel AlertLevel = EHuntAnimalAlertLevel::Calm;

	/** Current fine-grained behavioral activity driving Idle/Graze/Scan/Rest/Flee state transitions. */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Wildlife|AI")
	EHuntAnimalActivity ActivityState = EHuntAnimalActivity::Idle;

	/** Active locomotion gait requested by wildlife AI. */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Wildlife|AI")
	EHuntAnimalGait CurrentGait = EHuntAnimalGait::Stopped;

	/** Unified threat awareness [0..1]. */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Wildlife|AI")
	float Awareness = 0.0f;

	/** Acute stress level [0..1]. */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Wildlife|AI")
	float StressLevel = 0.0f;

	/** True while frozen in Suspicious freeze-and-stare state. */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Wildlife|AI")
	bool bIsSuspicious = false;

	/** True while in Alert / AlarmBarking state. */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Wildlife|AI")
	bool bIsAlert = false;

	/** True while in Fleeing / Evading state. */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Wildlife|AI")
	bool bIsFleeing = false;

	/** True while actively lifting head to scan surroundings (maps to IdleLookAround). */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Wildlife|AI")
	bool bIsVigilantScanning = false;

	/** True while chewing cud during scan or bedding (maps to IdleChew). */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Wildlife|AI")
	bool bIsChewing = false;

	/** True while lying down resting in cover (maps to GoToRest / IdleRest / RestToGoBackUp). */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Wildlife|AI")
	bool bIsBedding = false;

	/** True while deeply asleep during a long safe bedding bout (maps to IdleSleep). */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Wildlife|AI")
	bool bIsSleeping = false;

	/** True while drinking at shallow water edge. */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Wildlife|AI")
	bool bIsDrinking = false;

	/** True during the pulse of an alarm bark vocalization. */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Wildlife|AI")
	bool bIsBarking = false;

	/** True while moving slowly between bites (maps to WalkGraze). */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Wildlife|AI")
	bool bIsWalkGrazing = false;

	/** Smoothed relative head/neck look yaw (degrees, [-75..75]) toward threat or vigilance scan point. */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Wildlife|AI")
	float HeadLookYaw = 0.0f;

	/** Smoothed relative head/neck look pitch (degrees, [-35..35]). */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Wildlife|AI")
	float HeadLookPitch = 0.0f;

	/** Blend weight [0..1] for procedural neck/head look-at control in Animation Blueprints. */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Wildlife|AI")
	float HeadLookAlpha = 0.0f;

private:
	TWeakObjectPtr<AHuntAnimalCharacter> CachedAnimalOwner;
	float PreviousYaw = 0.0f;
	bool bHasPreviousYaw = false;
};
