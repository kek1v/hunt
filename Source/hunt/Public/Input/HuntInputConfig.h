// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "HuntInputConfig.generated.h"

class UInputAction;

/**
 * Data-driven registry mapping core player input actions for AHuntPlayerController.
 * Create a Data Asset instance (e.g. DA_HuntInputConfig) in Content/Input/ and assign it to BP_HuntPlayerController.
 */
UCLASS(BlueprintType, Const)
class HUNT_API UHuntInputConfig : public UDataAsset
{
	GENERATED_BODY()

public:
	/** 2D movement axis (ValueType: Axis2D, X = Right/Left, Y = Forward/Backward). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Locomotion")
	TObjectPtr<const UInputAction> MoveAction;

	/** 2D look axis (ValueType: Axis2D, X = Yaw, Y = Pitch). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Locomotion")
	TObjectPtr<const UInputAction> LookAction;

	/** Jump action (ValueType: Digital/Bool). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Locomotion")
	TObjectPtr<const UInputAction> JumpAction;

	/** Hold to sprint (ValueType: Digital/Bool). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Stance")
	TObjectPtr<const UInputAction> SprintAction;

	/** Toggle crouch stance (ValueType: Digital/Bool). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Stance")
	TObjectPtr<const UInputAction> CrouchAction;

	/** Hold for quiet/slow stalking movement speed (ValueType: Digital/Bool). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Stance")
	TObjectPtr<const UInputAction> QuietWalkAction;

	/** Interact with focused world object (ValueType: Digital/Bool). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Interaction")
	TObjectPtr<const UInputAction> InteractAction;

	/** Toggle between First-Person and Third-Person camera perspective (ValueType: Digital/Bool). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Camera")
	TObjectPtr<const UInputAction> ToggleCameraViewAction;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Weapon")
	TObjectPtr<const UInputAction> AimAction;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Weapon")
	TObjectPtr<const UInputAction> FireAction;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Weapon")
	TObjectPtr<const UInputAction> CycleBoltAction;

#if WITH_EDITOR
	virtual EDataValidationResult IsDataValid(class FDataValidationContext& Context) const override;
#endif
};
