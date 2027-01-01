// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "HuntCharacterMovementComponent.generated.h"

/** Keeps the swimming movement mode on river grids that have no APhysicsVolume. */
UCLASS()
class UHuntCharacterMovementComponent : public UCharacterMovementComponent
{
	GENERATED_BODY()

public:
	void SetRiverCurrent(const FVector& InCurrent, float InCoupling);
	void ClearRiverCurrent();

protected:
	virtual void PhysSwimming(float DeltaTime, int32 Iterations) override;
	virtual void CalcVelocity(float DeltaTime, float Friction, bool bFluid, float BrakingDeceleration) override;

private:
	FVector TargetCurrent = FVector::ZeroVector;
	FVector Drift = FVector::ZeroVector;
	float CurrentCoupling = 0.f;
};
