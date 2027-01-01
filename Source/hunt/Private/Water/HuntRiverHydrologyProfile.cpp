// Copyright Epic Games, Inc. All Rights Reserved.

#include "Water/HuntRiverHydrologyProfile.h"

float UHuntRiverHydrologyProfile::EvaluateVerticalVelocityScale(float RelativeHeightAboveBed) const
{
	const float ClampedZ = FMath::Clamp(RelativeHeightAboveBed, 0.0f, 1.0f);
	const float Profile = FMath::Pow(ClampedZ, FMath::Max(0.01f, VerticalVelocityExponent));
	return FMath::Lerp(BedFrictionFloor, 1.0f, Profile);
}

float UHuntRiverHydrologyProfile::EvaluateImmersedVelocityScale(float ImmersionCm, float ColumnDepthCm) const
{
	const double Fraction = ColumnDepthCm > 1.f ? FMath::Clamp(double(ImmersionCm) / ColumnDepthCm, 0.0, 1.0) : 0.0;
	if (Fraction < UE_KINDA_SMALL_NUMBER)
	{
		return 1.f;
	}
	// Integrate the same power law used by point samples without extra river queries.
	const double Power = 1.0 + FMath::Max(0.01f, VerticalVelocityExponent);
	const double Mean = (1.0 - FMath::Pow(1.0 - Fraction, Power)) / (Fraction * Power);
	return FMath::Lerp(BedFrictionFloor, 1.f, static_cast<float>(Mean));
}

float UHuntRiverHydrologyProfile::EvaluateRiffleFactor(float SurfaceSpeedCmPerSec, float WaterColumnDepthCm) const
{
	const float SpeedSpan = FMath::Max(1.0f, RiffleSpeedMinCmPerSec - PoolSpeedMaxCmPerSec);
	const float SpeedAlpha = FMath::Clamp((SurfaceSpeedCmPerSec - PoolSpeedMaxCmPerSec) / SpeedSpan, 0.0f, 1.0f);

	// Shallow water amplifies riffle character; deep water stays calmer even when moving moderately fast.
	const float ShallowAlpha = 1.0f - FMath::Clamp((WaterColumnDepthCm - 25.0f) / 140.0f, 0.0f, 0.65f);
	return FMath::Clamp(SpeedAlpha * (0.45f + 0.55f * ShallowAlpha), 0.0f, 1.0f);
}

float UHuntRiverHydrologyProfile::EvaluateAmbientNoise(float SurfaceSpeedCmPerSec, float RiffleFactor, float Turbulence) const
{
	const float SpeedNorm = FMath::Clamp(SurfaceSpeedCmPerSec / FMath::Max(20.0f, MaxAmbientNoiseSpeedCmPerSec), 0.0f, 1.0f);
	const float Energy = 0.25f * SpeedNorm + 0.45f * FMath::Clamp(RiffleFactor, 0.0f, 1.0f) + 0.30f * FMath::Clamp(Turbulence, 0.0f, 1.0f);
	return FMath::Clamp(Energy, 0.0f, 1.0f);
}

float UHuntRiverHydrologyProfile::EvaluateTrackWashoutRate(float WaterColumnDepthCm, float SurfaceSpeedCmPerSec) const
{
	if (WaterColumnDepthCm <= MinValidWaterDepthCm)
	{
		return 0.0f;
	}

	const float DepthFactor = FMath::Clamp(WaterColumnDepthCm / 35.0f, 0.25f, 2.5f);
	return (TrackWashoutBaseRate + FMath::Max(0.0f, SurfaceSpeedCmPerSec) * TrackWashoutSpeedFactor) * DepthFactor;
}
