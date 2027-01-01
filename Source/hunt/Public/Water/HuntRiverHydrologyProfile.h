// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "HuntRiverHydrologyProfile.generated.h"

/**
 * Scale-independent hydrological parameters for rivers and streams.
 * All spacing and velocity profile rules are normalized (relative to channel width or depth)
 * so the same profile drives small creeks and kilometer-scale rivers on large maps without drift.
 */
UCLASS(BlueprintType)
class HUNT_API UHuntRiverHydrologyProfile : public UDataAsset
{
	GENERATED_BODY()

public:
	/** Minimum pool-riffle repeat spacing expressed in channel widths. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hunt|Hydrology|Morphology", meta = (ClampMin = "1.0"))
	float PoolRiffleSpacingWidthsMin = 5.0f;

	/** Maximum pool-riffle repeat spacing expressed in channel widths. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hunt|Hydrology|Morphology", meta = (ClampMin = "1.0"))
	float PoolRiffleSpacingWidthsMax = 7.0f;

	/** Relative natural variation applied to pool-riffle spacing. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hunt|Hydrology|Morphology", meta = (ClampMin = "0.0", ClampMax = "0.5"))
	float PoolRiffleSpacingJitter = 0.18f;

	/** Lower bound of calm pool surface current speed (cm/s; 10 cm/s = 0.1 m/s). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hunt|Hydrology|Velocity", meta = (ClampMin = "0.0", Units = "cm/s"))
	float PoolSpeedMinCmPerSec = 10.0f;

	/** Upper bound of calm pool surface current speed (cm/s; 40 cm/s = 0.4 m/s). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hunt|Hydrology|Velocity", meta = (ClampMin = "0.0", Units = "cm/s"))
	float PoolSpeedMaxCmPerSec = 40.0f;

	/** Lower bound of shallow riffle surface current speed (cm/s; 80 cm/s = 0.8 m/s). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hunt|Hydrology|Velocity", meta = (ClampMin = "0.0", Units = "cm/s"))
	float RiffleSpeedMinCmPerSec = 80.0f;

	/** Upper bound of shallow riffle surface current speed (cm/s; 150 cm/s = 1.5 m/s). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hunt|Hydrology|Velocity", meta = (ClampMin = "0.0", Units = "cm/s"))
	float RiffleSpeedMaxCmPerSec = 150.0f;

	/** Depth multiplier on the outer (cut-bank) side of a bend. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hunt|Hydrology|Bends", meta = (ClampMin = "1.0"))
	float OuterBendDepthMultiplier = 1.45f;

	/** Depth multiplier on the inner (sand/gravel bar) side of a bend. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hunt|Hydrology|Bends", meta = (ClampMin = "0.1", ClampMax = "1.0"))
	float InnerBendDepthMultiplier = 0.42f;

	/** Speed multiplier on the outer (cut-bank) side of a bend. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hunt|Hydrology|Bends", meta = (ClampMin = "1.0"))
	float OuterBendSpeedMultiplier = 1.28f;

	/** Speed multiplier on the inner (bar) side of a bend. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hunt|Hydrology|Bends", meta = (ClampMin = "0.05", ClampMax = "1.0"))
	float InnerBendSpeedMultiplier = 0.48f;

	/** Normalized shift of the thalweg toward the outer bank in bends. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hunt|Hydrology|Bends", meta = (ClampMin = "0.0", ClampMax = "0.85"))
	float ThalwegCurvatureShift = 0.42f;

	/** Power-law exponent shaping vertical flow profile (faster near surface, slower near bed). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hunt|Hydrology|Profile", meta = (ClampMin = "0.05", ClampMax = "1.5"))
	float VerticalVelocityExponent = 0.22f;

	/** Minimum fraction of surface speed retained directly at the riverbed due to friction floor. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hunt|Hydrology|Profile", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float BedFrictionFloor = 0.28f;

	/** Lateral bank friction slowdown factor [0..0.95] used for analytic fallback queries. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hunt|Hydrology|Profile", meta = (ClampMin = "0.0", ClampMax = "0.95"))
	float BankSlowdownFactor = 0.58f;

	/** Reference 2D curl magnitude (1/s) mapping to EddyFactor = 1.0 behind boulders and bends. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hunt|Hydrology|Turbulence", meta = (ClampMin = "0.1"))
	float EddyCurlReference = 1.6f;

	/** Surface speed (cm/s) above which air entrainment and foam begin to form. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hunt|Hydrology|Turbulence", meta = (ClampMin = "10.0", Units = "cm/s"))
	float FoamSpeedThresholdCmPerSec = 68.0f;

	/** RiffleFactor threshold above which standing waves form over shallow beds. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hunt|Hydrology|Turbulence", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float StandingWaveRiffleThreshold = 0.55f;

	/** Height above waterline (cm) kept wet and darkened on shorelines and rocks. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hunt|Hydrology|Visuals", meta = (ClampMin = "0.0", Units = "cm"))
	float WetShorelineHeightCm = 28.0f;

	/** Surface speed (cm/s) representing maximum ambient river acoustic energy. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hunt|Hydrology|Audio", meta = (ClampMin = "20.0", Units = "cm/s"))
	float MaxAmbientNoiseSpeedCmPerSec = 150.0f;

	/** Base track washout rate (1/s) in standing water. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hunt|Hydrology|Tracks", meta = (ClampMin = "0.0"))
	float TrackWashoutBaseRate = 0.08f;

	/** Additional track washout rate per cm/s of current velocity. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hunt|Hydrology|Tracks", meta = (ClampMin = "0.0"))
	float TrackWashoutSpeedFactor = 0.012f;

	/** Minimum water column depth (cm) considered valid water rather than dry bed noise. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hunt|Hydrology|Streaming", meta = (ClampMin = "0.1", Units = "cm"))
	float MinValidWaterDepthCm = 1.5f;

	/** Edge blend width (cm) for seamless transitions between adjacent baked shallow-water domains. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hunt|Hydrology|Streaming", meta = (ClampMin = "10.0", Units = "cm"))
	float BakedDomainEdgeBlendCm = 250.0f;

	/** Returns vertical velocity scale in [BedFrictionFloor..1.0] for normalized height above bed [0..1]. */
	UFUNCTION(BlueprintPure, Category = "Hunt|Hydrology")
	float EvaluateVerticalVelocityScale(float RelativeHeightAboveBed) const;

	/** Average current over the immersed part of an upright body, from its feet to the surface. */
	float EvaluateImmersedVelocityScale(float ImmersionCm, float ColumnDepthCm) const;

	/** Returns [0..1] riffle intensity (0 = calm deep pool, 1 = fast shallow riffle). */
	UFUNCTION(BlueprintPure, Category = "Hunt|Hydrology")
	float EvaluateRiffleFactor(float SurfaceSpeedCmPerSec, float WaterColumnDepthCm) const;

	/** Returns [0..1] acoustic noise energy for audio synthesis and wildlife masking. */
	UFUNCTION(BlueprintPure, Category = "Hunt|Hydrology")
	float EvaluateAmbientNoise(float SurfaceSpeedCmPerSec, float RiffleFactor, float Turbulence) const;

	/** Returns track washout rate (1/s) driven by water column depth and surface current speed. */
	UFUNCTION(BlueprintPure, Category = "Hunt|Hydrology")
	float EvaluateTrackWashoutRate(float WaterColumnDepthCm, float SurfaceSpeedCmPerSec) const;
};
