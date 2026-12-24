// Copyright Epic Games, Inc. All Rights Reserved.

#include "Water/HuntWaterSubsystem.h"
#include "Engine/World.h"
#include "Water/HuntWaterBody.h"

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
}

void UHuntWaterSubsystem::UnregisterWaterBody(AHuntWaterBody* InWaterBody)
{
	RegisteredWaterBodies.RemoveAll([InWaterBody](const TWeakObjectPtr<AHuntWaterBody>& InEntry)
	{
		return !InEntry.IsValid() || InEntry.Get() == InWaterBody;
	});
}

bool UHuntWaterSubsystem::QueryWaterAtLocation(const FVector& InWorldLocation, FHuntWaterQueryResult& OutResult) const
{
	OutResult = FHuntWaterQueryResult();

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
		// Prefer the highest surface; when heights tie (e.g., stream mouth entering the lake), prefer faster flow.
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

void UHuntWaterSubsystem::SubmitWaterDisturber(const FHuntWaterDisturber& InDisturber)
{
	if (InDisturber.Radius <= KINDA_SMALL_NUMBER || FMath::IsNearlyZero(InDisturber.Strength))
	{
		return;
	}

	// Hard cap prevents unbounded growth if no ripple simulator actor is placed in the level.
	if (PendingDisturbers.Num() >= 32)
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
