// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "HuntStaminaComponent.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FHuntOnStaminaChangedSignature, float, CurrentStamina, float, MaxStamina, float, NormalizedStamina);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FHuntOnExhaustionStateChangedSignature, bool, bIsExhausted);

/**
 * Manages player stamina consumption (sprint/jump), recovery delays, and exhaustion hysteresis.
 * Driven explicitly by AHuntCharacter::Tick so there is no extra component Tick overhead.
 */
UCLASS(ClassGroup = (Hunt), meta = (BlueprintSpawnableComponent))
class HUNT_API UHuntStaminaComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UHuntStaminaComponent();

	/** Fires whenever current stamina changes. */
	UPROPERTY(BlueprintAssignable, Category = "Hunt|Stamina")
	FHuntOnStaminaChangedSignature OnStaminaChanged;

	/** Fires when entering or recovering from exhaustion. */
	UPROPERTY(BlueprintAssignable, Category = "Hunt|Stamina")
	FHuntOnExhaustionStateChangedSignature OnExhaustionStateChanged;

	/** Updates drain/regeneration for the current frame. */
	void UpdateStamina(float InDeltaSeconds, bool bInIsSprinting, bool bInIsMoving, float InExtraDrainPerSecond = 0.0f);

	/** Attempts to spend InAmount stamina; returns false if insufficient or exhausted. */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Stamina")
	bool ConsumeStamina(float InAmount);

	/** Spends jump stamina cost if available. */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Stamina")
	bool ConsumeJumpStamina();

	/** Restores up to MaxStamina points (e.g. rest or consumable). */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Stamina")
	void RestoreStamina(float InAmount);

	UFUNCTION(BlueprintPure, Category = "Hunt|Stamina")
	bool CanSprint() const;

	UFUNCTION(BlueprintPure, Category = "Hunt|Stamina")
	bool CanJump() const;

	UFUNCTION(BlueprintPure, Category = "Hunt|Stamina")
	float GetCurrentStamina() const { return CurrentStamina; }

	UFUNCTION(BlueprintPure, Category = "Hunt|Stamina")
	float GetMaxStamina() const { return MaxStamina; }

	UFUNCTION(BlueprintPure, Category = "Hunt|Stamina")
	float GetStaminaNormalized() const;

	UFUNCTION(BlueprintPure, Category = "Hunt|Stamina")
	bool IsExhausted() const { return bIsExhausted; }

	UFUNCTION(BlueprintPure, Category = "Hunt|Stamina")
	float GetRegenDelayRemaining() const { return RegenDelayRemaining; }

protected:
	virtual void BeginPlay() override;

	/** Maximum stamina pool. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Stamina", meta = (ClampMin = "1.0"))
	float MaxStamina = 100.0f;

	/** Stamina drained per second while actively sprinting. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Stamina", meta = (ClampMin = "0.0"))
	float SprintDrainPerSecond = 18.0f;

	/** Stamina cost deducted per jump. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Stamina", meta = (ClampMin = "0.0"))
	float JumpStaminaCost = 15.0f;

	/** Stamina regenerated per second while standing still. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Stamina", meta = (ClampMin = "0.0"))
	float IdleRegenPerSecond = 20.0f;

	/** Stamina regenerated per second while walking or moving quietly. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Stamina", meta = (ClampMin = "0.0"))
	float WalkRegenPerSecond = 9.0f;

	/** Delay before stamina begins recovering after normal exertion (seconds). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Stamina", meta = (ClampMin = "0.0", Units = "s"))
	float RegenDelaySeconds = 1.25f;

	/** Delay before stamina begins recovering after hitting zero (seconds). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Stamina", meta = (ClampMin = "0.0", Units = "s"))
	float ExhaustedRegenDelaySeconds = 2.5f;

	/** Normalized stamina threshold [0..1] required to exit exhaustion and sprint/jump again. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Stamina", meta = (ClampMin = "0.05", ClampMax = "1.0"))
	float ExhaustionRecoveryThresholdNormalized = 0.25f;

	/** Minimum stamina required to execute a jump. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Stamina", meta = (ClampMin = "0.0"))
	float MinStaminaToJump = 10.0f;

private:
	void SetCurrentStamina(float InNewValue);
	void SetExhausted(bool bInNewExhausted);

	float CurrentStamina = 100.0f;
	float RegenDelayRemaining = 0.0f;
	bool bIsExhausted = false;
};
