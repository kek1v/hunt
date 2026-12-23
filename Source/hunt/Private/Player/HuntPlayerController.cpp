// Copyright Epic Games, Inc. All Rights Reserved.

#include "Player/HuntPlayerController.h"
#include "Character/HuntCharacter.h"
#include "Debug/HuntDebugSettings.h"
#include "Debug/HuntLogChannels.h"
#include "Engine/LocalPlayer.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "Input/HuntInputConfig.h"
#include "InputActionValue.h"
#include "InputMappingContext.h"

void AHuntPlayerController::BeginPlay()
{
	Super::BeginPlay();

	if (!IsLocalController())
	{
		return;
	}

	PossessedHuntCharacter = Cast<AHuntCharacter>(GetPawn());

	if (DefaultMappingContext)
	{
		AddInputMappingContext(DefaultMappingContext, DefaultMappingPriority);
	}
	else
	{
		UE_LOG(
			LogHuntInput,
			Warning,
			TEXT("%s has no DefaultMappingContext assigned. Create BP_HuntPlayerController and assign IMC_Default."),
			*GetName());
	}
}

void AHuntPlayerController::SetupInputComponent()
{
	Super::SetupInputComponent();

	UEnhancedInputComponent* EnhancedInputComp = Cast<UEnhancedInputComponent>(InputComponent);
	if (!EnhancedInputComp)
	{
		UE_LOG(
			LogHuntInput,
			Error,
			TEXT("%s failed to cast InputComponent to UEnhancedInputComponent. Verify DefaultInputComponentClass in DefaultInput.ini."),
			*GetName());
		return;
	}

	if (!InputConfig)
	{
		if (IsLocalController())
		{
			UE_LOG(
				LogHuntInput,
				Warning,
				TEXT("%s has no InputConfig (UHuntInputConfig) assigned. Assign DA_HuntInputConfig in BP_HuntPlayerController."),
				*GetName());
		}
		return;
	}

	if (InputConfig->MoveAction)
	{
		EnhancedInputComp->BindAction(InputConfig->MoveAction, ETriggerEvent::Triggered, this, &ThisClass::HandleMoveInput);
	}

	if (InputConfig->LookAction)
	{
		EnhancedInputComp->BindAction(InputConfig->LookAction, ETriggerEvent::Triggered, this, &ThisClass::HandleLookInput);
	}

	if (InputConfig->JumpAction)
	{
		EnhancedInputComp->BindAction(InputConfig->JumpAction, ETriggerEvent::Started, this, &ThisClass::HandleJumpStarted);
		EnhancedInputComp->BindAction(InputConfig->JumpAction, ETriggerEvent::Completed, this, &ThisClass::HandleJumpStopped);
		EnhancedInputComp->BindAction(InputConfig->JumpAction, ETriggerEvent::Canceled, this, &ThisClass::HandleJumpStopped);
	}

	if (InputConfig->CrouchAction)
	{
		EnhancedInputComp->BindAction(InputConfig->CrouchAction, ETriggerEvent::Started, this, &ThisClass::HandleCrouchToggled);
	}

	if (InputConfig->QuietWalkAction)
	{
		EnhancedInputComp->BindAction(InputConfig->QuietWalkAction, ETriggerEvent::Started, this, &ThisClass::HandleQuietWalkStarted);
		EnhancedInputComp->BindAction(InputConfig->QuietWalkAction, ETriggerEvent::Completed, this, &ThisClass::HandleQuietWalkStopped);
		EnhancedInputComp->BindAction(InputConfig->QuietWalkAction, ETriggerEvent::Canceled, this, &ThisClass::HandleQuietWalkStopped);
	}

	UE_LOG(LogHuntInput, Log, TEXT("%s bound Enhanced Input actions from %s."), *GetName(), *InputConfig->GetName());
}

void AHuntPlayerController::OnPossess(APawn* InPawn)
{
	Super::OnPossess(InPawn);

	PossessedHuntCharacter = Cast<AHuntCharacter>(InPawn);
	UE_LOG(
		LogHuntPlayer,
		Log,
		TEXT("%s possessed pawn %s (AHuntCharacter=%s)."),
		*GetName(),
		*GetNameSafe(InPawn),
		PossessedHuntCharacter.IsValid() ? TEXT("true") : TEXT("false"));
}

void AHuntPlayerController::OnUnPossess()
{
	PossessedHuntCharacter.Reset();
	Super::OnUnPossess();
}

void AHuntPlayerController::AddInputMappingContext(const UInputMappingContext* InMappingContext, int32 InPriority)
{
	if (!InMappingContext || !IsLocalController())
	{
		return;
	}

	ULocalPlayer* LocalPlayer = GetLocalPlayer();
	if (!LocalPlayer)
	{
		return;
	}

	if (UEnhancedInputLocalPlayerSubsystem* InputSubsystem = LocalPlayer->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>())
	{
		InputSubsystem->AddMappingContext(InMappingContext, InPriority);
		UE_LOG(LogHuntInput, Log, TEXT("Registered InputMappingContext '%s' (Priority=%d)."), *InMappingContext->GetName(), InPriority);
	}
}

void AHuntPlayerController::RemoveInputMappingContext(const UInputMappingContext* InMappingContext)
{
	if (!InMappingContext || !IsLocalController())
	{
		return;
	}

	if (ULocalPlayer* LocalPlayer = GetLocalPlayer())
	{
		if (UEnhancedInputLocalPlayerSubsystem* InputSubsystem = LocalPlayer->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>())
		{
			InputSubsystem->RemoveMappingContext(InMappingContext);
			UE_LOG(LogHuntInput, Log, TEXT("Removed InputMappingContext '%s'."), *InMappingContext->GetName());
		}
	}
}

AHuntCharacter* AHuntPlayerController::ResolveControlledHuntCharacter()
{
	if (!PossessedHuntCharacter.IsValid())
	{
		PossessedHuntCharacter = Cast<AHuntCharacter>(GetPawn());
	}
	return PossessedHuntCharacter.Get();
}

void AHuntPlayerController::HandleMoveInput(const FInputActionValue& InInputActionValue)
{
	if (AHuntCharacter* HuntChar = ResolveControlledHuntCharacter())
	{
		HuntChar->ApplyMoveInput(InInputActionValue.Get<FVector2D>());
	}
}

void AHuntPlayerController::HandleLookInput(const FInputActionValue& InInputActionValue)
{
	if (AHuntCharacter* HuntChar = ResolveControlledHuntCharacter())
	{
		HuntChar->ApplyLookInput(InInputActionValue.Get<FVector2D>());
	}
}

void AHuntPlayerController::HandleJumpStarted(const FInputActionValue& InInputActionValue)
{
	if (UHuntDebugSettings::ShouldLogDiscreteInput())
	{
		UE_LOG(LogHuntInput, Verbose, TEXT("JumpStarted triggered."));
	}

	if (AHuntCharacter* HuntChar = ResolveControlledHuntCharacter())
	{
		HuntChar->StartJumpInput();
	}
}

void AHuntPlayerController::HandleJumpStopped(const FInputActionValue& InInputActionValue)
{
	if (AHuntCharacter* HuntChar = ResolveControlledHuntCharacter())
	{
		HuntChar->StopJumpInput();
	}
}

void AHuntPlayerController::HandleCrouchToggled(const FInputActionValue& InInputActionValue)
{
	if (UHuntDebugSettings::ShouldLogDiscreteInput())
	{
		UE_LOG(LogHuntInput, Verbose, TEXT("CrouchToggled triggered."));
	}

	if (AHuntCharacter* HuntChar = ResolveControlledHuntCharacter())
	{
		HuntChar->ToggleCrouchInput();
	}
}

void AHuntPlayerController::HandleQuietWalkStarted(const FInputActionValue& InInputActionValue)
{
	if (UHuntDebugSettings::ShouldLogDiscreteInput())
	{
		UE_LOG(LogHuntInput, Verbose, TEXT("QuietWalk enabled."));
	}

	if (AHuntCharacter* HuntChar = ResolveControlledHuntCharacter())
	{
		HuntChar->SetQuietWalkEnabled(true);
	}
}

void AHuntPlayerController::HandleQuietWalkStopped(const FInputActionValue& InInputActionValue)
{
	if (UHuntDebugSettings::ShouldLogDiscreteInput())
	{
		UE_LOG(LogHuntInput, Verbose, TEXT("QuietWalk disabled."));
	}

	if (AHuntCharacter* HuntChar = ResolveControlledHuntCharacter())
	{
		HuntChar->SetQuietWalkEnabled(false);
	}
}
