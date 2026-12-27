// Copyright Epic Games, Inc. All Rights Reserved.

#include "Water/HuntWaterBody.h"
#include "Components/SceneComponent.h"
#include "Components/SplineComponent.h"
#include "Engine/World.h"
#include "Misc/FileHelper.h"

namespace
{
	// Little-endian record written by Tools/Montana/river_field.py. All units in cm and seconds.
	struct FRiverSample
	{
		uint32 Key;
		float Z;
		float Depth;
		int16 VX, VY;
	};
	static_assert(sizeof(FRiverSample) == 16);

	FRiverSample ReadRiverSample(const TArray<uint8>& Bytes, int32 Index)
	{
		FRiverSample S;
		FMemory::Memcpy(&S, Bytes.GetData() + Index * sizeof(S), sizeof(S));
		return S;
	}
}

#if WITH_EDITOR
bool AHuntWaterBody::ImportRiverGrid(const FString& Filename, int32 Resolution, double SpacingCm)
{
	TArray<uint8> Bytes;
	if (Resolution < 2 || Resolution > 32768 || !FMath::IsFinite(SpacingCm) || SpacingCm <= 0 ||
		!FFileHelper::LoadFileToArray(Bytes, *Filename) || Bytes.IsEmpty() || Bytes.Num() % sizeof(FRiverSample))
	{
		return false;
	}
	uint32 Previous = 0;
	const int32 Count = Bytes.Num() / sizeof(FRiverSample);
	for (int32 I = 0; I < Count; ++I)
	{
		const FRiverSample S = ReadRiverSample(Bytes, I);
		if ((I && S.Key <= Previous) || S.Key >= uint32(Resolution * Resolution) ||
			!FMath::IsFinite(S.Z) || !FMath::IsFinite(S.Depth))
		{
			return false;
		}
		Previous = S.Key;
	}
	Modify();
	RiverSamples = MoveTemp(Bytes);
	GridResolution = Resolution;
	GridSpacingCm = SpacingCm;
	WaterBodyType = EHuntWaterBodyType::RiverGrid;
	return true;
}
#endif

bool AHuntWaterBody::QueryRiverGrid(const FVector& Location, FHuntWaterQueryResult& Result) const
{
	if (GridSpacingCm <= 0 || GridResolution < 2 || RiverSamples.IsEmpty())
	{
		return false;
	}
	const FVector P = (Location - GetActorLocation()) / GridSpacingCm;
	const double X = P.X + (GridResolution - 1) * 0.5;
	const double Y = P.Y + (GridResolution - 1) * 0.5;
	if (X < 0 || Y < 0 || X >= GridResolution - 1 || Y >= GridResolution - 1)
	{
		return false;
	}

	// Match the NW-SE triangle diagonal used by Landscape and the rendered surface.
	const int32 I = FMath::FloorToInt(X), J = FMath::FloorToInt(Y);
	const double U = X - I, V = Y - J;
	const uint32 A = J * GridResolution + I;
	const uint32 Keys[] = { A, A + uint32(U >= V ? 1 : GridResolution), A + GridResolution + 1 };
	const double Weights[] = { 1 - FMath::Max(U, V), FMath::Abs(U - V), FMath::Min(U, V) };
	double Z = 0, Depth = 0;
	FVector Flow = FVector::ZeroVector;
	float Heights[3];
	const int32 Count = RiverSamples.Num() / sizeof(FRiverSample);
	for (int32 K = 0; K < 3; ++K)
	{
		int32 Lo = 0, Hi = Count;
		while (Lo < Hi)
		{
			const int32 Mid = (Lo + Hi) / 2;
			if (ReadRiverSample(RiverSamples, Mid).Key < Keys[K])
			{
				Lo = Mid + 1;
			}
			else
			{
				Hi = Mid;
			}
		}
		if (Lo == Count)
		{
			return false;
		}
		const FRiverSample S = ReadRiverSample(RiverSamples, Lo);
		if (S.Key != Keys[K])
		{
			return false;
		}
		Heights[K] = S.Z;
		Z += Weights[K] * S.Z;
		Depth += Weights[K] * S.Depth;
		Flow += Weights[K] * FVector(S.VX, S.VY, 0);
	}
	Z += GetActorLocation().Z;
	if (Depth <= 0 || Location.Z < Z - Depth - 5.0)
	{
		return false;
	}
	const double D1 = Heights[0] - Heights[1], D2 = Heights[1] - Heights[2];
	Result.SurfaceNormal = FVector(U >= V ? D1 : D2, U >= V ? D2 : D1, GridSpacingCm).GetSafeNormal();
	Result.bInWater = true;
	Result.SurfaceHeightZ = static_cast<float>(Z);
	Result.BedHeightZ = static_cast<float>(Z - Depth);
	Result.WaterColumnDepth = static_cast<float>(Depth);
	Result.ImmersionDepth = static_cast<float>(FMath::Max(0.0, Z - Location.Z));
	Result.ChannelCenterFactor = FMath::Min(Result.WaterColumnDepth / 55.0f, 1.f);
	Result.SurfaceFlowVelocity = Result.FlowVelocity = Flow;
	Result.WaterBody = const_cast<AHuntWaterBody*>(this);
	return true;
}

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

	if (WaterBodyType == EHuntWaterBodyType::RiverGrid)
	{
		return QueryRiverGrid(InWorldLocation, OutResult);
	}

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
