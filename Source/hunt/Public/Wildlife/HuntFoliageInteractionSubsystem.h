// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "HuntFoliageInteractionSubsystem.generated.h"

class AActor;
class UMaterialParameterCollection;
class UMaterialParameterCollectionInstance;

/**
 * Tracks up to 6 simultaneous actors (player and wildlife) and updates shared
 * foliage bending MPCs so grass, ferns, and bushes physically bend away on contact.
 */
UCLASS()
class HUNT_API UHuntFoliageInteractionSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	static constexpr int32 MaxBenders = 6;

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;
	virtual bool IsTickable() const override;
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;

	/** Registers an actor as a grass/foliage bender. Higher priority wins limited MPC slots (player = 100, animals = 10). */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Foliage")
	void RegisterBender(
		AActor* InActor,
		float InWidthScale = 1.0f,
		float InBendStrength = 1.0f,
		int32 InPriority = 10,
		float InMinActiveSpeedNorm = 0.0f);

	/** Removes an actor from the active foliage bender registry. */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Foliage")
	void UnregisterBender(AActor* InActor);

	/** Updates minimum normalized speed (used e.g. for an animal running in place so grass stays parted/rustling). */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Foliage")
	void SetBenderMinActiveSpeed(AActor* InActor, float InMinActiveSpeedNorm);

private:
	struct FBenderEntry
	{
		TWeakObjectPtr<AActor> Actor;
		FVector TrailLocation = FVector::ZeroVector;
		FVector LastLocation = FVector::ZeroVector;
		float WidthScale = 1.0f;
		float BendStrength = 1.0f;
		float MinActiveSpeedNorm = 0.0f;
		int32 Priority = 10;
		bool bInitialized = false;
	};

	struct FSlotCache
	{
		FVector PlayerPos = FVector::ZeroVector;
		FVector TrailPos = FVector::ZeroVector;
		float Speed = -1.0f;
		float Width = -1.0f;
		float Strength = -1.0f;
		bool bActive = true;
		bool bHasWritten = false;
	};

	void EnsureMPCsLoaded();
	void RefreshMPCInstances(UWorld& World);
	void WriteEmptySlot(int32 SlotIndex);

	TArray<FBenderEntry> RegisteredBenders;
	FSlotCache SlotCache[MaxBenders];
	FVector LastLegacyPlayerPos = FVector::ZeroVector;
	bool bHasWrittenLegacyPos = false;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialParameterCollection> BendingMPC;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialParameterCollection> FrostscapeBendingMPC;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialParameterCollection> SpruceBendingMPC;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialParameterCollection> LegacyFoliageMPC;

	TWeakObjectPtr<UMaterialParameterCollectionInstance> BendingMPCInst;
	TWeakObjectPtr<UMaterialParameterCollectionInstance> FrostscapeMPCInst;
	TWeakObjectPtr<UMaterialParameterCollectionInstance> SpruceMPCInst;
	TWeakObjectPtr<UMaterialParameterCollectionInstance> LegacyMPCInst;

	bool bMPCsAttemptedLoad = false;
};
