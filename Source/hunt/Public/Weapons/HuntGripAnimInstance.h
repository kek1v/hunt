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
	virtual void NativePostEvaluateAnimation() override;

private:
	struct FArm
	{
		int32 Shoulder = INDEX_NONE;
		int32 Elbow = INDEX_NONE;
		int32 Wrist = INDEX_NONE;
		FQuat PalmBasis = FQuat::Identity;
		TArray<int32> Descendants;
		struct FDigit
		{
			FQuat Grip = FQuat::Identity;
			FQuat Open = FQuat::Identity;
			FQuat Bolt = FQuat::Identity;
		};
		TMap<int32, FDigit> Fingers;
	};
	FArm Arms[2];
	int32 SpineUpper = INDEX_NONE;
	int32 NeckRoot = INDEX_NONE;
	TArray<int32> HeadChain;
};
