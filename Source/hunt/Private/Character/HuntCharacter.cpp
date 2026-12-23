// Copyright Epic Games, Inc. All Rights Reserved.

#include "Character/HuntCharacter.h"
#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "Debug/HuntDebugSettings.h"
#include "Debug/HuntLogChannels.h"
#include "DisplayDebugHelpers.h"
#include "Engine/Canvas.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Controller.h"

AHuntCharacter::AHuntCharacter()
{
	PrimaryActorTick.bCanEverTick = false;
	PrimaryActorTick.bStartWithTickEnabled = false;

	UCapsuleComponent* CapsuleComp = GetCapsuleComponent();
	check(CapsuleComp);
	CapsuleComp->InitCapsuleSize(42.0f, 96.0f);

	bUseControllerRotationPitch = false;
	bUseControllerRotationYaw = true;
	bUseControllerRotationRoll = false;

	ViewCameraComponent = CreateDefaultSubobject<UCameraComponent>(TEXT("ViewCameraComponent"));
	ViewCameraComponent->SetupAttachment(CapsuleComp);
	ViewCameraComponent->SetRelativeLocation(FVector(0.0f, 0.0f, 64.0f));
	ViewCameraComponent->bUsePawnControlRotation = true;

	if (UCharacterMovementComponent* MoveComp = GetCharacterMovement())
	{
		MoveComp->GetNavAgentPropertiesRef().bCanCrouch = true;
		MoveComp->MaxWalkSpeed = NormalWalkSpeed;
		MoveComp->MaxWalkSpeedCrouched = QuietWalkSpeed;
	}
}

void AHuntCharacter::BeginPlay()
{
	Super::BeginPlay();
	RefreshMaxWalkSpeed();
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

	Jump();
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
		Crouch();
	}
}

void AHuntCharacter::SetQuietWalkEnabled(bool bInEnabled)
{
	if (bIsQuietWalkActive == bInEnabled)
	{
		return;
	}

	bIsQuietWalkActive = bInEnabled;
	RefreshMaxWalkSpeed();
}

void AHuntCharacter::RefreshMaxWalkSpeed()
{
	if (UCharacterMovementComponent* MoveComp = GetCharacterMovement())
	{
		MoveComp->MaxWalkSpeed = bIsQuietWalkActive ? QuietWalkSpeed : NormalWalkSpeed;
	}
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
	const TCHAR* StanceLabel = bIsCrouched
		? TEXT("Crouched")
		: (bIsQuietWalkActive ? TEXT("QuietWalk") : TEXT("NormalWalk"));

	DebugManager.DrawString(FString::Printf(
		TEXT("[Hunt Locomotion] Stance: %s | Horizontal Speed: %.1f cm/s (%.2f m/s)"),
		StanceLabel,
		SpeedCmPerSec,
		SpeedMetersPerSec));
#endif
}
