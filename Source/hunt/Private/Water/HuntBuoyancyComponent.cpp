// Copyright Epic Games, Inc. All Rights Reserved.

#include "Water/HuntBuoyancyComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Water/HuntWaterSubsystem.h"

UHuntBuoyancyComponent::UHuntBuoyancyComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = true;
	PrimaryComponentTick.TickGroup = TG_PrePhysics;
}

void UHuntBuoyancyComponent::BeginPlay()
{
	Super::BeginPlay();

	UPrimitiveComponent* TargetPrim = ResolveSimulatingPrimitive();
	SimulatingPrimitive = TargetPrim;

	if (TargetPrim)
	{
		OriginalAngularDamping = TargetPrim->GetAngularDamping();
		BuildDefaultPontoonsIfEmpty(TargetPrim);
	}
}

UPrimitiveComponent* UHuntBuoyancyComponent::ResolveSimulatingPrimitive() const
{
	const AActor* OwnerActor = GetOwner();
	if (!OwnerActor)
	{
		return nullptr;
	}

	if (UPrimitiveComponent* RootPrim = Cast<UPrimitiveComponent>(OwnerActor->GetRootComponent()))
	{
		return RootPrim;
	}

	TArray<UPrimitiveComponent*> Primitives;
	OwnerActor->GetComponents<UPrimitiveComponent>(Primitives);
	for (UPrimitiveComponent* Prim : Primitives)
	{
		if (Prim && Prim->IsSimulatingPhysics())
		{
			return Prim;
		}
	}

	return Primitives.Num() > 0 ? Primitives[0] : nullptr;
}

void UHuntBuoyancyComponent::BuildDefaultPontoonsIfEmpty(const UPrimitiveComponent* InTargetPrim)
{
	if (Pontoons.Num() > 0 || !InTargetPrim)
	{
		return;
	}

	const FBoxSphereBounds LocalBounds = InTargetPrim->CalcBounds(FTransform::Identity);
	const float HalfLenX = FMath::Max(25.0f, static_cast<float>(LocalBounds.BoxExtent.X) * 0.65f);
	const float DefaultRadius = FMath::Clamp(static_cast<float>(LocalBounds.BoxExtent.Z) * 0.85f, 18.0f, 65.0f);

	FHuntBuoyancyPontoon Front;
	Front.LocalOffset = FVector(HalfLenX, 0.0, 0.0);
	Front.Radius = DefaultRadius;
	Front.BuoyancyScale = 1.0f;

	FHuntBuoyancyPontoon Rear;
	Rear.LocalOffset = FVector(-HalfLenX, 0.0, 0.0);
	Rear.Radius = DefaultRadius;
	Rear.BuoyancyScale = 1.0f;

	Pontoons.Add(Front);
	Pontoons.Add(Rear);
}

void UHuntBuoyancyComponent::TickComponent(float InDeltaTime, ELevelTick InTickType, FActorComponentTickFunction* InThisTickFunction)
{
	Super::TickComponent(InDeltaTime, InTickType, InThisTickFunction);

	UPrimitiveComponent* Prim = SimulatingPrimitive.Get();
	if (!Prim || !Prim->IsSimulatingPhysics() || Pontoons.Num() == 0)
	{
		bIsInWater = false;
		CurrentSubmergedRatio = 0.0f;
		return;
	}

	const UWorld* World = GetWorld();
	UHuntWaterSubsystem* WaterSubsystem = World ? World->GetSubsystem<UHuntWaterSubsystem>() : nullptr;
	if (!WaterSubsystem)
	{
		bIsInWater = false;
		CurrentSubmergedRatio = 0.0f;
		return;
	}

	const float Mass = FMath::Max(0.1f, Prim->GetMass());
	const float GravityAccel = FMath::Abs(World->GetGravityZ());
	const float Weight = Mass * GravityAccel;
	const float MaxTotalBuoyancy = Weight * MaxBuoyancyForceMultiplier;

	float TotalSubmergedWeight = 0.0f;
	float TotalPontoonScale = 0.0f;
	for (const FHuntBuoyancyPontoon& Pontoon : Pontoons)
	{
		TotalPontoonScale += FMath::Max(0.0f, Pontoon.BuoyancyScale);
	}
	if (TotalPontoonScale <= KINDA_SMALL_NUMBER)
	{
		return;
	}

	const FTransform CompTransform = Prim->GetComponentTransform();
	bool bAnySubmerged = false;

	for (const FHuntBuoyancyPontoon& Pontoon : Pontoons)
	{
		const FVector PontoonWorldPos = CompTransform.TransformPosition(Pontoon.LocalOffset);
		FHuntWaterQueryResult WaterQuery;
		if (!WaterSubsystem->QueryWaterAtLocation(PontoonWorldPos, WaterQuery))
		{
			continue;
		}

		const float Diameter = FMath::Max(10.0f, Pontoon.Radius * 2.0f);
		const float SubmergeAlpha = FMath::Clamp(
			(WaterQuery.SurfaceHeightZ - static_cast<float>(PontoonWorldPos.Z) + Pontoon.Radius) / Diameter,
			0.0f,
			1.0f);

		if (SubmergeAlpha <= KINDA_SMALL_NUMBER)
		{
			continue;
		}

		bAnySubmerged = true;
		const float Share = Pontoon.BuoyancyScale / TotalPontoonScale;
		TotalSubmergedWeight += SubmergeAlpha * Share;

		const float UpwardForce = FMath::Clamp(
			Weight * BuoyancyCoefficient * SubmergeAlpha * Share,
			0.0f,
			MaxTotalBuoyancy * Share);

		// Relative velocity against the moving water current produces both damping and downstream drift.
		const FVector PointVelocity = Prim->GetPhysicsLinearVelocityAtPoint(PontoonWorldPos);
		const FVector RelativeVelocity = PointVelocity - WaterQuery.FlowVelocity;
		const FVector DragForce = -RelativeVelocity * (Mass * WaterLinearDrag * SubmergeAlpha * Share);
		const FVector FlowAdvection = (WaterQuery.FlowVelocity - FVector(PointVelocity.X, PointVelocity.Y, 0.0))
			* (Mass * FlowDragCoefficient * SubmergeAlpha * Share);

		const FVector TotalForce = FVector(0.0, 0.0, UpwardForce) + DragForce + FVector(FlowAdvection.X, FlowAdvection.Y, 0.0);
		Prim->AddForceAtLocation(TotalForce, PontoonWorldPos);
	}

	bIsInWater = bAnySubmerged;
	CurrentSubmergedRatio = FMath::Clamp(TotalSubmergedWeight, 0.0f, 1.0f);

	if (bAnySubmerged)
	{
		const FVector OwnerPos = Prim->GetComponentLocation();
		FHuntWaterQueryResult CenterQuery;
		WaterSubsystem->QueryFlowFieldAtLocation(OwnerPos, CenterQuery);

		// Spin gently inside eddies behind rocks and inside bends.
		if (CenterQuery.EddyFactor > KINDA_SMALL_NUMBER && EddyYawTorqueStrength > KINDA_SMALL_NUMBER)
		{
			const float EddySign = (CenterQuery.FlowVelocity.Y >= 0.0) ? 1.0f : -1.0f;
			const float YawTorque = EddySign * CenterQuery.EddyFactor * EddyYawTorqueStrength * CurrentSubmergedRatio * Mass * 0.05f;
			Prim->AddTorqueInRadians(FVector(0.0, 0.0, YawTorque));
		}

		WakeImpactCooldown = FMath::Max(0.0f, WakeImpactCooldown - InDeltaTime);
		const FVector RelVel = Prim->GetPhysicsLinearVelocity() - CenterQuery.FlowVelocity;
		const float RelSpeed = static_cast<float>(RelVel.Size());
		if (WakeImpactCooldown <= 0.0f && RelSpeed > 35.0f)
		{
			WakeImpactCooldown = WakeImpactInterval;
			const FVector ImpactLoc(OwnerPos.X, OwnerPos.Y, CenterQuery.SurfaceHeightZ);
			const FVector ImpactVel(RelVel.X * 0.35, RelVel.Y * 0.35, -FMath::Clamp(RelSpeed * 0.5f, 45.0f, 180.0f));
			WaterSubsystem->RegisterWaterImpact(ImpactLoc, ImpactVel, 62.0f);
		}
	}
	else
	{
		WakeImpactCooldown = 0.0f;
	}

	if (bIsInWater != bWasSubmergedLastTick)
	{
		bWasSubmergedLastTick = bIsInWater;
		Prim->SetAngularDamping(bIsInWater ? (OriginalAngularDamping + WaterAngularDrag) : OriginalAngularDamping);
	}
}
