// Copyright Epic Games, Inc. All Rights Reserved.

#include "Character/HuntStaminaComponent.h"

UHuntStaminaComponent::UHuntStaminaComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	PrimaryComponentTick.bStartWithTickEnabled = false;

	MaxStamina = 200.0f;
	SprintDrainPerSecond = 10.0f;
	JumpStaminaCost = 10.0f;
	IdleRegenPerSecond = 32.0f;
	WalkRegenPerSecond = 16.0f;
	RegenDelaySeconds = 0.9f;
	ExhaustedRegenDelaySeconds = 1.8f;
	ExhaustionRecoveryThresholdNormalized = 0.15f;
	MinStaminaToJump = 5.0f;
	CurrentStamina = MaxStamina;
}

void UHuntStaminaComponent::BeginPlay()
{
	Super::BeginPlay();

	CurrentStamina = MaxStamina;
	RegenDelayRemaining = 0.0f;
	bIsExhausted = false;
	OnStaminaChanged.Broadcast(CurrentStamina, MaxStamina, GetStaminaNormalized());
}

void UHuntStaminaComponent::UpdateStamina(float InDeltaSeconds, bool bInIsSprinting, bool bInIsMoving, float InExtraDrainPerSecond)
{
	if (InDeltaSeconds <= KINDA_SMALL_NUMBER || MaxStamina <= KINDA_SMALL_NUMBER)
	{
		return;
	}

	const float TotalDrainPerSecond = (bInIsSprinting ? SprintDrainPerSecond : 0.0f) + FMath::Max(0.0f, InExtraDrainPerSecond);
	if (TotalDrainPerSecond > KINDA_SMALL_NUMBER)
	{
		RegenDelayRemaining = RegenDelaySeconds;
		SetCurrentStamina(CurrentStamina - TotalDrainPerSecond * InDeltaSeconds);

		if (CurrentStamina <= KINDA_SMALL_NUMBER)
		{
			SetCurrentStamina(0.0f);
			RegenDelayRemaining = ExhaustedRegenDelaySeconds;
			SetExhausted(true);
		}
		return;
	}

	if (RegenDelayRemaining > 0.0f)
	{
		RegenDelayRemaining = FMath::Max(0.0f, RegenDelayRemaining - InDeltaSeconds);
		return;
	}

	const float RegenRate = bInIsMoving ? WalkRegenPerSecond : IdleRegenPerSecond;
	if (CurrentStamina < MaxStamina && RegenRate > 0.0f)
	{
		SetCurrentStamina(CurrentStamina + RegenRate * InDeltaSeconds);
	}

	if (bIsExhausted && GetStaminaNormalized() >= ExhaustionRecoveryThresholdNormalized)
	{
		SetExhausted(false);
	}
}

bool UHuntStaminaComponent::ConsumeStamina(float InAmount)
{
	if (InAmount <= 0.0f)
	{
		return true;
	}

	if (bIsExhausted || CurrentStamina < InAmount)
	{
		return false;
	}

	RegenDelayRemaining = RegenDelaySeconds;
	SetCurrentStamina(CurrentStamina - InAmount);

	if (CurrentStamina <= KINDA_SMALL_NUMBER)
	{
		SetCurrentStamina(0.0f);
		RegenDelayRemaining = ExhaustedRegenDelaySeconds;
		SetExhausted(true);
	}

	return true;
}

bool UHuntStaminaComponent::ConsumeJumpStamina()
{
	if (!CanJump())
	{
		return false;
	}

	RegenDelayRemaining = RegenDelaySeconds;
	SetCurrentStamina(CurrentStamina - JumpStaminaCost);

	if (CurrentStamina <= KINDA_SMALL_NUMBER)
	{
		SetCurrentStamina(0.0f);
		RegenDelayRemaining = ExhaustedRegenDelaySeconds;
		SetExhausted(true);
	}

	return true;
}

void UHuntStaminaComponent::RestoreStamina(float InAmount)
{
	if (InAmount <= 0.0f)
	{
		return;
	}

	SetCurrentStamina(CurrentStamina + InAmount);
	if (bIsExhausted && GetStaminaNormalized() >= ExhaustionRecoveryThresholdNormalized)
	{
		SetExhausted(false);
	}
}

bool UHuntStaminaComponent::CanSprint() const
{
	return !bIsExhausted && CurrentStamina > KINDA_SMALL_NUMBER;
}

bool UHuntStaminaComponent::CanJump() const
{
	return !bIsExhausted && CurrentStamina >= MinStaminaToJump;
}

float UHuntStaminaComponent::GetStaminaNormalized() const
{
	return MaxStamina > KINDA_SMALL_NUMBER ? FMath::Clamp(CurrentStamina / MaxStamina, 0.0f, 1.0f) : 0.0f;
}

void UHuntStaminaComponent::SetCurrentStamina(float InNewValue)
{
	const float ClampedValue = FMath::Clamp(InNewValue, 0.0f, MaxStamina);
	if (FMath::IsNearlyEqual(CurrentStamina, ClampedValue, 0.001f))
	{
		return;
	}

	CurrentStamina = ClampedValue;
	OnStaminaChanged.Broadcast(CurrentStamina, MaxStamina, GetStaminaNormalized());
}

void UHuntStaminaComponent::SetExhausted(bool bInNewExhausted)
{
	if (bIsExhausted == bInNewExhausted)
	{
		return;
	}

	bIsExhausted = bInNewExhausted;
	OnExhaustionStateChanged.Broadcast(bIsExhausted);
}
