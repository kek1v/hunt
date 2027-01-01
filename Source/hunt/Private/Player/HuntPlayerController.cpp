// Copyright Epic Games, Inc. All Rights Reserved.

#include "Player/HuntPlayerController.h"
#include "Camera/PlayerCameraManager.h"
#include "Character/HuntCharacter.h"
#include "Core/HuntGameUserSettings.h"
#include "Weapons/HuntWinchesterComponent.h"
#include "Debug/HuntDebugSettings.h"
#include "Debug/HuntLogChannels.h"
#include "Engine/LocalPlayer.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "GameFramework/GameUserSettings.h"
#include "InputKeyEventArgs.h"
#include "UI/SHuntGraphicsMenu.h"
#include "Weather/HuntWeatherSubsystem.h"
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

	ApplyCameraPitchLimits();
	if (const UHuntGameUserSettings* HuntSettings = UHuntGameUserSettings::GetHuntGameUserSettings())
	{
		HuntSettings->ApplyCustomRenderCVars();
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

bool AHuntPlayerController::InputKey(const FInputKeyEventArgs& Params)
{
	if (Params.Event == IE_Pressed && (Params.Key == EKeys::F10 || Params.Key == EKeys::Escape)
		&& IsLocalController())
	{
		HuntGraphics();
		return true;
	}
	return Super::InputKey(Params);
}

void AHuntPlayerController::HuntGraphics()
{
	OpenSettingsMenu(0);
}

void AHuntPlayerController::HuntWeatherMenu()
{
	OpenSettingsMenu(SHuntGraphicsMenu::WeatherTabIndex);
}

void AHuntPlayerController::OpenSettingsMenu(int32 InInitialTabIndex)
{
	if (GraphicsMenu)
	{
		CloseGraphicsMenu();
		return;
	}

	UGameViewportClient* Viewport = GetWorld() ? GetWorld()->GetGameViewport() : nullptr;
	UGameUserSettings* Settings = UGameUserSettings::GetGameUserSettings();
	if (!IsLocalController() || !Viewport || !Settings)
	{
		return;
	}

	HandleAimStopped();
	MenuViewport = Viewport;
	bCursorBeforeMenu = ShouldShowMouseCursor();
	FlushPressedKeys();
	bPausedForMenu = !IsPaused() && SetPause(true);
	UHuntWeatherSubsystem* Weather = GetWorld() ? GetWorld()->GetSubsystem<UHuntWeatherSubsystem>() : nullptr;
	GraphicsMenu = SNew(SHuntGraphicsMenu, *Settings)
		.WeatherSubsystem(Weather)
		.InitialTabIndex(InInitialTabIndex)
		.OnClose(FSimpleDelegate::CreateUObject(this, &ThisClass::CloseGraphicsMenu));
	Viewport->AddViewportWidgetContent(GraphicsMenu.ToSharedRef(), 100);
	SetShowMouseCursor(true);
	SetInputMode(FInputModeUIOnly().SetWidgetToFocus(GraphicsMenu).SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock));
}

void AHuntPlayerController::CloseGraphicsMenu()
{
	if (!GraphicsMenu)
	{
		return;
	}
	if (UGameViewportClient* Viewport = MenuViewport.Get())
	{
		Viewport->RemoveViewportWidgetContent(GraphicsMenu.ToSharedRef());
	}
	GraphicsMenu.Reset();
	MenuViewport.Reset();
	SetShowMouseCursor(bCursorBeforeMenu);
	SetInputMode(FInputModeGameOnly());
	FlushPressedKeys();
	if (bPausedForMenu)
	{
		bPausedForMenu = false;
		SetPause(false);
	}
}

void AHuntPlayerController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	CloseGraphicsMenu();
	Super::EndPlay(EndPlayReason);
}

void AHuntPlayerController::ApplyCameraPitchLimits()
{
	if (PlayerCameraManager)
	{
		PlayerCameraManager->ViewPitchMin = ViewPitchMinDegrees;
		PlayerCameraManager->ViewPitchMax = ViewPitchMaxDegrees;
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

	if (InputConfig->AimAction)
	{
		EnhancedInputComp->BindAction(InputConfig->AimAction, ETriggerEvent::Started, this, &ThisClass::HandleAimStarted);
		EnhancedInputComp->BindAction(InputConfig->AimAction, ETriggerEvent::Completed, this, &ThisClass::HandleAimStopped);
		EnhancedInputComp->BindAction(InputConfig->AimAction, ETriggerEvent::Canceled, this, &ThisClass::HandleAimStopped);
	}
	if (InputConfig->FireAction)
	{
		EnhancedInputComp->BindAction(InputConfig->FireAction, ETriggerEvent::Started, this, &ThisClass::HandleFire);
	}
	if (InputConfig->CycleBoltAction)
	{
		EnhancedInputComp->BindAction(InputConfig->CycleBoltAction, ETriggerEvent::Started, this, &ThisClass::HandleCycleBolt);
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

	if (InputConfig->SprintAction)
	{
		EnhancedInputComp->BindAction(InputConfig->SprintAction, ETriggerEvent::Started, this, &ThisClass::HandleSprintStarted);
		EnhancedInputComp->BindAction(InputConfig->SprintAction, ETriggerEvent::Completed, this, &ThisClass::HandleSprintStopped);
		EnhancedInputComp->BindAction(InputConfig->SprintAction, ETriggerEvent::Canceled, this, &ThisClass::HandleSprintStopped);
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

	if (InputConfig->InteractAction)
	{
		EnhancedInputComp->BindAction(InputConfig->InteractAction, ETriggerEvent::Started, this, &ThisClass::HandleInteractTriggered);
	}

	if (InputConfig->ToggleCameraViewAction)
	{
		EnhancedInputComp->BindAction(InputConfig->ToggleCameraViewAction, ETriggerEvent::Started, this, &ThisClass::HandleToggleCameraView);
	}

	UE_LOG(LogHuntInput, Log, TEXT("%s bound Enhanced Input actions from %s."), *GetName(), *InputConfig->GetName());
}

void AHuntPlayerController::OnPossess(APawn* InPawn)
{
	Super::OnPossess(InPawn);

	PossessedHuntCharacter = Cast<AHuntCharacter>(InPawn);
	ApplyCameraPitchLimits();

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
	HandleAimStopped();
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

void AHuntPlayerController::HandleAimStarted()
{
	if (AHuntCharacter* Hunter = ResolveControlledHuntCharacter())
	{
		Hunter->GetWinchester()->SetAimHeld(true);
	}
}

void AHuntPlayerController::HandleAimStopped()
{
	if (AHuntCharacter* Hunter = ResolveControlledHuntCharacter())
	{
		Hunter->GetWinchester()->SetAimHeld(false);
	}
}

void AHuntPlayerController::HandleFire()
{
	if (!GraphicsMenu.IsValid())
	{
		if (AHuntCharacter* Hunter = ResolveControlledHuntCharacter())
		{
			Hunter->GetWinchester()->Fire();
		}
	}
}

void AHuntPlayerController::HandleCycleBolt()
{
	if (AHuntCharacter* Hunter = ResolveControlledHuntCharacter())
	{
		Hunter->GetWinchester()->CycleBolt();
	}
}

void AHuntPlayerController::HandleMoveInput(const FInputActionValue& InInputActionValue)
{
	if (AHuntCharacter* HuntChar = ResolveControlledHuntCharacter())
	{
		HuntChar->ApplyMoveInput(InInputActionValue.Get<FVector2D>());
	}
}

float AHuntPlayerController::GetEffectiveLookSensitivity(float InAimAlpha) const
{
	const UHuntGameUserSettings* Settings = UHuntGameUserSettings::GetHuntGameUserSettings();
	const float HipSensitivity = Settings ? Settings->GetMouseSensitivity() : UHuntGameUserSettings::DefaultMouseSensitivity;
	const float AimSensitivity = Settings ? Settings->GetAimMouseSensitivity() : UHuntGameUserSettings::DefaultMouseSensitivity;
	return FMath::Lerp(HipSensitivity, AimSensitivity, FMath::Clamp(InAimAlpha, 0.0f, 1.0f));
}

void AHuntPlayerController::HandleLookInput(const FInputActionValue& InInputActionValue)
{
	if (AHuntCharacter* HuntChar = ResolveControlledHuntCharacter())
	{
		const FVector2D RawLook = InInputActionValue.Get<FVector2D>();
		const double PitchSign = bInvertLookY ? -1.0 : 1.0;
		const UHuntWinchesterComponent* Winchester = HuntChar->GetWinchester();
		const float AimAlpha = Winchester ? Winchester->GetAimAlpha() : 0.0f;
		const float WeaponLookScale = Winchester ? Winchester->GetLookScale() : 1.0f;
		const float UserSensitivity = GetEffectiveLookSensitivity(AimAlpha);
		const FVector2D ScaledLook(RawLook.X * LookYawScale, RawLook.Y * LookPitchScale * PitchSign);
		HuntChar->ApplyLookInput(ScaledLook * UserSensitivity * WeaponLookScale);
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

void AHuntPlayerController::HandleSprintStarted(const FInputActionValue& InInputActionValue)
{
	if (UHuntDebugSettings::ShouldLogDiscreteInput())
	{
		UE_LOG(LogHuntInput, Verbose, TEXT("Sprint started (toggle=%s)."), bToggleSprint ? TEXT("true") : TEXT("false"));
	}

	if (AHuntCharacter* HuntChar = ResolveControlledHuntCharacter())
	{
		const bool bNewSprintState = bToggleSprint ? !HuntChar->IsSprintRequested() : true;
		if (bNewSprintState && bToggleQuietWalk && HuntChar->IsQuietWalkEnabled())
		{
			HuntChar->SetQuietWalkEnabled(false);
		}
		HuntChar->SetSprintEnabled(bNewSprintState);
	}
}

void AHuntPlayerController::HandleSprintStopped(const FInputActionValue& InInputActionValue)
{
	if (bToggleSprint)
	{
		return;
	}

	if (UHuntDebugSettings::ShouldLogDiscreteInput())
	{
		UE_LOG(LogHuntInput, Verbose, TEXT("Sprint disabled."));
	}

	if (AHuntCharacter* HuntChar = ResolveControlledHuntCharacter())
	{
		HuntChar->SetSprintEnabled(false);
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
		UE_LOG(LogHuntInput, Verbose, TEXT("QuietWalk started (toggle=%s)."), bToggleQuietWalk ? TEXT("true") : TEXT("false"));
	}

	if (AHuntCharacter* HuntChar = ResolveControlledHuntCharacter())
	{
		const bool bNewQuietState = bToggleQuietWalk ? !HuntChar->IsQuietWalkEnabled() : true;
		HuntChar->SetQuietWalkEnabled(bNewQuietState);
	}
}

void AHuntPlayerController::HandleQuietWalkStopped(const FInputActionValue& InInputActionValue)
{
	if (bToggleQuietWalk)
	{
		return;
	}

	if (UHuntDebugSettings::ShouldLogDiscreteInput())
	{
		UE_LOG(LogHuntInput, Verbose, TEXT("QuietWalk disabled."));
	}

	if (AHuntCharacter* HuntChar = ResolveControlledHuntCharacter())
	{
		HuntChar->SetQuietWalkEnabled(false);
	}
}

void AHuntPlayerController::HandleInteractTriggered(const FInputActionValue& InInputActionValue)
{
	if (UHuntDebugSettings::ShouldLogDiscreteInput())
	{
		UE_LOG(LogHuntInput, Verbose, TEXT("Interact triggered."));
	}

	if (AHuntCharacter* HuntChar = ResolveControlledHuntCharacter())
	{
		HuntChar->TryInteractInput();
	}
}

void AHuntPlayerController::HandleToggleCameraView(const FInputActionValue& InInputActionValue)
{
	if (UHuntDebugSettings::ShouldLogDiscreteInput())
	{
		UE_LOG(LogHuntInput, Verbose, TEXT("ToggleCameraView triggered."));
	}

	if (AHuntCharacter* HuntChar = ResolveControlledHuntCharacter())
	{
		HuntChar->ToggleCameraPerspective();
	}
}
