// Copyright Epic Games, Inc. All Rights Reserved.

#include "Water/HuntWaterSubsystem.h"
#include "BakedShallowWaterSimulationComponent.h"
#include "BasicShallowWaterSubsystem.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"
#include "Water/HuntRiverHydrologyProfile.h"
#include "Water/HuntWaterBody.h"
#include "WaterBodyComponent.h"
#include "WaterBodyManager.h"
#include "WaterBodyRiverComponent.h"
#include "WaterSplineComponent.h"
#include "WaterSubsystem.h"

#if WITH_EDITOR
#include "Engine/TextureRenderTarget2D.h"
#include "FFTOceanPatchSubsystem.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "RenderingThread.h"
#include "ShallowWaterRiverActor.h"
#include "UObject/UObjectIterator.h"
#include "WaterBodyActor.h"
#endif

namespace
{
	constexpr int32 MaxPendingDisturbers = 32;
	constexpr int32 LakeContourSampleCount = 64;

	bool IsPointInPolygon2D(const FVector2D& Point, const TArray<FVector2D>& Polygon)
	{
		const int32 NumPts = Polygon.Num();
		if (NumPts < 3)
		{
			return false;
		}

		bool bInside = false;
		for (int32 i = 0, j = NumPts - 1; i < NumPts; j = i++)
		{
			const FVector2D& Pi = Polygon[i];
			const FVector2D& Pj = Polygon[j];

			const bool bCrossesY = ((Pi.Y > Point.Y) != (Pj.Y > Point.Y));
			if (bCrossesY)
			{
				const double IntersectX = (Pj.X - Pi.X) * (Point.Y - Pi.Y) / (Pj.Y - Pi.Y) + Pi.X;
				if (Point.X < IntersectX)
				{
					bInside = !bInside;
				}
			}
		}
		return bInside;
	}

	float ComputeMinDistanceToPolygonEdges2D(const FVector2D& Point, const TArray<FVector2D>& Polygon)
	{
		const int32 NumPts = Polygon.Num();
		if (NumPts < 2)
		{
			return 0.0f;
		}

		double MinDistSq = TNumericLimits<double>::Max();
		for (int32 i = 0, j = NumPts - 1; i < NumPts; j = i++)
		{
			const FVector2D Closest = FMath::ClosestPointOnSegment2D(Point, Polygon[j], Polygon[i]);
			MinDistSq = FMath::Min(MinDistSq, FVector2D::DistSquared(Point, Closest));
		}
		return static_cast<float>(FMath::Sqrt(MinDistSq));
	}
}

void UHuntWaterSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	EnsureDefaultHydrologyProfile();

	if (UWorld* World = GetWorld())
	{
		ActorSpawnedDelegateHandle = World->AddOnActorSpawnedHandler(
			FOnActorSpawned::FDelegate::CreateUObject(this, &UHuntWaterSubsystem::HandleActorSpawned));

		if (FWaterBodyManager* WaterBodyManager = UWaterSubsystem::GetWaterBodyManager(World))
		{
			WaterBodyAddedDelegateHandle = WaterBodyManager->OnWaterBodyAdded.AddUObject(
				this, &UHuntWaterSubsystem::HandleWaterBodyAdded);
		}
#if WITH_EDITOR
		if (World->WorldType == EWorldType::Editor)
		{
			WorldCleanupDelegateHandle = FWorldDelegates::OnWorldCleanup.AddUObject(
				this, &UHuntWaterSubsystem::HandleWorldCleanup);
		}
#endif
	}
}

void UHuntWaterSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	if (!WaterBodyAddedDelegateHandle.IsValid())
	{
		if (FWaterBodyManager* WaterBodyManager = UWaterSubsystem::GetWaterBodyManager(&InWorld))
		{
			WaterBodyAddedDelegateHandle = WaterBodyManager->OnWaterBodyAdded.AddUObject(
				this, &UHuntWaterSubsystem::HandleWaterBodyAdded);
		}
	}
	RefreshWaterSources();
}

void UHuntWaterSubsystem::Deinitialize()
{
	if (UWorld* World = GetWorld())
	{
		if (ActorSpawnedDelegateHandle.IsValid())
		{
			World->RemoveOnActorSpawnedHandler(ActorSpawnedDelegateHandle);
			ActorSpawnedDelegateHandle.Reset();
		}

		if (WaterBodyAddedDelegateHandle.IsValid())
		{
			if (FWaterBodyManager* WaterBodyManager = UWaterSubsystem::GetWaterBodyManager(World))
			{
				WaterBodyManager->OnWaterBodyAdded.Remove(WaterBodyAddedDelegateHandle);
			}
			WaterBodyAddedDelegateHandle.Reset();
		}
	}

#if WITH_EDITOR
	if (WorldCleanupDelegateHandle.IsValid())
	{
		FWorldDelegates::OnWorldCleanup.Remove(WorldCleanupDelegateHandle);
		WorldCleanupDelegateHandle.Reset();
	}
#endif

	CachedBakedSimDomains.Reset();
	CachedLakeContours.Reset();
	RegisteredWaterBodies.Reset();
	RiverImpactMPC = nullptr;
	NextRiverImpact = 0;
	PendingDisturbers.Reset();

	Super::Deinitialize();
}

void UHuntWaterSubsystem::HandleActorSpawned(AActor* InActor)
{
	if (!InActor)
	{
		return;
	}

	TInlineComponentArray<UBakedShallowWaterSimulationComponent*> BakedComponents(InActor);
	for (UBakedShallowWaterSimulationComponent* Comp : BakedComponents)
	{
		CacheBakedComponent(Comp);
	}
}

void UHuntWaterSubsystem::HandleWaterBodyAdded(UWaterBodyComponent* InWaterBodyComponent)
{
	if (InWaterBodyComponent)
	{
		CacheBakedComponent(InWaterBodyComponent->GetBakedShallowWaterSimulation());
	}
}

#if WITH_EDITOR
void UHuntWaterSubsystem::HandleWorldCleanup(UWorld* InWorld, bool bSessionEnded, bool bCleanupResources)
{
	UWorld* EditorWorld = GetWorld();
	if (!EditorWorld || EditorWorld->WorldType != EWorldType::Editor || !InWorld || InWorld == EditorWorld || !InWorld->IsPlayInEditor())
	{
		return;
	}

	// Guard against UE 5.9 WaterAdvanced PIE teardown crash (UE-23902):
	// PIE's UpdateRenderState binds PIE's transient OceanNormalRT to NormalDetailTex on transient MIDs.
	// Clear/rebind all MIDs holding PIE's OceanNormalRT and flush rendering commands BEFORE GC frees it.
	UTextureRenderTarget2D* EditorNormalRT = nullptr;
	if (UFFTOceanPatchSubsystem* OceanSubsystem = EditorWorld->GetSubsystem<UFFTOceanPatchSubsystem>())
	{
		EditorNormalRT = OceanSubsystem->GetOceanNormalRT(EditorWorld);
	}

	static const FName NormalDetailParamName(TEXT("NormalDetailTex"));
	const FHashedMaterialParameterInfo NormalDetailParam(NormalDetailParamName);
	int32 ReboundCount = 0;

	for (TObjectIterator<UMaterialInstanceDynamic> It; It; ++It)
	{
		UMaterialInstanceDynamic* MID = *It;
		if (!IsValid(MID))
		{
			continue;
		}

		UTexture* CurrentTex = nullptr;
		if (MID->GetTextureParameterValue(NormalDetailParam, CurrentTex, /*bOveriddenOnly=*/ true) && CurrentTex)
		{
			const bool bStaleOrPIE = !IsValid(CurrentTex)
				|| CurrentTex->IsIn(InWorld)
				|| CurrentTex->GetTypedOuter<UWorld>() == InWorld;
			if (bStaleOrPIE)
			{
				const bool bMIDInPIE = MID->IsIn(InWorld) || MID->GetTypedOuter<UWorld>() == InWorld;
				MID->SetTextureParameterValue(NormalDetailParamName, bMIDInPIE ? nullptr : EditorNormalRT);
				++ReboundCount;
			}
		}
	}

	for (TActorIterator<AShallowWaterRiver> It(EditorWorld); It; ++It)
	{
		if (UShallowWaterRiverComponent* RiverComp = It->FindComponentByClass<UShallowWaterRiverComponent>())
		{
			if (RiverComp->RenderState == EShallowWaterRenderState::WaterComponentWithBakedSim
				|| RiverComp->RenderState == EShallowWaterRenderState::BakedSim)
			{
				RiverComp->UpdateRenderState();
			}
		}
	}

	FlushRenderingCommands();

	UE_LOG(LogTemp, Log, TEXT("HuntWaterSubsystem: Rebound %d NormalDetailTex MID(s) on PIE world cleanup"), ReboundCount);
}
#endif

void UHuntWaterSubsystem::CacheBakedComponent(UBakedShallowWaterSimulationComponent* InBakedComponent)
{
	if (!InBakedComponent || !InBakedComponent->BakedSimulationData || !InBakedComponent->BakedSimulationData->HasValidData())
	{
		return;
	}

	const UShallowWaterSimulationDataBase* SimData = InBakedComponent->BakedSimulationData;
	const FVector2D HalfSize = SimData->Size * 0.5;
	const FVector2D CenterXY(SimData->Position.X, SimData->Position.Y);
	const FBox2D DomainBounds(CenterXY - HalfSize, CenterXY + HalfSize);
	const float CellX = SimData->NumCells.X > 0 ? static_cast<float>(SimData->Size.X / SimData->NumCells.X) : 50.0f;
	const float CellY = SimData->NumCells.Y > 0 ? static_cast<float>(SimData->Size.Y / SimData->NumCells.Y) : 50.0f;

	for (FCachedBakedSimDomain& Existing : CachedBakedSimDomains)
	{
		if (Existing.Component.Get() == InBakedComponent)
		{
			Existing.WorldBoundsXY = DomainBounds;
			Existing.ApproxCellSizeCm = FMath::Max(10.0f, FMath::Max(CellX, CellY));
			return;
		}
	}

	FCachedBakedSimDomain Entry;
	Entry.Component = InBakedComponent;
	Entry.WorldBoundsXY = DomainBounds;
	Entry.ApproxCellSizeCm = FMath::Max(10.0f, FMath::Max(CellX, CellY));
	CachedBakedSimDomains.Add(Entry);
}

void UHuntWaterSubsystem::EnsureDefaultHydrologyProfile() const
{
	if (!HydrologyProfile)
	{
		HydrologyProfile = NewObject<UHuntRiverHydrologyProfile>(const_cast<UHuntWaterSubsystem*>(this));
	}
}

void UHuntWaterSubsystem::RegisterWaterBody(AHuntWaterBody* InWaterBody)
{
	if (!InWaterBody)
	{
		return;
	}

	RegisteredWaterBodies.RemoveAll([](const TWeakObjectPtr<AHuntWaterBody>& InEntry)
	{
		return !InEntry.IsValid();
	});

	RegisteredWaterBodies.AddUnique(InWaterBody);
	if (!RiverImpactMPC && InWaterBody->GetWaterBodyType() == EHuntWaterBodyType::RiverGrid
		&& InWaterBody->GetNetMode() != NM_DedicatedServer)
	{
		RiverImpactMPC = LoadObject<UMaterialParameterCollection>(nullptr,
			TEXT("/Game/Environment/Materials/MPC_HuntWater.MPC_HuntWater"));
	}
}

void UHuntWaterSubsystem::UnregisterWaterBody(AHuntWaterBody* InWaterBody)
{
	RegisteredWaterBodies.RemoveAll([InWaterBody](const TWeakObjectPtr<AHuntWaterBody>& InEntry)
	{
		return !InEntry.IsValid() || InEntry.Get() == InWaterBody;
	});
}

void UHuntWaterSubsystem::RegisterBakedShallowWaterComponent(UBakedShallowWaterSimulationComponent* InBakedComponent)
{
	CachedBakedSimDomains.RemoveAll([](const FCachedBakedSimDomain& Entry)
	{
		return !Entry.Component.IsValid();
	});
	CacheBakedComponent(InBakedComponent);
}

void UHuntWaterSubsystem::RefreshWaterSources()
{
	CachedBakedSimDomains.Reset();
	CachedLakeContours.Reset();

	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	// Discover baked shallow-water domains attached to official UE Water bodies (World Partition safe).
	if (FWaterBodyManager* WaterBodyManager = UWaterSubsystem::GetWaterBodyManager(World))
	{
		WaterBodyManager->ForEachWaterBodyComponent([this](UWaterBodyComponent* WaterBodyComp) -> bool
		{
			if (WaterBodyComp)
			{
				CacheBakedComponent(WaterBodyComp->GetBakedShallowWaterSimulation());
			}
			return true;
		});
	}

	// Also discover any standalone UBakedShallowWaterSimulationComponent actor components.
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		if (AActor* Actor = *It)
		{
			TInlineComponentArray<UBakedShallowWaterSimulationComponent*> BakedComponents(Actor);
			for (UBakedShallowWaterSimulationComponent* Comp : BakedComponents)
			{
				CacheBakedComponent(Comp);
			}
		}
	}
}

void UHuntWaterSubsystem::SetHydrologyProfile(UHuntRiverHydrologyProfile* InProfile)
{
	HydrologyProfile = InProfile;
	EnsureDefaultHydrologyProfile();
}

UHuntRiverHydrologyProfile* UHuntWaterSubsystem::GetHydrologyProfile() const
{
	EnsureDefaultHydrologyProfile();
	return HydrologyProfile;
}

bool UHuntWaterSubsystem::QueryFlowFieldAtLocation(const FVector& InWorldLocation, FHuntWaterQueryResult& OutResult) const
{
	OutResult = FHuntWaterQueryResult();

	const UWorld* World = GetWorld();
	if (!World)
	{
		return false;
	}

	const UHuntRiverHydrologyProfile* Profile = GetHydrologyProfile();
	if (!Profile)
	{
		return false;
	}

	FHuntWaterQueryResult BakedResult;
	float BakedEdgeWeight = 0.0f;
	const bool bHasBaked = SampleBakedDomains(InWorldLocation, *Profile, BakedResult, BakedEdgeWeight);

	if (bHasBaked && BakedEdgeWeight >= 1.0f - KINDA_SMALL_NUMBER)
	{
		OutResult = BakedResult;
		FinalizeDerivedMetrics(InWorldLocation, *Profile, OutResult);
		return true;
	}

	FHuntWaterQueryResult OfficialResult;
	const bool bHasOfficial = SampleOfficialWaterBodies(InWorldLocation, *Profile, OfficialResult);

	if (bHasBaked && bHasOfficial)
	{
		// Smoothly stitch adjacent baked shallow-water domains into official water body splines on large maps.
		OutResult = (BakedEdgeWeight >= 0.5f) ? BakedResult : OfficialResult;
		OutResult.SurfaceHeightZ = FMath::Lerp(OfficialResult.SurfaceHeightZ, BakedResult.SurfaceHeightZ, BakedEdgeWeight);
		OutResult.WaterColumnDepth = FMath::Lerp(OfficialResult.WaterColumnDepth, BakedResult.WaterColumnDepth, BakedEdgeWeight);
		OutResult.SurfaceFlowVelocity = FMath::Lerp(OfficialResult.SurfaceFlowVelocity, BakedResult.SurfaceFlowVelocity, BakedEdgeWeight);
		OutResult.SurfaceNormal = FMath::Lerp(OfficialResult.SurfaceNormal, BakedResult.SurfaceNormal, BakedEdgeWeight).GetSafeNormal();
		OutResult.EddyFactor = FMath::Lerp(OfficialResult.EddyFactor, BakedResult.EddyFactor, BakedEdgeWeight);
		OutResult.ChannelCenterFactor = FMath::Lerp(OfficialResult.ChannelCenterFactor, BakedResult.ChannelCenterFactor, BakedEdgeWeight);
		OutResult.bFromBakedShallowWater = (BakedEdgeWeight > 0.0f);
		OutResult.OfficialWaterBody = OfficialResult.OfficialWaterBody;
		FinalizeDerivedMetrics(InWorldLocation, *Profile, OutResult);
		return true;
	}

	if (bHasBaked)
	{
		OutResult = BakedResult;
		FinalizeDerivedMetrics(InWorldLocation, *Profile, OutResult);
		return true;
	}

	if (bHasOfficial)
	{
		OutResult = OfficialResult;
		FinalizeDerivedMetrics(InWorldLocation, *Profile, OutResult);
		return true;
	}

	if (SampleLegacyWaterBodies(InWorldLocation, OutResult))
	{
		OutResult.SurfaceFlowVelocity = OutResult.FlowVelocity;
		OutResult.WaterColumnDepth = FMath::Max(OutResult.ImmersionDepth, OutResult.WaterColumnDepth);
		FinalizeDerivedMetrics(InWorldLocation, *Profile, OutResult);
		return true;
	}

	return false;
}

bool UHuntWaterSubsystem::QueryWaterAtLocation(const FVector& InWorldLocation, FHuntWaterQueryResult& OutResult) const
{
	return QueryFlowFieldAtLocation(InWorldLocation, OutResult);
}

bool UHuntWaterSubsystem::SampleBakedDomains(
	const FVector& InWorldLocation,
	const UHuntRiverHydrologyProfile& InProfile,
	FHuntWaterQueryResult& OutResult,
	float& OutEdgeWeight) const
{
	OutEdgeWeight = 0.0f;
	const FVector2D QueryXY(InWorldLocation.X, InWorldLocation.Y);
	const float BlendWidth = FMath::Max(10.0f, InProfile.BakedDomainEdgeBlendCm);

	bool bFoundAny = false;
	float BestSurfaceZ = -FLT_MAX;
	float BestWeight = 0.0f;

	for (int32 Index = CachedBakedSimDomains.Num() - 1; Index >= 0; --Index)
	{
		const FCachedBakedSimDomain& Entry = CachedBakedSimDomains[Index];
		const UBakedShallowWaterSimulationComponent* BakedComp = Entry.Component.Get();
		if (!BakedComp || !BakedComp->BakedSimulationData || !BakedComp->BakedSimulationData->HasValidData())
		{
			CachedBakedSimDomains.RemoveAtSwap(Index);
			continue;
		}

		if (!Entry.WorldBoundsXY.IsInside(QueryXY))
		{
			continue;
		}

		const UShallowWaterSimulationDataBase* SimData = BakedComp->BakedSimulationData;
		FVector SampleVelocity = FVector::ZeroVector;
		float SampleSurfaceZ = 0.0f;
		float SampleDepth = 0.0f;
		SimData->SampleShallowWaterSimulationAtPosition(InWorldLocation, SampleVelocity, SampleSurfaceZ, SampleDepth);

		if (SampleDepth <= InProfile.MinValidWaterDepthCm)
		{
			continue;
		}

		const double DistMinX = QueryXY.X - Entry.WorldBoundsXY.Min.X;
		const double DistMaxX = Entry.WorldBoundsXY.Max.X - QueryXY.X;
		const double DistMinY = QueryXY.Y - Entry.WorldBoundsXY.Min.Y;
		const double DistMaxY = Entry.WorldBoundsXY.Max.Y - QueryXY.Y;
		const double MinEdgeDist = FMath::Min(FMath::Min(DistMinX, DistMaxX), FMath::Min(DistMinY, DistMaxY));
		const float EdgeWeight = FMath::Clamp(static_cast<float>(MinEdgeDist) / BlendWidth, 0.0f, 1.0f);

		const bool bHigherSurface = SampleSurfaceZ > BestSurfaceZ + 1.0f;
		const bool bTiedBetterWeight = FMath::IsNearlyEqual(SampleSurfaceZ, BestSurfaceZ, 1.0f) && (EdgeWeight > BestWeight);
		if (!bFoundAny || bHigherSurface || bTiedBetterWeight)
		{
			bFoundAny = true;
			BestSurfaceZ = SampleSurfaceZ;
			BestWeight = EdgeWeight;

			OutResult = FHuntWaterQueryResult();
			OutResult.bInWater = true;
			OutResult.bFromBakedShallowWater = true;
			OutResult.SurfaceHeightZ = SampleSurfaceZ;
			OutResult.WaterColumnDepth = SampleDepth;
			OutResult.SurfaceFlowVelocity = FVector(SampleVelocity.X, SampleVelocity.Y, 0.0);
			OutResult.SurfaceNormal = SimData->ComputeShallowWaterSimulationNormalAtPosition(InWorldLocation).GetSafeNormal();
			if (OutResult.SurfaceNormal.Z < 0.0f)
			{
				OutResult.SurfaceNormal = -OutResult.SurfaceNormal;
			}

			// Estimate 2D vorticity/curl (1/s) from neighboring grid samples to detect reverse eddies behind rocks and bends.
			const double Step = static_cast<double>(FMath::Max(40.0f, Entry.ApproxCellSizeCm));
			FVector VelPX = FVector::ZeroVector;
			FVector VelNX = FVector::ZeroVector;
			FVector VelPY = FVector::ZeroVector;
			FVector VelNY = FVector::ZeroVector;
			float DummyH = 0.0f;
			float DummyD = 0.0f;

			SimData->SampleShallowWaterSimulationAtPosition(InWorldLocation + FVector(Step, 0.0, 0.0), VelPX, DummyH, DummyD);
			SimData->SampleShallowWaterSimulationAtPosition(InWorldLocation - FVector(Step, 0.0, 0.0), VelNX, DummyH, DummyD);
			SimData->SampleShallowWaterSimulationAtPosition(InWorldLocation + FVector(0.0, Step, 0.0), VelPY, DummyH, DummyD);
			SimData->SampleShallowWaterSimulationAtPosition(InWorldLocation - FVector(0.0, Step, 0.0), VelNY, DummyH, DummyD);

			const double Curl = ((VelPY.X - VelNY.X) * -1.0 + (VelPX.Y - VelNX.Y)) / (2.0 * Step);
			OutResult.EddyFactor = FMath::Clamp(static_cast<float>(FMath::Abs(Curl)) / FMath::Max(0.1f, InProfile.EddyCurlReference), 0.0f, 1.0f);
			OutResult.ChannelCenterFactor = FMath::Clamp(SampleDepth / 120.0f, 0.15f, 1.0f);
		}
	}

	OutEdgeWeight = BestWeight;
	return bFoundAny;
}

bool UHuntWaterSubsystem::SampleOfficialWaterBodies(
	const FVector& InWorldLocation,
	const UHuntRiverHydrologyProfile& InProfile,
	FHuntWaterQueryResult& OutResult) const
{
	const UWorld* World = GetWorld();
	if (!World)
	{
		return false;
	}

	FWaterBodyManager* WaterBodyManager = UWaterSubsystem::GetWaterBodyManager(World);
	if (!WaterBodyManager)
	{
		return false;
	}

	const EWaterBodyQueryFlags QueryFlags =
		EWaterBodyQueryFlags::ComputeLocation |
		EWaterBodyQueryFlags::ComputeNormal |
		EWaterBodyQueryFlags::ComputeVelocity |
		EWaterBodyQueryFlags::ComputeDepth |
		EWaterBodyQueryFlags::ComputeImmersionDepth;

	bool bFoundAny = false;
	float BestSurfaceZ = -FLT_MAX;
	float BestSpeedSq = -1.0f;

	WaterBodyManager->ForEachWaterBodyComponent([&](UWaterBodyComponent* WaterBodyComp) -> bool
	{
		if (!WaterBodyComp || !WaterBodyComp->IsRegistered())
		{
			return true;
		}

		// Fast XY bounds reject before spline/grid evaluation for large-map performance.
		const FBox CompBox = WaterBodyComp->Bounds.GetBox().ExpandBy(FVector(50.0, 50.0, 2000.0));
		if (InWorldLocation.X < CompBox.Min.X || InWorldLocation.X > CompBox.Max.X ||
			InWorldLocation.Y < CompBox.Min.Y || InWorldLocation.Y > CompBox.Max.Y)
		{
			return true;
		}

		const TValueOrError<FWaterBodyQueryResult, EWaterBodyQueryError> MaybeQuery =
			WaterBodyComp->TryQueryWaterInfoClosestToWorldLocation(InWorldLocation, QueryFlags);
		if (!MaybeQuery.HasValue())
		{
			return true;
		}

		const FWaterBodyQueryResult& Query = MaybeQuery.GetValue();
		if (Query.IsInExclusionVolume())
		{
			return true;
		}

		float ColumnDepth = Query.GetWaterSurfaceDepth();
		float CenterFactor = 1.0f;
		FVector SurfaceVel = Query.GetVelocity();
		bool bFromBaked = WaterBodyComp->UseBakedSimulationForQueriesAndPhysics();

		if (bFromBaked)
		{
			if (ColumnDepth <= InProfile.MinValidWaterDepthCm)
			{
				return true;
			}
			CenterFactor = FMath::Clamp(ColumnDepth / 120.0f, 0.15f, 1.0f);
		}
		else if (const UWaterBodyRiverComponent* RiverComp = Cast<UWaterBodyRiverComponent>(WaterBodyComp))
		{
			const UWaterSplineComponent* SplineComp = RiverComp->GetWaterSpline();
			if (!SplineComp)
			{
				return true;
			}

			const float SplineKey = Query.GetSplineInputKey().IsSet()
				? Query.GetSplineInputKey().GetValue()
				: RiverComp->FindInputKeyClosestToWorldLocation(InWorldLocation);
			const FVector ClosestSplinePos = SplineComp->GetLocationAtSplineInputKey(SplineKey, ESplineCoordinateSpace::World);
			const float Dist2D = static_cast<float>(FVector::Dist2D(InWorldLocation, ClosestSplinePos));
			const float HalfWidth = RiverComp->GetRiverWidthAtSplineInputKey(SplineKey) * 0.5f;

			if (HalfWidth <= KINDA_SMALL_NUMBER || Dist2D > HalfWidth)
			{
				return true;
			}

			CenterFactor = FMath::Clamp(1.0f - Dist2D / FMath::Max(HalfWidth, 1.0f), 0.0f, 1.0f);
			const float LateralScale = FMath::Lerp(1.0f - InProfile.BankSlowdownFactor, 1.0f, FMath::Sqrt(CenterFactor));
			SurfaceVel *= LateralScale;
			if (ColumnDepth <= InProfile.MinValidWaterDepthCm)
			{
				const float SplineDepth = RiverComp->GetRiverDepthAtSplineInputKey(SplineKey);
				ColumnDepth = FMath::Max(ColumnDepth, SplineDepth * FMath::Sqrt(CenterFactor));
			}
		}
		else if (WaterBodyComp->GetWaterBodyType() == EWaterBodyType::Lake)
		{
			float DistToEdge = 0.0f;
			if (!IsPointInsideLakeContour(WaterBodyComp, InWorldLocation, DistToEdge))
			{
				return true;
			}

			CenterFactor = FMath::Clamp(DistToEdge / 300.0f, 0.15f, 1.0f);
			if (ColumnDepth <= InProfile.MinValidWaterDepthCm)
			{
				ColumnDepth = FMath::Max(ColumnDepth, WaterBodyComp->GetChannelDepth() * CenterFactor);
			}
		}

		if (ColumnDepth <= InProfile.MinValidWaterDepthCm)
		{
			return true;
		}

		const float SurfaceZ = static_cast<float>(Query.GetWaterSurfaceLocation().Z);
		const float SpeedSq = static_cast<float>(SurfaceVel.SizeSquared());
		const bool bHigherSurface = SurfaceZ > BestSurfaceZ + 1.0f;
		const bool bTiedFaster = FMath::IsNearlyEqual(SurfaceZ, BestSurfaceZ, 1.0f) && (SpeedSq > BestSpeedSq);

		if (!bFoundAny || bHigherSurface || bTiedFaster)
		{
			bFoundAny = true;
			BestSurfaceZ = SurfaceZ;
			BestSpeedSq = SpeedSq;

			OutResult = FHuntWaterQueryResult();
			OutResult.bInWater = true;
			OutResult.bFromBakedShallowWater = bFromBaked;
			OutResult.SurfaceHeightZ = SurfaceZ;
			OutResult.WaterColumnDepth = ColumnDepth;
			OutResult.SurfaceNormal = Query.GetWaterSurfaceNormal().GetSafeNormal();
			OutResult.SurfaceFlowVelocity = FVector(SurfaceVel.X, SurfaceVel.Y, 0.0);
			OutResult.ChannelCenterFactor = CenterFactor;
			OutResult.OfficialWaterBody = WaterBodyComp;
		}

		return true;
	});

	return bFoundAny;
}

bool UHuntWaterSubsystem::IsPointInsideLakeContour(
	const UWaterBodyComponent* InWaterBodyComp,
	const FVector& InWorldLocation,
	float& OutDistToEdge) const
{
	OutDistToEdge = 0.0f;
	if (!InWaterBodyComp)
	{
		return false;
	}

	const UWaterSplineComponent* SplineComp = InWaterBodyComp->GetWaterSpline();
	if (!SplineComp)
	{
		return false;
	}

	const int32 NumPts = SplineComp->GetNumberOfSplinePoints();
	const float SplineLen = SplineComp->GetSplineLength();
	if (NumPts < 3 || SplineLen <= KINDA_SMALL_NUMBER)
	{
		return false;
	}

	FCachedLakeContour& Contour = CachedLakeContours.FindOrAdd(InWaterBodyComp);
	if (Contour.PointsXY.Num() == 0 ||
		Contour.CachedSplinePointCount != NumPts ||
		!FMath::IsNearlyEqual(Contour.CachedSplineLength, SplineLen, 1.0f))
	{
		Contour.PointsXY.Reset(LakeContourSampleCount);
		Contour.BoundsXY = FBox2D(ForceInit);
		Contour.CachedSplinePointCount = NumPts;
		Contour.CachedSplineLength = SplineLen;

		for (int32 i = 0; i < LakeContourSampleCount; ++i)
		{
			const float Dist = (static_cast<float>(i) / static_cast<float>(LakeContourSampleCount)) * SplineLen;
			const FVector WorldPt = SplineComp->GetLocationAtDistanceAlongSpline(Dist, ESplineCoordinateSpace::World);
			const FVector2D Pt2D(WorldPt.X, WorldPt.Y);
			Contour.PointsXY.Add(Pt2D);
			Contour.BoundsXY += Pt2D;
		}
	}

	const FVector2D QueryXY(InWorldLocation.X, InWorldLocation.Y);
	if (!Contour.BoundsXY.IsInside(QueryXY))
	{
		return false;
	}

	if (!IsPointInPolygon2D(QueryXY, Contour.PointsXY))
	{
		return false;
	}

	OutDistToEdge = ComputeMinDistanceToPolygonEdges2D(QueryXY, Contour.PointsXY);
	return true;
}

bool UHuntWaterSubsystem::SampleLegacyWaterBodies(const FVector& InWorldLocation, FHuntWaterQueryResult& OutResult) const
{
	const UWorld* World = GetWorld();
	if (!World)
	{
		return false;
	}

	const float WorldTimeSeconds = static_cast<float>(World->GetTimeSeconds());
	bool bFoundAny = false;
	float BestSurfaceZ = -FLT_MAX;
	float BestFlowSpeedSq = -1.0f;

	for (int32 Index = RegisteredWaterBodies.Num() - 1; Index >= 0; --Index)
	{
		const AHuntWaterBody* Body = RegisteredWaterBodies[Index].Get();
		if (!Body)
		{
			RegisteredWaterBodies.RemoveAtSwap(Index);
			continue;
		}

		FHuntWaterQueryResult Candidate;
		if (!Body->QueryWaterAtLocation(InWorldLocation, WorldTimeSeconds, Candidate))
		{
			continue;
		}

		const float CandidateFlowSpeedSq = static_cast<float>(Candidate.FlowVelocity.SizeSquared());
		const bool bHigherSurface = Candidate.SurfaceHeightZ > BestSurfaceZ + 1.0f;
		const bool bTiedWithFasterFlow =
			FMath::IsNearlyEqual(Candidate.SurfaceHeightZ, BestSurfaceZ, 1.0f) && (CandidateFlowSpeedSq > BestFlowSpeedSq);

		if (!bFoundAny || bHigherSurface || bTiedWithFasterFlow)
		{
			bFoundAny = true;
			BestSurfaceZ = Candidate.SurfaceHeightZ;
			BestFlowSpeedSq = CandidateFlowSpeedSq;
			OutResult = Candidate;
		}
	}

	return bFoundAny;
}

void UHuntWaterSubsystem::FinalizeDerivedMetrics(
	const FVector& InWorldLocation,
	const UHuntRiverHydrologyProfile& InProfile,
	FHuntWaterQueryResult& InOutResult) const
{
	InOutResult.WaterColumnDepth = FMath::Max(0.0f, InOutResult.WaterColumnDepth);
	InOutResult.BedHeightZ = InOutResult.SurfaceHeightZ - InOutResult.WaterColumnDepth;
	InOutResult.ImmersionDepth = FMath::Max(0.0f, InOutResult.SurfaceHeightZ - static_cast<float>(InWorldLocation.Z));

	// Vertical velocity profile: fastest at surface thalweg, slower near the riverbed.
	const float HeightAboveBed = static_cast<float>(InWorldLocation.Z) - InOutResult.BedHeightZ;
	const float RelHeightAboveBed = InOutResult.WaterColumnDepth > 1.0f
		? FMath::Clamp(HeightAboveBed / InOutResult.WaterColumnDepth, 0.0f, 1.0f)
		: 1.0f;

	const float VerticalScale = InProfile.EvaluateVerticalVelocityScale(RelHeightAboveBed);
	InOutResult.FlowVelocity = InOutResult.SurfaceFlowVelocity * VerticalScale;
	InOutResult.FlowSpeedMetersPerSec = static_cast<float>(InOutResult.FlowVelocity.Size()) * 0.01f;

	const float SurfaceSpeedCmPerSec = static_cast<float>(InOutResult.SurfaceFlowVelocity.Size());
	InOutResult.RiffleFactor = InProfile.EvaluateRiffleFactor(SurfaceSpeedCmPerSec, InOutResult.WaterColumnDepth);

	const float SpeedFoam = FMath::Clamp(
		(SurfaceSpeedCmPerSec - InProfile.FoamSpeedThresholdCmPerSec) /
		FMath::Max(20.0f, InProfile.RiffleSpeedMaxCmPerSec - InProfile.FoamSpeedThresholdCmPerSec),
		0.0f,
		1.0f);
	InOutResult.Turbulence = FMath::Clamp(FMath::Max(SpeedFoam, InOutResult.EddyFactor * 0.85f), 0.0f, 1.0f);
	InOutResult.AmbientNoiseLevel = InProfile.EvaluateAmbientNoise(SurfaceSpeedCmPerSec, InOutResult.RiffleFactor, InOutResult.Turbulence);
	InOutResult.TrackWashoutRate = InProfile.EvaluateTrackWashoutRate(InOutResult.WaterColumnDepth, SurfaceSpeedCmPerSec);
}

void UHuntWaterSubsystem::RegisterWaterImpact(
	const FVector& InWorldLocation,
	const FVector& InImpactVelocity,
	float InImpactRadius)
{
	if (InImpactRadius <= KINDA_SMALL_NUMBER)
	{
		return;
	}

	UWorld* World = GetWorld();
	if (World)
	{
		if (UBasicShallowWaterSubsystem* SWSub = World->GetSubsystem<UBasicShallowWaterSubsystem>())
		{
			if (SWSub->IsShallowWaterInitialized())
			{
				SWSub->RegisterImpact(InWorldLocation, InImpactVelocity, InImpactRadius);
			}
		}
	}

	FHuntWaterDisturber Disturber;
	Disturber.WorldLocation = InWorldLocation;
	Disturber.Radius = InImpactRadius;
	Disturber.Strength = -FMath::Clamp(static_cast<float>(InImpactVelocity.Size()) / 250.0f, 0.15f, 1.0f);
	SubmitWaterDisturber(Disturber);

	// Distant animals must not evict a nearby footstep. Leave the simulation queue untouched.
	const APlayerController* PC = RiverImpactMPC && World ? World->GetFirstPlayerController() : nullptr;
	const APawn* Observer = PC ? PC->GetPawn() : nullptr;
	if (!Observer || FVector::DistSquared(Observer->GetActorLocation(), InWorldLocation) > FMath::Square(4000.0))
	{
		return;
	}
	if (UMaterialParameterCollectionInstance* Instance = World->GetParameterCollectionInstance(RiverImpactMPC))
	{
		static const FName Slots[] = { TEXT("RiverImpact0"), TEXT("RiverImpact1"), TEXT("RiverImpact2"), TEXT("RiverImpact3") };
		const float Energy = FMath::Clamp(-Disturber.Strength * InImpactRadius / 45.0f, 0.0f, 1.0f);
		Instance->SetVectorParameterValue(Slots[NextRiverImpact], FLinearColor(
			static_cast<float>(InWorldLocation.X), static_cast<float>(InWorldLocation.Y),
			static_cast<float>(World->GetTimeSeconds()), Energy));
		NextRiverImpact = (NextRiverImpact + 1) % UE_ARRAY_COUNT(Slots);
	}
}

float UHuntWaterSubsystem::GetRiverAmbientNoiseAtLocation(const FVector& InWorldLocation) const
{
	FHuntWaterQueryResult Query;
	return QueryFlowFieldAtLocation(InWorldLocation, Query) ? Query.AmbientNoiseLevel : 0.0f;
}

float UHuntWaterSubsystem::GetTrackWashoutRateAtLocation(const FVector& InWorldLocation) const
{
	FHuntWaterQueryResult Query;
	return QueryFlowFieldAtLocation(InWorldLocation, Query) ? Query.TrackWashoutRate : 0.0f;
}

void UHuntWaterSubsystem::SubmitWaterDisturber(const FHuntWaterDisturber& InDisturber)
{
	if (InDisturber.Radius <= KINDA_SMALL_NUMBER || FMath::IsNearlyZero(InDisturber.Strength))
	{
		return;
	}

	if (PendingDisturbers.Num() >= MaxPendingDisturbers)
	{
		return;
	}

	PendingDisturbers.Add(InDisturber);
}

void UHuntWaterSubsystem::ConsumeFrameDisturbers(TArray<FHuntWaterDisturber>& OutDisturbers)
{
	OutDisturbers = MoveTemp(PendingDisturbers);
	PendingDisturbers.Reset();
}

int32 UHuntWaterSubsystem::GetRegisteredWaterBodyCount() const
{
	int32 Count = 0;
	for (const TWeakObjectPtr<AHuntWaterBody>& Entry : RegisteredWaterBodies)
	{
		if (Entry.IsValid())
		{
			++Count;
		}
	}
	return Count;
}

int32 UHuntWaterSubsystem::GetBakedDomainCount() const
{
	int32 Count = 0;
	for (const FCachedBakedSimDomain& Entry : CachedBakedSimDomains)
	{
		if (Entry.Component.IsValid())
		{
			++Count;
		}
	}
	return Count;
}

#if WITH_EDITOR
bool UHuntWaterSubsystem::ResetAndSimulateShallowWaterRiver(AShallowWaterRiver* InRiverActor)
{
	UShallowWaterRiverComponent* Comp = InRiverActor ? InRiverActor->FindComponentByClass<UShallowWaterRiverComponent>() : nullptr;
	if (!Comp)
	{
		return false;
	}

	Comp->RenderState = EShallowWaterRenderState::LiveSim;
	Comp->UpdateRenderState();
	Comp->Rebuild();
	Comp->ReregisterComponent();
	return true;
}

bool UHuntWaterSubsystem::BakeShallowWaterRiver(AShallowWaterRiver* InRiverActor)
{
	UShallowWaterRiverComponent* Comp = InRiverActor ? InRiverActor->FindComponentByClass<UShallowWaterRiverComponent>() : nullptr;
	if (!Comp)
	{
		return false;
	}

	Comp->Bake();
	Comp->RenderState = EShallowWaterRenderState::WaterComponentWithBakedSim;
	Comp->UpdateRenderState();

	FIntPoint OutCells(0, 0);
	FVector2D OutSize(0.0, 0.0);
	return HasValidBakedShallowWaterData(InRiverActor, OutCells, OutSize);
}

bool UHuntWaterSubsystem::HasValidBakedShallowWaterData(const AShallowWaterRiver* InRiverActor, FIntPoint& OutNumCells, FVector2D& OutWorldSize)
{
	OutNumCells = FIntPoint(0, 0);
	OutWorldSize = FVector2D::ZeroVector;

	const UShallowWaterRiverComponent* Comp = InRiverActor ? InRiverActor->FindComponentByClass<UShallowWaterRiverComponent>() : nullptr;
	if (!Comp)
	{
		return false;
	}

	for (const TSoftObjectPtr<AWaterBody>& WaterBodyPtr : Comp->SourceRiverWaterBodies)
	{
		if (const AWaterBody* WaterBody = WaterBodyPtr.Get())
		{
			if (const UWaterBodyComponent* WBComp = WaterBody->GetWaterBodyComponent())
			{
				if (const UBakedShallowWaterSimulationComponent* BakedComp = WBComp->GetBakedShallowWaterSimulation())
				{
					if (BakedComp->BakedSimulationData && BakedComp->BakedSimulationData->HasValidData())
					{
						OutNumCells = FIntPoint(BakedComp->BakedSimulationData->NumCells.X, BakedComp->BakedSimulationData->NumCells.Y);
						OutWorldSize = BakedComp->BakedSimulationData->Size;
						return true;
					}
				}
			}
		}
	}

	return false;
}
#endif
