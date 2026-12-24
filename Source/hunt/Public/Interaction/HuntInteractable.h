// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Interface.h"
#include "HuntInteractable.generated.h"

class AActor;

UINTERFACE(MinimalAPI, BlueprintType)
class UHuntInteractable : public UInterface
{
	GENERATED_BODY()
};

/**
 * Interface for world actors that can be focused and interacted with by AHuntCharacter.
 * Implement in C++ or Blueprint to expose prompts and contextual actions (pickup, examine, door, track, etc.).
 */
class HUNT_API IHuntInteractable
{
	GENERATED_BODY()

public:
	/** Returns true if InInstigator can currently interact with this object. */
	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category = "Hunt|Interaction")
	bool CanInteract(AActor* InInstigator) const;

	/** Returns the localized prompt text displayed while focused (e.g. "Inspect Track", "Open Gate"). */
	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category = "Hunt|Interaction")
	FText GetInteractionPrompt(AActor* InInstigator) const;

	/** Executes the interaction initiated by InInstigator. */
	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category = "Hunt|Interaction")
	void Interact(AActor* InInstigator);
};
