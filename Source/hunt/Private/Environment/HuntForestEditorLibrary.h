#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "HuntForestEditorLibrary.generated.h"

class UHierarchicalInstancedStaticMeshComponent;

UCLASS()
class UHuntForestEditorLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
#if WITH_EDITOR
	/** Resolve canopy overlaps with PCG, then bake one World Partition cell. */
	UFUNCTION(BlueprintCallable, Category="Hunt|Editor")
	static int32 BakeForestCell(const FString& Filename, const TArray<UHierarchicalInstancedStaticMeshComponent*>& Species);
#endif
};
