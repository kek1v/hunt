// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Engine/EngineTypes.h"
#include "HuntInteractionComponent.generated.h"

class AActor;
struct FTimerHandle;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FHuntOnFocusedInteractableChangedSignature, AActor*, NewInteractable, const FText&, Prompt);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FHuntOnInteractionExecutedSignature, AActor*, InteractedActor);

/**
 * Lightweight, timer-driven environment interaction scanner for the player character.
 * Performs a center line trace followed by a forgiving sphere sweep clamped to the first blocking hit
 * so walls always prevent interacting through geometry.
 */
UCLASS(ClassGroup = (Hunt), meta = (BlueprintSpawnableComponent))
class HUNT_API UHuntInteractionComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UHuntInteractionComponent();

	/** Fires whenever the focused interactable actor or its prompt text changes. */
	UPROPERTY(BlueprintAssignable, Category = "Hunt|Interaction")
	FHuntOnFocusedInteractableChangedSignature OnFocusedInteractableChanged;

	/** Fires after an interaction is successfully executed on a target actor. */
	UPROPERTY(BlueprintAssignable, Category = "Hunt|Interaction")
	FHuntOnInteractionExecutedSignature OnInteractionExecuted;

	/** Attempts to interact with the currently focused actor, re-validating CanInteract first. */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Interaction")
	bool TryInteract();

	UFUNCTION(BlueprintPure, Category = "Hunt|Interaction")
	AActor* GetFocusedInteractable() const { return FocusedActor.Get(); }

	UFUNCTION(BlueprintPure, Category = "Hunt|Interaction")
	FText GetFocusedPrompt() const { return FocusedPrompt; }

	UFUNCTION(BlueprintPure, Category = "Hunt|Interaction")
	bool HasFocusedInteractable() const { return FocusedActor.IsValid(); }

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type InEndPlayReason) override;

	/** Maximum interaction trace distance from the camera/eyes in cm. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Interaction", meta = (ClampMin = "10.0", Units = "cm"))
	float InteractionDistance = 260.0f;

	/** Fallback sphere sweep radius when center ray misses small props, clamped to first line blocker (cm). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Interaction", meta = (ClampMin = "0.0", Units = "cm"))
	float FallbackSphereRadius = 12.0f;

	/** Interval between focus trace updates in seconds (avoids per-frame Tick cost). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Interaction", meta = (ClampMin = "0.02", Units = "s"))
	float TraceIntervalSeconds = 0.08f;

	/** Collision channel used for interaction visibility traces. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Interaction")
	TEnumAsByte<ECollisionChannel> TraceChannel = ECC_Visibility;

private:
	void PerformFocusTrace();
	bool ResolveViewRay(FVector& OutStart, FVector& OutEnd) const;
	void SetFocusedTarget(AActor* InNewActor, const FText& InNewPrompt);

	TWeakObjectPtr<AActor> FocusedActor;
	FText FocusedPrompt;
	FTimerHandle FocusTraceTimerHandle;
};
