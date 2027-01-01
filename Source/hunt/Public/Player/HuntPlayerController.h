// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "HuntPlayerController.generated.h"

class AHuntCharacter;
class SHuntGraphicsMenu;
class UGameViewportClient;
class UHuntInputConfig;
class UInputMappingContext;
struct FInputActionValue;

/**
 * First-Person player controller managing Enhanced Input Mapping Contexts, look sensitivity,
 * camera pitch clamping, and routing player input intents to AHuntCharacter.
 */
UCLASS()
class HUNT_API AHuntPlayerController : public APlayerController
{
	GENERATED_BODY()

public:
	AHuntPlayerController() = default;

	UFUNCTION(Exec)
	void HuntGraphics();

	UFUNCTION(Exec)
	void HuntWeatherMenu();

	virtual bool InputKey(const FInputKeyEventArgs& Params) override;

	/** Adds an Input Mapping Context to the local player's Enhanced Input subsystem. */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Input")
	void AddInputMappingContext(const UInputMappingContext* InMappingContext, int32 InPriority = 0);

	/** Removes an Input Mapping Context from the local player's Enhanced Input subsystem. */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Input")
	void RemoveInputMappingContext(const UInputMappingContext* InMappingContext);

	/** Returns the blended user mouse sensitivity multiplier for the given aim alpha (0 = hip, 1 = ADS). */
	UFUNCTION(BlueprintPure, Category = "Hunt|Camera")
	float GetEffectiveLookSensitivity(float InAimAlpha) const;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void SetupInputComponent() override;
	virtual void OnPossess(APawn* InPawn) override;
	virtual void OnUnPossess() override;

	/** Default locomotion mapping context applied on BeginPlay for local players (e.g. IMC_Default). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Input")
	TObjectPtr<const UInputMappingContext> DefaultMappingContext;

	/** Priority used when registering DefaultMappingContext. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Input")
	int32 DefaultMappingPriority = 0;

	/** Data asset mapping logical input actions for this controller (e.g. DA_HuntInputConfig). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Input")
	TObjectPtr<const UHuntInputConfig> InputConfig;

	/** When true, QuietWalkAction toggles slow/quiet walk instead of requiring hold. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hunt|Input")
	bool bToggleQuietWalk = false;

	/** When true, SprintAction toggles sprint instead of requiring hold. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hunt|Input")
	bool bToggleSprint = false;

	/** Horizontal look sensitivity multiplier applied to LookAction X input. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hunt|Camera", meta = (ClampMin = "0.05", ClampMax = "10.0"))
	float LookYawScale = 1.0f;

	/** Vertical look sensitivity multiplier applied to LookAction Y input. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hunt|Camera", meta = (ClampMin = "0.05", ClampMax = "10.0"))
	float LookPitchScale = 1.0f;

	/** Inverts vertical look axis when true. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hunt|Camera")
	bool bInvertLookY = false;

	/** Minimum camera pitch angle in degrees (looking down). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Camera", meta = (ClampMin = "-89.9", ClampMax = "0.0"))
	float ViewPitchMinDegrees = -80.0f;

	/** Maximum camera pitch angle in degrees (looking up). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Camera", meta = (ClampMin = "0.0", ClampMax = "89.9"))
	float ViewPitchMaxDegrees = 80.0f;

private:
	void OpenSettingsMenu(int32 InInitialTabIndex);
	void CloseGraphicsMenu();
	TSharedPtr<SHuntGraphicsMenu> GraphicsMenu;
	TWeakObjectPtr<UGameViewportClient> MenuViewport;
	bool bPausedForMenu = false;
	bool bCursorBeforeMenu = false;

	void ApplyCameraPitchLimits();

	void HandleAimStarted();
	void HandleAimStopped();
	void HandleFire();
	void HandleCycleBolt();
	void HandleMoveInput(const FInputActionValue& InInputActionValue);
	void HandleLookInput(const FInputActionValue& InInputActionValue);
	void HandleJumpStarted(const FInputActionValue& InInputActionValue);
	void HandleJumpStopped(const FInputActionValue& InInputActionValue);
	void HandleSprintStarted(const FInputActionValue& InInputActionValue);
	void HandleSprintStopped(const FInputActionValue& InInputActionValue);
	void HandleCrouchToggled(const FInputActionValue& InInputActionValue);
	void HandleQuietWalkStarted(const FInputActionValue& InInputActionValue);
	void HandleQuietWalkStopped(const FInputActionValue& InInputActionValue);
	void HandleInteractTriggered(const FInputActionValue& InInputActionValue);
	void HandleToggleCameraView(const FInputActionValue& InInputActionValue);

	AHuntCharacter* ResolveControlledHuntCharacter();

	TWeakObjectPtr<AHuntCharacter> PossessedHuntCharacter;
};
