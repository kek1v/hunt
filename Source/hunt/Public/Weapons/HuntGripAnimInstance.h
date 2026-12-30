#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "HuntGripAnimInstance.generated.h"

/** Final arm pass shared by the retargeted body and the first-person pose. */
UCLASS(Transient, Blueprintable)
class HUNT_API UHuntGripAnimInstance : public UAnimInstance
{
	GENERATED_BODY()

public:
	virtual void NativeInitializeAnimation() override;
	virtual void NativeUpdateAnimation(float DeltaSeconds) override;
	virtual void NativePostEvaluateAnimation() override;

private:
	struct FArm
	{
		int32 Clavicle = INDEX_NONE;
		int32 Shoulder = INDEX_NONE;
		int32 Elbow = INDEX_NONE;
		int32 Wrist = INDEX_NONE;
		int32 ForearmTwistNearElbow = INDEX_NONE;
		int32 ForearmTwistNearWrist = INDEX_NONE;
		double HumerusLength = 0.0;
		double ForearmLength = 0.0;
		FQuat PalmBasis = FQuat::Identity;
		FQuat UpperFromBend = FQuat::Identity;
		FVector FilteredShoulder = FVector::ZeroVector;
		bool bHasBendPlane = false;
		TArray<int32> ClavicleExtras;
		TArray<int32> LimbExtras;
		TArray<int32> FingerBones;
		struct FDigit
		{
			FQuat Grip = FQuat::Identity;
			FQuat Open = FQuat::Identity;
			FQuat Bolt = FQuat::Identity;
		};
		TMap<int32, FDigit> Fingers;
	};
	struct FLeg
	{
		int32 Thigh = INDEX_NONE;
		int32 Calf = INDEX_NONE;
		int32 Foot = INDEX_NONE;
		double ThighLength = 0.0;
		double CalfLength = 0.0;
		TArray<int32> LimbExtras;
		TArray<int32> FootDescendants;
	};
	FArm Arms[2];
	FLeg Legs[2];
	int32 Pelvis = INDEX_NONE;
	TArray<int32> PelvisDescendants;
	TArray<int32> SpineChain;
	FQuat RefSpineUpperCS = FQuat::Identity;
	FQuat RefHeadLeafCS = FQuat::Identity;
	int32 SpineUpper = INDEX_NONE;
	int32 NeckRoot = INDEX_NONE;
	TArray<int32> HeadChain;

	float LastDeltaSeconds = 0.f;
	float CalmWalkAlpha = 0.f;
	bool bHasSmoothedPelvisZ = false;
	double SmoothedPelvisRelZ = 0.0;
	bool bHasSmoothedHeadNod = false;
	double SmoothedHeadNod = 0.0;
	double LastControlPitch = 0.0;
};
