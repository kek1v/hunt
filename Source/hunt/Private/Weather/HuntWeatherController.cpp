// Copyright Epic Games, Inc. All Rights Reserved.

#include "Weather/HuntWeatherController.h"

#include "Engine/World.h"
#include "Weather/HuntWeatherProfile.h"
#include "Weather/HuntWeatherSubsystem.h"

AHuntWeatherController::AHuntWeatherController()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = false;
#if WITH_EDITORONLY_DATA
	bIsSpatiallyLoaded = false;
#endif
}

void AHuntWeatherController::BeginPlay()
{
	Super::BeginPlay();
	ApplyToWeatherSubsystem();
}

void AHuntWeatherController::ApplyToWeatherSubsystem()
{
	if (UWorld* World = GetWorld())
	{
		if (UHuntWeatherSubsystem* WeatherSub = World->GetSubsystem<UHuntWeatherSubsystem>())
		{
			WeatherSub->RegisterWeatherController(this);
		}
	}
}
