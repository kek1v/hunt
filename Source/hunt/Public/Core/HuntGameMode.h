// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "HuntGameMode.generated.h"

/**
 * Base GameMode establishing default PlayerController and Character classes for the hunt prototype.
 * World simulation systems belong in dedicated WorldSubsystems rather than inside GameMode.
 */
UCLASS()
class HUNT_API AHuntGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	AHuntGameMode();

	virtual void InitGame(const FString& InMapName, const FString& InOptions, FString& OutErrorMessage) override;
};
