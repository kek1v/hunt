// Copyright Epic Games, Inc. All Rights Reserved.

#include "Character/HuntClimbComponent.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Character/HuntCharacter.h"
#include "Character/HuntStaminaComponent.h"
#include "CollisionQueryParams.h"
#include "CollisionShape.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Debug/HuntLogChannels.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Controller.h"
#include "MotionWarpingComponent.h"

UHuntClimbComponent::UHuntClimbComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
}

void UHuntClimbComponent::NotifyJumpInputChanged(bool bInJumpHeld)
{
	bJumpHeldForAirCatch = bInJumpHeld;
	if (!bInJumpHeld)
	{
		AirCatchPollAccumulator = 0.0f;
	}
	UpdateTickEnabled();
}

void UHuntClimbComponent::UpdateTickEnabled()
{
	const bool bShouldTick = bIsClimbing || bIsBlendingPostClimbYaw || bJumpHeldForAirCatch;
	if (IsComponentTickEnabled() != bShouldTick)
	{
		SetComponentTickEnabled(bShouldTick);
	}
}

void UHuntClimbComponent::BeginPlay()
{
	Super::BeginPlay();
	CachedCharacter = Cast<AHuntCharacter>(GetOwner());

	// Load default GASP traversal montages after engine modules/plugins are mounted
	// to avoid premature CDO loading before DrawDebugLibrary / MovieSceneAnimMixer.
	if (MantleMontages.Num() == 0)
	{
		static const TCHAR* const DefaultMantlePaths[] = {
			TEXT("/Game/Characters/UEFN_Mannequin/Animations/Traversal/Mantle/AM_M_Neutral_Traversal_Mantle_1_0_stand_F_Lfoot.AM_M_Neutral_Traversal_Mantle_1_0_stand_F_Lfoot"),
			TEXT("/Game/Characters/UEFN_Mannequin/Animations/Traversal/Mantle/AM_M_Neutral_Traversal_Mantle_1_0_stand_F_Rfoot.AM_M_Neutral_Traversal_Mantle_1_0_stand_F_Rfoot")
		};
		for (const TCHAR* const Path : DefaultMantlePaths)
		{
			if (UAnimMontage* Montage = LoadObject<UAnimMontage>(nullptr, Path))
			{
				MantleMontages.Add(Montage);
			}
		}
	}

	if (HighClimbMontages.Num() == 0)
	{
		static const TCHAR* const DefaultHighClimbPaths[] = {
			TEXT("/Game/Characters/UEFN_Mannequin/Animations/Traversal/Climb/AM_M_Neutral_Traversal_Climb_Start_2_5_stand_F_Lfoot.AM_M_Neutral_Traversal_Climb_Start_2_5_stand_F_Lfoot"),
			TEXT("/Game/Characters/UEFN_Mannequin/Animations/Traversal/Climb/AM_M_Neutral_Traversal_Climb_Start_2_5_stand_F_Rfoot.AM_M_Neutral_Traversal_Climb_Start_2_5_stand_F_Rfoot")
		};
		for (const TCHAR* const Path : DefaultHighClimbPaths)
		{
			if (UAnimMontage* Montage = LoadObject<UAnimMontage>(nullptr, Path))
			{
				HighClimbMontages.Add(Montage);
			}
		}
	}

	UpdateTickEnabled();
}

void UHuntClimbComponent::EndPlay(const EEndPlayReason::Type InEndPlayReason)
{
	if (bIsClimbing)
	{
		FinishClimb(true);
	}
	else if (bIsBlendingPostClimbYaw)
	{
		if (AHuntCharacter* OwnerChar = CachedCharacter.Get())
		{
			OwnerChar->bUseControllerRotationYaw = bSavedUseControllerRotationYaw;
		}
		bIsBlendingPostClimbYaw = false;
		PostClimbYawBlendElapsed = 0.0f;
	}
	Super::EndPlay(InEndPlayReason);
}

void UHuntClimbComponent::TickComponent(float InDeltaTime, ELevelTick InTickType, FActorComponentTickFunction* InThisTickFunction)
{
	Super::TickComponent(InDeltaTime, InTickType, InThisTickFunction);

	AHuntCharacter* OwnerChar = CachedCharacter.Get();
	if (!OwnerChar)
	{
		OwnerChar = Cast<AHuntCharacter>(GetOwner());
		CachedCharacter = OwnerChar;
		if (!OwnerChar)
		{
			return;
		}
	}

	if (bIsClimbing)
	{
		ActiveClimbElapsed += InDeltaTime;

		const USkeletalMeshComponent* MeshComp = OwnerChar->GetMesh();
		UAnimInstance* AnimInstance = MeshComp ? MeshComp->GetAnimInstance() : nullptr;
		const bool bMontageStillPlaying = AnimInstance && ActiveMontage.IsValid() && AnimInstance->Montage_IsPlaying(ActiveMontage.Get());
		if (!bMontageStillPlaying || ActiveClimbElapsed >= MaxClimbSafetyDuration)
		{
			FinishClimb(false);
			return;
		}

		if (!bClimbBlendOutTriggered && AnimInstance && ActiveMontage.IsValid())
		{
			const float CurrentPos = AnimInstance->Montage_GetPosition(ActiveMontage.Get());
			const float RemainingTime = ActiveMontageDuration - CurrentPos;

			const FVector PendingInput2D(OwnerChar->GetPendingMovementInputVector().X, OwnerChar->GetPendingMovementInputVector().Y, 0.0);
			const UCharacterMovementComponent* MoveComp = OwnerChar->GetCharacterMovement();
			const FVector Accel2D = MoveComp
				? FVector(MoveComp->GetCurrentAcceleration().X, MoveComp->GetCurrentAcceleration().Y, 0.0)
				: FVector::ZeroVector;
			const bool bHasMoveInput = !PendingInput2D.IsNearlyZero(0.05) || !Accel2D.IsNearlyZero(1.0);

			if (IsInEarlyExitWindow() && bHasMoveInput)
			{
				TriggerSmoothClimbBlendOut(AnimInstance, ActiveMontage.Get(), ClimbWalkExitBlendOutDuration);
				if (bIsClimbing)
				{
					FinishClimb(false);
				}
				return;
			}
			else if (RemainingTime <= ClimbIdleBlendOutDuration)
			{
				TriggerSmoothClimbBlendOut(AnimInstance, ActiveMontage.Get(), ClimbIdleBlendOutDuration);
				if (bIsClimbing)
				{
					FinishClimb(false);
				}
				return;
			}
		}
		return;
	}

	if (bIsBlendingPostClimbYaw)
	{
		PostClimbYawBlendElapsed += InDeltaTime;
		AController* Controller = OwnerChar->GetController();
		if (!Controller)
		{
			OwnerChar->bUseControllerRotationYaw = bSavedUseControllerRotationYaw;
			bIsBlendingPostClimbYaw = false;
			PostClimbYawBlendElapsed = 0.0f;
			UpdateTickEnabled();
		}
		else
		{
			const float CurrentYaw = OwnerChar->GetActorRotation().Yaw;
			const float TargetYaw = Controller->GetControlRotation().Yaw;
			const FRotator NewRot = FMath::RInterpTo(
				FRotator(0.0, CurrentYaw, 0.0),
				FRotator(0.0, TargetYaw, 0.0),
				InDeltaTime,
				PostClimbYawBlendSpeed);
			const float RawStep = FMath::FindDeltaAngleDegrees(CurrentYaw, NewRot.Yaw);
			const float MaxStep = 360.0f * InDeltaTime;
			const float ClampedYaw = FRotator::NormalizeAxis(CurrentYaw + FMath::Clamp(RawStep, -MaxStep, MaxStep));
			OwnerChar->SetActorRotation(FRotator(0.0, ClampedYaw, 0.0));

			if (FMath::Abs(FMath::FindDeltaAngleDegrees(ClampedYaw, TargetYaw)) <= 1.0f
				|| PostClimbYawBlendElapsed >= MaxPostClimbYawBlendDuration)
			{
				OwnerChar->bUseControllerRotationYaw = bSavedUseControllerRotationYaw;
				bIsBlendingPostClimbYaw = false;
				PostClimbYawBlendElapsed = 0.0f;
				UpdateTickEnabled();
			}
		}
	}

	// Lightweight mid-air ledge catch polling only while falling and holding jump.
	const UCharacterMovementComponent* MoveComp = OwnerChar->GetCharacterMovement();
	if (OwnerChar->IsJumpHeld() && MoveComp && MoveComp->IsFalling())
	{
		AirCatchPollAccumulator += InDeltaTime;
		if (AirCatchPollAccumulator >= AirCatchPollInterval)
		{
			AirCatchPollAccumulator = 0.0f;
			TryStartClimb();
		}
	}
	else
	{
		AirCatchPollAccumulator = 0.0f;
		if (!OwnerChar->IsJumpHeld())
		{
			bJumpHeldForAirCatch = false;
			UpdateTickEnabled();
		}
	}
}

bool UHuntClimbComponent::IsInEarlyExitWindow() const
{
	if (!bIsClimbing || ActiveMontageDuration <= KINDA_SMALL_NUMBER)
	{
		return false;
	}

	float CurrentPos = ActiveClimbElapsed;
	if (const AHuntCharacter* OwnerChar = CachedCharacter.Get())
	{
		if (const USkeletalMeshComponent* MeshComp = OwnerChar->GetMesh())
		{
			if (const UAnimInstance* AnimInstance = MeshComp->GetAnimInstance())
			{
				if (ActiveMontage.IsValid())
				{
					CurrentPos = AnimInstance->Montage_GetPosition(ActiveMontage.Get());
				}
			}
		}
	}

	return (CurrentPos / ActiveMontageDuration) >= EarlyExitMontageFraction;
}

bool UHuntClimbComponent::TryStartClimb()
{
	if (bIsClimbing)
	{
		return false;
	}

	AHuntCharacter* OwnerChar = CachedCharacter.Get();
	if (!OwnerChar)
	{
		OwnerChar = Cast<AHuntCharacter>(GetOwner());
		CachedCharacter = OwnerChar;
		if (!OwnerChar)
		{
			return false;
		}
	}

	UMotionWarpingComponent* MotionWarpingComp = OwnerChar->GetMotionWarpingComponent();
	USkeletalMeshComponent* MeshComp = OwnerChar->GetMesh();
	UAnimInstance* AnimInstance = MeshComp ? MeshComp->GetAnimInstance() : nullptr;
	UCharacterMovementComponent* MoveComp = OwnerChar->GetCharacterMovement();
	UCapsuleComponent* CapsuleComp = OwnerChar->GetCapsuleComponent();
	if (!MotionWarpingComp || !AnimInstance || !MoveComp || !CapsuleComp)
	{
		return false;
	}

	if (UHuntStaminaComponent* StaminaComp = OwnerChar->GetStaminaComponent())
	{
		if (StaminaComp->IsExhausted() || !StaminaComp->CanJump())
		{
			return false;
		}
	}

	FHuntClimbLedgeInfo DetectedLedge;
	if (!DetectClimbableLedge(DetectedLedge))
	{
		return false;
	}

	UAnimMontage* ChosenMontage = SelectMontageForClimb(DetectedLedge.ClimbType);
	if (!ChosenMontage)
	{
		UE_LOG(LogHuntPlayer, Warning, TEXT("%s has no climb montage configured for type %d."), *GetNameSafe(OwnerChar), static_cast<int32>(DetectedLedge.ClimbType));
		return false;
	}

	if (OwnerChar->bIsCrouched)
	{
		OwnerChar->UnCrouch();
		MoveComp->UnCrouch(false);
	}

	if (UHuntStaminaComponent* StaminaComp = OwnerChar->GetStaminaComponent())
	{
		const float DesiredCost = (DetectedLedge.ClimbType == EHuntClimbType::HighClimb) ? HighClimbStaminaCost : MantleStaminaCost;
		StaminaComp->ConsumeStamina(FMath::Min(DesiredCost, StaminaComp->GetCurrentStamina()));
	}

	MotionWarpingComp->AddOrUpdateWarpTargetFromLocationAndRotation(
		FrontLedgeWarpTargetName,
		DetectedLedge.FrontLedgeLocation,
		DetectedLedge.FrontLedgeRotation);

	SavedCapsuleCollision = CapsuleComp->GetCollisionEnabled();
	if (!bIsBlendingPostClimbYaw)
	{
		bSavedUseControllerRotationYaw = OwnerChar->bUseControllerRotationYaw;
	}
	bIsBlendingPostClimbYaw = false;
	PostClimbYawBlendElapsed = 0.0f;
	bClimbBlendOutTriggered = false;
	OwnerChar->bUseControllerRotationYaw = false;

	MoveComp->StopMovementImmediately();
	MoveComp->SetMovementMode(MOVE_Flying);
	CapsuleComp->SetCollisionEnabled(ECollisionEnabled::QueryOnly);

	const float MontageDuration = AnimInstance->Montage_Play(ChosenMontage, 1.0f);
	if (MontageDuration <= 0.0f)
	{
		MotionWarpingComp->RemoveWarpTarget(FrontLedgeWarpTargetName);
		CapsuleComp->SetCollisionEnabled(SavedCapsuleCollision);
		OwnerChar->bUseControllerRotationYaw = bSavedUseControllerRotationYaw;
		MoveComp->SetMovementMode(MoveComp->CurrentFloor.bBlockingHit ? MOVE_Walking : MOVE_Falling);
		return false;
	}

	bIsClimbing = true;
	ActiveClimbType = DetectedLedge.ClimbType;
	ActiveLedgeInfo = DetectedLedge;
	ActiveMontage = ChosenMontage;
	ActiveClimbElapsed = 0.0f;
	ActiveMontageDuration = MontageDuration;
	UpdateTickEnabled();

	FOnMontageBlendingOutStarted BlendingOutDelegate;
	BlendingOutDelegate.BindUObject(this, &ThisClass::HandleMontageBlendingOut);
	AnimInstance->Montage_SetBlendingOutDelegate(BlendingOutDelegate, ChosenMontage);

	FOnMontageEnded EndedDelegate;
	EndedDelegate.BindUObject(this, &ThisClass::HandleMontageEnded);
	AnimInstance->Montage_SetEndDelegate(EndedDelegate, ChosenMontage);

	UE_LOG(
		LogHuntPlayer,
		Log,
		TEXT("%s started %s climb (height=%.1f cm, ledge=%s, montage=%s)."),
		*OwnerChar->GetName(),
		ActiveClimbType == EHuntClimbType::HighClimb ? TEXT("HighClimb") : TEXT("Mantle"),
		ActiveLedgeInfo.LedgeHeight,
		*ActiveLedgeInfo.FrontLedgeLocation.ToCompactString(),
		*ChosenMontage->GetName());

	OnClimbStarted.Broadcast(ActiveClimbType, ActiveLedgeInfo.LedgeHeight);
	return true;
}

void UHuntClimbComponent::CancelClimb()
{
	if (!bIsClimbing)
	{
		return;
	}

	UAnimInstance* AnimInstanceToStop = nullptr;
	UAnimMontage* MontageToStop = ActiveMontage.Get();
	const bool bShouldStopMontage = !bClimbBlendOutTriggered && MontageToStop != nullptr;
	if (bShouldStopMontage)
	{
		if (AHuntCharacter* OwnerChar = CachedCharacter.Get())
		{
			if (USkeletalMeshComponent* MeshComp = OwnerChar->GetMesh())
			{
				AnimInstanceToStop = MeshComp->GetAnimInstance();
			}
		}
	}

	FinishClimb(true);

	if (bShouldStopMontage && AnimInstanceToStop && MontageToStop)
	{
		TriggerSmoothClimbBlendOut(AnimInstanceToStop, MontageToStop, 0.25f);
		bClimbBlendOutTriggered = false;
	}
}

void UHuntClimbComponent::TriggerSmoothClimbBlendOut(UAnimInstance* InAnimInstance, UAnimMontage* InMontage, float InBlendOutDuration)
{
	if (!InAnimInstance || !InMontage)
	{
		return;
	}

	bClimbBlendOutTriggered = true;

	FMontageBlendSettings BlendSettings;
	BlendSettings.BlendProfile = nullptr;
	BlendSettings.Blend.BlendTime = FMath::Max(0.15f, InBlendOutDuration);
	BlendSettings.Blend.BlendOption = EAlphaBlendOption::HermiteCubic;
	BlendSettings.BlendMode = EMontageBlendMode::Inertialization;
	InAnimInstance->Montage_StopWithBlendSettings(BlendSettings, InMontage);
}

bool UHuntClimbComponent::DetectClimbableLedge(FHuntClimbLedgeInfo& OutLedge) const
{
	const AHuntCharacter* OwnerChar = CachedCharacter.Get();
	UWorld* World = GetWorld();
	if (!OwnerChar || !World || bIsClimbing || OwnerChar->GetWaterState() == EHuntWaterState::Swimming)
	{
		return false;
	}

	const UCapsuleComponent* CapsuleComp = OwnerChar->GetCapsuleComponent();
	const UCharacterMovementComponent* MoveComp = OwnerChar->GetCharacterMovement();
	if (!CapsuleComp || !MoveComp)
	{
		return false;
	}

	const FVector ActorLoc = OwnerChar->GetActorLocation();
	const float CurrentHalfHeight = CapsuleComp->GetScaledCapsuleHalfHeight();
	const float CapsuleRadius = CapsuleComp->GetScaledCapsuleRadius();
	const float FeetZ = ActorLoc.Z - CurrentHalfHeight;

	float StandingHalfHeight = 96.0f;
	if (const ACharacter* DefaultChar = OwnerChar->GetClass()->GetDefaultObject<ACharacter>())
	{
		if (const UCapsuleComponent* DefaultCapsule = DefaultChar->GetCapsuleComponent())
		{
			StandingHalfHeight = DefaultCapsule->GetUnscaledCapsuleHalfHeight();
		}
	}

	const FVector Forward2D = FVector(OwnerChar->GetActorForwardVector().X, OwnerChar->GetActorForwardVector().Y, 0.0).GetSafeNormal();
	if (Forward2D.IsNearlyZero())
	{
		return false;
	}

	const float MinHeight = MoveComp->IsFalling() ? MinClimbHeightAir : MinClimbHeightGround;
	const float ProbeDist = MaxWallProbeDistance + (OwnerChar->IsSprinting() ? SprintWallProbeBonus : 0.0f);

	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(HuntClimbDetect), false, OwnerChar);
	QueryParams.bReturnPhysicalMaterial = false;

	// 1. Forward wall capsule sweep at chest level, then overhead if needed for tall ledges.
	FHitResult WallHit;
	const FCollisionShape WallShape = FCollisionShape::MakeCapsule(22.0f, 55.0f);
	const FVector WallStartLow(ActorLoc.X, ActorLoc.Y, FeetZ + 110.0f);
	bool bFoundWall = World->SweepSingleByChannel(
		WallHit,
		WallStartLow,
		WallStartLow + Forward2D * ProbeDist,
		FQuat::Identity,
		ECC_Pawn,
		WallShape,
		QueryParams);

	if (!bFoundWall)
	{
		const FVector WallStartHigh(ActorLoc.X, ActorLoc.Y, FeetZ + 190.0f);
		bFoundWall = World->SweepSingleByChannel(
			WallHit,
			WallStartHigh,
			WallStartHigh + Forward2D * ProbeDist,
			FQuat::Identity,
			ECC_Pawn,
			WallShape,
			QueryParams);
	}

	if (!bFoundWall || !WallHit.bBlockingHit || Cast<ACharacter>(WallHit.GetActor()) != nullptr)
	{
		return false;
	}

	if (WallHit.ImpactNormal.Z >= MaxWallSurfaceNormalZ)
	{
		return false;
	}

	FVector WallNormal2D(WallHit.ImpactNormal.X, WallHit.ImpactNormal.Y, 0.0);
	if (!WallNormal2D.Normalize())
	{
		return false;
	}

	const FVector IntoWall2D = -WallNormal2D;
	if (FVector::DotProduct(Forward2D, IntoWall2D) < static_cast<double>(MinFacingWallDot))
	{
		return false;
	}

	// 2. Downward sphere sweep slightly inside the wall face to find the climbable top surface.
	const FCollisionShape TopShape = FCollisionShape::MakeSphere(18.0f);
	const float TopStartZ = FeetZ + MaxClimbHeight + 35.0f;
	const float TopEndZ = FeetZ + MinHeight - 10.0f;

	FHitResult TopHit;
	bool bFoundTop = false;
	const float Insets[2] = { LedgeForwardInset, LedgeForwardInset + 16.0f };
	for (const float Inset : Insets)
	{
		const FVector ProbeXY = FVector(WallHit.ImpactPoint.X, WallHit.ImpactPoint.Y, 0.0) + IntoWall2D * Inset;
		const FVector TopStart(ProbeXY.X, ProbeXY.Y, TopStartZ);
		const FVector TopEnd(ProbeXY.X, ProbeXY.Y, TopEndZ);

		FHitResult CandidateHit;
		if (World->SweepSingleByChannel(CandidateHit, TopStart, TopEnd, FQuat::Identity, ECC_Pawn, TopShape, QueryParams)
			&& CandidateHit.bBlockingHit
			&& !CandidateHit.bStartPenetrating)
		{
			TopHit = CandidateHit;
			bFoundTop = true;
			break;
		}
	}

	if (!bFoundTop || TopHit.ImpactNormal.Z < MinTopSurfaceNormalZ)
	{
		return false;
	}

	const float LedgeHeight = static_cast<float>(TopHit.ImpactPoint.Z - FeetZ);
	if (LedgeHeight < MinHeight || LedgeHeight > MaxClimbHeight)
	{
		return false;
	}

	// 3. Horizontal edge refinement just below the top lip so the character's hands align tightly to the front rim.
	FVector FrontLedgeLoc(WallHit.ImpactPoint.X, WallHit.ImpactPoint.Y, TopHit.ImpactPoint.Z);
	FVector LedgeNormal2D = WallNormal2D;

	const FVector EdgeStart(TopHit.ImpactPoint.X + WallNormal2D.X * 80.0, TopHit.ImpactPoint.Y + WallNormal2D.Y * 80.0, TopHit.ImpactPoint.Z - 14.0);
	const FVector EdgeEnd(TopHit.ImpactPoint.X - WallNormal2D.X * 10.0, TopHit.ImpactPoint.Y - WallNormal2D.Y * 10.0, TopHit.ImpactPoint.Z - 14.0);
	FHitResult EdgeHit;
	if (World->SweepSingleByChannel(EdgeHit, EdgeStart, EdgeEnd, FQuat::Identity, ECC_Pawn, FCollisionShape::MakeSphere(10.0f), QueryParams)
		&& EdgeHit.bBlockingHit
		&& !EdgeHit.bStartPenetrating
		&& EdgeHit.ImpactNormal.Z < MaxWallSurfaceNormalZ)
	{
		FVector RefinedNormal(EdgeHit.ImpactNormal.X, EdgeHit.ImpactNormal.Y, 0.0);
		if (RefinedNormal.Normalize())
		{
			LedgeNormal2D = RefinedNormal;
			FrontLedgeLoc.X = EdgeHit.ImpactPoint.X;
			FrontLedgeLoc.Y = EdgeHit.ImpactPoint.Y;
		}
	}

	// 4. Verify standing capsule clearance on top of the ledge.
	const FCollisionShape StandShape = FCollisionShape::MakeCapsule(CapsuleRadius * 0.9f, StandingHalfHeight * 0.92f);
	const FVector StandDir2D = -LedgeNormal2D;
	const float StandInsets[2] = { StandingClearanceInset, StandingClearanceInset * 0.65f };
	FVector ValidStandLoc = FVector::ZeroVector;
	bool bHasClearance = false;

	for (const float StandInset : StandInsets)
	{
		const FVector CandidateLoc(
			FrontLedgeLoc.X + StandDir2D.X * StandInset,
			FrontLedgeLoc.Y + StandDir2D.Y * StandInset,
			TopHit.ImpactPoint.Z + StandingHalfHeight + 4.0);
		if (!World->OverlapBlockingTestByChannel(CandidateLoc, FQuat::Identity, ECC_Pawn, StandShape, QueryParams))
		{
			ValidStandLoc = CandidateLoc;
			bHasClearance = true;
			break;
		}
	}

	if (!bHasClearance)
	{
		return false;
	}

	OutLedge.FrontLedgeLocation = FrontLedgeLoc;
	OutLedge.FrontLedgeRotation = FRotator(0.0, StandDir2D.Rotation().Yaw, 0.0);
	OutLedge.TopStandLocation = ValidStandLoc;
	OutLedge.LedgeHeight = LedgeHeight;
	OutLedge.ClimbType = (LedgeHeight >= HighClimbHeightThreshold) ? EHuntClimbType::HighClimb : EHuntClimbType::Mantle;
	OutLedge.ObstacleActor = TopHit.GetActor();
	OutLedge.ObstacleComponent = TopHit.GetComponent();
	return true;
}

UAnimMontage* UHuntClimbComponent::SelectMontageForClimb(EHuntClimbType InClimbType)
{
	const TArray<TObjectPtr<UAnimMontage>>& Pool = (InClimbType == EHuntClimbType::HighClimb) ? HighClimbMontages : MantleMontages;
	if (Pool.Num() == 0)
	{
		return nullptr;
	}

	for (int32 Attempt = 0; Attempt < Pool.Num(); ++Attempt)
	{
		const int32 Index = (MontageAlternationIndex + Attempt) % Pool.Num();
		if (UAnimMontage* Candidate = Pool[Index].Get())
		{
			MontageAlternationIndex = (Index + 1) % Pool.Num();
			return Candidate;
		}
	}

	return nullptr;
}

void UHuntClimbComponent::FinishClimb(bool bInInterrupted)
{
	if (!bIsClimbing)
	{
		return;
	}

	bIsClimbing = false;
	bClimbBlendOutTriggered = false;
	ActiveClimbType = EHuntClimbType::None;
	ActiveMontage = nullptr;
	ActiveClimbElapsed = 0.0f;
	ActiveMontageDuration = 0.0f;

	if (AHuntCharacter* OwnerChar = CachedCharacter.Get())
	{
		if (UMotionWarpingComponent* MotionWarpingComp = OwnerChar->GetMotionWarpingComponent())
		{
			MotionWarpingComp->RemoveWarpTarget(FrontLedgeWarpTargetName);
		}

		if (UCapsuleComponent* CapsuleComp = OwnerChar->GetCapsuleComponent())
		{
			CapsuleComp->SetCollisionEnabled(SavedCapsuleCollision);
		}

		if (UCharacterMovementComponent* MoveComp = OwnerChar->GetCharacterMovement())
		{
			if (MoveComp->MovementMode == MOVE_Flying)
			{
				FVector InputDir2D(OwnerChar->GetPendingMovementInputVector().X, OwnerChar->GetPendingMovementInputVector().Y, 0.0);
				if (InputDir2D.IsNearlyZero(0.05))
				{
					InputDir2D = FVector(MoveComp->GetCurrentAcceleration().X, MoveComp->GetCurrentAcceleration().Y, 0.0);
				}
				const bool bHasMoveInput = InputDir2D.Normalize(0.05);

				MoveComp->SetMovementMode(MOVE_Walking);
				MoveComp->Velocity.Z = 0.0;

				if (bHasMoveInput)
				{
					// Seed minimal horizontal velocity so SandboxCharacter_CMC_ABP::IsMoving is immediately true
					// on frame 0 without a 1-frame Idle flash before Walk_Start.
					const double SeedSpeed = FMath::Clamp(MoveComp->Velocity.Size2D(), 40.0, 140.0);
					MoveComp->Velocity.X = InputDir2D.X * SeedSpeed;
					MoveComp->Velocity.Y = InputDir2D.Y * SeedSpeed;
				}
				else if (MoveComp->Velocity.Size2D() < 20.0)
				{
					MoveComp->Velocity.X = 0.0;
					MoveComp->Velocity.Y = 0.0;
				}

				MoveComp->FindFloor(OwnerChar->GetActorLocation(), MoveComp->CurrentFloor, false);
			}
		}

		if (!bInInterrupted && bSavedUseControllerRotationYaw && OwnerChar->GetController())
		{
			const float DeltaYaw = FMath::FindDeltaAngleDegrees(
				OwnerChar->GetActorRotation().Yaw,
				OwnerChar->GetController()->GetControlRotation().Yaw);
			if (FMath::Abs(DeltaYaw) > 1.0f)
			{
				OwnerChar->bUseControllerRotationYaw = false;
				bIsBlendingPostClimbYaw = true;
				PostClimbYawBlendElapsed = 0.0f;
			}
			else
			{
				OwnerChar->bUseControllerRotationYaw = bSavedUseControllerRotationYaw;
				bIsBlendingPostClimbYaw = false;
				PostClimbYawBlendElapsed = 0.0f;
			}
		}
		else
		{
			OwnerChar->bUseControllerRotationYaw = bSavedUseControllerRotationYaw;
			bIsBlendingPostClimbYaw = false;
			PostClimbYawBlendElapsed = 0.0f;
		}
	}

	UpdateTickEnabled();
	OnClimbEnded.Broadcast(bInInterrupted);
}

void UHuntClimbComponent::HandleMontageBlendingOut(UAnimMontage* InMontage, bool bInInterrupted)
{
	if (bIsClimbing && (!ActiveMontage.IsValid() || InMontage == ActiveMontage.Get()))
	{
		// CancelClimb() and EndPlay() call FinishClimb(true) directly before any delegate fires,
		// so any delegate callback while climbing is a normal completion (including BP_NotifyState_MontageBlendOut).
		FinishClimb(false);
	}
}

void UHuntClimbComponent::HandleMontageEnded(UAnimMontage* InMontage, bool bInInterrupted)
{
	if (bIsClimbing && (!ActiveMontage.IsValid() || InMontage == ActiveMontage.Get()))
	{
		FinishClimb(false);
	}
}
