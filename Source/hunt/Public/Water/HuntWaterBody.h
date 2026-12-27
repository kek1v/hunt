// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Water/HuntWaterSubsystem.h"
#include "HuntWaterBody.generated.h"

class USceneComponent;
class USplineComponent;

/**
 * Water volume shape and current model.
 */
UENUM(BlueprintType)
enum class EHuntWaterBodyType : uint8
{
	Lake,
	River,
	RiverGrid
};

/**
 * Analytic water volume representing either a lake (elliptical footprint) or a flowing river (spline channel).
 * Registers with UHuntWaterSubsystem so player locomotion and buoyant props query it without per-frame actor searches.
 */
UCLASS()
class HUNT_API AHuntWaterBody : public AActor
{
	GENERATED_BODY()

public:
	AHuntWaterBody();

	/** Populates the river spline from an ordered array of world-space points (upstream to downstream). */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Water")
	void SetSplinePointsWorld(const TArray<FVector>& InWorldPoints);

	/** Evaluates whether InWorldLocation lies inside this water body and computes height/depth/current. */
	bool QueryWaterAtLocation(const FVector& InWorldLocation, float InWorldTimeSeconds, FHuntWaterQueryResult& OutResult) const;

	UFUNCTION(BlueprintPure, Category = "Hunt|Water")
	EHuntWaterBodyType GetWaterBodyType() const { return WaterBodyType; }

	USplineComponent* GetWaterSpline() const { return WaterSpline; }

#if WITH_EDITOR
	/** Import sorted, sparse samples from the terrain pipeline into this actor's package. */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Water|Editor")
	bool ImportRiverGrid(const FString& Filename, int32 Resolution, double SpacingCm);
#endif

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type InEndPlayReason) override;

	float EvaluateWaveOffset(const FVector& InWorldLocation, float InWorldTimeSeconds) const;
	bool QueryLake(const FVector& InWorldLocation, float InWorldTimeSeconds, FHuntWaterQueryResult& OutResult) const;
	bool QueryRiver(const FVector& InWorldLocation, float InWorldTimeSeconds, FHuntWaterQueryResult& OutResult) const;
	bool QueryRiverGrid(const FVector& Location, FHuntWaterQueryResult& Result) const;

	UPROPERTY()
	TArray<uint8> RiverSamples;

	UPROPERTY()
	int32 GridResolution = 0;

	UPROPERTY()
	double GridSpacingCm = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Hunt|Water")
	TObjectPtr<USceneComponent> SceneRoot;

	/** Centerline spline used when WaterBodyType is River (ordered upstream -> downstream). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Hunt|Water")
	TObjectPtr<USplineComponent> WaterSpline;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hunt|Water")
	EHuntWaterBodyType WaterBodyType = EHuntWaterBodyType::Lake;

	/** Horizontal ellipse semi-axes (cm) for Lake footprint centered on actor location. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hunt|Water|Lake", meta = (ClampMin = "50.0"))
	FVector2D LakeHalfExtents = FVector2D(7000.0, 5600.0);

	/** Maximum depth below the lake surface that still counts as inside the water volume (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hunt|Water|Lake", meta = (ClampMin = "50.0", Units = "cm"))
	float LakeMaxDepth = 1500.0f;

	/** Half-width of the river channel at the upstream spline start (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hunt|Water|River", meta = (ClampMin = "25.0", Units = "cm"))
	float StartHalfWidth = 220.0f;

	/** Half-width of the river channel at the downstream spline end (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hunt|Water|River", meta = (ClampMin = "25.0", Units = "cm"))
	float EndHalfWidth = 580.0f;

	/** Maximum depth below the river surface that still counts as inside the water volume (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hunt|Water|River", meta = (ClampMin = "50.0", Units = "cm"))
	float RiverMaxDepth = 600.0f;

	/** Base flow speed in cm/s (keep low for lakes, 140..220 cm/s for mountain creeks). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hunt|Water|Current", meta = (ClampMin = "0.0", Units = "cm/s"))
	float BaseFlowSpeed = 160.0f;

	/** Normalized horizontal wind drift direction for lakes. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hunt|Water|Current")
	FVector LakeDriftDirection = FVector(1.0, 0.0, 0.0);

	/** Multiplier boosting river current speed on steeper downhill segments. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hunt|Water|Current", meta = (ClampMin = "0.0"))
	float SlopeFlowBoost = 2.5f;

	/** Parabolic edge drag [0..0.95]: 0 = uniform flow, higher = slower near banks than center. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hunt|Water|Current", meta = (ClampMin = "0.0", ClampMax = "0.95"))
	float BankSlowdownFactor = 0.55f;

	/** Vertical amplitude of shared surface waves in cm. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hunt|Water|Waves", meta = (ClampMin = "0.0", Units = "cm"))
	float WaveAmplitude = 3.5f;

	/** Temporal frequency of shared surface waves in rad/s. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hunt|Water|Waves", meta = (ClampMin = "0.0"))
	float WaveFrequency = 1.6f;

	/** Spatial wavelength of shared surface waves in cm. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hunt|Water|Waves", meta = (ClampMin = "10.0", Units = "cm"))
	float WaveWavelength = 450.0f;
};
