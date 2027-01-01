// Copyright Epic Games, Inc. All Rights Reserved.

#include "HuntCharacterMovementComponent.h"
#include "GameFramework/PhysicsVolume.h"

void UHuntCharacterMovementComponent::SetRiverCurrent(const FVector& InCurrent, float InCoupling)
{
	TargetCurrent = FVector(InCurrent.X, InCurrent.Y, 0.0);
	CurrentCoupling = FMath::Max(0.1f, InCoupling);
}

void UHuntCharacterMovementComponent::ClearRiverCurrent()
{
	CurrentCoupling = 0.f;
	Drift = FVector::ZeroVector;
}

void UHuntCharacterMovementComponent::PhysSwimming(float DeltaTime, int32 Iterations)
{
	if (CurrentCoupling > 0.f && !GetPhysicsVolume()->bWaterVolume)
	{
		// The grid drives buoyancy. Reuse UE's swept 3D movement and slide response without
		// PhysSwimming switching to Falling on every frame outside a water volume.
		Super::PhysFlying(DeltaTime, Iterations);
		return;
	}
	Super::PhysSwimming(DeltaTime, Iterations);
}

void UHuntCharacterMovementComponent::CalcVelocity(float DeltaTime, float Friction, bool bFluid, float BrakingDeceleration)
{
	if (CurrentCoupling <= 0.f || (!IsSwimming() && !IsMovingOnGround()))
	{
		Super::CalcVelocity(DeltaTime, Friction, bFluid, BrakingDeceleration);
		return;
	}

	// Apply input, braking and speed limits in the moving water's frame. Keep buoyancy
	// independent of horizontal braking. A wader with planted feet can hold position.
	const bool bFloating = IsSwimming() && !GetPhysicsVolume()->bWaterVolume;
	const double VerticalSpeed = Velocity.Z;
	Velocity -= Drift;
	if (bFloating)
	{
		Velocity.Z = 0.0;
	}
	Super::CalcVelocity(DeltaTime, Friction, bFluid, BrakingDeceleration);
	if (bFloating)
	{
		Velocity.Z = VerticalSpeed;
	}
	const FVector Target = IsMovingOnGround() && Acceleration.IsNearlyZero() ? FVector::ZeroVector : TargetCurrent;
	Drift = FMath::Lerp(Drift, Target, 1.f - FMath::Exp(-CurrentCoupling * DeltaTime));
	Velocity += Drift;
}
