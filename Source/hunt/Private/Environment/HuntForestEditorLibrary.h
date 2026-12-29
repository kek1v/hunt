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
	/** Bake the Landscape grass maps or inspect their saved weights after a reload. */
	UFUNCTION(BlueprintCallable, Category="Hunt|Editor")
	static int32 CheckGrassMaps(UWorld* World, bool bBuild);

	/** Use the editor's partition creation path so the grid and its descriptor share a name. */
	UFUNCTION(BlueprintCallable, Category="Hunt|Editor")
	static UObject* AddForestGrid(UObject* RuntimeHash);

	/** Resolve canopy overlaps with PCG, then bake one World Partition cell. */
	UFUNCTION(BlueprintCallable, Category="Hunt|Editor")
	static int32 BakeForestCell(const FString& Filename, const TArray<UHierarchicalInstancedStaticMeshComponent*>& Species);
#endif
};
