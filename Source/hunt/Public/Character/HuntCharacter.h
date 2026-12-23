// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "HuntCharacter.generated.h"

class UCameraComponent;
class UCanvas;
class FDebugDisplayInfo;

/**
 * Base player character handling physical locomotion and stance transitions.
 * Input reading is owned by AHuntPlayerController; camera setup is a lightweight prototype view
 * until 1st-person vs 3rd-person perspective is finalized (see Docs/OPEN_QUESTIONS.md).
 */
UCLASS()
class HUNT_API AHuntCharacter : public ACharacter
{
	GENERATED_BODY()

public:
	AHuntCharacter();

	virtual void DisplayDebug(UCanvas* InCanvas, const FDebugDisplayInfo& InDebugDisplay, float& InOutYL, float& InOutYPos) override;

	/** Applies 2D movement intent (X = Right, Y = Forward). */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Locomotion")
	void ApplyMoveInput(const FVector2D& InMovementVector);

	/** Applies 2D look rotation intent (X = Yaw, Y = Pitch). */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Locomotion")
	void ApplyLookInput(const FVector2D& InLookAxisVector);

	/** Begins jump action. */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Locomotion")
	void StartJumpInput();

	/** Ends jump action. */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Locomotion")
	void StopJumpInput();

	/** Toggles crouch stance if permitted by movement component. */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Stance")
	void ToggleCrouchInput();

	/** Enables or disables quiet/slow stalking walk speed. */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Stance")
	void SetQuietWalkEnabled(bool bInEnabled);

	UFUNCTION(BlueprintPure, Category = "Hunt|Stance")
	bool IsQuietWalkEnabled() const { return bIsQuietWalkActive; }

	UCameraComponent* GetViewCameraComponent() const { return ViewCameraComponent; }

protected:
	virtual void BeginPlay() override;

	void RefreshMaxWalkSpeed();

	/** Temporary prototype eye-level camera component (replaceable via Blueprint/C++ once 1P/3P decision is approved). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Hunt|Camera")
	TObjectPtr<UCameraComponent> ViewCameraComponent;

	/** Default upright walking speed in centimeters per second (cm/s). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Movement", meta = (ClampMin = "10.0", Units = "cm/s"))
	float NormalWalkSpeed = 420.0f;

	/** Quiet stalking walk speed in centimeters per second (cm/s). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Movement", meta = (ClampMin = "10.0", Units = "cm/s"))
	float QuietWalkSpeed = 180.0f;

private:
	bool bIsQuietWalkActive = false;
};
