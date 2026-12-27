#include "Environment/HuntForestEditorLibrary.h"

#if WITH_EDITOR
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Data/PCGPointArrayData.h"
#include "Elements/PCGSelfPruning.h"
#include "Misc/FileHelper.h"

int32 UHuntForestEditorLibrary::BakeForestCell(const FString& Filename, const TArray<UHierarchicalInstancedStaticMeshComponent*>& Species)
{
	// Little-endian float32 rows from forest.py, world coordinates and exclusion radii in cm.
	struct FTree
	{
		float X, Y, Z, Yaw, Scale, Radius, Kind;
	};
	static_assert(sizeof(FTree) == 28);
	TArray<uint8> Bytes;
	if (Species.IsEmpty() || !FFileHelper::LoadFileToArray(Bytes, *Filename) ||
		Bytes.IsEmpty() || Bytes.Num() % sizeof(FTree) != 0)
	{
		return INDEX_NONE;
	}
	for (const auto* Component : Species)
	{
		if (!IsValid(Component) || !Component->GetStaticMesh() || Component->GetInstanceCount() > 0)
		{
			return INDEX_NONE;
		}
	}
	const int32 Count = Bytes.Num() / sizeof(FTree);
	auto Read = [&Bytes](int32 Index)
	{
		FTree T;
		FMemory::Memcpy(&T, Bytes.GetData() + Index * sizeof(FTree), sizeof(FTree));
		return T;
	};
	UPCGPointArrayData* Candidates = NewObject<UPCGPointArrayData>();
	Candidates->SetNumPoints(Count);
	auto Transform = Candidates->GetTransformValueRange();
	auto Min = Candidates->GetBoundsMinValueRange();
	auto Max = Candidates->GetBoundsMaxValueRange();
	auto Steepness = Candidates->GetSteepnessValueRange();
	auto Seeds = Candidates->GetSeedValueRange();
	for (int32 Index = 0; Index < Count; ++Index)
	{
		const FTree T = Read(Index);
		const FVector Position(T.X, T.Y, T.Z);
		if (Position.ContainsNaN() || !FMath::IsFinite(T.Yaw) || !(T.Scale > 0 && T.Scale < 10) ||
			!(T.Radius > 0 && T.Radius < 1000) || !(T.Kind >= 0 && T.Kind < Species.Num()) || T.Kind != int32(T.Kind))
		{
			return INDEX_NONE;
		}
		Transform[Index] = FTransform(Position);
		Max[Index] = FVector(T.Radius, T.Radius, 400);
		Min[Index] = -FVector(T.Radius, T.Radius, 400);
		Steepness[Index] = 1.f;
		Seeds[Index] = Index; // Rows are deterministically shuffled before import.
	}
	PCGSelfPruningElement::FIterationState State;
	State.InputData = Candidates;
	FPCGSelfPruningParameters Params;
	Params.PruningType = EPCGSelfPruningType::AllEqual;
	if (!PCGSelfPruningElement::ExecuteSlice(State, Params) || !State.OutputData)
	{
		return INDEX_NONE;
	}
	TArray<TArray<FTransform>> Batches;
	Batches.SetNum(Species.Num());
	const auto Selected = State.OutputData->GetConstSeedValueRange();
	const int32 Kept = State.OutputData->GetNumPoints();
	for (int32 I = 0; I < Kept; ++I)
	{
		if (Selected[I] < 0 || Selected[I] >= Count)
		{
			return INDEX_NONE;
		}
		const FTree T = Read(Selected[I]);
		Batches[int32(T.Kind)].Emplace(FRotator(0, T.Yaw, 0), FVector(T.X, T.Y, T.Z), FVector(T.Scale));
	}
	for (int32 I = 0; I < Species.Num(); ++I)
	{
		if (!Batches[I].IsEmpty())
		{
			Species[I]->SetCanEverAffectNavigation(false);
			Species[I]->AddInstances(Batches[I], false, true, false);
		}
	}
	return Kept;
}
#endif
