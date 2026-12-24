// Copyright Epic Games, Inc. All Rights Reserved.

#include "Water/HuntWaterBody.h"
#include "Components/SceneComponent.h"
#include "Components/SplineComponent.h"
#include "Engine/World.h"

AHuntWaterBody::AHuntWaterBody()
{
	PrimaryActorTick.bCanEverTick = false;

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);

	WaterSpline = CreateDefaultSubobject<USplineComponent>(TEXT("WaterSpline"));
	WaterSpline->SetupAttachment(SceneRoot);
	WaterSpline->SetClosedLoop(false);
}

void AHuntWaterBody::BeginPlay()
{
	Super::BeginPlay();

	if (UWorld* World = GetWorld())
	{
		if (UHuntWaterSubsystem* WaterSubsystem = World->GetSubsystem<UHuntWaterSubsystem>())
		{
			WaterSubsystem->RegisterWaterBody(this);
		}
	}
}

void AHuntWaterBody::EndPlay(const EEndPlayReason::Type InEndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		if (UHuntWaterSubsystem* WaterSubsystem = World->GetSubsystem<UHuntWaterSubsystem>())
		{
			WaterSubsystem->UnregisterWaterBody(this);
		}
	}

	Super::EndPlay(InEndPlayReason);
}

void AHuntWaterBody::SetSplinePointsWorld(const TArray<FVector>& InWorldPoints)
{
	if (!WaterSpline)
	{
		return;
	}

	WaterSpline->ClearSplinePoints(false);
	for (int32 Index = 0; Index < InWorldPoints.Num(); ++Index)
	{
		WaterSpline->AddSplinePoint(InWorldPoints[Index], ESplineCoordinateSpace::World, false);
		WaterSpline->SetSplinePointType(Index, ESplinePointType::Curve, false);
	}
	WaterSpline->UpdateSpline();
	UpdateComponentTransforms();
}

float AHuntWaterBody::EvaluateWaveOffset(const FVector& InWorldLocation, float InWorldTimeSeconds) const
{
	if (WaveAmplitude <= KINDA_SMALL_NUMBER || WaveWavelength <= KINDA_SMALL_NUMBER)
	{
		return 0.0f;
	}

	const float K = UE_TWO_PI / WaveWavelength;
	const float PhaseA = static_cast<float>(InWorldLocation.X) * K + InWorldTimeSeconds * WaveFrequency;
	const float PhaseB = static_cast<float>(InWorldLocation.Y) * (K * 0.73f) - InWorldTimeSeconds * (WaveFrequency * 0.81f);
	return WaveAmplitude * (0.65f * FMath::Sin(PhaseA) + 0.35f * FMath::Cos(PhaseB));
}

bool AHuntWaterBody::QueryWaterAtLocation(const FVector& InWorldLocation, float InWorldTimeSeconds, FHuntWaterQueryResult& OutResult) const
{
	OutResult = FHuntWaterQueryResult();

	if (WaterBodyType == EHuntWaterBodyType::Lake)
	{
		return QueryLake(InWorldLocation, InWorldTimeSeconds, OutResult);
	}

	return QueryRiver(InWorldLocation, InWorldTimeSeconds, OutResult);
}

bool AHuntWaterBody::QueryLake(const FVector& InWorldLocation, float InWorldTimeSeconds, FHuntWaterQueryResult& OutResult) const
{
	const FVector Center = GetActorLocation();
	const double Rx = FMath::Max(50.0, LakeHalfExtents.X);
	const double Ry = FMath::Max(50.0, LakeHalfExtents.Y);
	const double NormX = (InWorldLocation.X - Center.X) / Rx;
	const double NormY = (InWorldLocation.Y - Center.Y) / Ry;
	const double DistSq = NormX * NormX + NormY * NormY;

	if (DistSq > 1.0)
	{
		return false;
	}

	const float SurfaceZ = static_cast<float>(Center.Z) + EvaluateWaveOffset(InWorldLocation, InWorldTimeSeconds);
	if (InWorldLocation.Z < SurfaceZ - LakeMaxDepth)
	{
		return false;
	}

	const FVector DriftDir = FVector(LakeDriftDirection.X, LakeDriftDirection.Y, 0.0).GetSafeNormal();
	OutResult.bInWater = true;
	OutResult.SurfaceHeightZ = SurfaceZ;
	OutResult.ImmersionDepth = FMath::Max(0.0f, SurfaceZ - static_cast<float>(InWorldLocation.Z));
	OutResult.ChannelCenterFactor = FMath::Clamp(1.0f - static_cast<float>(FMath::Sqrt(DistSq)), 0.0f, 1.0f);
	OutResult.FlowVelocity = DriftDir * BaseFlowSpeed;
	OutResult.WaterBody = const_cast<AHuntWaterBody*>(this);
	return true;
}

bool AHuntWaterBody::QueryRiver(const FVector& InWorldLocation, float InWorldTimeSeconds, FHuntWaterQueryResult& OutResult) const
{
	if (!WaterSpline || WaterSpline->GetNumberOfSplinePoints() < 2)
	{
		return false;
	}

	const float SplineLength = FMath::Max(1.0f, WaterSpline->GetSplineLength());
	const float InputKey = WaterSpline->FindInputKeyClosestToWorldLocation(InWorldLocation);
	const FVector ClosestWorldPos = WaterSpline->GetLocationAtSplineInputKey(InputKey, ESplineCoordinateSpace::World);
	const float DistanceAlongSpline = WaterSpline->GetDistanceAlongSplineAtSplineInputKey(InputKey);
	const float NormalizedT = FMath::Clamp(DistanceAlongSpline / SplineLength, 0.0f, 1.0f);
	const float LocalHalfWidth = FMath::Lerp(StartHalfWidth, EndHalfWidth, NormalizedT);

	const float Dist2D = static_cast<float>(FVector::Dist2D(InWorldLocation, ClosestWorldPos));
	if (Dist2D > LocalHalfWidth)
	{
		return false;
	}

	const float SurfaceZ = static_cast<float>(ClosestWorldPos.Z) + EvaluateWaveOffset(InWorldLocation, InWorldTimeSeconds);
	if (InWorldLocation.Z < SurfaceZ - RiverMaxDepth)
	{
		return false;
	}

	const FVector RawTangent = WaterSpline->GetDirectionAtSplineInputKey(InputKey, ESplineCoordinateSpace::World).GetSafeNormal();
	const FVector FlowDir2D = FVector(RawTangent.X, RawTangent.Y, 0.0).GetSafeNormal();
	const float DownhillSlope = FMath::Max(0.0f, static_cast<float>(-RawTangent.Z));
	const float NormalizedEdgeDist = FMath::Clamp(Dist2D / FMath::Max(1.0f, LocalHalfWidth), 0.0f, 1.0f);
	const float ParabolicFactor = FMath::Clamp(1.0f - BankSlowdownFactor * (NormalizedEdgeDist * NormalizedEdgeDist), 0.05f, 1.0f);
	const float FlowSpeed = BaseFlowSpeed * ParabolicFactor * (1.0f + DownhillSlope * SlopeFlowBoost);

	OutResult.bInWater = true;
	OutResult.SurfaceHeightZ = SurfaceZ;
	OutResult.ImmersionDepth = FMath::Max(0.0f, SurfaceZ - static_cast<float>(InWorldLocation.Z));
	OutResult.ChannelCenterFactor = 1.0f - NormalizedEdgeDist;
	OutResult.FlowVelocity = FlowDir2D * FlowSpeed;
	OutResult.WaterBody = const_cast<AHuntWaterBody*>(this);
	return true;
}
