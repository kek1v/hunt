// Copyright Epic Games, Inc. All Rights Reserved.

#include "Wildlife/HuntFoliageInteractionSubsystem.h"

#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"

namespace HuntFoliageMPCNames
{
	static const FName PlayerPos[UHuntFoliageInteractionSubsystem::MaxBenders] = {
		TEXT("PlayerPos_0"), TEXT("PlayerPos_1"), TEXT("PlayerPos_2"),
		TEXT("PlayerPos_3"), TEXT("PlayerPos_4"), TEXT("PlayerPos_5")
	};
	static const FName TrailPos[UHuntFoliageInteractionSubsystem::MaxBenders] = {
		TEXT("TrailPos_0"), TEXT("TrailPos_1"), TEXT("TrailPos_2"),
		TEXT("TrailPos_3"), TEXT("TrailPos_4"), TEXT("TrailPos_5")
	};
	static const FName CharacterSpeed[UHuntFoliageInteractionSubsystem::MaxBenders] = {
		TEXT("Character Speed_0"), TEXT("Character Speed_1"), TEXT("Character Speed_2"),
		TEXT("Character Speed_3"), TEXT("Character Speed_4"), TEXT("Character Speed_5")
	};
	static const FName CharacterWidth[UHuntFoliageInteractionSubsystem::MaxBenders] = {
		TEXT("Character Width_0"), TEXT("Character Width_1"), TEXT("Character Width_2"),
		TEXT("Character Width_3"), TEXT("Character Width_4"), TEXT("Character Width_5")
	};
	static const FName BendingStrength[UHuntFoliageInteractionSubsystem::MaxBenders] = {
		TEXT("Bending Strength_0"), TEXT("Bending Strength_1"), TEXT("Bending Strength_2"),
		TEXT("Bending Strength_3"), TEXT("Bending Strength_4"), TEXT("Bending Strength_5")
	};
	static const FName LegacyPlayerLocation(TEXT("PlayerLocation"));
}

bool UHuntFoliageInteractionSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	if (!Super::ShouldCreateSubsystem(Outer))
	{
		return false;
	}

	const UWorld* World = Cast<UWorld>(Outer);
	return World && World->IsGameWorld();
}

void UHuntFoliageInteractionSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	EnsureMPCsLoaded();
}

void UHuntFoliageInteractionSubsystem::Deinitialize()
{
	RegisteredBenders.Reset();
	BendingMPCInst.Reset();
	FrostscapeMPCInst.Reset();
	SpruceMPCInst.Reset();
	LegacyMPCInst.Reset();
	Super::Deinitialize();
}

TStatId UHuntFoliageInteractionSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UHuntFoliageInteractionSubsystem, STATGROUP_Tickables);
}

bool UHuntFoliageInteractionSubsystem::IsTickable() const
{
	const UWorld* World = GetWorld();
	return World && World->IsGameWorld();
}

void UHuntFoliageInteractionSubsystem::EnsureMPCsLoaded()
{
	if (bMPCsAttemptedLoad)
	{
		return;
	}

	bMPCsAttemptedLoad = true;
	BendingMPC = LoadObject<UMaterialParameterCollection>(
		nullptr,
		TEXT("/Game/PN_GrassLibrary/Materials/MaterialFunctions/PN_BendingParameters.PN_BendingParameters"));
	FrostscapeBendingMPC = LoadObject<UMaterialParameterCollection>(
		nullptr,
		TEXT("/Game/Frostscape/WorldSettings/MPC_Season.MPC_Season"));
	SpruceBendingMPC = LoadObject<UMaterialParameterCollection>(
		nullptr,
		TEXT("/Game/PN_interactiveSpruceForest/Materials/MaterialFunctions/PN_BendingParameters.PN_BendingParameters"));
	LegacyFoliageMPC = LoadObject<UMaterialParameterCollection>(
		nullptr,
		TEXT("/Game/Environment/Materials/MPC_HuntFoliage.MPC_HuntFoliage"));
}

void UHuntFoliageInteractionSubsystem::RefreshMPCInstances(UWorld& World)
{
	if (BendingMPC && !BendingMPCInst.IsValid())
	{
		BendingMPCInst = World.GetParameterCollectionInstance(BendingMPC);
	}
	if (FrostscapeBendingMPC && !FrostscapeMPCInst.IsValid())
	{
		FrostscapeMPCInst = World.GetParameterCollectionInstance(FrostscapeBendingMPC);
	}
	if (SpruceBendingMPC && !SpruceMPCInst.IsValid())
	{
		SpruceMPCInst = World.GetParameterCollectionInstance(SpruceBendingMPC);
	}
	if (LegacyFoliageMPC && !LegacyMPCInst.IsValid())
	{
		LegacyMPCInst = World.GetParameterCollectionInstance(LegacyFoliageMPC);
	}
}

void UHuntFoliageInteractionSubsystem::RegisterBender(
	AActor* InActor,
	float InWidthScale,
	float InBendStrength,
	int32 InPriority,
	float InMinActiveSpeedNorm)
{
	if (!InActor)
	{
		return;
	}

	for (FBenderEntry& Entry : RegisteredBenders)
	{
		if (Entry.Actor.Get() == InActor)
		{
			Entry.WidthScale = FMath::Max(0.1f, InWidthScale);
			Entry.BendStrength = FMath::Max(0.0f, InBendStrength);
			Entry.Priority = InPriority;
			Entry.MinActiveSpeedNorm = FMath::Clamp(InMinActiveSpeedNorm, 0.0f, 1.0f);
			return;
		}
	}

	FBenderEntry NewEntry;
	NewEntry.Actor = InActor;
	NewEntry.LastLocation = InActor->GetActorLocation();
	NewEntry.TrailLocation = NewEntry.LastLocation;
	NewEntry.WidthScale = FMath::Max(0.1f, InWidthScale);
	NewEntry.BendStrength = FMath::Max(0.0f, InBendStrength);
	NewEntry.MinActiveSpeedNorm = FMath::Clamp(InMinActiveSpeedNorm, 0.0f, 1.0f);
	NewEntry.Priority = InPriority;
	NewEntry.bInitialized = true;
	RegisteredBenders.Add(NewEntry);
}

void UHuntFoliageInteractionSubsystem::UnregisterBender(AActor* InActor)
{
	if (!InActor)
	{
		return;
	}

	RegisteredBenders.RemoveAll([InActor](const FBenderEntry& Entry)
	{
		return !Entry.Actor.IsValid() || Entry.Actor.Get() == InActor;
	});
}

void UHuntFoliageInteractionSubsystem::SetBenderMinActiveSpeed(AActor* InActor, float InMinActiveSpeedNorm)
{
	if (!InActor)
	{
		return;
	}

	const float ClampedSpeed = FMath::Clamp(InMinActiveSpeedNorm, 0.0f, 1.0f);
	for (FBenderEntry& Entry : RegisteredBenders)
	{
		if (Entry.Actor.Get() == InActor)
		{
			Entry.MinActiveSpeedNorm = ClampedSpeed;
			return;
		}
	}
}

void UHuntFoliageInteractionSubsystem::WriteEmptySlot(int32 SlotIndex)
{
	FSlotCache& Cache = SlotCache[SlotIndex];
	if (!Cache.bActive)
	{
		return;
	}

	Cache.bActive = false;
	Cache.bHasWritten = false;
	Cache.Speed = 0.0f;
	Cache.Width = 0.0f;
	Cache.Strength = 0.0f;

	auto ZeroMPC = [SlotIndex](UMaterialParameterCollectionInstance* MPCInst)
	{
		if (!MPCInst)
		{
			return;
		}
		MPCInst->SetScalarParameterValue(HuntFoliageMPCNames::CharacterSpeed[SlotIndex], 0.0f);
		MPCInst->SetScalarParameterValue(HuntFoliageMPCNames::CharacterWidth[SlotIndex], 0.0f);
		MPCInst->SetScalarParameterValue(HuntFoliageMPCNames::BendingStrength[SlotIndex], 0.0f);
	};

	ZeroMPC(BendingMPCInst.Get());
	ZeroMPC(FrostscapeMPCInst.Get());
	ZeroMPC(SpruceMPCInst.Get());
}

void UHuntFoliageInteractionSubsystem::Tick(float DeltaTime)
{
	UWorld* World = GetWorld();
	if (!World || !World->IsGameWorld())
	{
		return;
	}

	EnsureMPCsLoaded();
	RefreshMPCInstances(*World);

	// Prune stale actor references without allocating.
	for (int32 i = RegisteredBenders.Num() - 1; i >= 0; --i)
	{
		if (!RegisteredBenders[i].Actor.IsValid())
		{
			RegisteredBenders.RemoveAtSwap(i, EAllowShrinking::No);
		}
	}

	const int32 BenderCount = RegisteredBenders.Num();
	if (BenderCount > 1)
	{
		// Determine slot-0 anchor (highest priority actor, typically the player)
		FVector AnchorLocation = FVector::ZeroVector;
		int32 BestPriority = TNumericLimits<int32>::Lowest();
		for (const FBenderEntry& Entry : RegisteredBenders)
		{
			if (Entry.Priority > BestPriority)
			{
				BestPriority = Entry.Priority;
				AnchorLocation = Entry.Actor->GetActorLocation();
			}
		}

		// Sort by priority descending, then proximity to anchor ascending
		RegisteredBenders.Sort([&AnchorLocation](const FBenderEntry& A, const FBenderEntry& B)
		{
			if (A.Priority != B.Priority)
			{
				return A.Priority > B.Priority;
			}

			const double DistSqA = FVector::DistSquared2D(A.Actor->GetActorLocation(), AnchorLocation);
			const double DistSqB = FVector::DistSquared2D(B.Actor->GetActorLocation(), AnchorLocation);
			return DistSqA < DistSqB;
		});
	}

	UMaterialParameterCollectionInstance* BendingInst = BendingMPCInst.Get();
	UMaterialParameterCollectionInstance* FrostscapeInst = FrostscapeMPCInst.Get();
	UMaterialParameterCollectionInstance* SpruceInst = SpruceMPCInst.Get();
	UMaterialParameterCollectionInstance* LegacyInst = LegacyMPCInst.Get();

	const float SafeDelta = FMath::Max(DeltaTime, KINDA_SMALL_NUMBER);
	const int32 ActiveCount = FMath::Min(BenderCount, MaxBenders);

	constexpr double PosChangeThresholdSq = 0.0625; // 0.25 cm
	constexpr float ScalarChangeThreshold = 0.002f;

	for (int32 Index = 0; Index < MaxBenders; ++Index)
	{
		if (Index >= ActiveCount)
		{
			WriteEmptySlot(Index);
			continue;
		}

		FBenderEntry& Entry = RegisteredBenders[Index];
		AActor* Actor = Entry.Actor.Get();
		if (!Actor)
		{
			WriteEmptySlot(Index);
			continue;
		}

		const FVector CurrentLocation = Actor->GetActorLocation();
		if (!Entry.bInitialized)
		{
			Entry.LastLocation = CurrentLocation;
			Entry.TrailLocation = CurrentLocation;
			Entry.bInitialized = true;
		}

		const float ActorVel2D = static_cast<float>(Actor->GetVelocity().Size2D());
		const float DerivedSpeed2D = static_cast<float>(FVector::Dist2D(CurrentLocation, Entry.LastLocation)) / SafeDelta;
		const float Speed2D = FMath::Max(ActorVel2D, DerivedSpeed2D);
		const float NormalizedSpeed = FMath::Clamp(FMath::Max(Speed2D / 600.0f, Entry.MinActiveSpeedNorm), 0.0f, 1.0f);

		Entry.TrailLocation = FMath::VInterpTo(Entry.TrailLocation, CurrentLocation, DeltaTime, 2.8f);
		Entry.LastLocation = CurrentLocation;

		FSlotCache& Cache = SlotCache[Index];
		const bool bPosChanged = !Cache.bHasWritten || FVector::DistSquared(CurrentLocation, Cache.PlayerPos) > PosChangeThresholdSq;
		const bool bTrailChanged = !Cache.bHasWritten || FVector::DistSquared(Entry.TrailLocation, Cache.TrailPos) > PosChangeThresholdSq;
		const bool bSpeedChanged = !Cache.bHasWritten || FMath::Abs(NormalizedSpeed - Cache.Speed) > ScalarChangeThreshold;
		const bool bWidthChanged = !Cache.bHasWritten || FMath::Abs(Entry.WidthScale - Cache.Width) > ScalarChangeThreshold;
		const bool bStrengthChanged = !Cache.bHasWritten || FMath::Abs(Entry.BendStrength - Cache.Strength) > ScalarChangeThreshold;

		if (!Cache.bActive || bPosChanged || bTrailChanged || bSpeedChanged || bWidthChanged || bStrengthChanged)
		{
			Cache.bActive = true;
			Cache.bHasWritten = true;
			Cache.PlayerPos = CurrentLocation;
			Cache.TrailPos = Entry.TrailLocation;
			Cache.Speed = NormalizedSpeed;
			Cache.Width = Entry.WidthScale;
			Cache.Strength = Entry.BendStrength;

			auto WriteSlot = [Index, &CurrentLocation, &Entry, NormalizedSpeed, bPosChanged, bTrailChanged, bSpeedChanged, bWidthChanged, bStrengthChanged](UMaterialParameterCollectionInstance* Inst)
			{
				if (!Inst)
				{
					return;
				}
				if (bPosChanged)
				{
					Inst->SetVectorParameterValue(
						HuntFoliageMPCNames::PlayerPos[Index],
						FLinearColor(CurrentLocation.X, CurrentLocation.Y, CurrentLocation.Z, 1.0f));
				}
				if (bTrailChanged)
				{
					Inst->SetVectorParameterValue(
						HuntFoliageMPCNames::TrailPos[Index],
						FLinearColor(Entry.TrailLocation.X, Entry.TrailLocation.Y, Entry.TrailLocation.Z, 1.0f));
				}
				if (bSpeedChanged)
				{
					Inst->SetScalarParameterValue(HuntFoliageMPCNames::CharacterSpeed[Index], NormalizedSpeed);
				}
				if (bWidthChanged)
				{
					Inst->SetScalarParameterValue(HuntFoliageMPCNames::CharacterWidth[Index], Entry.WidthScale);
				}
				if (bStrengthChanged)
				{
					Inst->SetScalarParameterValue(HuntFoliageMPCNames::BendingStrength[Index], Entry.BendStrength);
				}
			};

			WriteSlot(BendingInst);
			WriteSlot(FrostscapeInst);
			WriteSlot(SpruceInst);
		}

		if (Index == 0 && LegacyInst && (!bHasWrittenLegacyPos || FVector::DistSquared(CurrentLocation, LastLegacyPlayerPos) > PosChangeThresholdSq))
		{
			bHasWrittenLegacyPos = true;
			LastLegacyPlayerPos = CurrentLocation;
			LegacyInst->SetVectorParameterValue(
				HuntFoliageMPCNames::LegacyPlayerLocation,
				FLinearColor(CurrentLocation.X, CurrentLocation.Y, CurrentLocation.Z, 1.0f));
		}
	}
}
