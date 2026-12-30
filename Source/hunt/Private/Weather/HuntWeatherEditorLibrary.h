// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "HuntWeatherEditorLibrary.generated.h"

class UMaterialInterface;
class UNiagaraSystem;

/**
 * Editor-only utilities for authoring deterministic weather precipitation Niagara assets from Python.
 */
UCLASS()
class UHuntWeatherEditorLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
#if WITH_EDITOR
	/** Rebuilds InSystem from UE 5.9 built-in Niagara templates for rain streaks or snowfall flakes. */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Weather|Editor")
	static bool ConfigurePrecipitationSystem(
		UNiagaraSystem* InSystem,
		UMaterialInterface* InSpriteMaterial,
		bool bInIsRain);
#endif
};
