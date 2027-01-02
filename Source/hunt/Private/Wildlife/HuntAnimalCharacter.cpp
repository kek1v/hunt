// Copyright Epic Games, Inc. All Rights Reserved.

#include "Wildlife/HuntAnimalCharacter.h"
#include "Wildlife/HuntFoliageInteractionSubsystem.h"
#include "Wildlife/HuntRoeDeerAIComponent.h"
#include "Wildlife/HuntRoeDeerProfile.h"
#include "Wildlife/HuntWildlifeSubsystem.h"
#include "Water/HuntWaterSubsystem.h"

#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "DisplayDebugHelpers.h"
#include "Engine/Canvas.h"
#include "Engine/CollisionProfile.h"
#include "Engine/HitResult.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"

AHuntAnimalCharacter::AHuntAnimalCharacter()
{
	PrimaryActorTick.bCanEverTick = true;

	RoeDeerAI = CreateDefaultSubobject<UHuntRoeDeerAIComponent>(TEXT("RoeDeerAI"));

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

		if (UHuntWildlifeSubsystem* WildlifeSub = World->GetSubsystem<UHuntWildlifeSubsystem>())
		{
			WildlifeSub->RegisterAnimal(this);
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

		if (UHuntWildlifeSubsystem* WildlifeSub = World->GetSubsystem<UHuntWildlifeSubsystem>())
		{
			WildlifeSub->UnregisterAnimal(this);
		}
	}

	Super::EndPlay(EndPlayReason);
}

bool AHuntAnimalCharacter::IsUsingWildAI() const
{
	return BehaviorMode == EHuntAnimalBehaviorMode::WildAI
		|| (BehaviorMode == EHuntAnimalBehaviorMode::PatrolWaypoints
			&& bAutoEnableWildAIWhenNoWaypoints
			&& PatrolWaypoints.Num() == 0);
}

EHuntAnimalAlertLevel AHuntAnimalCharacter::GetAlertLevel() const
{
	return RoeDeerAI ? RoeDeerAI->GetAlertLevel() : EHuntAnimalAlertLevel::Calm;
}

EHuntAnimalActivity AHuntAnimalCharacter::GetActivity() const
{
	return RoeDeerAI ? RoeDeerAI->GetActivity() : (bIsGrazing ? EHuntAnimalActivity::Foraging : EHuntAnimalActivity::Idle);
}

EHuntAnimalGait AHuntAnimalCharacter::GetDesiredGait() const
{
	return RoeDeerAI ? RoeDeerAI->GetDesiredGait() : EHuntAnimalGait::Walk;
}

void AHuntAnimalCharacter::NotifyProjectileHit(const FVector& InHitLocation, const FVector& InShotDirection, AActor* InInstigator)
{
	if (RoeDeerAI)
	{
		RoeDeerAI->NotifyProjectileHit(InHitLocation, InShotDirection, InInstigator);
	}
}

void AHuntAnimalCharacter::DisplayDebug(UCanvas* InCanvas, const FDebugDisplayInfo& InDebugDisplay, float& InOutYL, float& InOutYPos)
{
	Super::DisplayDebug(InCanvas, InDebugDisplay, InOutYL, InOutYPos);

#if HUNT_WITH_DEBUG
	if (!InCanvas || !RoeDeerAI)
	{
		return;
	}

	FDisplayDebugManager& DebugManager = InCanvas->DisplayDebugManager;
	DebugManager.SetDrawColor(FColor(180, 235, 140));
	DebugManager.DrawString(FString::Printf(TEXT("[Hunt RoeDeer] %s"), *RoeDeerAI->BuildDebugSummaryString()));
#endif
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

	if (IsUsingWildAI())
	{
		UpdateWildAIBehavior(DeltaSeconds);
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
		const FVector SteeredDir = ComputeAvoidanceDirection(DesiredDir, false);
		AddMovementInput(SteeredDir, 1.0f, true);
	}
}

void AHuntAnimalCharacter::UpdateWildAIBehavior(float DeltaSeconds)
{
	UCharacterMovementComponent* MoveComp = GetCharacterMovement();
	if (!RoeDeerAI || !MoveComp)
	{
		return;
	}

	RoeDeerAI->TickBrain(DeltaSeconds);

	const EHuntAnimalActivity ActiveActivity = RoeDeerAI->GetActivity();
	const EHuntAnimalGait TargetGait = RoeDeerAI->GetDesiredGait();
	bIsGrazing = (ActiveActivity == EHuntAnimalActivity::Foraging || ActiveActivity == EHuntAnimalActivity::Drinking);

	ApplyGaitMovementTuning(TargetGait);

	if (RoeDeerAI->HasMoveTarget() && TargetGait != EHuntAnimalGait::Stopped)
	{
		FVector ToTarget = RoeDeerAI->GetMoveTarget() - GetActorLocation();
		ToTarget.Z = 0.0;
		const float Dist2D = static_cast<float>(ToTarget.Size());
		if (Dist2D > 25.0f)
		{
			const bool bFleeing = (TargetGait == EHuntAnimalGait::BoundFlee);
			const FVector DesiredDir = ToTarget / Dist2D;
			const FVector SteeredDir = ComputeAvoidanceDirection(DesiredDir, bFleeing);
			AddMovementInput(SteeredDir, 1.0f, true);
		}
	}
	else if (RoeDeerAI->HasDesiredFacingDirection() && GetVelocity().Size2D() < 35.0)
	{
		const FVector FacingDir = RoeDeerAI->GetDesiredFacingDirection().GetSafeNormal2D();
		if (!FacingDir.IsNearlyZero())
		{
			const UHuntRoeDeerProfile* Profile = RoeDeerAI->GetSpeciesProfile();
			const float TurnRate = Profile ? Profile->Locomotion.StationaryTurnRateDegPerSec : 165.0f;
			const FRotator CurrentRot = GetActorRotation();
			const FRotator TargetRot(0.0, FacingDir.Rotation().Yaw, 0.0);
			const FRotator NewRot = FMath::RInterpConstantTo(CurrentRot, TargetRot, DeltaSeconds, TurnRate);
			SetActorRotation(NewRot);
		}
	}
}

void AHuntAnimalCharacter::ApplyGaitMovementTuning(EHuntAnimalGait InGait)
{
	UCharacterMovementComponent* MoveComp = GetCharacterMovement();
	if (!MoveComp)
	{
		return;
	}

	const UHuntRoeDeerProfile* Profile = RoeDeerAI ? RoeDeerAI->GetSpeciesProfile() : nullptr;
	const float TargetSpeed = Profile
		? Profile->GetSpeedForGait(InGait)
		: ((InGait == EHuntAnimalGait::BoundFlee) ? RunSpeed : WalkSpeed);

	switch (InGait)
	{
	case EHuntAnimalGait::Stopped:
		MoveComp->BrakingDecelerationWalking = 520.0f;
		break;
	case EHuntAnimalGait::BrowseWalk:
		MoveComp->MaxWalkSpeed = TargetSpeed;
		MoveComp->MaxAcceleration = 320.0f;
		MoveComp->BrakingDecelerationWalking = 380.0f;
		MoveComp->RotationRate = FRotator(0.0f, Profile ? Profile->Locomotion.WalkTurnRateDegPerSec : 155.0f, 0.0f);
		break;
	case EHuntAnimalGait::Walk:
		MoveComp->MaxWalkSpeed = TargetSpeed;
		MoveComp->MaxAcceleration = 460.0f;
		MoveComp->BrakingDecelerationWalking = 420.0f;
		MoveComp->RotationRate = FRotator(0.0f, Profile ? Profile->Locomotion.WalkTurnRateDegPerSec : 155.0f, 0.0f);
		break;
	case EHuntAnimalGait::Trot:
		MoveComp->MaxWalkSpeed = TargetSpeed;
		MoveComp->MaxAcceleration = 760.0f;
		MoveComp->BrakingDecelerationWalking = 560.0f;
		MoveComp->RotationRate = FRotator(0.0f, Profile ? Profile->Locomotion.FleeTurnRateDegPerSec * 0.82f : 220.0f, 0.0f);
		break;
	case EHuntAnimalGait::BoundFlee:
		MoveComp->MaxWalkSpeed = TargetSpeed;
		MoveComp->MaxAcceleration = 1350.0f;
		MoveComp->BrakingDecelerationWalking = 780.0f;
		MoveComp->RotationRate = FRotator(0.0f, Profile ? Profile->Locomotion.FleeTurnRateDegPerSec : 275.0f, 0.0f);
		break;
	default:
		break;
	}
}

FVector AHuntAnimalCharacter::ComputeAvoidanceDirection(const FVector& DesiredDir, bool bInEmergencyFlee) const
{
	UWorld* World = GetWorld();
	if (!World || !World->GetPhysicsScene() || ObstacleAvoidanceDistance <= 10.0f)
	{
		return DesiredDir;
	}

	const float LookAheadDist = bInEmergencyFlee ? (ObstacleAvoidanceDistance * 1.45f) : ObstacleAvoidanceDistance;
	const FVector ActorLoc = GetActorLocation();
	const FVector TraceStart = ActorLoc + FVector(0.0f, 0.0f, 18.0f);
	FCollisionQueryParams Params(SCENE_QUERY_STAT(HuntAnimalAvoidance), false, this);

	const UHuntWaterSubsystem* WaterSub = World->GetSubsystem<UHuntWaterSubsystem>();
	const UHuntRoeDeerProfile* Profile = RoeDeerAI ? RoeDeerAI->GetSpeciesProfile() : nullptr;
	const float AvoidDepthCm = Profile ? Profile->Locomotion.AvoidWaterDepthCm : 48.0f;
	const float MaxSlopeCos = FMath::Cos(FMath::DegreesToRadians(
		Profile ? (bInEmergencyFlee ? Profile->Locomotion.MaxFleeSlopeDeg : Profile->Locomotion.MaxCalmSlopeDeg) : 40.0f));

	auto ScoreDirection = [World, WaterSub, &ActorLoc, &TraceStart, &Params, LookAheadDist, AvoidDepthCm, MaxSlopeCos, bInEmergencyFlee, &DesiredDir](const FVector& InDir) -> float
	{
		float Score = static_cast<float>(FVector::DotProduct(InDir, DesiredDir));

		// 1. Horizontal obstacle clearance trace (trees, boulders, logs, cliffs).
		FHitResult Hit;
		const FVector TraceEnd = TraceStart + InDir * LookAheadDist;
		if (World->LineTraceSingleByChannel(Hit, TraceStart, TraceEnd, ECC_Visibility, Params))
		{
			if (Hit.ImpactNormal.Z < 0.7f)
			{
				const float ClearRatio = FMath::Clamp(Hit.Distance / LookAheadDist, 0.0f, 1.0f);
				Score -= (1.0f - ClearRatio) * 2.2f;
			}
		}

		// 2. Forward ground slope & cliff drop check.
		const FVector AheadPt = ActorLoc + InDir * FMath::Min(LookAheadDist * 0.75f, 165.0f);
		FHitResult GroundHit;
		if (World->LineTraceSingleByChannel(GroundHit, AheadPt + FVector(0.0, 0.0, 140.0), AheadPt - FVector(0.0, 0.0, 260.0), ECC_WorldStatic, Params))
		{
			if (GroundHit.ImpactNormal.Z < MaxSlopeCos)
			{
				Score -= 1.4f;
			}
		}
		else
		{
			Score -= 1.8f; // Avoid stepping off sheer ledges.
		}

		// 3. Deep water avoidance during calm/non-cornered travel.
		if (WaterSub && !bInEmergencyFlee)
		{
			FHuntWaterQueryResult WaterQuery;
			if (WaterSub->QueryFlowFieldAtLocation(AheadPt, WaterQuery)
				&& WaterQuery.bInWater
				&& WaterQuery.WaterColumnDepth > AvoidDepthCm)
			{
				Score -= 1.3f;
			}
		}

		return Score;
	};

	const float CenterScore = ScoreDirection(DesiredDir);
	if (CenterScore >= 0.92f)
	{
		return DesiredDir;
	}

	constexpr float FanAnglesDeg[] = { -24.0f, 24.0f, -48.0f, 48.0f, -76.0f, 76.0f };
	FVector BestDir = DesiredDir;
	float BestScore = CenterScore;

	for (float AngleDeg : FanAnglesDeg)
	{
		const FVector CandDir = DesiredDir.RotateAngleAxis(AngleDeg, FVector::UpVector);
		const float CandScore = ScoreDirection(CandDir);
		if (CandScore > BestScore)
		{
			BestScore = CandScore;
			BestDir = CandDir;
		}
	}

	return BestDir;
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
