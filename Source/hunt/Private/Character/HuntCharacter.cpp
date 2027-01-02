// Copyright Epic Games, Inc. All Rights Reserved.

#include "Character/HuntCharacter.h"
#include "HuntCharacterMovementComponent.h"
#include "Camera/CameraComponent.h"
#include "Weapons/HuntWinchesterComponent.h"
#include "Weapons/HuntGripAnimInstance.h"
#include "Camera/CameraTypes.h"
#include "Character/HuntClimbComponent.h"
#include "Character/HuntFootPlacementComponent.h"
#include "Character/HuntStaminaComponent.h"
#include "MotionWarpingComponent.h"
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
#include "GameFramework/SpringArmComponent.h"
#include "Interaction/HuntInteractionComponent.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"
#include "Water/HuntRiverHydrologyProfile.h"
#include "Water/HuntWaterBody.h"
#include "Water/HuntWaterSubsystem.h"
#include "Weather/HuntWeatherSubsystem.h"
#include "Wildlife/HuntFoliageInteractionSubsystem.h"
#include "Wildlife/HuntWildlifeSubsystem.h"

AHuntCharacter::AHuntCharacter(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer.SetDefaultSubobjectClass<UHuntCharacterMovementComponent>(ACharacter::CharacterMovementComponentName))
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
	ViewCameraComponent->FirstPersonFieldOfView = 88.0f;
	ViewCameraComponent->bEnableFirstPersonScale = true;
	ViewCameraComponent->FirstPersonScale = 0.65f;

	ThirdPersonSpringArm = CreateDefaultSubobject<USpringArmComponent>(TEXT("ThirdPersonSpringArm"));
	ThirdPersonSpringArm->SetupAttachment(CapsuleComp);
	ThirdPersonSpringArm->SetRelativeLocation(FVector(0.0f, 0.0f, ThirdPersonStandingHeightOffset));
	ThirdPersonSpringArm->TargetArmLength = ThirdPersonArmLength;
	ThirdPersonSpringArm->SocketOffset = ThirdPersonSocketOffset;
	ThirdPersonSpringArm->bUsePawnControlRotation = true;
	ThirdPersonSpringArm->bDoCollisionTest = true;
	ThirdPersonSpringArm->ProbeSize = 14.0f;
	ThirdPersonSpringArm->ProbeChannel = ECC_Camera;
	ThirdPersonSpringArm->bEnableCameraLag = true;
	ThirdPersonSpringArm->CameraLagSpeed = 12.0f;
	ThirdPersonSpringArm->CameraLagMaxDistance = 40.0f;
	ThirdPersonSpringArm->bEnableCameraRotationLag = false;

	ThirdPersonCameraComponent = CreateDefaultSubobject<UCameraComponent>(TEXT("ThirdPersonCameraComponent"));
	ThirdPersonCameraComponent->SetupAttachment(ThirdPersonSpringArm, USpringArmComponent::SocketName);
	ThirdPersonCameraComponent->bUsePawnControlRotation = false;
	ThirdPersonCameraComponent->bAutoActivate = false;
	ThirdPersonCameraComponent->SetFieldOfView(ThirdPersonFOV);

	Winchester = CreateDefaultSubobject<UHuntWinchesterComponent>(TEXT("Winchester"));
	Winchester->SetupAttachment(CapsuleComp);

	StaminaComponent = CreateDefaultSubobject<UHuntStaminaComponent>(TEXT("StaminaComponent"));
	InteractionComponent = CreateDefaultSubobject<UHuntInteractionComponent>(TEXT("InteractionComponent"));
	FootPlacementComponent = CreateDefaultSubobject<UHuntFootPlacementComponent>(TEXT("FootPlacementComponent"));
	MotionWarpingComponent = CreateDefaultSubobject<UMotionWarpingComponent>(TEXT("MotionWarpingComponent"));
	ClimbComponent = CreateDefaultSubobject<UHuntClimbComponent>(TEXT("ClimbComponent"));

	// Grounded hunting locomotion defaults calibrated to a soft, calm walk (150 cm/s) and athletic run (490 cm/s).
	WalkProfile.MaxSpeed = 150.0f;
	WalkProfile.MaxAcceleration = 620.0f;
	WalkProfile.BrakingDeceleration = 820.0f;
	WalkProfile.GroundFriction = 5.8f;
	WalkProfile.BrakingFriction = 4.0f;
	WalkProfile.BobAmplitude = 0.65f;
	WalkProfile.BobFrequency = 4.8f;

	QuietWalkProfile.MaxSpeed = 115.0f;
	QuietWalkProfile.MaxAcceleration = 520.0f;
	QuietWalkProfile.BrakingDeceleration = 780.0f;
	QuietWalkProfile.GroundFriction = 6.2f;
	QuietWalkProfile.BrakingFriction = 4.5f;
	QuietWalkProfile.BobAmplitude = 0.35f;
	QuietWalkProfile.BobFrequency = 4.0f;

	SprintProfile.MaxSpeed = 490.0f;
	SprintProfile.MaxAcceleration = 1150.0f;
	SprintProfile.BrakingDeceleration = 1350.0f;
	SprintProfile.GroundFriction = 5.5f;
	SprintProfile.BrakingFriction = 3.5f;
	SprintProfile.BobAmplitude = 2.0f;
	SprintProfile.BobFrequency = 9.0f;

	CurrentCameraBaseZ = StandingCameraHeightOffset;
	CurrentCameraForwardX = CameraForwardOffset;
	CurrentThirdPersonBaseZ = ThirdPersonStandingHeightOffset;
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
		MoveComp->bOrientRotationToMovement = false;
		MoveComp->bUseControllerDesiredRotation = false;
		MoveComp->bAllowPhysicsRotationDuringAnimRootMotion = true;
		MoveComp->RotationRate = FRotator(0.0f, 540.0f, 0.0f);
		MoveComp->bEnablePhysicsInteraction = true;
		MoveComp->bPushForceScaledToMass = false;
		MoveComp->InitialPushForceFactor = 250.0f;
		MoveComp->PushForceFactor = 45000.0f;
		MoveComp->TouchForceFactor = 0.5f;
		MoveComp->StandingDownwardForceScale = 1.0f;
		MoveComp->JumpZVelocity = 450.0f;
		MoveComp->GravityScale = 1.55f;
		MoveComp->AirControl = 0.15f;
		MoveComp->FallingLateralFriction = 0.08f;
		MoveComp->BrakingDecelerationFalling = 40.0f;
	}

	ApplyMovementDefaultsImmediate();
}

void AHuntCharacter::BeginPlay()
{
	Super::BeginPlay();

	LastCollisionImpactTime = -10.0;
	LastWaterSplashTime = -10.0;
	bIsJumpHeld = false;
	bIsCameraUnderwater = false;
	CurrentWaterState = EHuntWaterState::Dry;
	CurrentWaterDepth = 0.0f;
	CurrentWaterSurfaceZ = 0.0f;
	CurrentWaterFlowVelocity = FVector::ZeroVector;

	if (!WaterRippleMPC)
	{
		WaterRippleMPC = LoadObject<UMaterialParameterCollection>(nullptr, TEXT("/Game/Environment/Materials/MPC_HuntWater.MPC_HuntWater"));
	}

	if (UCapsuleComponent* CapsuleComp = GetCapsuleComponent())
	{
		CapsuleComp->OnComponentHit.AddUniqueDynamic(this, &ThisClass::HandleCapsuleHit);
	}

	CurrentCameraBaseZ = bIsCrouched ? CrouchedCameraHeightOffset : StandingCameraHeightOffset;
	CurrentCameraForwardX = bIsCrouched ? CrouchedCameraForwardOffset : CameraForwardOffset;
	CurrentThirdPersonBaseZ = bIsCrouched ? ThirdPersonCrouchedHeightOffset : ThirdPersonStandingHeightOffset;
	bIsThirdPerson = bStartInThirdPerson;
	CurrentBobAmplitude = WalkProfile.BobAmplitude;
	CurrentBobFrequency = WalkProfile.BobFrequency;
	CurrentBobOffsetZ = 0.0f;
	PreviousHorizontalVelocity = FVector::ZeroVector;
	SmoothedLocalAcceleration = FVector::ZeroVector;
	CurrentPivotInertiaFactor = 0.0f;
	CurrentCameraInertiaRoll = 0.0f;
	CurrentCameraInertiaPitch = 0.0f;
	UnderwaterPostProcessWeight = 0.0f;
	if (ViewCameraComponent)
	{
		ViewCameraComponent->SetRelativeLocation(FVector(CurrentCameraForwardX, 0.0f, CurrentCameraBaseZ));
		ViewCameraComponent->SetFieldOfView(DefaultFOV);
	}
	if (ThirdPersonSpringArm)
	{
		ThirdPersonSpringArm->SetRelativeLocation(FVector(0.0f, 0.0f, CurrentThirdPersonBaseZ));
		ThirdPersonSpringArm->TargetArmLength = ThirdPersonArmLength;
		ThirdPersonSpringArm->SocketOffset = ThirdPersonSocketOffset;
	}
	if (ThirdPersonCameraComponent)
	{
		ThirdPersonCameraComponent->SetFieldOfView(ThirdPersonFOV);
	}
	ApplyCameraPerspective();

	// Both grip passes need this frame's rifle transform and locomotion pose.
	if (USkeletalMeshComponent* SourceMesh = GetMesh())
	{
		for (USkeletalMeshComponent* Visual : TInlineComponentArray<USkeletalMeshComponent*>(this))
		{
			if (Visual != SourceMesh && (Visual == FirstPersonMesh || Cast<UHuntGripAnimInstance>(Visual->GetAnimInstance())))
			{
				Visual->AddTickPrerequisiteActor(this);
				Visual->AddTickPrerequisiteComponent(SourceMesh);
			}
		}
	}

	ApplyMovementDefaultsImmediate();
	LastBroadcastGait = GetCurrentGait();

	if (UWorld* World = GetWorld())
	{
		if (UHuntFoliageInteractionSubsystem* FoliageSub = World->GetSubsystem<UHuntFoliageInteractionSubsystem>())
		{
			FoliageSub->RegisterBender(this, 1.0f, 1.0f, 100, 0.0f);
		}
	}
}

void AHuntCharacter::EndPlay(const EEndPlayReason::Type InEndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		if (UHuntFoliageInteractionSubsystem* FoliageSub = World->GetSubsystem<UHuntFoliageInteractionSubsystem>())
		{
			FoliageSub->UnregisterBender(this);
		}
	}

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

	UpdateWaterInteraction(InDeltaSeconds);
	UpdateRotationMode();
	UpdateLocomotionGait(InDeltaSeconds);
	UpdateFirstPersonCamera(InDeltaSeconds);
	UpdateThirdPersonCamera(InDeltaSeconds);
	UpdateCameraInertia(InDeltaSeconds);
	const bool bWasScoped = Winchester->IsThroughScope();
	Winchester->UpdatePose(*this, InDeltaSeconds);
	if (!bIsThirdPerson && FirstPersonMesh && bWasScoped != Winchester->IsThroughScope())
	{
		FirstPersonMesh->SetVisibility(!Winchester->IsThroughScope());
	}
}

void AHuntCharacter::CalcCamera(float InDeltaTime, FMinimalViewInfo& InOutResult)
{
	Super::CalcCamera(InDeltaTime, InOutResult);
	Winchester->ApplyZoom(InOutResult);

	if (bEnableCameraInertia && !bIsThirdPerson)
	{
		InOutResult.Rotation.Pitch += CurrentCameraInertiaPitch * (1.f - Winchester->GetAimAlpha());
		InOutResult.Rotation.Roll += CurrentCameraInertiaRoll * (1.f - Winchester->GetAimAlpha());
	}
}

void AHuntCharacter::ApplyMoveInput(const FVector2D& InMovementVector)
{
	if (!Controller || InMovementVector.IsNearlyZero())
	{
		return;
	}

	if (IsClimbing() && !ClimbComponent->IsInEarlyExitWindow())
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
	bIsJumpHeld = true;
	if (ClimbComponent)
	{
		ClimbComponent->NotifyJumpInputChanged(true);
	}

	if (CurrentWaterState == EHuntWaterState::Swimming)
	{
		return;
	}

	if (IsClimbing())
	{
		return;
	}

	if (ClimbComponent && ClimbComponent->TryStartClimb())
	{
		return;
	}

	if (bIsCrouched)
	{
		UnCrouch();
		if (!bIsSprintRequested)
		{
			return;
		}
		if (UCharacterMovementComponent* MoveComp = GetCharacterMovement())
		{
			MoveComp->UnCrouch(false);
		}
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
	bIsJumpHeld = false;
	if (ClimbComponent)
	{
		ClimbComponent->NotifyJumpInputChanged(false);
	}
	StopJumping();
}

void AHuntCharacter::ToggleCrouchInput()
{
	if (IsClimbing())
	{
		return;
	}

	if (bIsCrouched)
	{
		UnCrouch();
	}
	else if (CanCrouch())
	{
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
}

bool AHuntCharacter::TryInteractInput()
{
	if (IsClimbing())
	{
		return false;
	}

	return InteractionComponent ? InteractionComponent->TryInteract() : false;
}

bool AHuntCharacter::IsClimbing() const
{
	return ClimbComponent && ClimbComponent->IsClimbing();
}

bool AHuntCharacter::IsMovingForRotationMode() const
{
	const UCharacterMovementComponent* MoveComp = GetCharacterMovement();
	if (!MoveComp)
	{
		return false;
	}

	const FVector Accel2D(MoveComp->GetCurrentAcceleration().X, MoveComp->GetCurrentAcceleration().Y, 0.0);
	if (Accel2D.SizeSquared() > 1.0)
	{
		return true;
	}

	return GetVelocity().Size2D() > 15.0;
}

bool AHuntCharacter::WantsToStrafeForAnimation() const
{
	if (!bIsThirdPerson)
	{
		return true;
	}

	if (Winchester && (Winchester->IsAimHeld() || Winchester->GetAimAlpha() > 0.05f || Winchester->HasRecentFireIntent()))
	{
		return true;
	}

	// While standing still on the ground in 3P, keep Strafe active so GASP turns the head first via
	// AimOffset and then triggers mocap Turn-in-Place for the torso/feet once camera yaw exceeds threshold.
	if (!IsMovingForRotationMode() && !IsClimbing() && CurrentWaterState != EHuntWaterState::Swimming)
	{
		if (const UCharacterMovementComponent* MoveComp = GetCharacterMovement())
		{
			if (MoveComp->IsMovingOnGround())
			{
				return true;
			}
		}
	}

	return false;
}

bool AHuntCharacter::WantsToAimForAnimation() const
{
	if (!bIsThirdPerson)
	{
		return true;
	}

	if (Winchester && (Winchester->IsAimHeld() || Winchester->GetAimAlpha() > 0.05f || Winchester->HasRecentFireIntent()))
	{
		return true;
	}

	// Allow GASP ShouldTurnInPlace while standing idle in 3P so the torso follows promptly after the head turns.
	return WantsToStrafeForAnimation();
}

bool AHuntCharacter::WantsToWalkForAnimation() const
{
	return GetAnimationGaitIndex() == 0;
}

bool AHuntCharacter::WantsToSprintForAnimation() const
{
	return GetAnimationGaitIndex() == 2;
}

int32 AHuntCharacter::GetAnimationGaitIndex() const
{
	if (IsSprinting())
	{
		if (!bIsCrouched && SprintProfile.MaxSpeed >= 560.0f && GetVelocity().Size2D() >= 510.0)
		{
			return 2;
		}
		return 1;
	}

	return 0;
}

FRotator AHuntCharacter::GetAnimationOrientationIntent() const
{
	if (WantsToStrafeForAnimation())
	{
		return FRotator(0.0, GetControlRotation().Yaw, 0.0);
	}

	if (const UCharacterMovementComponent* MoveComp = GetCharacterMovement())
	{
		const FVector Accel2D(MoveComp->GetCurrentAcceleration().X, MoveComp->GetCurrentAcceleration().Y, 0.0);
		if (Accel2D.SizeSquared() > 1.0)
		{
			return FRotator(0.0, Accel2D.Rotation().Yaw, 0.0);
		}
	}

	return FRotator(0.0, GetActorRotation().Yaw, 0.0);
}

void AHuntCharacter::UpdateRotationMode()
{
	if (IsClimbing() || (ClimbComponent && ClimbComponent->IsBlendingPostClimbYaw()))
	{
		bIsTurningInPlace3P = false;
		return;
	}

	const bool bShouldStrafe = WantsToStrafeForAnimation();
	const bool bIsAimingOrFiring = Winchester && (Winchester->IsAimHeld() || Winchester->GetAimAlpha() > 0.05f || Winchester->HasRecentFireIntent());
	const bool bIsMoving = IsMovingForRotationMode();

	if (UCharacterMovementComponent* MoveComp = GetCharacterMovement())
	{
		MoveComp->bAllowPhysicsRotationDuringAnimRootMotion = true;

		if (!bIsThirdPerson)
		{
			// 1P requires zero-latency yaw alignment with the controller camera.
			bIsTurningInPlace3P = false;
			bUseControllerRotationYaw = true;
			MoveComp->bOrientRotationToMovement = false;
			MoveComp->bUseControllerDesiredRotation = false;
			MoveComp->RotationRate = FRotator(0.0f, 540.0f, 0.0f);
		}
		else if (bShouldStrafe)
		{
			bUseControllerRotationYaw = false;
			MoveComp->bOrientRotationToMovement = false;

			if (bIsMoving)
			{
				// Moving while aiming in 3P: smoothly turn capsule toward camera while strafing.
				bIsTurningInPlace3P = false;
				MoveComp->bUseControllerDesiredRotation = true;
				MoveComp->RotationRate = FRotator(0.0f, 540.0f, 0.0f);
			}
			else
			{
				// Standing in 3P: head turns first via AimOffset inside the deadzone while feet stay planted.
				// Once camera yaw exceeds the deadzone, latch bIsTurningInPlace3P until the torso fully aligns.
				double BodyWorldYaw = GetActorRotation().Yaw;
				if (const USkeletalMeshComponent* SourceMesh = GetMesh())
				{
					if (SourceMesh->DoesSocketExist(TEXT("root")))
					{
						const FQuat RootWorld = SourceMesh->GetSocketQuaternion(TEXT("root"))
							* FRotator(0.0, 90.0, 0.0).Quaternion();
						BodyWorldYaw = RootWorld.Rotator().Yaw;
					}
				}
				const double ControlYaw = GetControlRotation().Yaw;
				const double AbsYawDelta = FMath::Abs(FMath::FindDeltaAngleDegrees(BodyWorldYaw, ControlYaw));
				const double StartTurnThreshold = bIsAimingOrFiring ? 22.0 : 38.0;
				constexpr double FinishTurnThreshold = 6.0;

				if (!bIsTurningInPlace3P && AbsYawDelta > StartTurnThreshold)
				{
					bIsTurningInPlace3P = true;
				}
				else if (bIsTurningInPlace3P && AbsYawDelta < FinishTurnThreshold)
				{
					bIsTurningInPlace3P = false;
				}

				MoveComp->bUseControllerDesiredRotation = bIsTurningInPlace3P;
				MoveComp->RotationRate = FRotator(0.0f, bIsAimingOrFiring ? 480.0f : 360.0f, 0.0f);
			}
		}
		else
		{
			bIsTurningInPlace3P = false;
			bUseControllerRotationYaw = false;
			MoveComp->bOrientRotationToMovement = true;
			MoveComp->bUseControllerDesiredRotation = false;
			MoveComp->RotationRate = FRotator(0.0f, 540.0f, 0.0f);
		}
	}
	else
	{
		bIsTurningInPlace3P = false;
		bUseControllerRotationYaw = !bIsThirdPerson && bShouldStrafe;
	}
}

void AHuntCharacter::ToggleCameraPerspective()
{
	SetThirdPersonEnabled(!bIsThirdPerson);
}

void AHuntCharacter::SetThirdPersonEnabled(bool bInEnabled)
{
	if (bIsThirdPerson == bInEnabled)
	{
		return;
	}

	bIsThirdPerson = bInEnabled;
	ApplyCameraPerspective();

	UE_LOG(LogHuntPlayer, Log, TEXT("%s switched camera perspective to %s."), *GetName(), bIsThirdPerson ? TEXT("ThirdPerson") : TEXT("FirstPerson"));
	OnCameraPerspectiveChanged.Broadcast(bIsThirdPerson);
}

UCameraComponent* AHuntCharacter::GetActiveCameraComponent() const
{
	return (bIsThirdPerson && ThirdPersonCameraComponent) ? ThirdPersonCameraComponent.Get() : ViewCameraComponent.Get();
}

void AHuntCharacter::ApplyCameraPerspective()
{
	if (ViewCameraComponent)
	{
		ViewCameraComponent->SetActive(!bIsThirdPerson);
	}
	if (ThirdPersonCameraComponent)
	{
		ThirdPersonCameraComponent->SetActive(bIsThirdPerson);
	}
	if (USkeletalMeshComponent* WorldMesh = GetMesh())
	{
		WorldMesh->SetFirstPersonPrimitiveType(bIsThirdPerson
			? EFirstPersonPrimitiveType::None
			: EFirstPersonPrimitiveType::WorldSpaceRepresentation);
		WorldMesh->SetOwnerNoSee(!bIsThirdPerson);
	}
	if (FirstPersonMesh)
	{
		FirstPersonMesh->SetVisibility(!bIsThirdPerson, true);
	}
	UpdateRotationMode();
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

	if (!WantsToStrafeForAnimation())
	{
		return true;
	}

	const FVector Forward2D(GetActorForwardVector().X, GetActorForwardVector().Y, 0.0);
	const double ForwardDot = FVector::DotProduct(Accel2D.GetSafeNormal(), Forward2D.GetSafeNormal());
	return ForwardDot >= static_cast<double>(SprintMinForwardDot);
}

bool AHuntCharacter::CanSprintNow() const
{
	if (!bIsSprintRequested || bIsQuietWalkActive)
	{
		return false;
	}

	if (Winchester && Winchester->IsAimHeld())
	{
		return false;
	}

	if (CurrentWaterDepth > MaxSprintWaterDepth && CurrentWaterState != EHuntWaterState::Swimming)
	{
		return false;
	}

	if (StaminaComponent && !StaminaComponent->CanSprint())
	{
		return false;
	}

	const UCharacterMovementComponent* MoveComp = GetCharacterMovement();
	if (!MoveComp)
	{
		return false;
	}

	if (CurrentWaterState == EHuntWaterState::Swimming)
	{
		return HasForwardSprintIntent();
	}

	return MoveComp->IsMovingOnGround() && HasForwardSprintIntent();
}

bool AHuntCharacter::IsSprinting() const
{
	const double MinSprintSpeed = bIsCrouched
		? static_cast<double>(CrouchedWalkSpeed) * 0.75
		: static_cast<double>(WalkProfile.MaxSpeed) * 0.75;
	return CanSprintNow() && (GetVelocity().Size2D() >= MinSprintSpeed);
}

float AHuntCharacter::ComputeDirectionalSpeedMultiplier() const
{
	if (!WantsToStrafeForAnimation())
	{
		return 1.0f;
	}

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
	if (CurrentWaterState == EHuntWaterState::Swimming)
	{
		return EHuntGait::Swimming;
	}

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

	if (CurrentWaterState == EHuntWaterState::WaistDeep || CurrentWaterState == EHuntWaterState::AnkleDeep)
	{
		return IsSprinting() ? EHuntGait::Sprint : EHuntGait::Wading;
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
		MoveComp->JumpZVelocity = 450.0f;
		MoveComp->GravityScale = 1.55f;
		MoveComp->AirControl = 0.15f;
		MoveComp->FallingLateralFriction = 0.08f;
		MoveComp->BrakingDecelerationFalling = 40.0f;
	}

	CurrentTargetSpeed = WalkProfile.MaxSpeed;
}

void AHuntCharacter::UpdateWaterInteraction(float InDeltaSeconds)
{
	UWorld* World = GetWorld();
	UCapsuleComponent* CapsuleComp = GetCapsuleComponent();
	UCharacterMovementComponent* MoveComp = GetCharacterMovement();
	if (!World || !CapsuleComp || !MoveComp)
	{
		return;
	}

	const float CapsuleHalfHeight = CapsuleComp->GetScaledCapsuleHalfHeight();
	const FVector ActorLoc = GetActorLocation();
	const FVector FeetLoc(ActorLoc.X, ActorLoc.Y, ActorLoc.Z - CapsuleHalfHeight);
	const double CurrentTime = World->GetTimeSeconds();

	UHuntWaterSubsystem* WaterSubsystem = World->GetSubsystem<UHuntWaterSubsystem>();
	FHuntWaterQueryResult WaterQuery;
	const bool bInWaterFootprint = WaterSubsystem && WaterSubsystem->QueryWaterAtLocation(FeetLoc, WaterQuery);
	const bool bRiverGrid = WaterQuery.WaterBody.IsValid() && WaterQuery.WaterBody->GetWaterBodyType() == EHuntWaterBodyType::RiverGrid;

	const EHuntWaterState PrevState = CurrentWaterState;
	if (bInWaterFootprint && WaterQuery.ImmersionDepth > 0.0f)
	{
		CurrentWaterDepth = WaterQuery.ImmersionDepth;
		CurrentWaterSurfaceZ = WaterQuery.SurfaceHeightZ;
		CurrentWaterFlowVelocity = WaterQuery.FlowVelocity;
		if (bRiverGrid)
		{
			const float MeanScale = WaterSubsystem->GetHydrologyProfile()->EvaluateImmersedVelocityScale(
				CurrentWaterDepth, WaterQuery.WaterColumnDepth);
			CurrentWaterFlowVelocity = WaterQuery.SurfaceFlowVelocity * MeanScale;
		}

		// Hysteresis prevents rapid walking/swimming oscillation near shoreline depth threshold.
		const bool bWasSwimming = (PrevState == EHuntWaterState::Swimming);
		if (CurrentWaterDepth >= SwimEnterDepth || (bWasSwimming && CurrentWaterDepth >= SwimExitDepth))
		{
			CurrentWaterState = EHuntWaterState::Swimming;
		}
		else if (CurrentWaterDepth >= WaistWaterDepth)
		{
			CurrentWaterState = EHuntWaterState::WaistDeep;
		}
		else if (CurrentWaterDepth >= AnkleWaterDepth)
		{
			CurrentWaterState = EHuntWaterState::AnkleDeep;
		}
		else
		{
			CurrentWaterState = EHuntWaterState::Dry;
		}
	}
	else
	{
		CurrentWaterDepth = 0.0f;
		CurrentWaterSurfaceZ = static_cast<float>(FeetLoc.Z);
		CurrentWaterFlowVelocity = FVector::ZeroVector;
		CurrentWaterState = EHuntWaterState::Dry;
	}

	if (CurrentWaterState != PrevState)
	{
		if (CurrentWaterState == EHuntWaterState::Swimming)
		{
			if (bIsCrouched)
			{
				UnCrouch();
			}
			MoveComp->SetMovementMode(MOVE_Swimming);
		}
		else if (PrevState == EHuntWaterState::Swimming)
		{
			MoveComp->SetMovementMode(MoveComp->CurrentFloor.bBlockingHit ? MOVE_Walking : MOVE_Falling);
		}
		else if (CurrentWaterState == EHuntWaterState::WaistDeep && bIsCrouched)
		{
			UnCrouch();
		}

		// Splash on entering deeper water
		if (CurrentWaterState > PrevState && CurrentTime - LastWaterSplashTime >= static_cast<double>(WaterSplashCooldown * 0.5f))
		{
			LastWaterSplashTime = CurrentTime;
			const float EntrySpeedAlpha = FMath::Clamp(static_cast<float>(GetVelocity().Size()) / 400.0f, 0.25f, 1.0f);
			const FVector SplashLoc(ActorLoc.X, ActorLoc.Y, CurrentWaterSurfaceZ);
			OnWaterSplash.Broadcast(SplashLoc, EntrySpeedAlpha);
			if (WaterSubsystem)
			{
				const FVector ImpactVel(GetVelocity().X * 0.35, GetVelocity().Y * 0.35, -FMath::Lerp(120.0f, 340.0f, EntrySpeedAlpha));
				WaterSubsystem->RegisterWaterImpact(SplashLoc, ImpactVel, (CurrentWaterState == EHuntWaterState::Swimming) ? 75.0f : 52.0f);
			}
		}

		OnWaterStateChanged.Broadcast(CurrentWaterState, PrevState);
	}

	// A passive swimmer drifting with the current should not emit rhythmic strokes.
	const FVector StrokeVelocity = bRiverGrid && CurrentWaterState == EHuntWaterState::Swimming
		? GetVelocity() - CurrentWaterFlowVelocity * CurrentSwimFactor : GetVelocity();
	const double Speed2D = StrokeVelocity.Size2D();
	if (CurrentWaterState != EHuntWaterState::Dry && Speed2D > 40.0 && (CurrentTime - LastWaterSplashTime >= static_cast<double>(WaterSplashCooldown)))
	{
		LastWaterSplashTime = CurrentTime;
		const float StepAlpha = FMath::Clamp(static_cast<float>(Speed2D) / 360.0f, 0.2f, 0.9f);
		const FVector SplashLoc(ActorLoc.X, ActorLoc.Y, CurrentWaterSurfaceZ);
		OnWaterSplash.Broadcast(SplashLoc, StepAlpha);
		if (WaterSubsystem)
		{
			const FVector ImpactVel(StrokeVelocity.X * 0.3, StrokeVelocity.Y * 0.3, -FMath::Lerp(70.0f, 190.0f, StepAlpha));
			WaterSubsystem->RegisterWaterImpact(SplashLoc, ImpactVel, (CurrentWaterState == EHuntWaterState::Swimming) ? 62.0f : 42.0f);
		}
	}

	UHuntCharacterMovementComponent* RiverMovement = Cast<UHuntCharacterMovementComponent>(MoveComp);
	if (RiverMovement && PrevState != EHuntWaterState::Dry && (!bRiverGrid || CurrentWaterState == EHuntWaterState::Dry))
	{
		RiverMovement->ClearRiverCurrent();
	}

	// Apply river current advection & swimming surface buoyancy spring
	if (CurrentWaterState != EHuntWaterState::Dry && InDeltaSeconds > KINDA_SMALL_NUMBER)
	{
		float CurrentFactor = CurrentAnkleFactor;
		if (CurrentWaterState == EHuntWaterState::WaistDeep)
		{
			CurrentFactor = CurrentWaistFactor;
		}
		else if (CurrentWaterState == EHuntWaterState::Swimming)
		{
			CurrentFactor = CurrentSwimFactor;
		}

		const FVector TargetFlow = FVector(CurrentWaterFlowVelocity.X, CurrentWaterFlowVelocity.Y, 0.0) * CurrentFactor;
		if (bRiverGrid && RiverMovement)
		{
			RiverMovement->SetRiverCurrent(TargetFlow, CurrentVelocityCoupling);
		}
		else if (!TargetFlow.IsNearlyZero(1.0))
		{
			const float BlendAlpha = FMath::Clamp(InDeltaSeconds * CurrentVelocityCoupling * CurrentFactor, 0.0f, 1.0f);
			MoveComp->Velocity.X += TargetFlow.X * BlendAlpha;
			MoveComp->Velocity.Y += TargetFlow.Y * BlendAlpha;
		}

		if (CurrentWaterState == EHuntWaterState::Swimming)
		{
			MoveComp->MaxSwimSpeed = CanSprintNow() ? FastSwimSpeed : SwimSpeed;
			MoveComp->BrakingDecelerationSwimming = SwimBrakingDeceleration;

			const float TargetActorZ = CurrentWaterSurfaceZ - SwimTargetImmersionDepth + CapsuleHalfHeight;
			const float HeightError = TargetActorZ - static_cast<float>(ActorLoc.Z);
			const float SpringAccelZ = HeightError * SwimSurfaceSpringStiffness - static_cast<float>(MoveComp->Velocity.Z) * SwimSurfaceDamping;
			MoveComp->Velocity.Z += SpringAccelZ * InDeltaSeconds;

			if (bIsJumpHeld)
			{
				MoveComp->Velocity.Z = FMath::Max(MoveComp->Velocity.Z, 120.0);
			}
		}
	}

	// Eye-level underwater state check against active camera
	const UCameraComponent* ActiveCam = GetActiveCameraComponent();
	const bool bNewUnderwater = bInWaterFootprint && ActiveCam && (ActiveCam->GetComponentLocation().Z < CurrentWaterSurfaceZ);
	if (bNewUnderwater != bIsCameraUnderwater)
	{
		bIsCameraUnderwater = bNewUnderwater;
		OnUnderwaterStateChanged.Broadcast(bIsCameraUnderwater);
	}

	// Submit live shallow-water wake disturber when wading or swimming
	if (WaterSubsystem && CurrentWaterState != EHuntWaterState::Dry)
	{
		const float MoveAlpha = FMath::Clamp(static_cast<float>(Speed2D) / 300.0f, 0.0f, 1.0f);
		const float SplashBoost = (CurrentWaterState > PrevState) ? 0.55f : 0.0f;
		const float StrengthMag = FMath::Clamp(0.08f + MoveAlpha * 0.42f + SplashBoost, 0.08f, 0.95f);
		FHuntWaterDisturber PlayerWake;
		PlayerWake.WorldLocation = FVector(ActorLoc.X, ActorLoc.Y, CurrentWaterSurfaceZ);
		PlayerWake.Radius = (CurrentWaterState == EHuntWaterState::Swimming) ? 72.0f : 50.0f;
		PlayerWake.Strength = -StrengthMag;
		WaterSubsystem->SubmitWaterDisturber(PlayerWake);
	}

	UpdateUnderwaterPostProcess(InDeltaSeconds);
	UpdateWaterRippleMPC(static_cast<float>(CurrentTime));
}

void AHuntCharacter::UpdateUnderwaterPostProcess(float InDeltaSeconds)
{
	UCameraComponent* ActiveCam = GetActiveCameraComponent();
	if (!ActiveCam)
	{
		return;
	}

	const float TargetWeight = bIsCameraUnderwater ? 1.0f : 0.0f;
	const float BlendSpeed = bIsCameraUnderwater ? (1.0f / 0.15f) : (1.0f / 0.30f);
	UnderwaterPostProcessWeight = FMath::FInterpConstantTo(UnderwaterPostProcessWeight, TargetWeight, InDeltaSeconds, BlendSpeed);

	if (ViewCameraComponent && ViewCameraComponent != ActiveCam)
	{
		ViewCameraComponent->PostProcessBlendWeight = 0.0f;
	}
	if (ThirdPersonCameraComponent && ThirdPersonCameraComponent != ActiveCam)
	{
		ThirdPersonCameraComponent->PostProcessBlendWeight = 0.0f;
	}

	ActiveCam->PostProcessBlendWeight = UnderwaterPostProcessWeight;
	if (UnderwaterPostProcessWeight > KINDA_SMALL_NUMBER)
	{
		FPostProcessSettings& PP = ActiveCam->PostProcessSettings;
		PP.bOverride_ColorSaturation = true;
		PP.ColorSaturation = FVector4(0.68, 0.78, 0.85, 1.0);
		PP.bOverride_ColorGain = true;
		PP.ColorGain = FVector4(0.45, 0.74, 0.82, 1.0);
		PP.bOverride_VignetteIntensity = true;
		PP.VignetteIntensity = 0.65f;
		PP.bOverride_SceneFringeIntensity = true;
		PP.SceneFringeIntensity = 1.4f;
		PP.bOverride_BloomIntensity = true;
		PP.BloomIntensity = 0.85f;
		PP.bOverride_DepthOfFieldFocalDistance = true;
		PP.DepthOfFieldFocalDistance = 260.0f;
		PP.bOverride_DepthOfFieldFstop = true;
		PP.DepthOfFieldFstop = 2.8f;
	}
}

void AHuntCharacter::UpdateWaterRippleMPC(float InWorldTimeSeconds)
{
	if (!WaterRippleMPC)
	{
		return;
	}

	const bool bIsWet = (CurrentWaterState != EHuntWaterState::Dry);
	if (!bIsWet && !bWaterRippleMPCActive)
	{
		return;
	}

	UMaterialParameterCollectionInstance* MPCInst = CachedWaterRippleMPCInst.Get();
	if (!MPCInst)
	{
		if (UWorld* World = GetWorld())
		{
			MPCInst = World->GetParameterCollectionInstance(WaterRippleMPC);
			CachedWaterRippleMPCInst = MPCInst;
		}
	}
	if (!MPCInst)
	{
		return;
	}

	static const FName PlayerWaterPosName(TEXT("PlayerWaterPos"));
	static const FName PlayerWaterVelName(TEXT("PlayerWaterVel"));

	bWaterRippleMPCActive = bIsWet;
	const FVector ActorLoc = GetActorLocation();
	const FVector Vel = bIsWet ? GetVelocity() : FVector::ZeroVector;
	const float ImmersionAlpha = bIsWet
		? FMath::Clamp(CurrentWaterDepth / 60.0f, 0.25f, 1.0f)
		: 0.0f;

	MPCInst->SetVectorParameterValue(
		PlayerWaterPosName,
		FLinearColor(static_cast<float>(ActorLoc.X), static_cast<float>(ActorLoc.Y), CurrentWaterSurfaceZ, ImmersionAlpha));
	MPCInst->SetVectorParameterValue(
		PlayerWaterVelName,
		FLinearColor(static_cast<float>(Vel.X), static_cast<float>(Vel.Y), static_cast<float>(Vel.Size2D()), InWorldTimeSeconds));
}

void AHuntCharacter::UpdateLocomotionGait(float InDeltaSeconds)
{
	if (IsClimbing())
	{
		return;
	}

	if (UCharacterMovementComponent* MoveComp = GetCharacterMovement())
	{
		const FHuntGaitMovementProfile& TargetProfile = GetTargetGaitProfile();
		float WaterSpeedScale = 1.0f;
		if (CurrentWaterState == EHuntWaterState::AnkleDeep)
		{
			WaterSpeedScale = AnkleMaxSpeedMultiplier;
		}
		else if (CurrentWaterState == EHuntWaterState::WaistDeep)
		{
			WaterSpeedScale = WaistMaxSpeedMultiplier;
		}

		const bool bPreserveSprintInAir = MoveComp->IsFalling()
			&& bIsSprintRequested
			&& !bIsQuietWalkActive
			&& (!StaminaComponent || StaminaComponent->CanSprint());
		const float TargetSpeed = ((CanSprintNow() || bPreserveSprintInAir)
			? SprintProfile.MaxSpeed
			: TargetProfile.MaxSpeed * ComputeDirectionalSpeedMultiplier()) * WaterSpeedScale;

		CurrentTargetSpeed = TargetSpeed;

		const float RawPivotInertia = ComputePivotInertiaFactor();
		CurrentPivotInertiaFactor = FMath::FInterpTo(CurrentPivotInertiaFactor, RawPivotInertia, InDeltaSeconds, 12.0f);

		const float TargetAccel = TargetProfile.MaxAcceleration
			* FMath::Lerp(1.0f, PivotAccelerationScale, CurrentPivotInertiaFactor)
			* FMath::Lerp(0.65f, 1.0f, WaterSpeedScale);
		const float TargetGroundFriction = TargetProfile.GroundFriction * FMath::Lerp(1.0f, PivotFrictionScale, CurrentPivotInertiaFactor);
		const float TargetBrakingFriction = bEnableMovementInertia ? TargetProfile.BrakingFriction : TargetProfile.GroundFriction;

		MoveComp->bUseSeparateBrakingFriction = bEnableMovementInertia;
		MoveComp->BrakingFrictionFactor = bEnableMovementInertia ? 1.0f : 2.0f;
		MoveComp->MaxWalkSpeed = FMath::FInterpTo(MoveComp->MaxWalkSpeed, TargetSpeed, InDeltaSeconds, GaitTransitionInterpSpeed);
		MoveComp->MaxAcceleration = FMath::FInterpTo(MoveComp->MaxAcceleration, TargetAccel, InDeltaSeconds, GaitTransitionInterpSpeed);
		MoveComp->BrakingDecelerationWalking = FMath::FInterpTo(MoveComp->BrakingDecelerationWalking, TargetProfile.BrakingDeceleration, InDeltaSeconds, GaitTransitionInterpSpeed);
		MoveComp->GroundFriction = FMath::FInterpTo(MoveComp->GroundFriction, TargetGroundFriction, InDeltaSeconds, GaitTransitionInterpSpeed);
		MoveComp->BrakingFriction = FMath::FInterpTo(MoveComp->BrakingFriction, TargetBrakingFriction, InDeltaSeconds, GaitTransitionInterpSpeed);
		const float CrouchedSprintSpeed = FMath::Min(CrouchedWalkSpeed * 1.30f, SprintProfile.MaxSpeed);
		const float TargetCrouchedSpeed = (CanSprintNow()
			? CrouchedSprintSpeed
			: CrouchedWalkSpeed * ComputeDirectionalSpeedMultiplier()) * WaterSpeedScale;
		MoveComp->MaxWalkSpeedCrouched = FMath::FInterpTo(MoveComp->MaxWalkSpeedCrouched, TargetCrouchedSpeed, InDeltaSeconds, GaitTransitionInterpSpeed);

		// Asymmetric jump/fall gravity keeps jumps grounded and eliminates floaty hang time.
		constexpr float BaseGravityScale = 1.55f;
		constexpr float FallGravityScale = 2.35f;
		if (MoveComp->IsFalling())
		{
			const float DescentAlpha = FMath::GetMappedRangeValueClamped(
				FVector2D(60.0, -80.0),
				FVector2D(0.0, 1.0),
				GetVelocity().Z);
			MoveComp->GravityScale = FMath::Lerp(BaseGravityScale, FallGravityScale, DescentAlpha);
		}
		else
		{
			MoveComp->GravityScale = BaseGravityScale;
		}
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
		const bool bIsMoving = GetVelocity().Size2D() > 15.0;
		float ExtraWaterDrain = 0.0f;
		if (bIsMoving)
		{
			if (CurrentWaterState == EHuntWaterState::WaistDeep)
			{
				ExtraWaterDrain = WaistWadeStaminaDrain;
			}
			else if (CurrentWaterState == EHuntWaterState::Swimming)
			{
				ExtraWaterDrain = CanSprintNow() ? FastSwimStaminaDrain : SwimStaminaDrain;
			}
		}
		const bool bDrainSprintStamina = (NewGait == EHuntGait::Sprint) || (bIsCrouched && IsSprinting());
		StaminaComponent->UpdateStamina(InDeltaSeconds, bDrainSprintStamina, bIsMoving, ExtraWaterDrain);
	}
}

void AHuntCharacter::UpdateFirstPersonCamera(float InDeltaSeconds)
{
	if (!ViewCameraComponent)
	{
		return;
	}

	// Smooth eye-height and forward-offset interpolation between standing and crouched stances.
	const float TargetBaseZ = bIsCrouched ? CrouchedCameraHeightOffset : StandingCameraHeightOffset;
	const float TargetForwardX = bIsCrouched ? CrouchedCameraForwardOffset : CameraForwardOffset;
	CurrentCameraBaseZ = FMath::FInterpTo(CurrentCameraBaseZ, TargetBaseZ, InDeltaSeconds, CameraHeightInterpSpeed);
	CurrentCameraForwardX = FMath::FInterpTo(CurrentCameraForwardX, TargetForwardX, InDeltaSeconds, CameraHeightInterpSpeed);

	// Smooth per-gait vertical head bob scaled by current horizontal ground speed.
	const FHuntGaitMovementProfile& ActiveProfile = GetTargetGaitProfile();
	const bool bCrouchSprinting = bIsCrouched && IsSprinting();
	const float TargetBobAmplitude = bIsCrouched
		? (bCrouchSprinting ? CrouchedBobAmplitude * 1.65f : CrouchedBobAmplitude)
		: ActiveProfile.BobAmplitude;
	const float TargetBobFrequency = bIsCrouched
		? (bCrouchSprinting ? CrouchedBobFrequency * 1.55f : CrouchedBobFrequency)
		: ActiveProfile.BobFrequency;
	CurrentBobAmplitude = FMath::FInterpTo(CurrentBobAmplitude, TargetBobAmplitude, InDeltaSeconds, GaitTransitionInterpSpeed);
	CurrentBobFrequency = FMath::FInterpTo(CurrentBobFrequency, TargetBobFrequency, InDeltaSeconds, GaitTransitionInterpSpeed);

	float TargetBobZ = 0.0f;
	const UCharacterMovementComponent* MoveComp = GetCharacterMovement();
	const double HorizontalSpeed = GetVelocity().Size2D();
	if (bEnableHeadBob && MoveComp && MoveComp->IsMovingOnGround() && HorizontalSpeed > 15.0)
	{
		const float ReferenceSpeed = bIsCrouched
			? (MoveComp ? FMath::Max(1.0f, MoveComp->MaxWalkSpeedCrouched) : FMath::Max(1.0f, CrouchedWalkSpeed))
			: FMath::Max(1.0f, CurrentTargetSpeed);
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
	CamLoc.X = CurrentCameraForwardX;
	CamLoc.Y = 0.0f;
	CamLoc.Z = CurrentCameraBaseZ + CurrentBobOffsetZ;
	ViewCameraComponent->SetRelativeLocation(CamLoc);

	// Smooth Sprint / Crouch FOV response.
	const bool bSprintCameraActive = IsSprinting()
		|| (MoveComp && MoveComp->IsFalling() && bIsSprintRequested && !bIsQuietWalkActive && (!StaminaComponent || StaminaComponent->CanSprint()));
	const float TargetFOV = bIsCrouched
		? (IsSprinting() ? FMath::Lerp(CrouchedFOV, SprintFOV, 0.5f) : CrouchedFOV)
		: (bSprintCameraActive ? SprintFOV : DefaultFOV);
	const float NewFOV = FMath::FInterpTo(ViewCameraComponent->FieldOfView, TargetFOV, InDeltaSeconds, FOVInterpSpeed);
	if (!FMath::IsNearlyEqual(NewFOV, ViewCameraComponent->FieldOfView, 0.01f))
	{
		ViewCameraComponent->SetFieldOfView(NewFOV);
	}
}

void AHuntCharacter::UpdateThirdPersonCamera(float InDeltaSeconds)
{
	if (!ThirdPersonSpringArm || !ThirdPersonCameraComponent)
	{
		return;
	}

	const float TargetBaseZ = bIsCrouched ? ThirdPersonCrouchedHeightOffset : ThirdPersonStandingHeightOffset;
	CurrentThirdPersonBaseZ = FMath::FInterpTo(CurrentThirdPersonBaseZ, TargetBaseZ, InDeltaSeconds, CameraHeightInterpSpeed);
	ThirdPersonSpringArm->SetRelativeLocation(FVector(0.0f, 0.0f, CurrentThirdPersonBaseZ));

	const FVector TargetSocketOffset = bIsCrouched ? ThirdPersonCrouchedSocketOffset : ThirdPersonSocketOffset;
	ThirdPersonSpringArm->SocketOffset = FMath::VInterpTo(ThirdPersonSpringArm->SocketOffset, TargetSocketOffset, InDeltaSeconds, CameraHeightInterpSpeed);

	const UCharacterMovementComponent* MoveComp = GetCharacterMovement();
	const bool bSprintCameraActive = IsSprinting()
		|| (MoveComp && MoveComp->IsFalling() && bIsSprintRequested && !bIsQuietWalkActive && (!StaminaComponent || StaminaComponent->CanSprint()));
	const float TargetArmLength = bIsCrouched
		? (IsSprinting() ? FMath::Lerp(ThirdPersonCrouchedArmLength, ThirdPersonArmLength, 0.75f) : ThirdPersonCrouchedArmLength)
		: (bSprintCameraActive ? ThirdPersonSprintArmLength : ThirdPersonArmLength);
	ThirdPersonSpringArm->TargetArmLength = FMath::FInterpTo(ThirdPersonSpringArm->TargetArmLength, TargetArmLength, InDeltaSeconds, FOVInterpSpeed);

	const float TargetFOV = bIsCrouched
		? (IsSprinting() ? FMath::Lerp(ThirdPersonCrouchedFOV, ThirdPersonSprintFOV, 0.5f) : ThirdPersonCrouchedFOV)
		: (bSprintCameraActive ? ThirdPersonSprintFOV : ThirdPersonFOV);
	const float NewFOV = FMath::FInterpTo(ThirdPersonCameraComponent->FieldOfView, TargetFOV, InDeltaSeconds, FOVInterpSpeed);
	if (!FMath::IsNearlyEqual(NewFOV, ThirdPersonCameraComponent->FieldOfView, 0.01f))
	{
		ThirdPersonCameraComponent->SetFieldOfView(NewFOV);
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
	const float MaxWalkSpeedVal = MoveComp ? (bIsCrouched ? MoveComp->MaxWalkSpeedCrouched : MoveComp->MaxWalkSpeed) : 0.0f;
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
	case EHuntGait::Wading: GaitLabel = TEXT("Wading"); break;
	case EHuntGait::Swimming: GaitLabel = TEXT("Swimming"); break;
	case EHuntGait::InAir: GaitLabel = TEXT("InAir"); break;
	default: break;
	}

	const UCameraComponent* ActiveCam = GetActiveCameraComponent();
	const float CurrentFOV = ActiveCam ? ActiveCam->FieldOfView : 0.0f;
	DebugManager.DrawString(FString::Printf(
		TEXT("[Hunt %s] Gait: %s | Speed: %.1f cm/s (%.2f m/s) | TargetMax: %.1f | Accel: %.0f | FOV: %.1f | EyeZ: %.1f cm | Quiet=%d SprintReq=%d Crouch=%d"),
		bIsThirdPerson ? TEXT("3P") : TEXT("1P"),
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

	const TCHAR* WaterLabel = TEXT("Dry");
	switch (CurrentWaterState)
	{
	case EHuntWaterState::AnkleDeep: WaterLabel = TEXT("AnkleDeep"); break;
	case EHuntWaterState::WaistDeep: WaterLabel = TEXT("WaistDeep"); break;
	case EHuntWaterState::Swimming: WaterLabel = TEXT("Swimming"); break;
	default: break;
	}
	DebugManager.DrawString(FString::Printf(
		TEXT("[Hunt Water] State: %s | Depth: %.1f cm | Flow: %.1f cm/s | Underwater: %s"),
		WaterLabel,
		CurrentWaterDepth,
		CurrentWaterFlowVelocity.Size2D(),
		bIsCameraUnderwater ? TEXT("YES") : TEXT("no")));

	if (FootPlacementComponent)
	{
		const FRotator LeftRot = FootPlacementComponent->GetLeftFootIKRotation();
		const FRotator RightRot = FootPlacementComponent->GetRightFootIKRotation();
		DebugManager.DrawString(FString::Printf(
			TEXT("[Hunt FootIK] Alpha: %.2f | Kneel: %.2f | PelvisZ: %.1f cm | L/R Z: %.1f/%.1f cm | L/R Roll: %.1f/%.1f deg (sev %.2f/%.2f)"),
			FootPlacementComponent->GetFootIKAlpha(),
			FootPlacementComponent->GetKneelAlpha(),
			FootPlacementComponent->GetPelvisIKOffset().Z,
			FootPlacementComponent->GetLeftFootIKOffset().Z,
			FootPlacementComponent->GetRightFootIKOffset().Z,
			LeftRot.Pitch,
			RightRot.Pitch,
			FootPlacementComponent->GetLeftAnkleRollSeverity(),
			FootPlacementComponent->GetRightAnkleRollSeverity()));
	}

	if (ClimbComponent)
	{
		DebugManager.DrawString(FString::Printf(
			TEXT("[Hunt Climb] Active: %s | Type: %d | LedgeH: %.1f cm"),
			ClimbComponent->IsClimbing() ? TEXT("YES") : TEXT("no"),
			static_cast<int32>(ClimbComponent->GetActiveClimbType()),
			ClimbComponent->GetActiveLedgeInfo().LedgeHeight));
	}

	if (UHuntDebugSettings::IsWeatherDebugEnabled())
	{
		if (const UWorld* World = GetWorld())
		{
			if (const UHuntWeatherSubsystem* WeatherSub = World->GetSubsystem<UHuntWeatherSubsystem>())
			{
				DebugManager.SetDrawColor(FColor(145, 210, 255));
				DebugManager.DrawString(WeatherSub->BuildDebugSummaryString());
			}
		}
	}

	if (UHuntDebugSettings::IsWildlifeAIDebugEnabled())
	{
		if (const UWorld* World = GetWorld())
		{
			if (const UHuntWildlifeSubsystem* WildlifeSub = World->GetSubsystem<UHuntWildlifeSubsystem>())
			{
				DebugManager.SetDrawColor(FColor(245, 215, 130));
				DebugManager.DrawString(WildlifeSub->BuildDebugSummaryString(GetActorLocation()));
			}
		}
	}
#endif
}
