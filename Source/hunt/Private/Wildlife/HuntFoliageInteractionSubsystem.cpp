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
	static TWeakObjectPtr<UMaterialParameterCollection> CachedSpruceBendingMPC;

	static UMaterialParameterCollection* GetSpruceBendingMPC()
	{
		if (!CachedSpruceBendingMPC.IsValid())
		{
			CachedSpruceBendingMPC = LoadObject<UMaterialParameterCollection>(
				nullptr,
				TEXT("/Game/PN_interactiveSpruceForest/Materials/MaterialFunctions/PN_BendingParameters.PN_BendingParameters"));
		}
		return CachedSpruceBendingMPC.Get();
	}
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
	HuntFoliageMPCNames::CachedSpruceBendingMPC.Reset();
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
	LegacyFoliageMPC = LoadObject<UMaterialParameterCollection>(
		nullptr,
		TEXT("/Game/Environment/Materials/MPC_HuntFoliage.MPC_HuntFoliage"));
	HuntFoliageMPCNames::GetSpruceBendingMPC();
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
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	auto ZeroMPC = [World, SlotIndex](UMaterialParameterCollection* MPC)
	{
		if (!MPC)
		{
			return;
		}
		if (UMaterialParameterCollectionInstance* MPCInst = World->GetParameterCollectionInstance(MPC))
		{
			MPCInst->SetScalarParameterValue(HuntFoliageMPCNames::CharacterSpeed[SlotIndex], 0.0f);
			MPCInst->SetScalarParameterValue(HuntFoliageMPCNames::CharacterWidth[SlotIndex], 0.0f);
			MPCInst->SetScalarParameterValue(HuntFoliageMPCNames::BendingStrength[SlotIndex], 0.0f);
		}
	};

	ZeroMPC(BendingMPC);
	ZeroMPC(FrostscapeBendingMPC);
	ZeroMPC(HuntFoliageMPCNames::GetSpruceBendingMPC());
}

void UHuntFoliageInteractionSubsystem::Tick(float DeltaTime)
{
	UWorld* World = GetWorld();
	if (!World || !World->IsGameWorld())
	{
		return;
	}

	EnsureMPCsLoaded();

	// Prune stale actor references
	RegisteredBenders.RemoveAll([](const FBenderEntry& Entry)
	{
		return !Entry.Actor.IsValid();
	});

	// Determine slot-0 anchor (highest priority actor, typically the player)
	FVector AnchorLocation = FVector::ZeroVector;
	int32 BestPriority = TNumericLimits<int32>::Lowest();
	for (const FBenderEntry& Entry : RegisteredBenders)
	{
		if (Entry.Priority > BestPriority && Entry.Actor.IsValid())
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

		const float DistSqA = A.Actor.IsValid() ? FVector::DistSquared2D(A.Actor->GetActorLocation(), AnchorLocation) : TNumericLimits<float>::Max();
		const float DistSqB = B.Actor.IsValid() ? FVector::DistSquared2D(B.Actor->GetActorLocation(), AnchorLocation) : TNumericLimits<float>::Max();
		return DistSqA < DistSqB;
	});

	UMaterialParameterCollectionInstance* BendingInst = BendingMPC ? World->GetParameterCollectionInstance(BendingMPC) : nullptr;
	UMaterialParameterCollectionInstance* FrostscapeInst = FrostscapeBendingMPC ? World->GetParameterCollectionInstance(FrostscapeBendingMPC) : nullptr;
	UMaterialParameterCollection* SpruceMPC = HuntFoliageMPCNames::GetSpruceBendingMPC();
	UMaterialParameterCollectionInstance* SpruceInst = SpruceMPC ? World->GetParameterCollectionInstance(SpruceMPC) : nullptr;
	UMaterialParameterCollectionInstance* LegacyInst = LegacyFoliageMPC ? World->GetParameterCollectionInstance(LegacyFoliageMPC) : nullptr;

	const float SafeDelta = FMath::Max(DeltaTime, KINDA_SMALL_NUMBER);
	const int32 ActiveCount = FMath::Min(RegisteredBenders.Num(), MaxBenders);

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

		const float ActorVel2D = Actor->GetVelocity().Size2D();
		const float DerivedSpeed2D = FVector::Dist2D(CurrentLocation, Entry.LastLocation) / SafeDelta;
		const float Speed2D = FMath::Max(ActorVel2D, DerivedSpeed2D);
		const float NormalizedSpeed = FMath::Clamp(FMath::Max(Speed2D / 600.0f, Entry.MinActiveSpeedNorm), 0.0f, 1.0f);

		Entry.TrailLocation = FMath::VInterpTo(Entry.TrailLocation, CurrentLocation, DeltaTime, 2.8f);
		Entry.LastLocation = CurrentLocation;

		auto WriteSlot = [Index, &CurrentLocation, &Entry, NormalizedSpeed](UMaterialParameterCollectionInstance* Inst)
		{
			if (!Inst)
			{
				return;
			}
			Inst->SetVectorParameterValue(
				HuntFoliageMPCNames::PlayerPos[Index],
				FLinearColor(CurrentLocation.X, CurrentLocation.Y, CurrentLocation.Z, 1.0f));
			Inst->SetVectorParameterValue(
				HuntFoliageMPCNames::TrailPos[Index],
				FLinearColor(Entry.TrailLocation.X, Entry.TrailLocation.Y, Entry.TrailLocation.Z, 1.0f));
			Inst->SetScalarParameterValue(HuntFoliageMPCNames::CharacterSpeed[Index], NormalizedSpeed);
			Inst->SetScalarParameterValue(HuntFoliageMPCNames::CharacterWidth[Index], Entry.WidthScale);
			Inst->SetScalarParameterValue(HuntFoliageMPCNames::BendingStrength[Index], Entry.BendStrength);
		};

		WriteSlot(BendingInst);
		WriteSlot(FrostscapeInst);
		WriteSlot(SpruceInst);

		if (Index == 0 && LegacyInst)
		{
			LegacyInst->SetVectorParameterValue(
				HuntFoliageMPCNames::LegacyPlayerLocation,
				FLinearColor(CurrentLocation.X, CurrentLocation.Y, CurrentLocation.Z, 1.0f));
		}
	}
}
