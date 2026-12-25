// Copyright Epic Games, Inc. All Rights Reserved.

#include "Wildlife/HuntAnimalCharacter.h"
#include "Wildlife/HuntFoliageInteractionSubsystem.h"
#include "Water/HuntWaterSubsystem.h"

#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/CollisionProfile.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"

AHuntAnimalCharacter::AHuntAnimalCharacter()
{
	PrimaryActorTick.bCanEverTick = true;

	// Default roe deer sizing (tuned for SK_DeerDoe, which faces +Y in local mesh space).
	if (UCapsuleComponent* CapsuleComp = GetCapsuleComponent())
	{
		CapsuleComp->InitCapsuleSize(36.0f, 52.0f);
		CapsuleComp->SetCollisionProfileName(UCollisionProfile::Pawn_ProfileName);
		CapsuleComp->SetNotifyRigidBodyCollision(true);
	}

	if (USkeletalMeshComponent* MeshComp = GetMesh())
	{
		MeshComp->SetRelativeLocation(FVector(0.0f, 0.0f, -52.0f));
		MeshComp->SetRelativeRotation(FRotator(0.0f, -90.0f, 0.0f));
		MeshComp->SetRelativeScale3D(FVector(0.78f));
		MeshComp->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		MeshComp->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	}

	BaseMeshRelativeQuat = FQuat(FRotator(0.0f, -90.0f, 0.0f));
	SmoothedSlopeTiltQuat = FQuat::Identity;

	bUseControllerRotationPitch = false;
	bUseControllerRotationYaw = false;
	bUseControllerRotationRoll = false;
	AutoPossessAI = EAutoPossessAI::Disabled;

	if (UCharacterMovementComponent* MoveComp = GetCharacterMovement())
	{
		MoveComp->bRunPhysicsWithNoController = true;
		MoveComp->bOrientRotationToMovement = true;
		MoveComp->RotationRate = FRotator(0.0f, 155.0f, 0.0f);
		MoveComp->MaxWalkSpeed = WalkSpeed;
		MoveComp->MaxAcceleration = 420.0f;
		MoveComp->BrakingDecelerationWalking = 380.0f;
		MoveComp->GroundFriction = 6.0f;
		MoveComp->MaxStepHeight = 42.0f;
		MoveComp->SetWalkableFloorAngle(46.0f);
		MoveComp->bEnablePhysicsInteraction = true;
		MoveComp->PushForceFactor = 25000.0f;
	}
}

void AHuntAnimalCharacter::BeginPlay()
{
	Super::BeginPlay();

	CurrentWaypointIndex = 0;
	PauseTimer = 0.0f;
	WaterRippleCooldown = 0.0f;
	bIsGrazing = false;
	SmoothedSlopeTiltQuat = FQuat::Identity;

	if (const USkeletalMeshComponent* MeshComp = GetMesh())
	{
		BaseMeshRelativeQuat = MeshComp->GetRelativeRotation().Quaternion();
	}

	if (UCharacterMovementComponent* MoveComp = GetCharacterMovement())
	{
		MoveComp->MaxWalkSpeed = WalkSpeed;
	}

	if (UWorld* World = GetWorld())
	{
		if (UHuntFoliageInteractionSubsystem* FoliageSub = World->GetSubsystem<UHuntFoliageInteractionSubsystem>())
		{
			const float MinSpeedNorm = (BehaviorMode == EHuntAnimalBehaviorMode::RunInPlace) ? 0.85f : 0.0f;
			FoliageSub->RegisterBender(this, GrassBendWidthScale, GrassBendStrength, 10, MinSpeedNorm);
		}
	}
}

void AHuntAnimalCharacter::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		if (UHuntFoliageInteractionSubsystem* FoliageSub = World->GetSubsystem<UHuntFoliageInteractionSubsystem>())
		{
			FoliageSub->UnregisterBender(this);
		}
	}

	Super::EndPlay(EndPlayReason);
}

void AHuntAnimalCharacter::SetBehaviorMode(EHuntAnimalBehaviorMode NewMode)
{
	BehaviorMode = NewMode;
	bIsGrazing = false;
	PauseTimer = 0.0f;

	if (UWorld* World = GetWorld())
	{
		if (UHuntFoliageInteractionSubsystem* FoliageSub = World->GetSubsystem<UHuntFoliageInteractionSubsystem>())
		{
			const float MinSpeedNorm = (BehaviorMode == EHuntAnimalBehaviorMode::RunInPlace) ? 0.85f : 0.0f;
			FoliageSub->SetBenderMinActiveSpeed(this, MinSpeedNorm);
		}
	}
}

void AHuntAnimalCharacter::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	UpdateBehavior(DeltaSeconds);
	UpdateSlopeAlignment(DeltaSeconds);
	UpdateWaterInteraction(DeltaSeconds);
}

void AHuntAnimalCharacter::UpdateBehavior(float DeltaSeconds)
{
	UCharacterMovementComponent* MoveComp = GetCharacterMovement();
	if (!MoveComp)
	{
		return;
	}

	if (BehaviorMode == EHuntAnimalBehaviorMode::RunInPlace)
	{
		bIsGrazing = false;
		// Keep animal anchored on its spot while running animation plays and grass/water react.
		MoveComp->Velocity.X = 0.0;
		MoveComp->Velocity.Y = 0.0;
		return;
	}

	if (BehaviorMode == EHuntAnimalBehaviorMode::Idle || PatrolWaypoints.Num() == 0)
	{
		bIsGrazing = false;
		return;
	}

	if (PauseTimer > 0.0f)
	{
		PauseTimer -= DeltaSeconds;
		bIsGrazing = true;
		if (PauseTimer <= 0.0f)
		{
			bIsGrazing = false;
		}
		return;
	}

	if (!PatrolWaypoints.IsValidIndex(CurrentWaypointIndex))
	{
		CurrentWaypointIndex = 0;
	}

	const FVector TargetLoc = PatrolWaypoints[CurrentWaypointIndex];
	FVector ToTarget = TargetLoc - GetActorLocation();
	ToTarget.Z = 0.0f;
	const float Dist2D = ToTarget.Size();

	if (Dist2D <= WaypointAcceptanceRadius)
	{
		if (CurrentWaypointIndex + 1 < PatrolWaypoints.Num())
		{
			++CurrentWaypointIndex;
		}
		else if (bLoopPatrol)
		{
			CurrentWaypointIndex = 0;
		}
		else
		{
			BehaviorMode = EHuntAnimalBehaviorMode::Idle;
			return;
		}

		if (WaypointPauseDuration > 0.0f)
		{
			PauseTimer = WaypointPauseDuration;
			bIsGrazing = true;
			return;
		}
	}

	if (Dist2D > KINDA_SMALL_NUMBER)
	{
		MoveComp->MaxWalkSpeed = WalkSpeed;
		const FVector DesiredDir = ToTarget / Dist2D;
		const FVector SteeredDir = ComputeAvoidanceDirection(DesiredDir);
		AddMovementInput(SteeredDir, 1.0f, true);
	}
}

FVector AHuntAnimalCharacter::ComputeAvoidanceDirection(const FVector& DesiredDir) const
{
	UWorld* World = GetWorld();
	if (!World || ObstacleAvoidanceDistance <= 10.0f)
	{
		return DesiredDir;
	}

	const FVector TraceStart = GetActorLocation() + FVector(0.0f, 0.0f, 15.0f);
	FCollisionQueryParams Params(SCENE_QUERY_STAT(HuntAnimalAvoidance), false, this);

	auto ProbeBlocked = [World, &TraceStart, &Params, this](const FVector& Dir) -> float
	{
		FHitResult Hit;
		const FVector TraceEnd = TraceStart + Dir * ObstacleAvoidanceDistance;
		if (World->LineTraceSingleByChannel(Hit, TraceStart, TraceEnd, ECC_Visibility, Params))
		{
			// Ignore gentle walkable terrain hits; avoid vertical obstacles (trees, rocks, boulders, player).
			if (Hit.ImpactNormal.Z < 0.7f)
			{
				return Hit.Distance;
			}
		}
		return -1.0f;
	};

	const float CenterHitDist = ProbeBlocked(DesiredDir);
	if (CenterHitDist < 0.0f)
	{
		return DesiredDir;
	}

	const FVector LeftDir = DesiredDir.RotateAngleAxis(-32.0f, FVector::UpVector);
	const FVector RightDir = DesiredDir.RotateAngleAxis(32.0f, FVector::UpVector);
	const float LeftHitDist = ProbeBlocked(LeftDir);
	const float RightHitDist = ProbeBlocked(RightDir);

	if (LeftHitDist < 0.0f && RightHitDist >= 0.0f)
	{
		return LeftDir;
	}
	if (RightHitDist < 0.0f && LeftHitDist >= 0.0f)
	{
		return RightDir;
	}
	if (LeftHitDist < 0.0f && RightHitDist < 0.0f)
	{
		return LeftDir;
	}

	return (LeftHitDist >= RightHitDist) ? LeftDir : RightDir;
}

void AHuntAnimalCharacter::UpdateSlopeAlignment(float DeltaSeconds)
{
	if (!bUseSlopeAlignment)
	{
		return;
	}

	USkeletalMeshComponent* MeshComp = GetMesh();
	UWorld* World = GetWorld();
	if (!MeshComp || !World)
	{
		return;
	}

	const float CapsuleHalfHeight = GetCapsuleComponent() ? GetCapsuleComponent()->GetScaledCapsuleHalfHeight() : 52.0f;
	const FVector Start = GetActorLocation();
	const FVector End = Start - FVector(0.0f, 0.0f, CapsuleHalfHeight + 55.0f);

	FCollisionQueryParams Params(SCENE_QUERY_STAT(HuntAnimalSlopeAlign), false, this);
	FHitResult Hit;
	FQuat TargetSlopeTilt = FQuat::Identity;

	if (World->LineTraceSingleByChannel(Hit, Start, End, ECC_Visibility, Params) && Hit.ImpactNormal.Z > 0.5f)
	{
		FVector SlopeNormal = Hit.ImpactNormal.GetSafeNormal();
		const float MaxRad = FMath::DegreesToRadians(MaxSlopeAlignAngle);
		const float AngleRad = FMath::Acos(FMath::Clamp(FVector::DotProduct(FVector::UpVector, SlopeNormal), -1.0f, 1.0f));
		if (AngleRad > MaxRad && AngleRad > KINDA_SMALL_NUMBER)
		{
			const FVector Axis = FVector::CrossProduct(FVector::UpVector, SlopeNormal).GetSafeNormal();
			TargetSlopeTilt = FQuat(Axis, MaxRad);
		}
		else if (AngleRad > KINDA_SMALL_NUMBER)
		{
			TargetSlopeTilt = FQuat::FindBetweenNormals(FVector::UpVector, SlopeNormal);
		}
	}

	SmoothedSlopeTiltQuat = FQuat::Slerp(
		SmoothedSlopeTiltQuat,
		TargetSlopeTilt,
		FMath::Clamp(DeltaSeconds * SlopeAlignInterpSpeed, 0.0f, 1.0f)).GetNormalized();

	const FQuat ActorQuat = GetActorQuat();
	const FQuat TargetWorldQuat = SmoothedSlopeTiltQuat * ActorQuat * BaseMeshRelativeQuat;
	const FQuat RelativeQuat = (ActorQuat.Inverse() * TargetWorldQuat).GetNormalized();
	MeshComp->SetRelativeRotation(RelativeQuat);
}

void AHuntAnimalCharacter::UpdateWaterInteraction(float DeltaSeconds)
{
	WaterRippleCooldown = FMath::Max(0.0f, WaterRippleCooldown - DeltaSeconds);

	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	UHuntWaterSubsystem* WaterSub = World->GetSubsystem<UHuntWaterSubsystem>();
	if (!WaterSub)
	{
		return;
	}

	const float CapsuleHalfHeight = GetCapsuleComponent() ? GetCapsuleComponent()->GetScaledCapsuleHalfHeight() : 52.0f;
	const FVector ActorLoc = GetActorLocation();
	const FVector FeetLoc(ActorLoc.X, ActorLoc.Y, ActorLoc.Z - CapsuleHalfHeight);

	FHuntWaterQueryResult WaterResult;
	if (!WaterSub->QueryFlowFieldAtLocation(FeetLoc, WaterResult) || !WaterResult.bInWater || WaterResult.ImmersionDepth <= 3.0f)
	{
		return;
	}

	// Apply gentle downstream river current advection when wading/crossing (skip RunInPlace test actors).
	if (!IsForceRunInPlace() && DeltaSeconds > KINDA_SMALL_NUMBER)
	{
		if (UCharacterMovementComponent* MoveComp = GetCharacterMovement())
		{
			const float DepthAlpha = FMath::Clamp(WaterResult.ImmersionDepth / 90.0f, 0.1f, 0.7f);
			const FVector HorizontalFlow(WaterResult.FlowVelocity.X, WaterResult.FlowVelocity.Y, 0.0);
			if (!HorizontalFlow.IsNearlyZero(1.0))
			{
				const float BlendAlpha = FMath::Clamp(DeltaSeconds * 2.0f * DepthAlpha, 0.0f, 1.0f);
				MoveComp->Velocity.X += HorizontalFlow.X * BlendAlpha;
				MoveComp->Velocity.Y += HorizontalFlow.Y * BlendAlpha;
			}
		}
	}

	if (WaterRippleCooldown > 0.0f)
	{
		return;
	}

	const bool bActiveInWater = IsForceRunInPlace() || GetVelocity().Size2D() > 15.0f;
	if (!bActiveInWater)
	{
		return;
	}

	const FVector ImpactLoc(ActorLoc.X, ActorLoc.Y, WaterResult.SurfaceHeightZ);
	const float Radius = IsForceRunInPlace() ? 58.0f : 44.0f;
	const float ImpactSpeed = IsForceRunInPlace() ? 220.0f : FMath::Clamp(static_cast<float>(GetVelocity().Size2D()) * 0.75f, 80.0f, 180.0f);
	WaterSub->RegisterWaterImpact(ImpactLoc, FVector(GetVelocity().X * 0.25, GetVelocity().Y * 0.25, -ImpactSpeed), Radius);

	WaterRippleCooldown = WaterRippleInterval;
}
