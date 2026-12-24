// Copyright Epic Games, Inc. All Rights Reserved.

#include "Wildlife/HuntAnimalAnimInstance.h"
#include "Wildlife/HuntAnimalCharacter.h"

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
	bIsRunning = bForceRunInPlace || GroundSpeed >= (RunReferenceSpeed * 0.62f);
	bIsMoving = bForceRunInPlace || GroundSpeed >= 12.0f;
	bIsTurningLeft = bIsMoving && !bIsRunning && TurnRate < -18.0f;
	bIsTurningRight = bIsMoving && !bIsRunning && TurnRate > 18.0f;

	WalkPlayRate = FMath::Clamp(GroundSpeed / FMath::Max(WalkReferenceSpeed, 10.0f), 0.70f, 1.45f);
	RunPlayRate = bForceRunInPlace
		? 1.0f
		: FMath::Clamp(GroundSpeed / FMath::Max(RunReferenceSpeed, 50.0f), 0.85f, 1.40f);
}
