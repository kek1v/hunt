// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "HuntPlayerController.generated.h"

class AHuntCharacter;
class UHuntInputConfig;
class UInputMappingContext;
struct FInputActionValue;

/**
 * Base player controller managing Enhanced Input Mapping Contexts and routing player input intents to AHuntCharacter.
 */
UCLASS()
class HUNT_API AHuntPlayerController : public APlayerController
{
	GENERATED_BODY()

public:
	AHuntPlayerController() = default;

	/** Adds an Input Mapping Context to the local player's Enhanced Input subsystem. */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Input")
	void AddInputMappingContext(const UInputMappingContext* InMappingContext, int32 InPriority = 0);

	/** Removes an Input Mapping Context from the local player's Enhanced Input subsystem. */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Input")
	void RemoveInputMappingContext(const UInputMappingContext* InMappingContext);

protected:
	virtual void BeginPlay() override;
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

private:
	void HandleMoveInput(const FInputActionValue& InInputActionValue);
	void HandleLookInput(const FInputActionValue& InInputActionValue);
	void HandleJumpStarted(const FInputActionValue& InInputActionValue);
	void HandleJumpStopped(const FInputActionValue& InInputActionValue);
	void HandleCrouchToggled(const FInputActionValue& InInputActionValue);
	void HandleQuietWalkStarted(const FInputActionValue& InInputActionValue);
	void HandleQuietWalkStopped(const FInputActionValue& InInputActionValue);

	AHuntCharacter* ResolveControlledHuntCharacter();

	TWeakObjectPtr<AHuntCharacter> PossessedHuntCharacter;
};
