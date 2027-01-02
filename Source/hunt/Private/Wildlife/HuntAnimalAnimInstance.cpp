// Copyright Epic Games, Inc. All Rights Reserved.

#include "Wildlife/HuntAnimalAnimInstance.h"
#include "Wildlife/HuntAnimalCharacter.h"
#include "Wildlife/HuntRoeDeerAIComponent.h"

void UHuntAnimalAnimInstance::NativeInitializeAnimation()
{
	Super::NativeInitializeAnimation();

	CachedAnimalOwner = Cast<AHuntAnimalCharacter>(TryGetPawnOwner());
	if (const AHuntAnimalCharacter* Animal = CachedAnimalOwner.Get())
	{
		PreviousYaw = Animal->GetActorRotation().Yaw;
		bHasPreviousYaw = true;
	}
	else
	{
		bHasPreviousYaw = false;
	}
}

void UHuntAnimalAnimInstance::NativeUpdateAnimation(float DeltaSeconds)
{
	Super::NativeUpdateAnimation(DeltaSeconds);

	AHuntAnimalCharacter* Animal = CachedAnimalOwner.Get();
	if (!Animal)
	{
		Animal = Cast<AHuntAnimalCharacter>(TryGetPawnOwner());
		CachedAnimalOwner = Animal;
	}

	if (!Animal)
	{
		return;
	}

	const float SafeDelta = FMath::Max(DeltaSeconds, KINDA_SMALL_NUMBER);
	const float RawSpeed = Animal->GetVelocity().Size2D();
	GroundSpeed = FMath::FInterpTo(GroundSpeed, RawSpeed, DeltaSeconds, 8.0f);

	const float CurrentYaw = Animal->GetActorRotation().Yaw;
	if (bHasPreviousYaw)
	{
		const float RawTurnRate = FMath::FindDeltaAngleDegrees(PreviousYaw, CurrentYaw) / SafeDelta;
		TurnRate = FMath::FInterpTo(TurnRate, RawTurnRate, DeltaSeconds, 7.0f);
	}
	else
	{
		TurnRate = 0.0f;
		bHasPreviousYaw = true;
	}
	PreviousYaw = CurrentYaw;

	bForceRunInPlace = Animal->IsForceRunInPlace();
	bIsGrazing = Animal->IsGrazing();
	bIsRunning = bForceRunInPlace || GroundSpeed >= (RunReferenceSpeed * 0.56f);
	bIsMoving = bForceRunInPlace || GroundSpeed >= 12.0f;
	bIsTurningLeft = bIsMoving && !bIsRunning && TurnRate < -18.0f;
	bIsTurningRight = bIsMoving && !bIsRunning && TurnRate > 18.0f;

	WalkPlayRate = FMath::Clamp(GroundSpeed / FMath::Max(WalkReferenceSpeed, 10.0f), 0.65f, 1.45f);
	RunPlayRate = bForceRunInPlace
		? 1.0f
		: FMath::Clamp(GroundSpeed / FMath::Max(RunReferenceSpeed, 50.0f), 0.78f, 1.48f);

	if (const UHuntRoeDeerAIComponent* Brain = Animal->GetRoeDeerAI())
	{
		AlertLevel = Brain->GetAlertLevel();
		ActivityState = Brain->GetActivity();
		CurrentGait = Brain->GetDesiredGait();
		Awareness = Brain->GetAwareness();
		StressLevel = Brain->GetNeeds().Stress;

		bIsSuspicious = (AlertLevel == EHuntAnimalAlertLevel::Suspicious);
		bIsAlert = (AlertLevel == EHuntAnimalAlertLevel::Alert);
		bIsFleeing = (AlertLevel == EHuntAnimalAlertLevel::Fleeing);
		bIsVigilantScanning = Brain->IsVigilantScanning();
		bIsChewing = Brain->IsChewing();
		bIsBedding = Brain->IsBedding();
		bIsSleeping = Brain->IsSleeping();
		bIsDrinking = Brain->IsDrinking();
		bIsBarking = Brain->IsBarking();
		bIsWalkGrazing = bIsMoving && !bIsRunning && (ActivityState == EHuntAnimalActivity::BrowsingMove);

		float TargetLookYaw = 0.0f;
		float TargetLookPitch = 0.0f;
		float TargetLookAlpha = 0.0f;
		if (Brain->HasHeadLookTarget() && !bIsRunning)
		{
			const FVector EyeLoc = Animal->GetActorLocation() + FVector(0.0, 0.0, 42.0);
			const FVector ToLook = Brain->GetHeadLookTarget() - EyeLoc;
			if (!ToLook.IsNearlyZero(10.0))
			{
				const FRotator WorldLookRot = ToLook.Rotation();
				const FRotator DeltaRot = (WorldLookRot - Animal->GetActorRotation()).GetNormalized();
				TargetLookYaw = FMath::Clamp(static_cast<float>(DeltaRot.Yaw), -75.0f, 75.0f);
				TargetLookPitch = FMath::Clamp(static_cast<float>(DeltaRot.Pitch), -35.0f, 35.0f);
				TargetLookAlpha = 1.0f;
			}
		}

		HeadLookYaw = FMath::FInterpTo(HeadLookYaw, TargetLookYaw, DeltaSeconds, 6.5f);
		HeadLookPitch = FMath::FInterpTo(HeadLookPitch, TargetLookPitch, DeltaSeconds, 6.5f);
		HeadLookAlpha = FMath::FInterpTo(HeadLookAlpha, TargetLookAlpha, DeltaSeconds, 5.5f);
	}
	else
	{
		AlertLevel = EHuntAnimalAlertLevel::Calm;
		ActivityState = bIsGrazing ? EHuntAnimalActivity::Foraging : EHuntAnimalActivity::Idle;
		CurrentGait = bIsRunning ? EHuntAnimalGait::BoundFlee : (bIsMoving ? EHuntAnimalGait::Walk : EHuntAnimalGait::Stopped);
		Awareness = 0.0f;
		StressLevel = 0.0f;
		bIsSuspicious = false;
		bIsAlert = false;
		bIsFleeing = false;
		bIsVigilantScanning = false;
		bIsChewing = false;
		bIsBedding = false;
		bIsSleeping = false;
		bIsDrinking = false;
		bIsBarking = false;
		bIsWalkGrazing = false;
		HeadLookYaw = FMath::FInterpTo(HeadLookYaw, 0.0f, DeltaSeconds, 6.0f);
		HeadLookPitch = FMath::FInterpTo(HeadLookPitch, 0.0f, DeltaSeconds, 6.0f);
		HeadLookAlpha = FMath::FInterpTo(HeadLookAlpha, 0.0f, DeltaSeconds, 6.0f);
	}
}
