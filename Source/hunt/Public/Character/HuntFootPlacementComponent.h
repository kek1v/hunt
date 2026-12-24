// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "HuntFootPlacementComponent.generated.h"

class ACharacter;
class USkeletalMeshComponent;

/**
 * Multi-probe procedural foot placement and ankle roll component.
 *
 * Performs 5 vertical surface probes per foot (center sphere sweep, heel, toe/ball,
 * inner edge, outer edge) relative to the owning character's capsule bottom.
 * Computes smoothed pelvis vertical drop / lateral tilt, per-foot vertical offsets,
 * and Component Space ankle rotations that tilt naturally across slopes and
 * reactively roll the ankle when stepping half-onto small rocks or ledges.
 */
UCLASS(ClassGroup = (Hunt), meta = (BlueprintSpawnableComponent))
class HUNT_API UHuntFootPlacementComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UHuntFootPlacementComponent();

	virtual void TickComponent(float InDeltaTime, ELevelTick InTickType, FActorComponentTickFunction* InThisTickFunction) override;

	/** Master blend alpha in [0, 1] (ramps to 0 in air/swimming). */
	UFUNCTION(BlueprintPure, Category = "Hunt|FootIK")
	float GetFootIKAlpha() const { return CurrentFootIKAlpha; }

	/** Component-space additive pelvis vertical offset (cm). */
	UFUNCTION(BlueprintPure, Category = "Hunt|FootIK")
	FVector GetPelvisIKOffset() const { return FVector(0.0f, 0.0f, CurrentPelvisOffsetZ); }

	/** Component-space additive pelvis roll rotation from unequal foot heights. */
	UFUNCTION(BlueprintPure, Category = "Hunt|FootIK")
	FRotator GetPelvisIKRotation() const { return FRotator(CurrentPelvisRollDeg, 0.0f, 0.0f); }

	/** Component-space additive left foot vertical offset (cm). */
	UFUNCTION(BlueprintPure, Category = "Hunt|FootIK")
	FVector GetLeftFootIKOffset() const { return FVector(0.0f, 0.0f, CurrentLeftFootOffsetZ); }

	/** Component-space additive right foot vertical offset (cm). */
	UFUNCTION(BlueprintPure, Category = "Hunt|FootIK")
	FVector GetRightFootIKOffset() const { return FVector(0.0f, 0.0f, CurrentRightFootOffsetZ); }

	/** Component-space additive left ankle rotation aligning the sole to terrain/rocks. */
	UFUNCTION(BlueprintPure, Category = "Hunt|FootIK")
	FRotator GetLeftFootIKRotation() const { return CurrentLeftFootRotationCS; }

	/** Component-space additive right ankle rotation aligning the sole to terrain/rocks. */
	UFUNCTION(BlueprintPure, Category = "Hunt|FootIK")
	FRotator GetRightFootIKRotation() const { return CurrentRightFootRotationCS; }

	/** Normalized [0, 1] intensity of lateral ankle roll caused by a small rock/edge under the left foot. */
	UFUNCTION(BlueprintPure, Category = "Hunt|FootIK")
	float GetLeftAnkleRollSeverity() const { return LeftAnkleRollSeverity; }

	/** Normalized [0, 1] intensity of lateral ankle roll caused by a small rock/edge under the right foot. */
	UFUNCTION(BlueprintPure, Category = "Hunt|FootIK")
	float GetRightAnkleRollSeverity() const { return RightAnkleRollSeverity; }

	/** Master crouch alpha [0, 1] driven directly from character crouch state. */
	UFUNCTION(BlueprintPure, Category = "Hunt|FootIK")
	float GetCrouchAlpha() const { return CurrentCrouchAlpha; }

	/** Active alpha [0, 1] for moving crouch (fades out as the character settles onto one knee). */
	UFUNCTION(BlueprintPure, Category = "Hunt|FootIK")
	float GetMovingCrouchAlpha() const { return CurrentMovingCrouchAlpha; }

	/** Active alpha [0, 1] for stationary one-knee kneeling idle (RDR2-style crouch). */
	UFUNCTION(BlueprintPure, Category = "Hunt|FootIK")
	float GetKneelAlpha() const { return CurrentKneelAlpha; }

protected:
	virtual void BeginPlay() override;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|FootIK|Bones")
	FName LeftFootBoneName = FName(TEXT("foot_l"));

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|FootIK|Bones")
	FName LeftBallBoneName = FName(TEXT("ball_l"));

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|FootIK|Bones")
	FName RightFootBoneName = FName(TEXT("foot_r"));

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|FootIK|Bones")
	FName RightBallBoneName = FName(TEXT("ball_r"));

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|FootIK|Trace")
	TEnumAsByte<ECollisionChannel> TraceChannel = ECC_Visibility;

	/** Distance above capsule bottom where each vertical probe starts (cm). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|FootIK|Trace", meta = (ClampMin = "10.0", Units = "cm"))
	float TraceUpDistance = 55.0f;

	/** Distance below capsule bottom where each vertical probe ends (cm). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|FootIK|Trace", meta = (ClampMin = "10.0", Units = "cm"))
	float TraceDownDistance = 60.0f;

	/** Sphere sweep radius for the center sole probe to avoid micro-cracks (cm). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|FootIK|Trace", meta = (ClampMin = "1.0", Units = "cm"))
	float CenterSweepRadius = 4.0f;

	/** Backward offset from foot bone to heel probe along foot forward axis (cm). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|FootIK|Trace", meta = (ClampMin = "1.0", Units = "cm"))
	float HeelOffsetCm = 9.0f;

	/** Forward offset from foot bone to toe probe along foot forward axis (cm). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|FootIK|Trace", meta = (ClampMin = "1.0", Units = "cm"))
	float ToeOffsetCm = 14.0f;

	/** Lateral half-width from sole center to inner/outer edge probes (cm). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|FootIK|Trace", meta = (ClampMin = "1.0", Units = "cm"))
	float SoleHalfWidthCm = 6.5f;

	/** Rest height of the ankle/foot bone above the ground plane (cm). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|FootIK|Trace", meta = (ClampMin = "0.0", Units = "cm"))
	float FootBoneBaseHeightZ = 8.5f;

	/** Maximum upward step offset allowed for a single foot (cm). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|FootIK|Limits", meta = (ClampMin = "0.0", Units = "cm"))
	float MaxFootStepUp = 38.0f;

	/** Maximum downward step offset allowed for a single foot (cm). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|FootIK|Limits", meta = (ClampMin = "0.0", Units = "cm"))
	float MaxFootStepDown = 32.0f;

	/** Maximum downward drop allowed for the pelvis to keep the lower foot grounded (cm). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|FootIK|Limits", meta = (ClampMin = "0.0", Units = "cm"))
	float MaxPelvisDrop = 34.0f;

	/** Maximum lateral hip tilt in degrees when feet stand on different heights. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|FootIK|Limits", meta = (ClampMin = "0.0", ClampMax = "12.0"))
	float MaxPelvisRollDegrees = 4.5f;

	/** Maximum toe-up / toe-down ankle pitch alignment in degrees. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|FootIK|Limits", meta = (ClampMin = "0.0", ClampMax = "50.0"))
	float MaxAnklePitchDegrees = 34.0f;

	/** Maximum lateral ankle roll in degrees (including small-rock edge twist). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|FootIK|Limits", meta = (ClampMin = "0.0", ClampMax = "45.0"))
	float MaxAnkleRollDegrees = 30.0f;

	/** Lateral outer-vs-inner height difference (cm) that triggers reactive small-rock ankle roll. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|FootIK|AnkleRoll", meta = (ClampMin = "0.5", Units = "cm"))
	float RockEdgeHeightThreshold = 3.0f;

	/** Multiplier amplifying natural ankle roll across a small rock edge. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|FootIK|AnkleRoll", meta = (ClampMin = "0.0", ClampMax = "2.5"))
	float RockRollAmplification = 1.35f;

	/** Foot lift above capsule ground (cm) above which reactive ankle roll fades out. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|FootIK|AnkleRoll", meta = (ClampMin = "2.0", Units = "cm"))
	float RockRollMaxFootLift = 14.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|FootIK|Smoothing", meta = (ClampMin = "1.0"))
	float FootHeightInterpSpeed = 16.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|FootIK|Smoothing", meta = (ClampMin = "1.0"))
	float FootRotationInterpSpeed = 14.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|FootIK|Smoothing", meta = (ClampMin = "1.0"))
	float PelvisHeightInterpSpeed = 12.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|FootIK|Smoothing", meta = (ClampMin = "1.0"))
	float PelvisRollInterpSpeed = 10.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|FootIK|Smoothing", meta = (ClampMin = "1.0"))
	float AlphaBlendInSpeed = 10.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|FootIK|Smoothing", meta = (ClampMin = "1.0"))
	float AlphaBlendOutSpeed = 12.0f;

	/** Maximum horizontal speed (cm/s) considered stationary for dropping onto one knee while crouched. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|FootIK|Kneel", meta = (ClampMin = "0.0", Units = "cm/s"))
	float KneelMaxMoveSpeed = 12.0f;

	/** Brief settle delay (seconds) after stopping in crouch before dropping onto one knee. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|FootIK|Kneel", meta = (ClampMin = "0.0", Units = "s"))
	float KneelDelaySeconds = 0.20f;

	/** Blend speed for entering/exiting the master crouch pose. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|FootIK|Kneel", meta = (ClampMin = "1.0"))
	float CrouchBlendSpeed = 10.0f;

	/** Weighted blend speed when dropping down onto the right knee. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|FootIK|Kneel", meta = (ClampMin = "1.0"))
	float KneelBlendInSpeed = 5.0f;

	/** Crisp blend speed when rising back to crouch-walk or standing. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|FootIK|Kneel", meta = (ClampMin = "1.0"))
	float KneelBlendOutSpeed = 9.0f;

	/** Sphere sweep radius used to probe terrain/rocks under the kneeling right knee and shin (cm). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|FootIK|Kneel", meta = (ClampMin = "1.0", Units = "cm"))
	float KneelKneeProbeRadius = 6.0f;

	/** Maximum upward pelvis compensation when terrain or a rock rises beneath the kneeling knee (cm). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|FootIK|Kneel", meta = (ClampMin = "0.0", Units = "cm"))
	float KneelMaxPelvisRaise = 26.0f;

	/** Maximum downward pelvis compensation when terrain slopes down beneath the kneeling knee (cm). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|FootIK|Kneel", meta = (ClampMin = "0.0", Units = "cm"))
	float KneelMaxPelvisDrop = 14.0f;

	/** Actor-local (X = Forward, Y = Right) contact point of the kneeling right knee (cm). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|FootIK|Kneel", meta = (Units = "cm"))
	FVector2D KneelRightKneeLocalXY = FVector2D(-1.5, 12.0);

	/** Actor-local (X = Forward, Y = Right) contact point of the kneeling back right foot (cm). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|FootIK|Kneel", meta = (Units = "cm"))
	FVector2D KneelRightFootLocalXY = FVector2D(-42.5, 12.0);

	/** Actor-local (X = Forward, Y = Right) contact point of the kneeling front left foot (cm). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|FootIK|Kneel", meta = (Units = "cm"))
	FVector2D KneelLeftFootLocalXY = FVector2D(27.0, -16.0);

private:
	struct FFootSampleResult
	{
		bool bHasSupport = false;
		float TargetOffsetZ = 0.0f;
		FRotator TargetRotationCS = FRotator::ZeroRotator;
		float RollSeverity = 0.0f;
	};

	FFootSampleResult SampleFootSurface(
		const UWorld* InWorld,
		const ACharacter* InOwnerChar,
		const USkeletalMeshComponent* InMesh,
		const FName& InFootBoneName,
		const FName& InBallBoneName,
		bool bInIsLeftFoot,
		float InCapsuleBottomZ,
		const FVector* InOverrideProbeXY = nullptr,
		float InOverrideBlend = 0.0f) const;

	void ResetOffsetsToZero(float InDeltaTime);

	TWeakObjectPtr<ACharacter> CachedCharacter;

	float CurrentFootIKAlpha = 0.0f;
	float CurrentPelvisOffsetZ = 0.0f;
	float CurrentPelvisRollDeg = 0.0f;
	float CurrentLeftFootOffsetZ = 0.0f;
	float CurrentRightFootOffsetZ = 0.0f;
	FRotator CurrentLeftFootRotationCS = FRotator::ZeroRotator;
	FRotator CurrentRightFootRotationCS = FRotator::ZeroRotator;
	float LeftAnkleRollSeverity = 0.0f;
	float RightAnkleRollSeverity = 0.0f;
	float CurrentCrouchAlpha = 0.0f;
	float CurrentKneelAlpha = 0.0f;
	float CurrentMovingCrouchAlpha = 0.0f;
	float StationaryCrouchTimer = 0.0f;
};
