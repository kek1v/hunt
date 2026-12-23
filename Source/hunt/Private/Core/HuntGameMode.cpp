// Copyright Epic Games, Inc. All Rights Reserved.

#include "Core/HuntGameMode.h"
#include "Character/HuntCharacter.h"
#include "Debug/HuntLogChannels.h"
#include "Player/HuntPlayerController.h"

AHuntGameMode::AHuntGameMode()
{
	PrimaryActorTick.bCanEverTick = false;

	PlayerControllerClass = AHuntPlayerController::StaticClass();
	DefaultPawnClass = AHuntCharacter::StaticClass();
}

void AHuntGameMode::InitGame(const FString& InMapName, const FString& InOptions, FString& OutErrorMessage)
{
	Super::InitGame(InMapName, InOptions, OutErrorMessage);

	UE_LOG(
		LogHuntGameMode,
		Log,
		TEXT("AHuntGameMode initialized on map '%s' (Pawn=%s, Controller=%s)."),
		*InMapName,
		*GetNameSafe(DefaultPawnClass),
		*GetNameSafe(PlayerControllerClass));
}
