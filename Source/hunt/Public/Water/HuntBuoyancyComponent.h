// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "HuntBuoyancyComponent.generated.h"

class UPrimitiveComponent;

/**
 * Single spherical sampling point contributing buoyancy, drag, and current push.
 */
USTRUCT(BlueprintType)
struct HUNT_API FHuntBuoyancyPontoon
{
	GENERATED_BODY()

	/** Offset in owner component local space (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hunt|Water|Buoyancy")
	FVector LocalOffset = FVector::ZeroVector;

	/** Effective sphere radius controlling partial submersion transition (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hunt|Water|Buoyancy", meta = (ClampMin = "5.0", Units = "cm"))
	float Radius = 35.0f;

	/** Multiplier for this pontoon's buoyancy force share. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hunt|Water|Buoyancy", meta = (ClampMin = "0.0"))
	float BuoyancyScale = 1.0f;
};

/**
 * Multi-pontoon Archimedes buoyancy, hydrodynamic drag, and river current coupling
 * for any physics-simulating prop (fallen logs, crates, driftwood).
 */
UCLASS(ClassGroup = (Hunt), meta = (BlueprintSpawnableComponent))
class HUNT_API UHuntBuoyancyComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UHuntBuoyancyComponent();

	virtual void TickComponent(float InDeltaTime, ELevelTick InTickType, FActorComponentTickFunction* InThisTickFunction) override;

	UFUNCTION(BlueprintPure, Category = "Hunt|Water|Buoyancy")
	bool IsInWater() const { return bIsInWater; }

	UFUNCTION(BlueprintPure, Category = "Hunt|Water|Buoyancy")
	float GetSubmergedRatio() const { return CurrentSubmergedRatio; }

protected:
	virtual void BeginPlay() override;

	UPrimitiveComponent* ResolveSimulatingPrimitive() const;
	void BuildDefaultPontoonsIfEmpty(const UPrimitiveComponent* InTargetPrim);

	/** Sampling pontoons; if empty on BeginPlay, two lengthwise pontoons are generated automatically. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hunt|Water|Buoyancy")
	TArray<FHuntBuoyancyPontoon> Pontoons;

	/** Ratio of upward buoyancy force to gravity at full submersion (> 1.0 floats). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hunt|Water|Buoyancy", meta = (ClampMin = "0.1"))
	float BuoyancyCoefficient = 1.55f;

	/** Linear hydrodynamic drag applied against velocity relative to water flow. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hunt|Water|Buoyancy", meta = (ClampMin = "0.0"))
	float WaterLinearDrag = 2.4f;

	/** Angular damping applied while any pontoon is submerged. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hunt|Water|Buoyancy", meta = (ClampMin = "0.0"))
	float WaterAngularDrag = 2.2f;

	/** Coupling strength pushing submerged props downstream with the river current. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hunt|Water|Buoyancy", meta = (ClampMin = "0.0"))
	float FlowDragCoefficient = 3.2f;

	/** Safety clamp on total upward buoyancy force as a multiple of object weight. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hunt|Water|Buoyancy", meta = (ClampMin = "1.0"))
	float MaxBuoyancyForceMultiplier = 3.5f;

	/** Strength of yaw recirculation torque applied inside eddies behind boulders and bends. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hunt|Water|Buoyancy", meta = (ClampMin = "0.0"))
	float EddyYawTorqueStrength = 1400.0f;

	/** Minimum interval (seconds) between local ripple impacts emitted by moving buoyant props. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hunt|Water|Buoyancy", meta = (ClampMin = "0.05"))
	float WakeImpactInterval = 0.15f;

private:
	TWeakObjectPtr<UPrimitiveComponent> SimulatingPrimitive;
	float OriginalAngularDamping = 0.0f;
	bool bWasSubmergedLastTick = false;
	bool bIsInWater = false;
	float CurrentSubmergedRatio = 0.0f;
	float WakeImpactCooldown = 0.0f;
};
