// Copyright Epic Games, Inc. All Rights Reserved.

#include "Character/HuntCharacter.h"
#include "Camera/CameraComponent.h"
#include "Camera/CameraTypes.h"
#include "Character/HuntStaminaComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Debug/HuntDebugSettings.h"
#include "Debug/HuntLogChannels.h"
#include "DisplayDebugHelpers.h"
#include "Engine/Canvas.h"
#include "Engine/CollisionProfile.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Controller.h"
#include "Interaction/HuntInteractionComponent.h"

AHuntCharacter::AHuntCharacter()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = true;

	UCapsuleComponent* CapsuleComp = GetCapsuleComponent();
	check(CapsuleComp);
	CapsuleComp->InitCapsuleSize(42.0f, 96.0f);
	CapsuleComp->SetCollisionProfileName(UCollisionProfile::Pawn_ProfileName);
	CapsuleComp->SetNotifyRigidBodyCollision(true);

	bUseControllerRotationPitch = false;
	bUseControllerRotationYaw = true;
	bUseControllerRotationRoll = false;

	if (USkeletalMeshComponent* WorldMesh = GetMesh())
	{
		WorldMesh->SetRelativeLocationAndRotation(FVector(0.0f, 0.0f, -96.0f), FRotator(0.0f, -90.0f, 0.0f));
		WorldMesh->SetOwnerNoSee(true);
		WorldMesh->bCastHiddenShadow = true;
		WorldMesh->FirstPersonPrimitiveType = EFirstPersonPrimitiveType::WorldSpaceRepresentation;
		WorldMesh->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
	}

	FirstPersonMesh = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("FirstPersonMesh"));
	FirstPersonMesh->SetupAttachment(GetMesh());
	FirstPersonMesh->SetOnlyOwnerSee(true);
	FirstPersonMesh->SetCastShadow(false);
	FirstPersonMesh->FirstPersonPrimitiveType = EFirstPersonPrimitiveType::FirstPerson;
	FirstPersonMesh->SetCollisionProfileName(FName(TEXT("NoCollision")));

	ViewCameraComponent = CreateDefaultSubobject<UCameraComponent>(TEXT("ViewCameraComponent"));
	ViewCameraComponent->SetupAttachment(CapsuleComp);
	ViewCameraComponent->SetRelativeLocation(FVector(CameraForwardOffset, 0.0f, StandingCameraHeightOffset));
	ViewCameraComponent->bUsePawnControlRotation = true;
	ViewCameraComponent->SetFieldOfView(DefaultFOV);
	ViewCameraComponent->bEnableFirstPersonFieldOfView = true;
	ViewCameraComponent->FirstPersonFieldOfView = 75.0f;
	ViewCameraComponent->bEnableFirstPersonScale = true;
	ViewCameraComponent->FirstPersonScale = 0.6f;

	StaminaComponent = CreateDefaultSubobject<UHuntStaminaComponent>(TEXT("StaminaComponent"));
	InteractionComponent = CreateDefaultSubobject<UHuntInteractionComponent>(TEXT("InteractionComponent"));

	// Realistic hunting locomotion defaults (cm/s) with separate braking friction for weight/inertia.
	WalkProfile.MaxSpeed = 320.0f;
	WalkProfile.MaxAcceleration = 650.0f;
	WalkProfile.BrakingDeceleration = 650.0f;
	WalkProfile.GroundFriction = 4.5f;
	WalkProfile.BrakingFriction = 2.5f;
	WalkProfile.BobAmplitude = 1.6f;
	WalkProfile.BobFrequency = 7.5f;

	QuietWalkProfile.MaxSpeed = 150.0f;
	QuietWalkProfile.MaxAcceleration = 420.0f;
	QuietWalkProfile.BrakingDeceleration = 750.0f;
	QuietWalkProfile.GroundFriction = 6.5f;
	QuietWalkProfile.BrakingFriction = 4.5f;
	QuietWalkProfile.BobAmplitude = 0.7f;
	QuietWalkProfile.BobFrequency = 5.0f;

	SprintProfile.MaxSpeed = 580.0f;
	SprintProfile.MaxAcceleration = 850.0f;
	SprintProfile.BrakingDeceleration = 520.0f;
	SprintProfile.GroundFriction = 2.8f;
	SprintProfile.BrakingFriction = 1.6f;
	SprintProfile.BobAmplitude = 3.0f;
	SprintProfile.BobFrequency = 11.0f;

	CurrentCameraBaseZ = StandingCameraHeightOffset;
	CurrentBobAmplitude = WalkProfile.BobAmplitude;
	CurrentBobFrequency = WalkProfile.BobFrequency;
	CurrentTargetSpeed = WalkProfile.MaxSpeed;

	if (UCharacterMovementComponent* MoveComp = GetCharacterMovement())
	{
		MoveComp->GetNavAgentPropertiesRef().bCanCrouch = true;
		MoveComp->SetCrouchedHalfHeight(58.0f);
		MoveComp->MaxStepHeight = 45.0f;
		MoveComp->SetWalkableFloorAngle(45.0f);
		MoveComp->bCanWalkOffLedgesWhenCrouching = true;
		MoveComp->bUseSeparateBrakingFriction = true;
		MoveComp->BrakingFrictionFactor = 1.0f;
		MoveComp->bEnablePhysicsInteraction = true;
		MoveComp->bPushForceScaledToMass = false;
		MoveComp->InitialPushForceFactor = 250.0f;
		MoveComp->PushForceFactor = 45000.0f;
		MoveComp->TouchForceFactor = 0.5f;
		MoveComp->StandingDownwardForceScale = 1.0f;
	}

	ApplyMovementDefaultsImmediate();
}

void AHuntCharacter::BeginPlay()
{
	Super::BeginPlay();

	LastCollisionImpactTime = -10.0;
	if (UCapsuleComponent* CapsuleComp = GetCapsuleComponent())
	{
		CapsuleComp->OnComponentHit.AddUniqueDynamic(this, &ThisClass::HandleCapsuleHit);
	}

	CurrentCameraBaseZ = bIsCrouched ? CrouchedCameraHeightOffset : StandingCameraHeightOffset;
	CurrentBobAmplitude = WalkProfile.BobAmplitude;
	CurrentBobFrequency = WalkProfile.BobFrequency;
	CurrentBobOffsetZ = 0.0f;
	PreviousHorizontalVelocity = FVector::ZeroVector;
	SmoothedLocalAcceleration = FVector::ZeroVector;
	CurrentPivotInertiaFactor = 0.0f;
	CurrentCameraInertiaRoll = 0.0f;
	CurrentCameraInertiaPitch = 0.0f;
	if (ViewCameraComponent)
	{
		ViewCameraComponent->SetRelativeLocation(FVector(CameraForwardOffset, 0.0f, CurrentCameraBaseZ));
		ViewCameraComponent->SetFieldOfView(DefaultFOV);
	}

	ApplyMovementDefaultsImmediate();
	LastBroadcastGait = GetCurrentGait();
}

void AHuntCharacter::EndPlay(const EEndPlayReason::Type InEndPlayReason)
{
	if (UCapsuleComponent* CapsuleComp = GetCapsuleComponent())
	{
		CapsuleComp->OnComponentHit.RemoveDynamic(this, &ThisClass::HandleCapsuleHit);
	}

	Super::EndPlay(InEndPlayReason);
}

void AHuntCharacter::HandleCapsuleHit(
	UPrimitiveComponent* InHitComponent,
	AActor* InOtherActor,
	UPrimitiveComponent* InOtherComp,
	FVector InNormalImpulse,
	const FHitResult& InHit)
{
	if (!InOtherActor || InOtherActor == this || InHit.ImpactNormal.Z > 0.7f)
	{
		return;
	}

	const float ImpactSpeed = static_cast<float>(FVector::DotProduct(PreviousHorizontalVelocity, -InHit.ImpactNormal));
	if (ImpactSpeed < CollisionImpactMinSpeed)
	{
		return;
	}

	const UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	const double CurrentTime = World->GetTimeSeconds();
	if (CurrentTime - LastCollisionImpactTime < static_cast<double>(CollisionImpactCooldown))
	{
		return;
	}

	LastCollisionImpactTime = CurrentTime;
	const float ImpactAlpha = FMath::Clamp(
		(ImpactSpeed - CollisionImpactMinSpeed) / FMath::Max(1.0f, SprintProfile.MaxSpeed - CollisionImpactMinSpeed),
		0.15f,
		1.0f);

	if (bEnableCameraInertia)
	{
		CurrentCameraInertiaPitch = FMath::Clamp(
			CurrentCameraInertiaPitch - CollisionImpactCameraBumpDegrees * ImpactAlpha,
			-FMath::Max(CameraInertiaMaxPitch, CollisionImpactCameraBumpDegrees),
			CameraInertiaMaxPitch);
	}

	UE_LOG(
		LogHuntPlayer,
		Verbose,
		TEXT("%s impacted %s (%s) at %.1f cm/s."),
		*GetName(),
		*InOtherActor->GetName(),
		*GetNameSafe(InOtherComp),
		ImpactSpeed);

	OnPhysicalImpact.Broadcast(InOtherActor, InOtherComp, InHit, ImpactSpeed);
}

void AHuntCharacter::Tick(float InDeltaSeconds)
{
	Super::Tick(InDeltaSeconds);

	UpdateLocomotionGait(InDeltaSeconds);
	UpdateFirstPersonCamera(InDeltaSeconds);
	UpdateCameraInertia(InDeltaSeconds);
}

void AHuntCharacter::CalcCamera(float InDeltaTime, FMinimalViewInfo& InOutResult)
{
	Super::CalcCamera(InDeltaTime, InOutResult);

	if (bEnableCameraInertia)
	{
		InOutResult.Rotation.Pitch += CurrentCameraInertiaPitch;
		InOutResult.Rotation.Roll += CurrentCameraInertiaRoll;
	}
}

void AHuntCharacter::ApplyMoveInput(const FVector2D& InMovementVector)
{
	if (!Controller || InMovementVector.IsNearlyZero())
	{
		return;
	}

	const FRotator ControlRot = Controller->GetControlRotation();
	const FRotator YawRot(0.0f, ControlRot.Yaw, 0.0f);

	const FRotationMatrix YawMatrix(YawRot);
	const FVector ForwardDir = YawMatrix.GetUnitAxis(EAxis::X);
	const FVector RightDir = YawMatrix.GetUnitAxis(EAxis::Y);

	if (!FMath::IsNearlyZero(InMovementVector.Y))
	{
		AddMovementInput(ForwardDir, static_cast<float>(InMovementVector.Y));
	}

	if (!FMath::IsNearlyZero(InMovementVector.X))
	{
		AddMovementInput(RightDir, static_cast<float>(InMovementVector.X));
	}
}

void AHuntCharacter::ApplyLookInput(const FVector2D& InLookAxisVector)
{
	if (!Controller || InLookAxisVector.IsNearlyZero())
	{
		return;
	}

	if (!FMath::IsNearlyZero(InLookAxisVector.X))
	{
		AddControllerYawInput(static_cast<float>(InLookAxisVector.X));
	}

	if (!FMath::IsNearlyZero(InLookAxisVector.Y))
	{
		AddControllerPitchInput(static_cast<float>(InLookAxisVector.Y));
	}
}

void AHuntCharacter::StartJumpInput()
{
	if (bIsCrouched)
	{
		UnCrouch();
		return;
	}

	if (!CanJump())
	{
		return;
	}

	if (StaminaComponent && !StaminaComponent->CanJump())
	{
		return;
	}

	Jump();
	if (StaminaComponent)
	{
		StaminaComponent->ConsumeJumpStamina();
	}
}

void AHuntCharacter::StopJumpInput()
{
	StopJumping();
}

void AHuntCharacter::ToggleCrouchInput()
{
	if (bIsCrouched)
	{
		UnCrouch();
	}
	else if (CanCrouch())
	{
		bIsSprintRequested = false;
		Crouch();
	}
}

void AHuntCharacter::SetQuietWalkEnabled(bool bInEnabled)
{
	bIsQuietWalkActive = bInEnabled;
}

void AHuntCharacter::SetSprintEnabled(bool bInEnabled)
{
	bIsSprintRequested = bInEnabled;

	if (bIsSprintRequested && bIsCrouched)
	{
		UnCrouch();
	}
}

bool AHuntCharacter::TryInteractInput()
{
	return InteractionComponent ? InteractionComponent->TryInteract() : false;
}

bool AHuntCharacter::HasForwardSprintIntent() const
{
	const UCharacterMovementComponent* MoveComp = GetCharacterMovement();
	if (!MoveComp)
	{
		return false;
	}

	const FVector Accel2D(MoveComp->GetCurrentAcceleration().X, MoveComp->GetCurrentAcceleration().Y, 0.0);
	if (Accel2D.SizeSquared() <= 1.0)
	{
		return false;
	}

	const FVector Forward2D(GetActorForwardVector().X, GetActorForwardVector().Y, 0.0);
	const double ForwardDot = FVector::DotProduct(Accel2D.GetSafeNormal(), Forward2D.GetSafeNormal());
	return ForwardDot >= static_cast<double>(SprintMinForwardDot);
}

bool AHuntCharacter::CanSprintNow() const
{
	if (!bIsSprintRequested || bIsCrouched || bIsQuietWalkActive)
	{
		return false;
	}

	if (StaminaComponent && !StaminaComponent->CanSprint())
	{
		return false;
	}

	const UCharacterMovementComponent* MoveComp = GetCharacterMovement();
	return MoveComp && MoveComp->IsMovingOnGround() && HasForwardSprintIntent();
}

bool AHuntCharacter::IsSprinting() const
{
	return CanSprintNow() && (GetVelocity().Size2D() >= static_cast<double>(WalkProfile.MaxSpeed) * 0.75);
}

float AHuntCharacter::ComputeDirectionalSpeedMultiplier() const
{
	const UCharacterMovementComponent* MoveComp = GetCharacterMovement();
	if (!MoveComp)
	{
		return 1.0f;
	}

	const FVector Accel2D(MoveComp->GetCurrentAcceleration().X, MoveComp->GetCurrentAcceleration().Y, 0.0);
	if (Accel2D.SizeSquared() <= 1.0)
	{
		return 1.0f;
	}

	const FVector Forward2D(GetActorForwardVector().X, GetActorForwardVector().Y, 0.0);
	const float ForwardDot = FMath::Clamp(static_cast<float>(FVector::DotProduct(Accel2D.GetSafeNormal(), Forward2D.GetSafeNormal())), -1.0f, 1.0f);
	if (ForwardDot >= 0.0f)
	{
		return FMath::Lerp(StrafeSpeedMultiplier, 1.0f, ForwardDot);
	}

	return FMath::Lerp(StrafeSpeedMultiplier, BackwardSpeedMultiplier, -ForwardDot);
}

float AHuntCharacter::ComputePivotInertiaFactor() const
{
	if (!bEnableMovementInertia)
	{
		return 0.0f;
	}

	const UCharacterMovementComponent* MoveComp = GetCharacterMovement();
	if (!MoveComp || !MoveComp->IsMovingOnGround())
	{
		return 0.0f;
	}

	const FVector Vel2D(GetVelocity().X, GetVelocity().Y, 0.0);
	const double Speed = Vel2D.Size();
	if (Speed <= static_cast<double>(PivotInertiaMinSpeed))
	{
		return 0.0f;
	}

	const FVector Accel2D(MoveComp->GetCurrentAcceleration().X, MoveComp->GetCurrentAcceleration().Y, 0.0);
	if (Accel2D.SizeSquared() <= 1.0)
	{
		return 0.0f;
	}

	const float Alignment = FMath::Clamp(static_cast<float>(FVector::DotProduct(Vel2D.GetSafeNormal(), Accel2D.GetSafeNormal())), -1.0f, 1.0f);
	const float TurnSeverity = FMath::Clamp((0.5f - Alignment) / 1.5f, 0.0f, 1.0f);
	const float SpeedRange = FMath::Max(1.0f, SprintProfile.MaxSpeed - PivotInertiaMinSpeed);
	const float SpeedWeight = FMath::Clamp((static_cast<float>(Speed) - PivotInertiaMinSpeed) / SpeedRange, 0.0f, 1.0f);
	return TurnSeverity * SpeedWeight;
}

const FHuntGaitMovementProfile& AHuntCharacter::GetTargetGaitProfile() const
{
	if (bIsQuietWalkActive)
	{
		return QuietWalkProfile;
	}

	if (CanSprintNow())
	{
		return SprintProfile;
	}

	return WalkProfile;
}

EHuntGait AHuntCharacter::GetCurrentGait() const
{
	const UCharacterMovementComponent* MoveComp = GetCharacterMovement();
	if (MoveComp && !MoveComp->IsMovingOnGround())
	{
		return EHuntGait::InAir;
	}

	if (bIsCrouched)
	{
		return EHuntGait::Crouched;
	}

	const double HorizontalSpeed = GetVelocity().Size2D();
	if (HorizontalSpeed < 5.0)
	{
		return EHuntGait::Idle;
	}

	if (IsSprinting())
	{
		return EHuntGait::Sprint;
	}

	if (bIsQuietWalkActive)
	{
		return EHuntGait::QuietWalk;
	}

	return EHuntGait::Walk;
}

void AHuntCharacter::ApplyMovementDefaultsImmediate()
{
	if (UCharacterMovementComponent* MoveComp = GetCharacterMovement())
	{
		MoveComp->bUseSeparateBrakingFriction = bEnableMovementInertia;
		MoveComp->BrakingFrictionFactor = bEnableMovementInertia ? 1.0f : 2.0f;
		MoveComp->MaxWalkSpeed = WalkProfile.MaxSpeed;
		MoveComp->MaxAcceleration = WalkProfile.MaxAcceleration;
		MoveComp->BrakingDecelerationWalking = WalkProfile.BrakingDeceleration;
		MoveComp->GroundFriction = WalkProfile.GroundFriction;
		MoveComp->BrakingFriction = bEnableMovementInertia ? WalkProfile.BrakingFriction : WalkProfile.GroundFriction;
		MoveComp->MaxWalkSpeedCrouched = CrouchedWalkSpeed;
	}

	CurrentTargetSpeed = WalkProfile.MaxSpeed;
}

void AHuntCharacter::UpdateLocomotionGait(float InDeltaSeconds)
{
	if (UCharacterMovementComponent* MoveComp = GetCharacterMovement())
	{
		const FHuntGaitMovementProfile& TargetProfile = GetTargetGaitProfile();
		const float TargetSpeed = CanSprintNow()
			? SprintProfile.MaxSpeed
			: TargetProfile.MaxSpeed * ComputeDirectionalSpeedMultiplier();

		CurrentTargetSpeed = TargetSpeed;

		const float RawPivotInertia = ComputePivotInertiaFactor();
		CurrentPivotInertiaFactor = FMath::FInterpTo(CurrentPivotInertiaFactor, RawPivotInertia, InDeltaSeconds, 12.0f);

		const float TargetAccel = TargetProfile.MaxAcceleration * FMath::Lerp(1.0f, PivotAccelerationScale, CurrentPivotInertiaFactor);
		const float TargetGroundFriction = TargetProfile.GroundFriction * FMath::Lerp(1.0f, PivotFrictionScale, CurrentPivotInertiaFactor);
		const float TargetBrakingFriction = bEnableMovementInertia ? TargetProfile.BrakingFriction : TargetProfile.GroundFriction;

		MoveComp->bUseSeparateBrakingFriction = bEnableMovementInertia;
		MoveComp->BrakingFrictionFactor = bEnableMovementInertia ? 1.0f : 2.0f;
		MoveComp->MaxWalkSpeed = FMath::FInterpTo(MoveComp->MaxWalkSpeed, TargetSpeed, InDeltaSeconds, GaitTransitionInterpSpeed);
		MoveComp->MaxAcceleration = FMath::FInterpTo(MoveComp->MaxAcceleration, TargetAccel, InDeltaSeconds, GaitTransitionInterpSpeed);
		MoveComp->BrakingDecelerationWalking = FMath::FInterpTo(MoveComp->BrakingDecelerationWalking, TargetProfile.BrakingDeceleration, InDeltaSeconds, GaitTransitionInterpSpeed);
		MoveComp->GroundFriction = FMath::FInterpTo(MoveComp->GroundFriction, TargetGroundFriction, InDeltaSeconds, GaitTransitionInterpSpeed);
		MoveComp->BrakingFriction = FMath::FInterpTo(MoveComp->BrakingFriction, TargetBrakingFriction, InDeltaSeconds, GaitTransitionInterpSpeed);
		MoveComp->MaxWalkSpeedCrouched = CrouchedWalkSpeed;
	}

	const EHuntGait NewGait = GetCurrentGait();
	if (NewGait != LastBroadcastGait)
	{
		const EHuntGait PreviousGait = LastBroadcastGait;
		LastBroadcastGait = NewGait;
		OnGaitChanged.Broadcast(NewGait, PreviousGait);
	}

	if (StaminaComponent)
	{
		StaminaComponent->UpdateStamina(InDeltaSeconds, NewGait == EHuntGait::Sprint, GetVelocity().Size2D() > 15.0);
	}
}

void AHuntCharacter::UpdateFirstPersonCamera(float InDeltaSeconds)
{
	if (!ViewCameraComponent)
	{
		return;
	}

	// Smooth eye-height interpolation between standing and crouched stances.
	const float TargetBaseZ = bIsCrouched ? CrouchedCameraHeightOffset : StandingCameraHeightOffset;
	CurrentCameraBaseZ = FMath::FInterpTo(CurrentCameraBaseZ, TargetBaseZ, InDeltaSeconds, CameraHeightInterpSpeed);

	// Smooth per-gait vertical head bob scaled by current horizontal ground speed.
	const FHuntGaitMovementProfile& ActiveProfile = GetTargetGaitProfile();
	const float TargetBobAmplitude = bIsCrouched ? CrouchedBobAmplitude : ActiveProfile.BobAmplitude;
	const float TargetBobFrequency = bIsCrouched ? CrouchedBobFrequency : ActiveProfile.BobFrequency;
	CurrentBobAmplitude = FMath::FInterpTo(CurrentBobAmplitude, TargetBobAmplitude, InDeltaSeconds, GaitTransitionInterpSpeed);
	CurrentBobFrequency = FMath::FInterpTo(CurrentBobFrequency, TargetBobFrequency, InDeltaSeconds, GaitTransitionInterpSpeed);

	float TargetBobZ = 0.0f;
	const UCharacterMovementComponent* MoveComp = GetCharacterMovement();
	const double HorizontalSpeed = GetVelocity().Size2D();
	if (bEnableHeadBob && MoveComp && MoveComp->IsMovingOnGround() && HorizontalSpeed > 15.0)
	{
		const float ReferenceSpeed = bIsCrouched ? FMath::Max(1.0f, CrouchedWalkSpeed) : FMath::Max(1.0f, CurrentTargetSpeed);
		const float SpeedAlpha = FMath::Clamp(static_cast<float>(HorizontalSpeed / ReferenceSpeed), 0.0f, 1.0f);
		CurrentBobPhase += InDeltaSeconds * CurrentBobFrequency * FMath::Max(0.35f, SpeedAlpha);
		TargetBobZ = FMath::Sin(CurrentBobPhase) * CurrentBobAmplitude * SpeedAlpha;
	}
	else
	{
		CurrentBobPhase = 0.0f;
	}
	CurrentBobOffsetZ = FMath::FInterpTo(CurrentBobOffsetZ, TargetBobZ, InDeltaSeconds, 12.0f);

	FVector CamLoc = ViewCameraComponent->GetRelativeLocation();
	CamLoc.X = CameraForwardOffset;
	CamLoc.Y = 0.0f;
	CamLoc.Z = CurrentCameraBaseZ + CurrentBobOffsetZ;
	ViewCameraComponent->SetRelativeLocation(CamLoc);

	// Smooth Sprint FOV response.
	const float TargetFOV = IsSprinting() ? SprintFOV : DefaultFOV;
	const float NewFOV = FMath::FInterpTo(ViewCameraComponent->FieldOfView, TargetFOV, InDeltaSeconds, FOVInterpSpeed);
	if (!FMath::IsNearlyEqual(NewFOV, ViewCameraComponent->FieldOfView, 0.01f))
	{
		ViewCameraComponent->SetFieldOfView(NewFOV);
	}
}

void AHuntCharacter::UpdateCameraInertia(float InDeltaSeconds)
{
	const FVector CurrentHorizVel(GetVelocity().X, GetVelocity().Y, 0.0);
	if (!bEnableCameraInertia || InDeltaSeconds <= KINDA_SMALL_NUMBER)
	{
		PreviousHorizontalVelocity = CurrentHorizVel;
		CurrentCameraInertiaRoll = FMath::FInterpTo(CurrentCameraInertiaRoll, 0.0f, InDeltaSeconds, CameraInertiaInterpSpeed);
		CurrentCameraInertiaPitch = FMath::FInterpTo(CurrentCameraInertiaPitch, 0.0f, InDeltaSeconds, CameraInertiaInterpSpeed);
		return;
	}

	const FVector WorldHorizAccel = (CurrentHorizVel - PreviousHorizontalVelocity) / static_cast<double>(InDeltaSeconds);
	PreviousHorizontalVelocity = CurrentHorizVel;

	const FVector Forward2D = FVector(GetActorForwardVector().X, GetActorForwardVector().Y, 0.0).GetSafeNormal();
	const FVector Right2D = FVector(GetActorRightVector().X, GetActorRightVector().Y, 0.0).GetSafeNormal();

	const FVector RawLocalAccel(
		FVector::DotProduct(WorldHorizAccel, Forward2D),
		FVector::DotProduct(WorldHorizAccel, Right2D),
		0.0);
	SmoothedLocalAcceleration = FMath::VInterpTo(SmoothedLocalAcceleration, RawLocalAccel, InDeltaSeconds, 10.0f);

	float TargetRoll = 0.0f;
	float TargetPitch = 0.0f;

	const UCharacterMovementComponent* MoveComp = GetCharacterMovement();
	if (MoveComp && MoveComp->IsMovingOnGround())
	{
		const float RightSpeed = static_cast<float>(FVector::DotProduct(CurrentHorizVel, Right2D));
		const float SpeedNorm = FMath::Clamp(RightSpeed / FMath::Max(1.0f, SprintProfile.MaxSpeed), -1.0f, 1.0f);
		const float LatAccelNorm = FMath::Clamp(static_cast<float>(SmoothedLocalAcceleration.Y) / 1000.0f, -1.0f, 1.0f);
		TargetRoll = FMath::Clamp((SpeedNorm * 0.65f + LatAccelNorm * 0.35f) * CameraInertiaMaxRoll, -CameraInertiaMaxRoll, CameraInertiaMaxRoll);

		const float FwdAccelNorm = FMath::Clamp(static_cast<float>(SmoothedLocalAcceleration.X) / 1000.0f, -1.0f, 1.0f);
		// Positive pitch looks up; negative acceleration (braking) gives a subtle forward/downward dip.
		TargetPitch = FMath::Clamp(FwdAccelNorm * CameraInertiaMaxPitch, -CameraInertiaMaxPitch, CameraInertiaMaxPitch);
	}

	CurrentCameraInertiaRoll = FMath::FInterpTo(CurrentCameraInertiaRoll, TargetRoll, InDeltaSeconds, CameraInertiaInterpSpeed);
	CurrentCameraInertiaPitch = FMath::FInterpTo(CurrentCameraInertiaPitch, TargetPitch, InDeltaSeconds, CameraInertiaInterpSpeed);
}

void AHuntCharacter::DisplayDebug(UCanvas* InCanvas, const FDebugDisplayInfo& InDebugDisplay, float& InOutYL, float& InOutYPos)
{
	Super::DisplayDebug(InCanvas, InDebugDisplay, InOutYL, InOutYPos);

#if HUNT_WITH_DEBUG
	if (!InCanvas || !UHuntDebugSettings::IsLocomotionDebugEnabled())
	{
		return;
	}

	FDisplayDebugManager& DebugManager = InCanvas->DisplayDebugManager;
	DebugManager.SetDrawColor(FColor(120, 230, 160));

	const double SpeedCmPerSec = GetVelocity().Size2D();
	const double SpeedMetersPerSec = SpeedCmPerSec * 0.01;
	const UCharacterMovementComponent* MoveComp = GetCharacterMovement();
	const float MaxWalkSpeedVal = MoveComp ? MoveComp->MaxWalkSpeed : 0.0f;
	const float MaxAccelVal = MoveComp ? MoveComp->MaxAcceleration : 0.0f;
	const float GroundFricVal = MoveComp ? MoveComp->GroundFriction : 0.0f;
	const float BrakingFricVal = MoveComp ? MoveComp->BrakingFriction : 0.0f;
	const EHuntGait Gait = GetCurrentGait();
	const TCHAR* GaitLabel = TEXT("Unknown");
	switch (Gait)
	{
	case EHuntGait::Idle: GaitLabel = TEXT("Idle"); break;
	case EHuntGait::Crouched: GaitLabel = TEXT("Crouched"); break;
	case EHuntGait::QuietWalk: GaitLabel = TEXT("QuietWalk"); break;
	case EHuntGait::Walk: GaitLabel = TEXT("Walk"); break;
	case EHuntGait::Sprint: GaitLabel = TEXT("Sprint"); break;
	case EHuntGait::InAir: GaitLabel = TEXT("InAir"); break;
	default: break;
	}

	const float CurrentFOV = ViewCameraComponent ? ViewCameraComponent->FieldOfView : 0.0f;
	DebugManager.DrawString(FString::Printf(
		TEXT("[Hunt FP] Gait: %s | Speed: %.1f cm/s (%.2f m/s) | TargetMax: %.1f | Accel: %.0f | FOV: %.1f | EyeZ: %.1f cm | Quiet=%d SprintReq=%d Crouch=%d"),
		GaitLabel,
		SpeedCmPerSec,
		SpeedMetersPerSec,
		MaxWalkSpeedVal,
		MaxAccelVal,
		CurrentFOV,
		CurrentCameraBaseZ,
		bIsQuietWalkActive ? 1 : 0,
		bIsSprintRequested ? 1 : 0,
		bIsCrouched ? 1 : 0));

	DebugManager.DrawString(FString::Printf(
		TEXT("[Hunt Inertia] GroundFric: %.2f | BrakingFric: %.2f | PivotInertia: %.2f | CamRoll: %.2f deg | CamPitch: %.2f deg"),
		GroundFricVal,
		BrakingFricVal,
		CurrentPivotInertiaFactor,
		CurrentCameraInertiaRoll,
		CurrentCameraInertiaPitch));

	if (StaminaComponent)
	{
		DebugManager.DrawString(FString::Printf(
			TEXT("[Hunt Stamina] %.1f / %.1f (%.0f%%) | Exhausted: %s | RegenDelay: %.2f s"),
			StaminaComponent->GetCurrentStamina(),
			StaminaComponent->GetMaxStamina(),
			StaminaComponent->GetStaminaNormalized() * 100.0f,
			StaminaComponent->IsExhausted() ? TEXT("YES") : TEXT("no"),
			StaminaComponent->GetRegenDelayRemaining()));
	}

	if (InteractionComponent)
	{
		const AActor* Target = InteractionComponent->GetFocusedInteractable();
		DebugManager.DrawString(FString::Printf(
			TEXT("[Hunt Interact] Target: %s | Prompt: %s"),
			Target ? *Target->GetName() : TEXT("None"),
			Target ? *InteractionComponent->GetFocusedPrompt().ToString() : TEXT("-")));
	}
#endif
}
