// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "HuntWaterRippleSimulator.generated.h"

class AStaticMeshActor;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UMaterialParameterCollection;
class UMaterialParameterCollectionInstance;
class UTextureRenderTarget2D;

/**
 * GPU shallow-water 2D wave-equation ping-pong simulator following the player camera/pawn.
 * Snaps its world window to exact texel increments to prevent advection smearing, advects wakes
 * along the local river current, and feeds live heightfields into SingleLayerWater surfaces.
 */
UCLASS()
class HUNT_API AHuntWaterRippleSimulator : public AActor
{
	GENERATED_BODY()

public:
	AHuntWaterRippleSimulator();

	virtual void Tick(float InDeltaSeconds) override;

protected:
	virtual void BeginPlay() override;

	void InitializeRenderTargets();
	void WrapWaterSurfaceMaterials();

	/** Square resolution of each RGBA16f ping-pong height target. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hunt|Water|Simulation", meta = (ClampMin = "64", ClampMax = "512"))
	int32 SimulationResolution = 256;

	/** World-space width/height of the simulation window following the player (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hunt|Water|Simulation", meta = (ClampMin = "500.0", Units = "cm"))
	float SimulationWorldSize = 2400.0f;

	/** CFL-stable 2D wave speed coefficient (keep <= 0.25 for unconditional stability). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hunt|Water|Simulation", meta = (ClampMin = "0.01", ClampMax = "0.249"))
	float WavePropagationSpeed = 0.24f;

	/** Per-frame wave amplitude retention (higher = longer expanding trails). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hunt|Water|Simulation", meta = (ClampMin = "0.85", ClampMax = "0.996"))
	float WaveDamping = 0.984f;

	/** Scales how strongly river current advects expanding ripples downstream. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hunt|Water|Simulation", meta = (ClampMin = "0.0", ClampMax = "2.5"))
	float FlowAdvectionScale = 0.85f;

	/** Unlit material executing one GPU wave-equation integration step. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hunt|Water|Simulation")
	TObjectPtr<UMaterialInterface> RippleSimulationMaterial;

	/** Material Parameter Collection receiving RippleSimParams = (CenterX, CenterY, WorldSize, Active). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hunt|Water|Simulation")
	TObjectPtr<UMaterialParameterCollection> WaterMPC;

	/** Water surface actors whose slot-0 material is wrapped in a MID receiving RippleHeightRT. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hunt|Water|Simulation")
	TArray<TObjectPtr<AStaticMeshActor>> WaterSurfaceActors;

private:
	UPROPERTY(Transient)
	TObjectPtr<UTextureRenderTarget2D> HeightRTs[3];

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> SimulationMID;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInstanceDynamic>> WaterSurfaceMIDs;

	TWeakObjectPtr<UMaterialParameterCollectionInstance> CachedWaterMPCInst;
	int32 CurrentRTIndex = 0;
	FVector2D SnappedCenterXY = FVector2D::ZeroVector;
	float IdleRippleTimeRemaining = 0.0f;
	bool bHasInitializedCenter = false;
	bool bSimulationSleeping = true;
};
