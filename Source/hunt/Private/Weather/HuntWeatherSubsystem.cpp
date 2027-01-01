// Copyright Epic Games, Inc. All Rights Reserved.

#include "Weather/HuntWeatherSubsystem.h"

#include "Components/AudioComponent.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/PostProcessComponent.h"
#include "Components/SkyAtmosphereComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/VolumetricCloudComponent.h"
#include "Components/WindDirectionalSourceComponent.h"
#include "Debug/HuntLogChannels.h"
#include "Engine/DirectionalLight.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/SkyLight.h"
#include "Engine/StaticMesh.h"
#include "Engine/WindDirectionalSource.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"
#include "Misc/App.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"
#include "Sound/SoundBase.h"
#include "Weather/HuntWeatherController.h"
#include "Weather/HuntWeatherProfile.h"

namespace HuntWeatherInternal
{
	static const FString DefaultProfileAssetPath = TEXT("/Game/Environment/Weather/DA_HuntWeatherProfile_Montana.DA_HuntWeatherProfile_Montana");
	static const FString MontanaFogMPCPath = TEXT("/Game/Environment/Atmosphere/MPC_MontanaFog.MPC_MontanaFog");
	static const FString GrassWindMPCPath = TEXT("/Game/PN_GrassLibrary/Materials/PN_WindParameters.PN_WindParameters");
	static const FString SpruceWindMPCPath = TEXT("/Game/PN_interactiveSpruceForest/Materials/PN_WindParameters.PN_WindParameters");
	static const FString FoliageWindMPCPath = TEXT("/Game/PN_FoliageCollection/Materials/PN_WindParameters.PN_WindParameters");

	static const FName MPCParam_WindDirection(TEXT("WindDirection"));
	static const FName MPCParam_WindStrength(TEXT("WindStrength"));
	static const FName MPCParam_WindVelocity(TEXT("WindVelocity"));
	static const FName MPCParam_RainIntensity(TEXT("RainIntensity"));
	static const FName MPCParam_SnowIntensity(TEXT("SnowIntensity"));
	static const FName MPCParam_SurfaceWetness(TEXT("SurfaceWetness"));
	static const FName MPCParam_SnowAccumulation(TEXT("SnowAccumulation"));
	static const FName MPCParam_CloudCoverage(TEXT("CloudCoverage"));
	static const FName MPCParam_FogDensity(TEXT("FogDensity"));
	static const FName MPCParam_LightningFlash(TEXT("LightningFlash"));
	static const FName MPCParam_TemperatureC(TEXT("TemperatureC"));
	static const FName MPCParam_TimeOfDay(TEXT("TimeOfDay"));
	static const FName MPCParam_PrecipitationTint(TEXT("PrecipitationTint"));

	static const FName FogMPC_WindDirection(TEXT("FogWindDirection"));
	static const FName FogMPC_WindSpeed(TEXT("FogWindSpeed"));
	static const FName FogMPC_DriftSpeed(TEXT("FogDriftSpeed"));
	static const FName FogMPC_GroundFogDensity(TEXT("GroundFogDensity"));
	static const FName FogMPC_LocalFogIntensity(TEXT("LocalFogIntensity"));
	static const FName FogMPC_AlbedoColor(TEXT("FogAlbedoColor"));

	static const FName CloudParam_GlobalCoverage(TEXT("Cloud_GlobalCoverage"));
	static const FName CloudParam_GlobalDensity(TEXT("Cloud_GlobalDensity"));
	static const FName CloudParam_StormClouds(TEXT("StormClouds"));
	static const FName CloudParam_AlbedoColor(TEXT("Cloud_AlbedoColor"));
	static const FName CloudParam_CloudType(TEXT("Layout_CloudType"));
	static const FName CloudParam_PhaseControls(TEXT("Phase_Controls"));
	static const FName CloudParam_MultiscatterControls(TEXT("Multiscatter_Controls"));
	static const FName CloudParam_NoiseStrength(TEXT("Noise_Strength"));
	static const FName CloudParam_WindControls(TEXT("Layout_WindControls"));
	static const FName CloudParam_LightningAnim(TEXT("Storm_LightningAnim"));

	static const FString SkySphereMeshPath = TEXT("/Engine/EngineSky/SM_SkySphere.SM_SkySphere");
	static const FName SkyDomeParam_SunDirection(TEXT("SunDirection"));
	static const FName SkyDomeParam_MoonDirection(TEXT("MoonDirection"));
	static const FName SkyDomeParam_TwilightFactor(TEXT("TwilightFactor"));
	static const FName SkyDomeParam_NightFactor(TEXT("NightFactor"));
	static const FName SkyDomeParam_CloudDimFactor(TEXT("CloudDimFactor"));
	static const FName SkyDomeParam_HorizonWarmColor(TEXT("HorizonWarmColor"));
	static const FName SkyDomeParam_ZenithTwilightColor(TEXT("ZenithTwilightColor"));
	static const FName SkyDomeParam_NightZenithColor(TEXT("NightZenithColor"));
	static const FName SkyDomeParam_NightHorizonColor(TEXT("NightHorizonColor"));

	static const FName NiagaraParam_SpawnRate(TEXT("SpawnRate"));
	static const FName NiagaraParam_WindVelocity(TEXT("WindVelocity"));
	static const FName NiagaraParam_Opacity(TEXT("Opacity"));

	static float WrapDegrees360(float InDegrees)
	{
		return FMath::Fmod(FMath::Fmod(InDegrees, 360.0f) + 360.0f, 360.0f);
	}

	static float ComputeCloudMaterialCoverage(float InNormalizedCoverage)
	{
		// M_MontanaVolumetricCloud uses Cloud_GlobalCoverage in [-2..2], with overcast baseline around 0.36..0.55.
		return FMath::Lerp(-0.60f, 0.85f, FMath::Clamp(InNormalizedCoverage, 0.0f, 1.0f));
	}

#if HUNT_WITH_DEBUG
	static UHuntWeatherSubsystem* ResolveWeatherSubsystemForConsole(UWorld* InWorld)
	{
		return InWorld ? InWorld->GetSubsystem<UHuntWeatherSubsystem>() : nullptr;
	}

	static FAutoConsoleCommandWithWorldAndArgs CmdWeatherSet(
		TEXT("hunt.Weather.Set"),
		TEXT("Usage: hunt.Weather.Set <Clear|PartlyCloudy|Overcast|Fog|LightRain|HeavyRain|Thunderstorm|Snow> [TransitionSeconds]"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& InArgs, UWorld* InWorld)
		{
			UHuntWeatherSubsystem* Sub = ResolveWeatherSubsystemForConsole(InWorld);
			if (!Sub || InArgs.IsEmpty())
			{
				UE_LOG(LogHuntWorld, Warning, TEXT("Usage: hunt.Weather.Set <WeatherType> [TransitionSeconds]"));
				return;
			}
			EHuntWeatherType Type = EHuntWeatherType::Clear;
			if (!HuntWeather::TryParseWeatherType(InArgs[0], Type))
			{
				UE_LOG(LogHuntWorld, Warning, TEXT("Unknown weather type '%s'."), *InArgs[0]);
				return;
			}
			const float TransitionSec = InArgs.Num() >= 2 ? FCString::Atof(*InArgs[1]) : 0.0f;
			Sub->SetWeather(Type, FMath::Max(0.0f, TransitionSec));
		}));

	static FAutoConsoleCommandWithWorldAndArgs CmdWeatherTime(
		TEXT("hunt.Weather.Time"),
		TEXT("Usage: hunt.Weather.Time <Hours 0..24> [TimeScale]"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& InArgs, UWorld* InWorld)
		{
			UHuntWeatherSubsystem* Sub = ResolveWeatherSubsystemForConsole(InWorld);
			if (!Sub || InArgs.IsEmpty())
			{
				UE_LOG(LogHuntWorld, Warning, TEXT("Usage: hunt.Weather.Time <Hours 0..24> [TimeScale]"));
				return;
			}
			const float Hours = FCString::Atof(*InArgs[0]);
			const float Scale = InArgs.Num() >= 2 ? FCString::Atof(*InArgs[1]) : -1.0f;
			Sub->SetTimeOfDay(Hours, Scale);
		}));

	static FAutoConsoleCommandWithWorldAndArgs CmdWeatherWind(
		TEXT("hunt.Weather.Wind"),
		TEXT("Usage: hunt.Weather.Wind <SpeedMps|clear> [AzimuthDeg]"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& InArgs, UWorld* InWorld)
		{
			UHuntWeatherSubsystem* Sub = ResolveWeatherSubsystemForConsole(InWorld);
			if (!Sub || InArgs.IsEmpty())
			{
				UE_LOG(LogHuntWorld, Warning, TEXT("Usage: hunt.Weather.Wind <SpeedMps|clear> [AzimuthDeg]"));
				return;
			}
			if (InArgs[0].Equals(TEXT("clear"), ESearchCase::IgnoreCase) || InArgs[0].Equals(TEXT("auto"), ESearchCase::IgnoreCase))
			{
				Sub->ClearWindOverride();
				return;
			}
			const float Speed = FMath::Max(0.0f, FCString::Atof(*InArgs[0]));
			const float Azimuth = InArgs.Num() >= 2 ? FCString::Atof(*InArgs[1]) : -1.0f;
			Sub->SetWindOverride(Speed, Azimuth);
		}));

	static FAutoConsoleCommandWithWorldAndArgs CmdWeatherDynamic(
		TEXT("hunt.Weather.Dynamic"),
		TEXT("Usage: hunt.Weather.Dynamic <0|1>"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& InArgs, UWorld* InWorld)
		{
			UHuntWeatherSubsystem* Sub = ResolveWeatherSubsystemForConsole(InWorld);
			if (!Sub || InArgs.IsEmpty())
			{
				return;
			}
			Sub->SetDynamicWeatherEnabled(FCString::Atoi(*InArgs[0]) != 0);
		}));

	static FAutoConsoleCommandWithWorldAndArgs CmdWeatherLightning(
		TEXT("hunt.Weather.Lightning"),
		TEXT("Usage: hunt.Weather.Lightning [DistanceMeters] [AzimuthDeg]"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& InArgs, UWorld* InWorld)
		{
			UHuntWeatherSubsystem* Sub = ResolveWeatherSubsystemForConsole(InWorld);
			if (!Sub)
			{
				return;
			}
			const float Dist = InArgs.Num() >= 1 ? FCString::Atof(*InArgs[0]) : -1.0f;
			const float Azimuth = InArgs.Num() >= 2 ? FCString::Atof(*InArgs[1]) : -1.0f;
			Sub->TriggerLightningStrike(Dist, Azimuth);
		}));

	static FAutoConsoleCommandWithWorldAndArgs CmdWeatherStatus(
		TEXT("hunt.Weather.Status"),
		TEXT("Logs the current authoritative weather snapshot."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld* InWorld)
		{
			if (const UHuntWeatherSubsystem* Sub = ResolveWeatherSubsystemForConsole(InWorld))
			{
				UE_LOG(LogHuntWorld, Log, TEXT("%s"), *Sub->BuildDebugSummaryString());
			}
		}));
#endif
}

bool UHuntWeatherSubsystem::ShouldCreateSubsystem(UObject* InOuter) const
{
	if (!Super::ShouldCreateSubsystem(InOuter))
	{
		return false;
	}

	const UWorld* World = Cast<UWorld>(InOuter);
	return World && World->IsGameWorld();
}

void UHuntWeatherSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	EnsureProfileLoaded();
	ApplyProfileDefaults();

	if (UWorld* World = GetWorld())
	{
		ActorSpawnedDelegateHandle = World->AddOnActorSpawnedHandler(
			FOnActorSpawned::FDelegate::CreateUObject(this, &UHuntWeatherSubsystem::HandleActorSpawned));
	}
}

void UHuntWeatherSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);

	EnsureProfileLoaded();
	EnsureMPCsLoaded();

	// Adopt any level-placed weather controller before initializing defaults.
	bool bHasController = false;
	for (TActorIterator<AHuntWeatherController> It(&InWorld); It; ++It)
	{
		RegisterWeatherController(*It);
		bHasController = true;
		break;
	}

	// Keep the Winchester zeroing practice range deterministic and calm unless overridden.
	if (!bHasController && InWorld.GetMapName().EndsWith(TEXT("L_WinchesterRange")))
	{
		ApplyWinchesterRangeCalmDefaults();
	}

	RefreshSceneActors();
	EnsureRuntimePresentationActors();
	AdvanceSimulation(0.0f);

	UE_LOG(
		LogHuntWorld,
		Log,
		TEXT("UHuntWeatherSubsystem ready on '%s': %s"),
		*InWorld.GetMapName(),
		*BuildDebugSummaryString());
}

void UHuntWeatherSubsystem::Deinitialize()
{
	if (UWorld* World = GetWorld())
	{
		if (ActorSpawnedDelegateHandle.IsValid())
		{
			World->RemoveOnActorSpawnedHandler(ActorSpawnedDelegateHandle);
			ActorSpawnedDelegateHandle.Reset();
		}
	}

	DestroyRuntimePresentationActors();
	PendingThunders.Reset();
	CloudMID = nullptr;
	SkyDomeMID = nullptr;
	RegisteredController.Reset();
	CachedSunLight.Reset();
	CachedSkyLight.Reset();
	CachedSkyAtmosphere.Reset();
	CachedVolumetricCloud.Reset();
	CachedHeightFog.Reset();
	CachedWindSource.Reset();

	Super::Deinitialize();
}

TStatId UHuntWeatherSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UHuntWeatherSubsystem, STATGROUP_Tickables);
}

bool UHuntWeatherSubsystem::IsTickable() const
{
	const UWorld* World = GetWorld();
	return World && World->IsGameWorld() && !World->IsPaused();
}

void UHuntWeatherSubsystem::Tick(float InDeltaTime)
{
	const float ClampedDelta = FMath::Clamp(InDeltaTime, 0.0f, 0.25f);
	AdvanceSimulation(ClampedDelta);
}

void UHuntWeatherSubsystem::EnsureProfileLoaded() const
{
	if (ActiveProfile)
	{
		return;
	}

	UHuntWeatherProfile* Loaded = LoadObject<UHuntWeatherProfile>(
		nullptr,
		*HuntWeatherInternal::DefaultProfileAssetPath);
	if (Loaded)
	{
		ActiveProfile = Loaded;
		return;
	}

	ActiveProfile = NewObject<UHuntWeatherProfile>(const_cast<UHuntWeatherSubsystem*>(this));
	if (ActiveProfile)
	{
		ActiveProfile->PopulateDefaultMontanaPresets();
	}
}

void UHuntWeatherSubsystem::EnsureMPCsLoaded()
{
	if (bMPCsAttemptedLoad)
	{
		return;
	}
	bMPCsAttemptedLoad = true;

	EnsureProfileLoaded();
	if (ActiveProfile && !ActiveProfile->WeatherMPC.IsNull())
	{
		WeatherMPC = ActiveProfile->WeatherMPC.LoadSynchronous();
	}

	MontanaFogMPC = LoadObject<UMaterialParameterCollection>(nullptr, *HuntWeatherInternal::MontanaFogMPCPath);
	GrassWindMPC = LoadObject<UMaterialParameterCollection>(nullptr, *HuntWeatherInternal::GrassWindMPCPath);
	SpruceWindMPC = LoadObject<UMaterialParameterCollection>(nullptr, *HuntWeatherInternal::SpruceWindMPCPath);
	FoliageWindMPC = LoadObject<UMaterialParameterCollection>(nullptr, *HuntWeatherInternal::FoliageWindMPCPath);
}

void UHuntWeatherSubsystem::ApplyProfileDefaults()
{
	EnsureProfileLoaded();
	if (!ActiveProfile)
	{
		return;
	}

	CurrentSeed = ActiveProfile->DefaultRandomSeed;
	WeatherRng.Initialize(CurrentSeed);
	TimeScale = ActiveProfile->TimeScale;
	bDynamicWeatherEnabled = ActiveProfile->bEnableDynamicWeatherByDefault;
	bTimeProgressionEnabled = ActiveProfile->bEnableTimeProgressionByDefault;
	bHasWindOverride = false;
	VisualOverrides = FHuntWeatherVisualOverrides();

	CurrentSnapshot.CurrentWeather = ActiveProfile->DefaultStartWeather;
	CurrentSnapshot.TargetWeather = ActiveProfile->DefaultStartWeather;
	CurrentSnapshot.TransitionAlpha = 0.0f;
	CurrentSnapshot.TimeOfDayHours = FMath::Clamp(ActiveProfile->DefaultStartTimeHours, 0.0f, 23.99f);
	CurrentSnapshot.DayNumber = 1;
	LastBroadcastHour = FMath::FloorToInt(CurrentSnapshot.TimeOfDayHours);

	TransitionElapsedSeconds = 0.0f;
	TransitionDurationSeconds = 90.0f;
	PrevailingWindAzimuthDeg = 120.0f;
	NextLightningCountdownSec = 15.0f;
	TimeSinceLastLightningSec = 100.0f;
	ActiveLightningIntensity = 0.0f;
	PendingThunders.Reset();

	if (const FHuntWeatherPresetEntry* Preset = ActiveProfile->FindPreset(CurrentSnapshot.CurrentWeather))
	{
		RemainingStateDurationSeconds = WeatherRng.FRandRange(
			Preset->MinDurationRealSeconds,
			FMath::Max(Preset->MinDurationRealSeconds, Preset->MaxDurationRealSeconds));
		CurrentSnapshot.SurfaceWetness = Preset->Visual.TargetWetness;
		CurrentSnapshot.SnowAccumulation = Preset->Visual.TargetSnowAccumulation;
	}
	else
	{
		RemainingStateDurationSeconds = 360.0f;
		CurrentSnapshot.SurfaceWetness = 0.0f;
		CurrentSnapshot.SnowAccumulation = 0.0f;
	}
}

void UHuntWeatherSubsystem::ApplyWinchesterRangeCalmDefaults()
{
	bDynamicWeatherEnabled = false;
	bTimeProgressionEnabled = false;
	CurrentSnapshot.CurrentWeather = EHuntWeatherType::Clear;
	CurrentSnapshot.TargetWeather = EHuntWeatherType::Clear;
	CurrentSnapshot.TransitionAlpha = 0.0f;
	CurrentSnapshot.TimeOfDayHours = 10.5f;
	CurrentSnapshot.SurfaceWetness = 0.0f;
	CurrentSnapshot.SnowAccumulation = 0.0f;
	bHasWindOverride = true;
	OverrideWindSpeedMps = 0.0f;
	OverrideWindAzimuthDeg = 90.0f;
	bPresentationEnabled = false;
}

void UHuntWeatherSubsystem::SetWeatherProfile(UHuntWeatherProfile* InProfile, bool bInApplyDefaults)
{
	if (!InProfile)
	{
		return;
	}

	ActiveProfile = InProfile;
	bMPCsAttemptedLoad = false;
	EnsureMPCsLoaded();

	if (bInApplyDefaults)
	{
		ApplyProfileDefaults();
	}

	AdvanceSimulation(0.0f);
}

UHuntWeatherProfile* UHuntWeatherSubsystem::GetWeatherProfile() const
{
	EnsureProfileLoaded();
	return ActiveProfile.Get();
}

void UHuntWeatherSubsystem::RegisterWeatherController(AHuntWeatherController* InController)
{
	if (!InController)
	{
		return;
	}

	RegisteredController = InController;

	if (InController->WeatherProfile)
	{
		SetWeatherProfile(InController->WeatherProfile, true);
	}

	if (InController->bOverrideRandomSeed)
	{
		SetRandomSeed(InController->RandomSeedOverride);
	}

	if (InController->bOverrideTimeScale)
	{
		TimeScale = FMath::Max(0.0f, InController->TimeScaleOverride);
	}

	if (InController->bOverrideStartTime)
	{
		SetTimeOfDay(InController->StartTimeOfDayHours, -1.0f);
	}

	if (InController->bOverrideDynamicWeather)
	{
		SetDynamicWeatherEnabled(InController->bEnableDynamicWeather);
	}

	if (InController->bOverrideStartWeather)
	{
		SetWeather(InController->StartWeather, 0.0f);
	}

	if (InController->bOverrideWind)
	{
		SetWindOverride(InController->WindSpeedOverrideMps, InController->WindAzimuthOverrideDeg);
	}

	SetPresentationEnabled(InController->bEnableWeatherPresentation);
	AdvanceSimulation(0.0f);
}

void UHuntWeatherSubsystem::SetWeather(EHuntWeatherType InWeatherType, float InTransitionSeconds)
{
	EnsureProfileLoaded();
	VisualOverrides = FHuntWeatherVisualOverrides();

	const EHuntWeatherType PreviousWeather = CurrentSnapshot.CurrentWeather;
	if (InTransitionSeconds <= KINDA_SMALL_NUMBER)
	{
		CurrentSnapshot.CurrentWeather = InWeatherType;
		CurrentSnapshot.TargetWeather = InWeatherType;
		CurrentSnapshot.TransitionAlpha = 0.0f;
		TransitionElapsedSeconds = 0.0f;
		TransitionDurationSeconds = 1.0f;

		if (const FHuntWeatherPresetEntry* Preset = ActiveProfile ? ActiveProfile->FindPreset(InWeatherType) : nullptr)
		{
			RemainingStateDurationSeconds = WeatherRng.FRandRange(
				Preset->MinDurationRealSeconds,
				FMath::Max(Preset->MinDurationRealSeconds, Preset->MaxDurationRealSeconds));
			// On immediate set, bring surface wetness/snow partway toward equilibrium for responsive testing.
			CurrentSnapshot.SurfaceWetness = Preset->Visual.TargetWetness;
			CurrentSnapshot.SnowAccumulation = Preset->Visual.TargetSnowAccumulation;
			ScheduleNextLightningCountdown(Preset->Visual);
		}

		AdvanceSimulation(0.0f);
		if (PreviousWeather != InWeatherType)
		{
			OnWeatherChanged.Broadcast(InWeatherType, PreviousWeather);
		}
		UE_LOG(LogHuntWorld, Log, TEXT("Weather set immediately to %s."), HuntWeather::LexToString(InWeatherType));
		return;
	}

	if (CurrentSnapshot.TargetWeather == InWeatherType && CurrentSnapshot.CurrentWeather != InWeatherType)
	{
		TransitionDurationSeconds = FMath::Max(1.0f, InTransitionSeconds);
		return;
	}

	CurrentSnapshot.TargetWeather = InWeatherType;
	TransitionElapsedSeconds = 0.0f;
	TransitionDurationSeconds = FMath::Max(0.1f, InTransitionSeconds);
	CurrentSnapshot.TransitionAlpha = 0.0f;

	OnWeatherTransitionStarted.Broadcast(InWeatherType, PreviousWeather, TransitionDurationSeconds);
	UE_LOG(
		LogHuntWorld,
		Log,
		TEXT("Weather transitioning from %s to %s over %.1f s."),
		HuntWeather::LexToString(PreviousWeather),
		HuntWeather::LexToString(InWeatherType),
		TransitionDurationSeconds);
}

void UHuntWeatherSubsystem::SetDynamicWeatherEnabled(bool bInEnabled)
{
	bDynamicWeatherEnabled = bInEnabled;
}

void UHuntWeatherSubsystem::SetTimeOfDay(float InHours, float InTimeScale)
{
	CurrentSnapshot.TimeOfDayHours = FMath::Fmod(FMath::Fmod(InHours, 24.0f) + 24.0f, 24.0f);
	if (InTimeScale >= 0.0f)
	{
		TimeScale = InTimeScale;
	}
	const int32 CurrentHour = FMath::FloorToInt(CurrentSnapshot.TimeOfDayHours);
	if (CurrentHour != LastBroadcastHour)
	{
		LastBroadcastHour = CurrentHour;
		OnTimeHourChanged.Broadcast(CurrentHour, CurrentSnapshot.DayNumber);
	}
	AdvanceSimulation(0.0f);
}

void UHuntWeatherSubsystem::SetTimeProgressionEnabled(bool bInEnabled)
{
	bTimeProgressionEnabled = bInEnabled;
}

void UHuntWeatherSubsystem::SetWindOverride(float InSpeedMps, float InAzimuthDeg)
{
	bHasWindOverride = true;
	OverrideWindSpeedMps = FMath::Clamp(InSpeedMps, 0.0f, 50.0f);
	if (InAzimuthDeg >= 0.0f)
	{
		OverrideWindAzimuthDeg = HuntWeatherInternal::WrapDegrees360(InAzimuthDeg);
		PrevailingWindAzimuthDeg = OverrideWindAzimuthDeg;
	}
	AdvanceSimulation(0.0f);
}

void UHuntWeatherSubsystem::ClearWindOverride()
{
	bHasWindOverride = false;
	AdvanceSimulation(0.0f);
}

void UHuntWeatherSubsystem::SetVisualOverrides(const FHuntWeatherVisualOverrides& InOverrides)
{
	VisualOverrides = InOverrides;
	VisualOverrides.CloudCoverage = FMath::Clamp(VisualOverrides.CloudCoverage, 0.0f, 1.0f);
	VisualOverrides.FogDensity = FMath::Clamp(VisualOverrides.FogDensity, 0.0005f, 0.040f);
	VisualOverrides.RainIntensity = FMath::Clamp(VisualOverrides.RainIntensity, 0.0f, 1.0f);
	VisualOverrides.SnowIntensity = FMath::Clamp(VisualOverrides.SnowIntensity, 0.0f, 1.0f);
	AdvanceSimulation(0.0f);
}

void UHuntWeatherSubsystem::ClearVisualOverrides()
{
	VisualOverrides = FHuntWeatherVisualOverrides();
	AdvanceSimulation(0.0f);
}

void UHuntWeatherSubsystem::SetRandomSeed(int32 InSeed)
{
	CurrentSeed = InSeed;
	WeatherRng.Initialize(CurrentSeed);
}

void UHuntWeatherSubsystem::SetPresentationEnabled(bool bInEnabled)
{
	bPresentationEnabled = bInEnabled;
	if (!bPresentationEnabled)
	{
		if (UNiagaraComponent* RainComp = RainNiagaraComponent.Get())
		{
			RainComp->Deactivate();
		}
		if (UNiagaraComponent* SnowComp = SnowNiagaraComponent.Get())
		{
			SnowComp->Deactivate();
		}
	}
}

void UHuntWeatherSubsystem::HandleActorSpawned(AActor* InActor)
{
	CacheSceneActorIfRelevant(InActor);
}

void UHuntWeatherSubsystem::CacheSceneActorIfRelevant(AActor* InActor)
{
	if (!InActor || InActor == RuntimeRigActor.Get() || InActor == OwnedMoonLight.Get())
	{
		return;
	}

	if (!CachedSunLight.IsValid())
	{
		if (ADirectionalLight* DirLight = Cast<ADirectionalLight>(InActor))
		{
			CachedSunLight = DirLight;
		}
	}
	if (!CachedSkyLight.IsValid())
	{
		if (ASkyLight* Sky = Cast<ASkyLight>(InActor))
		{
			CachedSkyLight = Sky;
		}
	}
	if (!CachedSkyAtmosphere.IsValid())
	{
		if (ASkyAtmosphere* Atmo = Cast<ASkyAtmosphere>(InActor))
		{
			CachedSkyAtmosphere = Atmo;
		}
	}
	if (!CachedVolumetricCloud.IsValid())
	{
		if (AVolumetricCloud* Cloud = Cast<AVolumetricCloud>(InActor))
		{
			CachedVolumetricCloud = Cloud;
		}
	}
	if (!CachedHeightFog.IsValid())
	{
		if (AExponentialHeightFog* Fog = Cast<AExponentialHeightFog>(InActor))
		{
			CachedHeightFog = Fog;
		}
	}
	if (!CachedWindSource.IsValid())
	{
		if (AWindDirectionalSource* Wind = Cast<AWindDirectionalSource>(InActor))
		{
			CachedWindSource = Wind;
		}
	}
}

void UHuntWeatherSubsystem::RefreshSceneActors()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	CachedSunLight.Reset();
	CachedSkyLight.Reset();
	CachedSkyAtmosphere.Reset();
	CachedVolumetricCloud.Reset();
	CachedHeightFog.Reset();
	CachedWindSource.Reset();

	for (TActorIterator<AActor> It(World); It; ++It)
	{
		CacheSceneActorIfRelevant(*It);
	}
}

void UHuntWeatherSubsystem::EnsureRuntimePresentationActors()
{
	if (bRuntimePresentationInitialized || !bPresentationEnabled)
	{
		return;
	}

	UWorld* World = GetWorld();
	if (!World || !World->IsGameWorld())
	{
		return;
	}

	bRuntimePresentationInitialized = true;
	EnsureProfileLoaded();

	FActorSpawnParameters SpawnParams;
	SpawnParams.ObjectFlags |= RF_Transient;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	// Create a dedicated transient moonlight directional light (AtmosphereSunLightIndex = 1)
	// so the sun can set naturally to the horizon and hand off smoothly without jumping across the sky.
	// Kept hidden during full daylight so it incurs 0 ms GPU shadow cost during the day.
	if (!OwnedMoonLight.IsValid() && FApp::CanEverRender())
	{
		if (ADirectionalLight* MoonActor = World->SpawnActor<ADirectionalLight>(
			ADirectionalLight::StaticClass(),
			FVector(0.0, 0.0, 95000.0),
			FRotator(-35.0f, 180.0f, 0.0f),
			SpawnParams))
		{
			OwnedMoonLight = MoonActor;
			if (UDirectionalLightComponent* MoonComp = Cast<UDirectionalLightComponent>(MoonActor->GetLightComponent()))
			{
				MoonComp->SetMobility(EComponentMobility::Movable);
				MoonComp->SetAtmosphereSunLight(true);
				MoonComp->SetAtmosphereSunLightIndex(1);
				MoonComp->SetAtmosphereSunDiskColorScale(FLinearColor(0.32f, 0.40f, 0.56f, 1.0f));
				MoonComp->SetUseTemperature(true);
				MoonComp->SetTemperature(7400.0f);
				MoonComp->SetIntensity(0.0f);
				MoonComp->SetIndirectLightingIntensity(1.15f);
				MoonComp->SetVolumetricScatteringIntensity(0.30f);
				MoonComp->SetLightSourceAngle(1.8f);
				MoonComp->SetLightSourceSoftAngle(2.6f);
				MoonComp->ContactShadowLength = 0.06f;
				MoonComp->bUseRayTracedDistanceFieldShadows = false;
				MoonComp->bCastCloudShadows = false;
				MoonComp->SetVisibility(false);
				MoonComp->MarkRenderStateDirty();
			}
		}
	}

	// Create a lightweight transient volumetric cloud actor when the level has none (e.g. L_BigHole_32km).
	if (!CachedVolumetricCloud.IsValid() && FApp::CanEverRender())
	{
		if (AVolumetricCloud* CloudActor = World->SpawnActor<AVolumetricCloud>(AVolumetricCloud::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams))
		{
			OwnedVolumetricCloud = CloudActor;
			CachedVolumetricCloud = CloudActor;
			if (UVolumetricCloudComponent* CloudComp = CloudActor->FindComponentByClass<UVolumetricCloudComponent>())
			{
				CloudComp->SetViewSampleCountScale(0.6f);
				CloudComp->SetShadowViewSampleCountScale(0.75f);
				CloudComp->SetReflectionViewSampleCountScale(0.5f);
				CloudComp->SetTracingStartMaxDistance(180.0f);
				CloudComp->SetTracingMaxDistance(65.0f);
				CloudComp->SetSkyLightCloudBottomOcclusion(0.45f);
			}
		}
	}

	// Bind a dynamic material instance to the volumetric cloud component for smooth runtime weather transitions.
	if (AVolumetricCloud* CloudActor = CachedVolumetricCloud.Get())
	{
		if (UVolumetricCloudComponent* CloudComp = CloudActor->FindComponentByClass<UVolumetricCloudComponent>())
		{
			UMaterialInterface* BaseMat = CloudComp->GetMaterial();
			if (!BaseMat && ActiveProfile && !ActiveProfile->CloudMaterial.IsNull())
			{
				BaseMat = ActiveProfile->CloudMaterial.LoadSynchronous();
			}
			if (BaseMat)
			{
				CloudMID = UMaterialInstanceDynamic::Create(BaseMat, this);
				if (CloudMID)
				{
					CloudComp->SetMaterial(CloudMID);
				}
			}
		}
	}

	// Create transient ExponentialHeightFog when the map has none (e.g. L_BigHole_32km).
	if (!CachedHeightFog.IsValid() && FApp::CanEverRender())
	{
		const float FogZ = ActiveProfile ? ActiveProfile->ElevationDatumZCm : 0.0f;
		if (AExponentialHeightFog* FogActor = World->SpawnActor<AExponentialHeightFog>(
			AExponentialHeightFog::StaticClass(),
			FVector(0.0, 0.0, FogZ),
			FRotator::ZeroRotator,
			SpawnParams))
		{
			OwnedHeightFog = FogActor;
			CachedHeightFog = FogActor;
			if (UExponentialHeightFogComponent* FogComp = FogActor->GetComponent())
			{
				FogComp->SetVolumetricFog(true);
				FogComp->SetVolumetricFogEmissive(FLinearColor::Black);
				FogComp->SetSecondFogHeightOffset(-2000.0f);
				FogComp->SetSecondFogHeightFalloff(0.045f);
			}
		}
	}

	// Create transient directional wind source if absent.
	if (!CachedWindSource.IsValid())
	{
		if (AWindDirectionalSource* WindActor = World->SpawnActor<AWindDirectionalSource>(
			AWindDirectionalSource::StaticClass(),
			FVector::ZeroVector,
			FRotator::ZeroRotator,
			SpawnParams))
		{
			OwnedWindSource = WindActor;
			CachedWindSource = WindActor;
		}
	}

	// Create a single transient presentation rig actor owning post-process, precipitation Niagara, and weather audio beds.
	if (AActor* Rig = World->SpawnActor<AActor>(AActor::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams))
	{
		RuntimeRigActor = Rig;
		USceneComponent* Root = NewObject<USceneComponent>(Rig, TEXT("WeatherRigRoot"));
		Root->RegisterComponent();
		Rig->SetRootComponent(Root);

		if (FApp::CanEverRender())
		{
			// Twilight / starfield / moon disc sky dome (IsSky material rendered behind SkyAtmosphere & clouds,
			// automatically captured by RealTime SkyLight for natural twilight & moonlit night ground fill).
			if (UStaticMesh* SkyMesh = LoadObject<UStaticMesh>(nullptr, *HuntWeatherInternal::SkySphereMeshPath))
			{
				UMaterialInterface* SkyBaseMat = (ActiveProfile && !ActiveProfile->SkyDomeMaterial.IsNull())
					? ActiveProfile->SkyDomeMaterial.LoadSynchronous()
					: nullptr;
				if (SkyBaseMat)
				{
					UStaticMeshComponent* DomeComp = NewObject<UStaticMeshComponent>(Rig, TEXT("WeatherSkyDome"));
					DomeComp->SetupAttachment(Root);
					DomeComp->SetAbsolute(false, true, true);
					DomeComp->SetWorldRotation(FRotator::ZeroRotator);
					DomeComp->SetWorldScale3D(FVector(18000.0));
					DomeComp->SetStaticMesh(SkyMesh);
					DomeComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
					DomeComp->SetGenerateOverlapEvents(false);
					DomeComp->SetCastShadow(false);
					DomeComp->bCastDynamicShadow = false;
					DomeComp->bCastStaticShadow = false;
					DomeComp->bReceivesDecals = false;
					DomeComp->bAffectDistanceFieldLighting = false;
					DomeComp->bAffectDynamicIndirectLighting = false;
					DomeComp->bVisibleInRayTracing = false;
					DomeComp->SetBoundsScale(10.0f);
					SkyDomeMID = UMaterialInstanceDynamic::Create(SkyBaseMat, this);
					if (SkyDomeMID)
					{
						DomeComp->SetMaterial(0, SkyDomeMID);
					}
					DomeComp->SetVisibility(false);
					DomeComp->RegisterComponent();
					RuntimeSkyDomeComponent = DomeComp;
				}
			}

			UPostProcessComponent* PPComp = NewObject<UPostProcessComponent>(Rig, TEXT("WeatherPostProcess"));
			PPComp->SetupAttachment(Root);
			PPComp->bUnbound = true;
			PPComp->Priority = -10.0f;
			PPComp->BlendWeight = 1.0f;
			PPComp->bEnabled = true;
			PPComp->RegisterComponent();
			RuntimePostProcessComponent = PPComp;

			if (ActiveProfile && !ActiveProfile->RainNiagaraSystem.IsNull())
			{
				if (UNiagaraSystem* RainSys = ActiveProfile->RainNiagaraSystem.LoadSynchronous())
				{
					UNiagaraComponent* RainComp = NewObject<UNiagaraComponent>(Rig, TEXT("RainNiagara"));
					RainComp->SetupAttachment(Root);
					RainComp->SetAutoActivate(false);
					RainComp->SetAsset(RainSys);
					RainComp->RegisterComponent();
					RainNiagaraComponent = RainComp;
				}
			}

			if (ActiveProfile && !ActiveProfile->SnowNiagaraSystem.IsNull())
			{
				if (UNiagaraSystem* SnowSys = ActiveProfile->SnowNiagaraSystem.LoadSynchronous())
				{
					UNiagaraComponent* SnowComp = NewObject<UNiagaraComponent>(Rig, TEXT("SnowNiagara"));
					SnowComp->SetupAttachment(Root);
					SnowComp->SetAutoActivate(false);
					SnowComp->SetAsset(SnowSys);
					SnowComp->RegisterComponent();
					SnowNiagaraComponent = SnowComp;
				}
			}
		}

		// Spawn optional looping environmental audio beds when audio is enabled.
		if (!IsRunningDedicatedServer() && FApp::CanEverRender() && ActiveProfile)
		{
			auto MakeLoopAudio = [Rig, Root](const TSoftObjectPtr<USoundBase>& SoundRef, const TCHAR* Name) -> UAudioComponent*
			{
				if (SoundRef.IsNull())
				{
					return nullptr;
				}
				USoundBase* Sound = SoundRef.LoadSynchronous();
				if (!Sound)
				{
					return nullptr;
				}
				UAudioComponent* Comp = NewObject<UAudioComponent>(Rig, Name);
				Comp->SetupAttachment(Root);
				Comp->bAutoActivate = false;
				Comp->bIsUISound = false;
				Comp->bAllowSpatialization = false;
				Comp->SetSound(Sound);
				Comp->SetVolumeMultiplier(0.001f);
				Comp->RegisterComponent();
				return Comp;
			};

			WindCalmAudioComponent = MakeLoopAudio(ActiveProfile->WindCalmLoopSound, TEXT("WindCalmAudio"));
			WindStrongAudioComponent = MakeLoopAudio(ActiveProfile->WindStrongLoopSound, TEXT("WindStrongAudio"));
			RainLightAudioComponent = MakeLoopAudio(ActiveProfile->RainLightLoopSound, TEXT("RainLightAudio"));
			RainHeavyAudioComponent = MakeLoopAudio(ActiveProfile->RainHeavyLoopSound, TEXT("RainHeavyAudio"));
		}
	}
}

void UHuntWeatherSubsystem::DestroyRuntimePresentationActors()
{
	auto SafeDestroy = [](auto& WeakActor)
	{
		if (AActor* Actor = WeakActor.Get())
		{
			if (!Actor->IsActorBeingDestroyed())
			{
				Actor->Destroy();
			}
		}
		WeakActor.Reset();
	};

	SafeDestroy(RuntimeRigActor);
	SafeDestroy(OwnedMoonLight);
	SafeDestroy(OwnedVolumetricCloud);
	SafeDestroy(OwnedHeightFog);
	SafeDestroy(OwnedWindSource);

	RuntimeSkyDomeComponent.Reset();
	RuntimePostProcessComponent.Reset();
	RainNiagaraComponent.Reset();
	SnowNiagaraComponent.Reset();
	WindCalmAudioComponent.Reset();
	WindStrongAudioComponent.Reset();
	RainLightAudioComponent.Reset();
	RainHeavyAudioComponent.Reset();
	bRuntimePresentationInitialized = false;
}

void UHuntWeatherSubsystem::AdvanceSimulation(float InDeltaSeconds)
{
	EnsureProfileLoaded();
	if (!ActiveProfile)
	{
		return;
	}

	const float Dt = FMath::Max(0.0f, InDeltaSeconds);
	SimulationTimeSeconds += static_cast<double>(Dt);

	// 1. Advance time of day.
	if (bTimeProgressionEnabled && Dt > 0.0f && TimeScale > 0.0f)
	{
		const float DeltaHours = (Dt * TimeScale) / 3600.0f;
		float NewHours = CurrentSnapshot.TimeOfDayHours + DeltaHours;
		while (NewHours >= 24.0f)
		{
			NewHours -= 24.0f;
			++CurrentSnapshot.DayNumber;
		}
		CurrentSnapshot.TimeOfDayHours = NewHours;

		const int32 CurrentHour = FMath::FloorToInt(CurrentSnapshot.TimeOfDayHours);
		if (CurrentHour != LastBroadcastHour)
		{
			LastBroadcastHour = CurrentHour;
			OnTimeHourChanged.Broadcast(CurrentHour, CurrentSnapshot.DayNumber);
		}
	}

	// 2. Advance Markov weather state machine & smooth transitions.
	if (CurrentSnapshot.CurrentWeather != CurrentSnapshot.TargetWeather)
	{
		if (Dt > 0.0f)
		{
			TransitionElapsedSeconds += Dt;
		}
		const float SafeDuration = FMath::Max(0.1f, TransitionDurationSeconds);
		const float LinearAlpha = FMath::Clamp(TransitionElapsedSeconds / SafeDuration, 0.0f, 1.0f);
		CurrentSnapshot.TransitionAlpha = FMath::SmoothStep(0.0f, 1.0f, LinearAlpha);

		if (LinearAlpha >= 1.0f)
		{
			const EHuntWeatherType PreviousWeather = CurrentSnapshot.CurrentWeather;
			CurrentSnapshot.CurrentWeather = CurrentSnapshot.TargetWeather;
			CurrentSnapshot.TransitionAlpha = 0.0f;
			TransitionElapsedSeconds = 0.0f;

			if (const FHuntWeatherPresetEntry* NewPreset = ActiveProfile->FindPreset(CurrentSnapshot.CurrentWeather))
			{
				RemainingStateDurationSeconds = WeatherRng.FRandRange(
					NewPreset->MinDurationRealSeconds,
					FMath::Max(NewPreset->MinDurationRealSeconds, NewPreset->MaxDurationRealSeconds));
				ScheduleNextLightningCountdown(NewPreset->Visual);
			}
			else
			{
				RemainingStateDurationSeconds = 300.0f;
			}

			OnWeatherChanged.Broadcast(CurrentSnapshot.CurrentWeather, PreviousWeather);
		}
	}
	else if (bDynamicWeatherEnabled && Dt > 0.0f)
	{
		RemainingStateDurationSeconds -= Dt;
		if (RemainingStateDurationSeconds <= 0.0f)
		{
			SelectNextWeatherTransition();
		}
	}

	// 3. Evaluate blended preset parameters.
	FHuntWeatherVisualSettings Visual;
	FHuntWeatherWindSettings Wind;
	FHuntWeatherAtmosphereSettings Atmo;
	EvaluateBlendedPresets(Visual, Wind, Atmo);

	// 4. Evaluate solar and lunar arcs.
	FVector SunLightDir = FVector(0.0, 0.0, -1.0);
	EvaluateSolarArc(
		CurrentSnapshot.TimeOfDayHours,
		CurrentSnapshot.SunElevationDeg,
		CurrentSnapshot.SunAzimuthDeg,
		SunLightDir);
	FVector MoonLightDir = FVector(0.0, 0.0, -1.0);
	EvaluateMoonArc(
		CurrentSnapshot.TimeOfDayHours,
		CurrentSnapshot.MoonElevationDeg,
		CurrentSnapshot.MoonAzimuthDeg,
		MoonLightDir);
	CurrentSnapshot.bIsNight = (CurrentSnapshot.SunElevationDeg < -6.0f);

	// 5. Evaluate wind & deterministic multi-octave gusts.
	if (bHasWindOverride)
	{
		CurrentSnapshot.WindAzimuthDeg = OverrideWindAzimuthDeg;
		CurrentSnapshot.WindDirection = DirectionFromAzimuthDeg(OverrideWindAzimuthDeg);
		CurrentSnapshot.WindSpeedMps = OverrideWindSpeedMps;
		CurrentSnapshot.GustFactor = 0.0f;
		CurrentSnapshot.WindTurbulence = OverrideWindSpeedMps > 0.1f ? FMath::Clamp(OverrideWindSpeedMps / 20.0f, 0.05f, 1.0f) : 0.0f;
	}
	else
	{
		// Gentle prevailing wind drift (~0.4 deg/s max) driven by low-frequency deterministic waves.
		if (Dt > 0.0f)
		{
			const float DriftRateDegPerSec = 0.35f * FMath::Sin(static_cast<float>(SimulationTimeSeconds * 0.017) + static_cast<float>(CurrentSeed % 97));
			PrevailingWindAzimuthDeg = HuntWeatherInternal::WrapDegrees360(PrevailingWindAzimuthDeg + DriftRateDegPerSec * Dt);
		}

		const double T = SimulationTimeSeconds;
		const double Freq = static_cast<double>(FMath::Max(0.01f, Wind.GustFrequencyHz));
		const double GustWave =
			0.55 * FMath::Sin(UE_TWO_PI * Freq * T) +
			0.30 * FMath::Sin(UE_TWO_PI * 1.73 * Freq * T + 1.15) +
			0.15 * FMath::Sin(UE_TWO_PI * 3.11 * Freq * T + 2.40);
		const float GustNorm = FMath::Clamp(static_cast<float>(0.5 * (GustWave + 1.0)), 0.0f, 1.0f);
		CurrentSnapshot.GustFactor = FMath::Pow(GustNorm, 1.35f);

		const float DirWobble = Wind.DirectionVarianceDeg *
			static_cast<float>(0.6 * FMath::Sin(0.31 * T + 0.4) + 0.4 * FMath::Sin(0.79 * T + 1.7));
		CurrentSnapshot.WindAzimuthDeg = HuntWeatherInternal::WrapDegrees360(PrevailingWindAzimuthDeg + DirWobble);
		CurrentSnapshot.WindDirection = DirectionFromAzimuthDeg(CurrentSnapshot.WindAzimuthDeg);
		CurrentSnapshot.WindSpeedMps = FMath::Max(0.0f, Wind.BaseSpeedMps + Wind.GustSpeedAddMps * CurrentSnapshot.GustFactor);
		CurrentSnapshot.WindTurbulence = Wind.Turbulence;
	}

	CurrentSnapshot.WindVelocityMps = CurrentSnapshot.WindDirection * CurrentSnapshot.WindSpeedMps;
	CurrentSnapshot.WindVelocityCmPerSec = CurrentSnapshot.WindVelocityMps * 100.0f;

	// 6. Evaluate temperature, humidity, pressure, precipitation, wetness, and snow accumulation.
	const float BaseDiurnalTemp = ActiveProfile->EvaluateBaseDiurnalTemperatureC(CurrentSnapshot.TimeOfDayHours);
	CurrentSnapshot.TemperatureC = BaseDiurnalTemp + Atmo.TemperatureOffsetC;
	CurrentSnapshot.Humidity = Atmo.Humidity;
	CurrentSnapshot.BarometricPressureHPa = Atmo.BarometricPressureHPa;
	CurrentSnapshot.RainIntensity = Visual.RainIntensity;
	CurrentSnapshot.SnowIntensity = Visual.SnowIntensity;
	CurrentSnapshot.PrecipitationIntensity = FMath::Clamp(Visual.RainIntensity + Visual.SnowIntensity, 0.0f, 1.0f);
	CurrentSnapshot.CloudCoverage = Visual.CloudCoverage;
	CurrentSnapshot.FogDensity = Visual.FogDensity;

	const float DaylightFactor = FMath::Clamp((CurrentSnapshot.SunElevationDeg + 6.0f) / 24.0f, 0.0f, 1.0f);
	if (Dt > 0.0f)
	{
		// Surface wetness rises in rain, dries with sun, wind, and warm temperatures.
		if (CurrentSnapshot.RainIntensity > 0.02f && CurrentSnapshot.SurfaceWetness < Visual.TargetWetness)
		{
			const float Rate = ActiveProfile->WetnessAccumulationRate * FMath::Max(0.25f, CurrentSnapshot.RainIntensity);
			CurrentSnapshot.SurfaceWetness = FMath::Min(Visual.TargetWetness, CurrentSnapshot.SurfaceWetness + Rate * Dt);
		}
		else if (CurrentSnapshot.SurfaceWetness > Visual.TargetWetness)
		{
			const float TempFactor = FMath::Clamp((CurrentSnapshot.TemperatureC + 5.0f) / 20.0f, 0.2f, 2.0f);
			const float DryBoost = (0.55f + 0.55f * DaylightFactor * (1.0f - CurrentSnapshot.CloudCoverage * 0.6f) + 0.05f * CurrentSnapshot.WindSpeedMps) * TempFactor;
			const float Rate = ActiveProfile->WetnessDryingRate * DryBoost;
			CurrentSnapshot.SurfaceWetness = FMath::Max(Visual.TargetWetness, CurrentSnapshot.SurfaceWetness - Rate * Dt);
		}
		else if (CurrentSnapshot.SurfaceWetness < Visual.TargetWetness)
		{
			CurrentSnapshot.SurfaceWetness = FMath::Min(Visual.TargetWetness, CurrentSnapshot.SurfaceWetness + ActiveProfile->WetnessAccumulationRate * 0.25f * Dt);
		}

		// Snow accumulates in snowfall at or near freezing, melts when above 0.5 C.
		if (CurrentSnapshot.SnowIntensity > 0.02f && CurrentSnapshot.TemperatureC <= 1.5f)
		{
			const float Rate = ActiveProfile->SnowAccumulationRate * CurrentSnapshot.SnowIntensity;
			CurrentSnapshot.SnowAccumulation = FMath::Min(Visual.TargetSnowAccumulation, CurrentSnapshot.SnowAccumulation + Rate * Dt);
		}
		else if (CurrentSnapshot.SnowAccumulation > 0.0f && CurrentSnapshot.TemperatureC > 0.5f)
		{
			const float WarmthScale = (CurrentSnapshot.TemperatureC - 0.5f) / 10.0f;
			const float Rate = ActiveProfile->SnowMeltingRate * FMath::Max(0.1f, WarmthScale);
			CurrentSnapshot.SnowAccumulation = FMath::Max(0.0f, CurrentSnapshot.SnowAccumulation - Rate * Dt);
		}
	}

	// 7. Lightning scheduling, flash envelope, and delayed thunder queue.
	if (Dt > 0.0f)
	{
		TimeSinceLastLightningSec += Dt;
		if (Visual.LightningFrequencyPerMin > 0.01f)
		{
			NextLightningCountdownSec -= Dt;
			if (NextLightningCountdownSec <= 0.0f)
			{
				TriggerLightningStrike();
				ScheduleNextLightningCountdown(Visual);
			}
		}

		for (int32 Index = PendingThunders.Num() - 1; Index >= 0; --Index)
		{
			FPendingThunderEvent& Event = PendingThunders[Index];
			Event.RemainingDelaySeconds -= Dt;
			if (Event.RemainingDelaySeconds <= 0.0f)
			{
				// Play thunder sound scaled by strike distance.
				if (bPresentationEnabled && !IsRunningDedicatedServer() && FApp::CanEverRender() && ActiveProfile->ThunderSounds.Num() > 0)
				{
					const int32 SoundIdx = WeatherRng.RandRange(0, ActiveProfile->ThunderSounds.Num() - 1);
					if (USoundBase* ThunderSound = ActiveProfile->ThunderSounds[SoundIdx].LoadSynchronous())
					{
						if (UWorld* World = GetWorld())
						{
							const float DistNorm = FMath::Clamp((Event.DistanceMeters - 300.0f) / 3500.0f, 0.0f, 1.0f);
							const float Volume = FMath::Lerp(0.95f, 0.25f, DistNorm) * FMath::Clamp(Event.Intensity, 0.5f, 1.2f);
							const float Pitch = FMath::Lerp(1.06f, 0.78f, DistNorm);
							UGameplayStatics::PlaySound2D(World, ThunderSound, Volume, Pitch);
						}
					}
				}
				PendingThunders.RemoveAtSwap(Index);
			}
		}
	}
	CurrentSnapshot.LightningFlashAlpha = EvaluateLightningFlashEnvelope(TimeSinceLastLightningSec) * ActiveLightningIntensity;

	// 8. Derive hunting gameplay metrics (visibility, ambient noise masking, scent, track washout, footsteps).
	const float NightVisFactor = FMath::Lerp(0.28f, 1.0f, DaylightFactor);
	CurrentSnapshot.VisibilityMeters = FMath::Max(25.0f, Atmo.VisibilityDistanceMeters * NightVisFactor);

	const float WindNoiseContribution = FMath::Clamp(CurrentSnapshot.WindSpeedMps / 18.0f, 0.0f, 0.45f);
	const float ThunderBoost = CurrentSnapshot.LightningFlashAlpha * 0.25f;
	CurrentSnapshot.AmbientNoiseLevel = FMath::Clamp(
		FMath::Max(Atmo.AmbientNoiseLevel, WindNoiseContribution) + ThunderBoost,
		0.0f,
		1.0f);

	CurrentSnapshot.ScentDispersionScale = Atmo.ScentDispersionScale;
	CurrentSnapshot.TrackWashoutRatePerSec = Atmo.TrackWashoutRatePerHour / 3600.0f;

	// Surface wetness and snow cover smoothly dampen footstep loudness even after precipitation stops.
	const float SurfaceQuietBonus = FMath::Max(CurrentSnapshot.SurfaceWetness * 0.22f, CurrentSnapshot.SnowAccumulation * 0.28f);
	CurrentSnapshot.FootstepNoiseScale = FMath::Clamp(Atmo.FootstepNoiseScale * (1.0f - SurfaceQuietBonus * 0.5f), 0.35f, 1.5f);

	// 9. Synchronize scene presentation, MPCs, Niagara precipitation, and audio beds.
	if (bPresentationEnabled)
	{
		UpdatePresentation(Dt, Visual, SunLightDir, MoonLightDir);
	}
}

void UHuntWeatherSubsystem::EvaluateBlendedPresets(
	FHuntWeatherVisualSettings& OutVisual,
	FHuntWeatherWindSettings& OutWind,
	FHuntWeatherAtmosphereSettings& OutAtmo) const
{
	const FHuntWeatherPresetEntry* FromPreset = ActiveProfile ? ActiveProfile->FindPreset(CurrentSnapshot.CurrentWeather) : nullptr;
	const FHuntWeatherPresetEntry* ToPreset = ActiveProfile ? ActiveProfile->FindPreset(CurrentSnapshot.TargetWeather) : nullptr;

	if (!FromPreset)
	{
		return;
	}

	if (!ToPreset || CurrentSnapshot.CurrentWeather == CurrentSnapshot.TargetWeather || CurrentSnapshot.TransitionAlpha <= KINDA_SMALL_NUMBER)
	{
		OutVisual = FromPreset->Visual;
		OutWind = FromPreset->Wind;
		OutAtmo = FromPreset->Atmosphere;
	}
	else
	{
		const float Alpha = CurrentSnapshot.TransitionAlpha;
		OutVisual = FHuntWeatherVisualSettings::Lerp(FromPreset->Visual, ToPreset->Visual, Alpha);
		OutWind = FHuntWeatherWindSettings::Lerp(FromPreset->Wind, ToPreset->Wind, Alpha);
		OutAtmo = FHuntWeatherAtmosphereSettings::Lerp(FromPreset->Atmosphere, ToPreset->Atmosphere, Alpha);
	}

	if (VisualOverrides.bOverrideCloudCoverage)
	{
		const float C = FMath::Clamp(VisualOverrides.CloudCoverage, 0.0f, 1.0f);
		OutVisual.CloudCoverage = C;
		OutVisual.CloudDensity = FMath::Lerp(0.008f, 0.028f, C);
		OutVisual.SunIntensityScale = FMath::Lerp(1.0f, 0.16f, FMath::Pow(C, 1.35f));
		OutVisual.SunCloudShadowStrength = FMath::Lerp(0.25f, 0.82f, C);
		OutVisual.CloudAmbientOcclusionStrength = FMath::Lerp(0.10f, 0.34f, C);
		OutVisual.LightShaftIntensity *= FMath::Clamp(1.0f - C * 1.15f, 0.0f, 1.0f);
		OutVisual.CloudTypeWeights = FMath::Lerp(
			FLinearColor(0.20f, 0.35f, 1.40f, 0.45f),
			FLinearColor(1.15f, 1.35f, 1.05f, 0.20f),
			FMath::SmoothStep(0.35f, 0.90f, C));
		OutVisual.CloudPhaseControls = FMath::Lerp(
			FLinearColor(0.76f, -0.22f, 0.52f, 1.0f),
			FLinearColor(0.42f, -0.20f, 0.44f, 1.0f),
			C);
		OutVisual.CloudMultiscatterControls = FMath::Lerp(
			FLinearColor(0.75f, 0.45f, 0.52f, 1.0f),
			FLinearColor(0.68f, 0.50f, 0.42f, 1.0f),
			C);
	}

	if (VisualOverrides.bOverrideFogDensity)
	{
		const float F = FMath::Clamp(VisualOverrides.FogDensity, 0.0005f, 0.040f);
		const float FogNorm = FMath::Clamp((F - 0.0005f) / 0.0395f, 0.0f, 1.0f);
		OutVisual.FogDensity = F;
		OutVisual.SecondFogDensity = F * 0.55f;
		OutVisual.FogMaxOpacity = FMath::Lerp(0.45f, 1.0f, FMath::Sqrt(FogNorm));
		OutVisual.FogStartDistance = FMath::Lerp(3500.0f, 400.0f, FMath::Sqrt(FogNorm));
		OutVisual.LocalFogIntensityScale = FMath::Lerp(0.15f, 1.40f, FogNorm);
		OutVisual.GroundFogDensity = FMath::Lerp(0.002f, 0.018f, FogNorm);
		OutAtmo.VisibilityDistanceMeters = FMath::Lerp(3500.0f, 110.0f, FMath::Pow(FogNorm, 0.55f));
	}

	if (VisualOverrides.bOverrideRainIntensity)
	{
		const float R = FMath::Clamp(VisualOverrides.RainIntensity, 0.0f, 1.0f);
		OutVisual.RainIntensity = R;
		OutVisual.TargetWetness = FMath::Max(OutVisual.TargetWetness, R);
	}

	if (VisualOverrides.bOverrideSnowIntensity)
	{
		const float S = FMath::Clamp(VisualOverrides.SnowIntensity, 0.0f, 1.0f);
		OutVisual.SnowIntensity = S;
		OutVisual.TargetSnowAccumulation = FMath::Max(OutVisual.TargetSnowAccumulation, S);
	}
}

void UHuntWeatherSubsystem::SelectNextWeatherTransition()
{
	const FHuntWeatherPresetEntry* CurrentPreset = ActiveProfile ? ActiveProfile->FindPreset(CurrentSnapshot.CurrentWeather) : nullptr;
	if (!CurrentPreset || CurrentPreset->Transitions.IsEmpty())
	{
		RemainingStateDurationSeconds = 300.0f;
		return;
	}

	float TotalWeight = 0.0f;
	for (const FHuntWeatherTransitionRule& Rule : CurrentPreset->Transitions)
	{
		TotalWeight += FMath::Max(0.0f, Rule.Weight);
	}

	if (TotalWeight <= KINDA_SMALL_NUMBER)
	{
		RemainingStateDurationSeconds = 300.0f;
		return;
	}

	float Pick = WeatherRng.FRandRange(0.0f, TotalWeight);
	const FHuntWeatherTransitionRule* SelectedRule = &CurrentPreset->Transitions.Last();
	for (const FHuntWeatherTransitionRule& Rule : CurrentPreset->Transitions)
	{
		const float W = FMath::Max(0.0f, Rule.Weight);
		if (Pick <= W)
		{
			SelectedRule = &Rule;
			break;
		}
		Pick -= W;
	}

	if (SelectedRule->TargetWeather == CurrentSnapshot.CurrentWeather)
	{
		RemainingStateDurationSeconds = WeatherRng.FRandRange(
			CurrentPreset->MinDurationRealSeconds,
			FMath::Max(CurrentPreset->MinDurationRealSeconds, CurrentPreset->MaxDurationRealSeconds));
		return;
	}

	SetWeather(SelectedRule->TargetWeather, SelectedRule->TransitionDurationSeconds);
}

void UHuntWeatherSubsystem::ScheduleNextLightningCountdown(const FHuntWeatherVisualSettings& InVisual)
{
	if (InVisual.LightningFrequencyPerMin <= 0.01f)
	{
		NextLightningCountdownSec = 30.0f;
		return;
	}

	const float MeanIntervalSec = 60.0f / InVisual.LightningFrequencyPerMin;
	const float MinInterval = FMath::Max(1.0f, InVisual.LightningMinIntervalSec);
	const float MaxInterval = FMath::Max(MinInterval + 2.0f, MeanIntervalSec * 1.75f);
	NextLightningCountdownSec = WeatherRng.FRandRange(MinInterval, MaxInterval);
}

void UHuntWeatherSubsystem::TriggerLightningStrike(float InDistanceMeters, float InAzimuthDeg)
{
	const float DistanceMeters = InDistanceMeters > 0.0f
		? FMath::Clamp(InDistanceMeters, 150.0f, 10000.0f)
		: WeatherRng.FRandRange(450.0f, 3600.0f);
	const float AzimuthDeg = InAzimuthDeg >= 0.0f
		? HuntWeatherInternal::WrapDegrees360(InAzimuthDeg)
		: WeatherRng.FRandRange(0.0f, 360.0f);

	FVector ReferenceOrigin = FVector::ZeroVector;
	if (const UWorld* World = GetWorld())
	{
		if (const APlayerController* PC = World->GetFirstPlayerController())
		{
			FRotator UnusedRot;
			PC->GetPlayerViewPoint(ReferenceOrigin, UnusedRot);
		}
	}

	const FVector HorizontalDir = DirectionFromAzimuthDeg(AzimuthDeg);
	const FVector StrikeLocation = ReferenceOrigin + HorizontalDir * (DistanceMeters * 100.0f) + FVector(0.0, 0.0, 80000.0);
	const float Intensity = WeatherRng.FRandRange(0.75f, 1.0f);
	const float ThunderDelaySec = DistanceMeters / SpeedOfSoundMps;

	TimeSinceLastLightningSec = 0.0f;
	ActiveLightningIntensity = Intensity;
	CurrentSnapshot.LightningFlashAlpha = EvaluateLightningFlashEnvelope(0.0f) * ActiveLightningIntensity;

	FPendingThunderEvent Thunder;
	Thunder.StrikeLocation = StrikeLocation;
	Thunder.DistanceMeters = DistanceMeters;
	Thunder.Intensity = Intensity;
	Thunder.RemainingDelaySeconds = ThunderDelaySec;
	PendingThunders.Add(Thunder);

	OnLightningStrike.Broadcast(StrikeLocation, Intensity, ThunderDelaySec);
	UE_LOG(
		LogHuntWorld,
		Verbose,
		TEXT("Lightning strike at %.0f m (bearing %.0f deg), thunder arriving in %.2f s."),
		DistanceMeters,
		AzimuthDeg,
		ThunderDelaySec);
}

float UHuntWeatherSubsystem::EvaluateLightningFlashEnvelope(float InElapsedSinceStrike) const
{
	if (InElapsedSinceStrike < 0.0f || InElapsedSinceStrike > 0.55f)
	{
		return 0.0f;
	}

	// Realistic double-stroke lightning flash: sharp initial peak at 0.03s, brief restrike at 0.17s, fast decay.
	const float PrimaryPeak = FMath::Exp(-FMath::Square((InElapsedSinceStrike - 0.03f) / 0.045f));
	const float RestrikePeak = 0.72f * FMath::Exp(-FMath::Square((InElapsedSinceStrike - 0.17f) / 0.065f));
	const float TailFade = 1.0f - FMath::SmoothStep(0.30f, 0.55f, InElapsedSinceStrike);
	return FMath::Clamp(FMath::Max(PrimaryPeak, RestrikePeak) * TailFade, 0.0f, 1.0f);
}

void UHuntWeatherSubsystem::EvaluateSolarArc(
	float InTimeHours,
	float& OutElevationDeg,
	float& OutAzimuthDeg,
	FVector& OutLightDirection) const
{
	const float LatDeg = ActiveProfile ? ActiveProfile->LatitudeDegrees : 45.62f;
	const int32 DayOfYear = ActiveProfile ? ActiveProfile->DayOfYear : 265;
	const float NorthYawOffset = ActiveProfile ? ActiveProfile->WorldNorthYawOffsetDeg : -90.0f;

	const float LatRad = FMath::DegreesToRadians(LatDeg);
	const float DeclinationRad = FMath::DegreesToRadians(
		23.44f * FMath::Sin(UE_TWO_PI * static_cast<float>(DayOfYear - 81) / 365.0f));
	const float HourAngleRad = FMath::DegreesToRadians((InTimeHours - 12.0f) * 15.0f);

	const float SinElev = FMath::Clamp(
		FMath::Sin(LatRad) * FMath::Sin(DeclinationRad) +
		FMath::Cos(LatRad) * FMath::Cos(DeclinationRad) * FMath::Cos(HourAngleRad),
		-1.0f,
		1.0f);
	const float ElevRad = FMath::Asin(SinElev);
	OutElevationDeg = FMath::RadiansToDegrees(ElevRad);

	const float CosElev = FMath::Max(0.001f, FMath::Cos(ElevRad));
	const float CosAzimuth = FMath::Clamp(
		(FMath::Sin(DeclinationRad) - FMath::Sin(LatRad) * SinElev) / (FMath::Cos(LatRad) * CosElev),
		-1.0f,
		1.0f);
	float AzimuthDeg = FMath::RadiansToDegrees(FMath::Acos(CosAzimuth));
	if (FMath::Sin(HourAngleRad) > 0.0f)
	{
		AzimuthDeg = 360.0f - AzimuthDeg;
	}
	OutAzimuthDeg = HuntWeatherInternal::WrapDegrees360(AzimuthDeg);

	// Convert astronomical azimuth (0=North, 90=East, clockwise) to UE world direction FROM sun TO ground.
	const float WorldYawRad = FMath::DegreesToRadians(NorthYawOffset + OutAzimuthDeg);
	const FVector DirectionToSun(
		FMath::Cos(ElevRad) * FMath::Cos(WorldYawRad),
		FMath::Cos(ElevRad) * FMath::Sin(WorldYawRad),
		FMath::Sin(ElevRad));
	OutLightDirection = -DirectionToSun.GetSafeNormal();
}

void UHuntWeatherSubsystem::EvaluateMoonArc(
	float InTimeHours,
	float& OutElevationDeg,
	float& OutAzimuthDeg,
	FVector& OutLightDirection) const
{
	const float LatDeg = ActiveProfile ? ActiveProfile->LatitudeDegrees : 45.62f;
	const int32 DayOfYear = ActiveProfile ? ActiveProfile->DayOfYear : 265;
	const float NorthYawOffset = ActiveProfile ? ActiveProfile->WorldNorthYawOffsetDeg : -90.0f;

	// Opposite the sun with a gentle lunar orbital inclination (~+7 deg) and slow 50-minute daily progression
	// so the moon rises cleanly at dusk, arcs across the southern Montana sky near 40-48 deg at midnight, and sets near dawn.
	const float DailyLagHours = FMath::Fmod(static_cast<float>(FMath::Max(0, CurrentSnapshot.DayNumber - 1)) * 0.8f, 24.0f);
	const float MoonClockHours = FMath::Fmod(FMath::Fmod(InTimeHours + 12.0f - DailyLagHours, 24.0f) + 24.0f, 24.0f);

	const float LatRad = FMath::DegreesToRadians(LatDeg);
	const float SunDeclDeg = 23.44f * FMath::Sin(UE_TWO_PI * static_cast<float>(DayOfYear - 81) / 365.0f);
	const float MoonDeclRad = FMath::DegreesToRadians(FMath::Clamp(-SunDeclDeg + 6.5f, -24.0f, 24.0f));
	const float HourAngleRad = FMath::DegreesToRadians((MoonClockHours - 12.0f) * 15.0f);

	const float SinElev = FMath::Clamp(
		FMath::Sin(LatRad) * FMath::Sin(MoonDeclRad) +
		FMath::Cos(LatRad) * FMath::Cos(MoonDeclRad) * FMath::Cos(HourAngleRad),
		-1.0f,
		1.0f);
	const float ElevRad = FMath::Asin(SinElev);
	OutElevationDeg = FMath::RadiansToDegrees(ElevRad);

	const float CosElev = FMath::Max(0.001f, FMath::Cos(ElevRad));
	const float CosAzimuth = FMath::Clamp(
		(FMath::Sin(MoonDeclRad) - FMath::Sin(LatRad) * SinElev) / (FMath::Cos(LatRad) * CosElev),
		-1.0f,
		1.0f);
	float AzimuthDeg = FMath::RadiansToDegrees(FMath::Acos(CosAzimuth));
	if (FMath::Sin(HourAngleRad) > 0.0f)
	{
		AzimuthDeg = 360.0f - AzimuthDeg;
	}
	OutAzimuthDeg = HuntWeatherInternal::WrapDegrees360(AzimuthDeg);

	const float WorldYawRad = FMath::DegreesToRadians(NorthYawOffset + OutAzimuthDeg);
	const FVector DirectionToMoon(
		FMath::Cos(ElevRad) * FMath::Cos(WorldYawRad),
		FMath::Cos(ElevRad) * FMath::Sin(WorldYawRad),
		FMath::Sin(ElevRad));
	OutLightDirection = -DirectionToMoon.GetSafeNormal();
}

FVector UHuntWeatherSubsystem::DirectionFromAzimuthDeg(float InAzimuthDeg) const
{
	const float NorthYawOffset = ActiveProfile ? ActiveProfile->WorldNorthYawOffsetDeg : -90.0f;
	const float WorldYawRad = FMath::DegreesToRadians(NorthYawOffset + InAzimuthDeg);
	return FVector(FMath::Cos(WorldYawRad), FMath::Sin(WorldYawRad), 0.0).GetSafeNormal();
}

float UHuntWeatherSubsystem::MeasureOverheadShelterAtLocation(const FVector& InWorldLocation) const
{
	const UWorld* World = GetWorld();
	if (!World)
	{
		return 0.0f;
	}

	const FVector Start = InWorldLocation + FVector(0.0, 0.0, 110.0);
	const FVector End = Start + FVector(0.0, 0.0, 2600.0);
	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(HuntWeatherShelter), false);
	if (const APlayerController* PC = World->GetFirstPlayerController())
	{
		if (const APawn* Pawn = PC->GetPawn())
		{
			QueryParams.AddIgnoredActor(Pawn);
		}
	}

	FHitResult Hit;
	if (!World->LineTraceSingleByChannel(Hit, Start, End, ECC_Visibility, QueryParams))
	{
		return 0.0f;
	}

	// Solid close roof/overhang (< 6 m) gives near-total shelter; high conifer canopy (6..26 m) gives partial shelter.
	const float HitDistCm = Hit.Distance;
	if (HitDistCm < 600.0f)
	{
		return 0.95f;
	}
	return FMath::Lerp(0.65f, 0.35f, FMath::Clamp((HitDistCm - 600.0f) / 2000.0f, 0.0f, 1.0f));
}

FVector UHuntWeatherSubsystem::GetWindVelocityAtLocationMps(const FVector& InWorldLocation, bool bInIncludeSpatialGusts) const
{
	if (CurrentSnapshot.WindSpeedMps <= KINDA_SMALL_NUMBER)
	{
		return FVector::ZeroVector;
	}

	// Elevation wind shear: wind intensifies on high ridges and calms slightly in valley floors.
	const float DatumZ = ActiveProfile ? ActiveProfile->ElevationDatumZCm : 84000.0f;
	const float DeltaKm = static_cast<float>((InWorldLocation.Z - DatumZ) / 100000.0);
	const float ElevationScale = FMath::Clamp(1.0f + DeltaKm * 0.45f, 0.72f, 1.65f);

	float SpatialScale = 1.0f;
	if (bInIncludeSpatialGusts && !bHasWindOverride)
	{
		const double ProjCm = FVector::DotProduct(
			FVector(InWorldLocation.X, InWorldLocation.Y, 0.0),
			CurrentSnapshot.WindDirection);
		const double WavePhase = ProjCm * 0.00018 - SimulationTimeSeconds * 0.55;
		const double CrossPhase = (InWorldLocation.X - InWorldLocation.Y) * 0.00011 + SimulationTimeSeconds * 0.23;
		const float Wave = static_cast<float>(0.65 * FMath::Sin(WavePhase) + 0.35 * FMath::Cos(CrossPhase));
		SpatialScale = 1.0f + Wave * 0.22f * FMath::Clamp(CurrentSnapshot.WindTurbulence, 0.1f, 1.0f);
	}

	return CurrentSnapshot.WindVelocityMps * (ElevationScale * SpatialScale);
}

void UHuntWeatherSubsystem::QueryWeatherAtLocation(
	const FVector& InWorldLocation,
	FHuntLocalWeatherQueryResult& OutResult,
	bool bInCheckShelter) const
{
	EnsureProfileLoaded();

	const float DatumZ = ActiveProfile ? ActiveProfile->ElevationDatumZCm : 84000.0f;
	const float LapseRate = ActiveProfile ? ActiveProfile->TemperatureLapseRateCPerKm : 6.5f;
	const float DeltaKm = static_cast<float>((InWorldLocation.Z - DatumZ) / 100000.0);

	OutResult.TemperatureC = CurrentSnapshot.TemperatureC - DeltaKm * LapseRate;
	OutResult.ShelterFactor = bInCheckShelter ? MeasureOverheadShelterAtLocation(InWorldLocation) : 0.0f;
	OutResult.bIsSheltered = (OutResult.ShelterFactor > 0.5f);

	const float WindShelterScale = FMath::Lerp(1.0f, 0.35f, OutResult.ShelterFactor);
	OutResult.LocalWindVelocityMps = GetWindVelocityAtLocationMps(InWorldLocation, true) * WindShelterScale;
	OutResult.LocalWindSpeedMps = static_cast<float>(OutResult.LocalWindVelocityMps.Size());

	const float PrecipExposure = 1.0f - OutResult.ShelterFactor;
	OutResult.EffectiveRainIntensity = CurrentSnapshot.RainIntensity * PrecipExposure;
	OutResult.EffectiveSnowIntensity = CurrentSnapshot.SnowIntensity * PrecipExposure;
	OutResult.EffectiveVisibilityMeters = CurrentSnapshot.VisibilityMeters;
	OutResult.EffectiveAmbientNoiseLevel = CurrentSnapshot.AmbientNoiseLevel * FMath::Lerp(1.0f, 0.72f, OutResult.ShelterFactor);
	OutResult.EffectiveTrackWashoutRatePerSec = CurrentSnapshot.TrackWashoutRatePerSec * PrecipExposure;
	OutResult.EffectiveFootstepNoiseScale = CurrentSnapshot.FootstepNoiseScale;

	OutResult.ScentDriftVelocityMps = OutResult.LocalWindVelocityMps;
	const float SpeedNorm = FMath::Clamp(OutResult.LocalWindSpeedMps / 8.0f, 0.0f, 1.0f);
	const float SpreadFactor = FMath::Clamp(CurrentSnapshot.WindTurbulence * 0.65f + (1.0f - SpeedNorm) * 0.35f, 0.0f, 1.0f);
	OutResult.ScentConeHalfAngleDeg = FMath::Lerp(12.0f, 46.0f, SpreadFactor);
}

FVector UHuntWeatherSubsystem::GetScentDriftVectorAtLocation(const FVector& InWorldLocation, float& OutConeHalfAngleDeg) const
{
	FHuntLocalWeatherQueryResult Local;
	QueryWeatherAtLocation(InWorldLocation, Local, false);
	OutConeHalfAngleDeg = Local.ScentConeHalfAngleDeg;
	return Local.ScentDriftVelocityMps;
}

float UHuntWeatherSubsystem::GetAmbientNoiseMaskingAtLocation(const FVector& InWorldLocation, bool bInCheckShelter) const
{
	FHuntLocalWeatherQueryResult Local;
	QueryWeatherAtLocation(InWorldLocation, Local, bInCheckShelter);
	return Local.EffectiveAmbientNoiseLevel;
}

float UHuntWeatherSubsystem::GetVisibilityDistanceMetersAtLocation(const FVector& InWorldLocation) const
{
	FHuntLocalWeatherQueryResult Local;
	QueryWeatherAtLocation(InWorldLocation, Local, false);
	return Local.EffectiveVisibilityMeters;
}

float UHuntWeatherSubsystem::GetTrackWashoutRateAtLocation(const FVector& InWorldLocation, bool bInCheckShelter) const
{
	FHuntLocalWeatherQueryResult Local;
	QueryWeatherAtLocation(InWorldLocation, Local, bInCheckShelter);
	return Local.EffectiveTrackWashoutRatePerSec;
}

float UHuntWeatherSubsystem::GetFootstepNoiseScaleAtLocation(const FVector& InWorldLocation) const
{
	FHuntLocalWeatherQueryResult Local;
	QueryWeatherAtLocation(InWorldLocation, Local, false);
	return Local.EffectiveFootstepNoiseScale;
}

FHuntWeatherSaveState UHuntWeatherSubsystem::ExportSaveState() const
{
	FHuntWeatherSaveState State;
	State.SchemaVersion = FHuntWeatherSaveState::CurrentSchemaVersion;
	State.RandomSeed = WeatherRng.GetCurrentSeed();
	State.TimeOfDayHours = CurrentSnapshot.TimeOfDayHours;
	State.DayNumber = CurrentSnapshot.DayNumber;
	State.CurrentWeather = CurrentSnapshot.CurrentWeather;
	State.TargetWeather = CurrentSnapshot.TargetWeather;
	State.TransitionAlpha = (CurrentSnapshot.CurrentWeather != CurrentSnapshot.TargetWeather && TransitionDurationSeconds > KINDA_SMALL_NUMBER)
		? FMath::Clamp(TransitionElapsedSeconds / TransitionDurationSeconds, 0.0f, 1.0f)
		: 0.0f;
	State.TransitionDurationSeconds = TransitionDurationSeconds;
	State.RemainingStateDurationSeconds = RemainingStateDurationSeconds;
	State.PrevailingWindAzimuthDeg = PrevailingWindAzimuthDeg;
	State.SurfaceWetness = CurrentSnapshot.SurfaceWetness;
	State.SnowAccumulation = CurrentSnapshot.SnowAccumulation;
	State.bDynamicWeatherEnabled = bDynamicWeatherEnabled;
	State.bTimeProgressionEnabled = bTimeProgressionEnabled;
	return State;
}

bool UHuntWeatherSubsystem::ImportSaveState(const FHuntWeatherSaveState& InState)
{
	if (InState.SchemaVersion != FHuntWeatherSaveState::CurrentSchemaVersion)
	{
		UE_LOG(
			LogHuntWorld,
			Warning,
			TEXT("Rejected FHuntWeatherSaveState with unsupported schema version %d (expected %d)."),
			InState.SchemaVersion,
			FHuntWeatherSaveState::CurrentSchemaVersion);
		return false;
	}

	EnsureProfileLoaded();
	CurrentSeed = InState.RandomSeed;
	WeatherRng.Initialize(CurrentSeed);

	CurrentSnapshot.TimeOfDayHours = FMath::Fmod(FMath::Fmod(InState.TimeOfDayHours, 24.0f) + 24.0f, 24.0f);
	CurrentSnapshot.DayNumber = FMath::Max(1, InState.DayNumber);
	CurrentSnapshot.CurrentWeather = InState.CurrentWeather;
	CurrentSnapshot.TargetWeather = InState.TargetWeather;
	const float LinearAlpha = FMath::Clamp(InState.TransitionAlpha, 0.0f, 1.0f);
	TransitionDurationSeconds = FMath::Max(0.1f, InState.TransitionDurationSeconds);
	TransitionElapsedSeconds = LinearAlpha * TransitionDurationSeconds;
	CurrentSnapshot.TransitionAlpha = FMath::SmoothStep(0.0f, 1.0f, LinearAlpha);
	RemainingStateDurationSeconds = FMath::Max(1.0f, InState.RemainingStateDurationSeconds);
	PrevailingWindAzimuthDeg = HuntWeatherInternal::WrapDegrees360(InState.PrevailingWindAzimuthDeg);
	CurrentSnapshot.SurfaceWetness = FMath::Clamp(InState.SurfaceWetness, 0.0f, 1.0f);
	CurrentSnapshot.SnowAccumulation = FMath::Clamp(InState.SnowAccumulation, 0.0f, 1.0f);
	bDynamicWeatherEnabled = InState.bDynamicWeatherEnabled;
	bTimeProgressionEnabled = InState.bTimeProgressionEnabled;
	bHasWindOverride = false;
	VisualOverrides = FHuntWeatherVisualOverrides();
	LastBroadcastHour = FMath::FloorToInt(CurrentSnapshot.TimeOfDayHours);
	PendingThunders.Reset();

	AdvanceSimulation(0.0f);
	return true;
}

FString UHuntWeatherSubsystem::BuildDebugSummaryString() const
{
	const int32 Hours = FMath::FloorToInt(CurrentSnapshot.TimeOfDayHours);
	const int32 Minutes = FMath::FloorToInt((CurrentSnapshot.TimeOfDayHours - static_cast<float>(Hours)) * 60.0f);

	const FString WeatherName = (CurrentSnapshot.CurrentWeather == CurrentSnapshot.TargetWeather)
		? FString(HuntWeather::LexToString(CurrentSnapshot.CurrentWeather))
		: FString::Printf(
			TEXT("%s -> %s (%.0f%%)"),
			HuntWeather::LexToString(CurrentSnapshot.CurrentWeather),
			HuntWeather::LexToString(CurrentSnapshot.TargetWeather),
			CurrentSnapshot.TransitionAlpha * 100.0f);

	return FString::Printf(
		TEXT("[Hunt Weather] %s | Day %d %02d:%02d (Sun %.1f deg) | %.1f C | Wind %.1f m/s %s (%.0f deg, gust %.0f%%) | Vis %.0f m | Rain %.0f%% Snow %.0f%% Wet %.0f%% | Noise %.2f | Shelter %.0f%%"),
		*WeatherName,
		CurrentSnapshot.DayNumber,
		Hours,
		Minutes,
		CurrentSnapshot.SunElevationDeg,
		CurrentSnapshot.TemperatureC,
		CurrentSnapshot.WindSpeedMps,
		HuntWeather::CompassLabelFromAzimuth(CurrentSnapshot.WindAzimuthDeg),
		CurrentSnapshot.WindAzimuthDeg,
		CurrentSnapshot.GustFactor * 100.0f,
		CurrentSnapshot.VisibilityMeters,
		CurrentSnapshot.RainIntensity * 100.0f,
		CurrentSnapshot.SnowIntensity * 100.0f,
		CurrentSnapshot.SurfaceWetness * 100.0f,
		CurrentSnapshot.AmbientNoiseLevel,
		CachedPlayerShelterFactor * 100.0f);
}

void UHuntWeatherSubsystem::UpdatePresentation(
	float InDeltaSeconds,
	const FHuntWeatherVisualSettings& InVisual,
	const FVector& InSunLightDirection,
	const FVector& InMoonLightDirection)
{
	if (!ActiveProfile)
	{
		return;
	}

	const float SunElev = CurrentSnapshot.SunElevationDeg;
	const float MoonElev = CurrentSnapshot.MoonElevationDeg;
	// Seamless physical Sun -> Civil/Nautical Twilight ("Blue Hour") -> Moonlit Night curves.
	const float SunDayAlpha = FMath::SmoothStep(-1.5f, 8.0f, SunElev);
	const float MoonNightAlpha = 1.0f - FMath::SmoothStep(-7.5f, -1.5f, SunElev);
	const float DaylightAlpha = FMath::SmoothStep(-5.5f, 10.0f, SunElev);
	const float ClearSkyAlpha = 1.0f - FMath::Clamp(InVisual.CloudCoverage * 0.78f, 0.0f, 0.92f);
	const float GoldenHourAlpha =
		FMath::SmoothStep(-1.0f, 3.2f, SunElev) *
		(1.0f - FMath::SmoothStep(8.5f, 20.0f, SunElev)) *
		ClearSkyAlpha;
	const float TwilightAlpha =
		FMath::SmoothStep(-10.5f, -2.8f, SunElev) *
		(1.0f - FMath::SmoothStep(-0.8f, 5.0f, SunElev));
	const float FlashAlpha = CurrentSnapshot.LightningFlashAlpha;

	// 1A. Primary Sun Directional Light (honest sunset to horizon, 0 shadow cost during deep night).
	if (ADirectionalLight* SunActor = CachedSunLight.Get())
	{
		if (UDirectionalLightComponent* SunComp = Cast<UDirectionalLightComponent>(SunActor->GetLightComponent()))
		{
			// Follow true astronomical arc down to +0.86 deg above the horizon (prevents under-terrain light leak
			// without freezing the sun artificially at +5 deg during twilight).
			FVector SunDir = InSunLightDirection;
			if (SunDir.Z > -0.015)
			{
				SunDir.Z = -0.015;
				SunDir.Normalize();
			}
			SunActor->SetActorRotation(SunDir.Rotation());

			const float DayIntensity = ActiveProfile->BaseSunIntensity * InVisual.SunIntensityScale * SunDayAlpha;
			const float LightningBoost = FlashAlpha * 1.6f;
			const float FinalSunIntensity = DayIntensity + LightningBoost;
			const bool bSunActive = FinalSunIntensity > 0.005f;

			SunComp->SetIntensity(bSunActive ? FinalSunIntensity : 0.0f);
			if (SunComp->CastShadows != bSunActive)
			{
				SunComp->SetCastShadows(bSunActive);
			}

			const float LowSunWarmth = (1.0f - FMath::SmoothStep(0.0f, 18.0f, FMath::Max(0.0f, SunElev))) * ClearSkyAlpha;
			const float DayTempK = FMath::Lerp(InVisual.SunTemperatureK, 3550.0f, LowSunWarmth);
			const float TargetTempK = FMath::Lerp(DayTempK, 8200.0f, FMath::Clamp(FlashAlpha * 0.70f, 0.0f, 1.0f));
			SunComp->SetUseTemperature(true);
			SunComp->SetTemperature(TargetTempK);
			SunComp->SetIndirectLightingIntensity(FMath::Lerp(0.85f, InVisual.SunIndirectLightingIntensity, DaylightAlpha));
			SunComp->SetVolumetricScatteringIntensity(
				InVisual.SunVolumetricScattering * FMath::Lerp(0.20f, 1.0f + GoldenHourAlpha * 0.55f, SunDayAlpha));

			// Soften long grazing sunrise/sunset shadows slightly so conifer shadows stay refined without aliasing.
			const float GrazingSoftness = (1.0f - FMath::SmoothStep(2.0f, 14.0f, FMath::Max(0.0f, SunElev))) * 1.15f;
			const float TargetSourceAngle = InVisual.SunSourceAngle + GrazingSoftness * 0.35f;
			const float TargetSoftAngle = InVisual.SunSourceSoftAngle + GrazingSoftness;
			if (FMath::Abs(SunComp->LightSourceAngle - TargetSourceAngle) > 0.08f)
			{
				SunComp->SetLightSourceAngle(TargetSourceAngle);
			}
			if (FMath::Abs(SunComp->LightSourceSoftAngle - TargetSoftAngle) > 0.08f)
			{
				SunComp->SetLightSourceSoftAngle(TargetSoftAngle);
			}

			// Delicate crepuscular sunbeams through conifers in clear/golden hour; disabled in overcast/fog/storm/night.
			const float EffectiveShafts = InVisual.LightShaftIntensity * SunDayAlpha * (1.0f - InVisual.CloudCoverage * 0.65f);
			const bool bWantShafts = (EffectiveShafts > 0.08f) && (SunElev > 0.2f);
			if (static_cast<bool>(SunComp->bEnableLightShaftOcclusion) != bWantShafts)
			{
				SunComp->SetEnableLightShaftOcclusion(bWantShafts);
			}
			if (bWantShafts)
			{
				SunComp->SetOcclusionMaskDarkness(FMath::Lerp(0.55f, 0.24f, EffectiveShafts));
			}

			bool bNeedSunRenderStateDirty = false;
			const bool bWantShaftBloom = (EffectiveShafts > 0.16f && GoldenHourAlpha > 0.18f && SunElev > 0.5f);
			if (static_cast<bool>(SunComp->bEnableLightShaftBloom) != bWantShaftBloom)
			{
				SunComp->bEnableLightShaftBloom = bWantShaftBloom;
				bNeedSunRenderStateDirty = true;
			}
			if (bWantShaftBloom)
			{
				SunComp->SetBloomScale(0.085f * GoldenHourAlpha * EffectiveShafts);
			}

			// Screen-space contact shadows keep grass blades, ferns, twigs, and rifle silhouettes grounded.
			constexpr float TargetContactShadowLen = 0.075f;
			if (FMath::Abs(SunComp->ContactShadowLength - TargetContactShadowLen) > 0.005f)
			{
				SunComp->ContactShadowLength = TargetContactShadowLen;
				bNeedSunRenderStateDirty = true;
			}

			const bool bWantCloudShadows = bSunActive && (InVisual.SunCloudShadowStrength > 0.01f);
			if (static_cast<bool>(SunComp->bCastCloudShadows) != bWantCloudShadows ||
				FMath::Abs(SunComp->CloudShadowStrength - InVisual.SunCloudShadowStrength) > 0.02f)
			{
				SunComp->bCastCloudShadows = bWantCloudShadows;
				SunComp->CloudShadowStrength = InVisual.SunCloudShadowStrength;
				SunComp->CloudShadowMapResolutionScale = 0.5f;
				SunComp->CloudShadowRaySampleCountScale = 0.5f;
				SunComp->CloudShadowExtent = 35.0f;
				bNeedSunRenderStateDirty = true;
			}

			if (bNeedSunRenderStateDirty)
			{
				SunComp->MarkRenderStateDirty();
			}
		}
	}

	// 1B. Dedicated Moon Directional Light (AtmosphereSunLightIndex = 1, 0 ms GPU cost during daylight).
	if (ADirectionalLight* MoonActor = OwnedMoonLight.Get())
	{
		if (UDirectionalLightComponent* MoonComp = Cast<UDirectionalLightComponent>(MoonActor->GetLightComponent()))
		{
			FVector MoonDir = InMoonLightDirection;
			if (MoonDir.Z > -0.10)
			{
				MoonDir.Z = -0.10;
				MoonDir.Normalize();
			}
			MoonActor->SetActorRotation(MoonDir.Rotation());

			const float MoonAboveHorizon = FMath::SmoothStep(-2.0f, 14.0f, MoonElev);
			const float CloudMoonAtten = FMath::Lerp(1.0f, 0.28f, InVisual.CloudCoverage);
			const float MoonIntensity = ActiveProfile->NightMoonIntensity * MoonNightAlpha * FMath::Max(0.22f, MoonAboveHorizon) * CloudMoonAtten;
			const bool bMoonActive = MoonIntensity > 0.005f;

			if (MoonComp->IsVisible() != bMoonActive)
			{
				MoonComp->SetVisibility(bMoonActive);
			}
			if (bMoonActive)
			{
				MoonComp->SetIntensity(MoonIntensity);
				MoonComp->SetTemperature(7400.0f);
				MoonComp->SetIndirectLightingIntensity(1.18f);
				MoonComp->SetVolumetricScatteringIntensity(0.32f * CloudMoonAtten);
			}
			else
			{
				MoonComp->SetIntensity(0.0f);
			}
		}
	}

	// 1C. Procedural Twilight, Starfield & Moon Disc Sky Dome (IsSky material captured by RealTime SkyLight).
	if (UStaticMeshComponent* DomeComp = RuntimeSkyDomeComponent.Get())
	{
		const bool bShowSkyDome = (SunElev < 14.0f);
		if (DomeComp->IsVisible() != bShowSkyDome)
		{
			DomeComp->SetVisibility(bShowSkyDome);
		}
		if (bShowSkyDome && SkyDomeMID)
		{
			const FVector DirToSun = (-InSunLightDirection).GetSafeNormal();
			const FVector DirToMoon = (-InMoonLightDirection).GetSafeNormal();
			const float NightDomeAlpha = 1.0f - FMath::SmoothStep(-9.0f, -2.2f, SunElev);
			const float CloudDim = 1.0f - FMath::Clamp(InVisual.CloudCoverage * 0.85f, 0.0f, 0.92f);

			SkyDomeMID->SetVectorParameterValue(
				HuntWeatherInternal::SkyDomeParam_SunDirection,
				FLinearColor(static_cast<float>(DirToSun.X), static_cast<float>(DirToSun.Y), static_cast<float>(DirToSun.Z), 0.0f));
			SkyDomeMID->SetVectorParameterValue(
				HuntWeatherInternal::SkyDomeParam_MoonDirection,
				FLinearColor(static_cast<float>(DirToMoon.X), static_cast<float>(DirToMoon.Y), static_cast<float>(DirToMoon.Z), 0.0f));
			SkyDomeMID->SetScalarParameterValue(HuntWeatherInternal::SkyDomeParam_TwilightFactor, TwilightAlpha * FMath::Lerp(0.45f, 1.0f, ClearSkyAlpha));
			SkyDomeMID->SetScalarParameterValue(HuntWeatherInternal::SkyDomeParam_NightFactor, NightDomeAlpha);
			SkyDomeMID->SetScalarParameterValue(HuntWeatherInternal::SkyDomeParam_CloudDimFactor, CloudDim);

			// Calibrated low-luminance twilight & velvety Montana night dome so Exposure keeps night genuinely dark.
			SkyDomeMID->SetVectorParameterValue(
				HuntWeatherInternal::SkyDomeParam_HorizonWarmColor,
				FLinearColor(0.88f, 0.36f, 0.14f, 1.0f));
			SkyDomeMID->SetVectorParameterValue(
				HuntWeatherInternal::SkyDomeParam_ZenithTwilightColor,
				FLinearColor(0.016f, 0.028f, 0.068f, 1.0f));
			SkyDomeMID->SetVectorParameterValue(
				HuntWeatherInternal::SkyDomeParam_NightZenithColor,
				FLinearColor(0.0012f, 0.0022f, 0.0052f, 1.0f));
			SkyDomeMID->SetVectorParameterValue(
				HuntWeatherInternal::SkyDomeParam_NightHorizonColor,
				FLinearColor(0.0075f, 0.0115f, 0.020f, 1.0f));
		}
	}

	// 2. SkyLight (eliminates double-darkening at dusk/twilight, lifts conifer canopies on both Medium and Epic).
	if (ASkyLight* SkyActor = CachedSkyLight.Get())
	{
		if (USkyLightComponent* SkyComp = SkyActor->GetLightComponent())
		{
			// RealTimeCapture already dims as SkyAtmosphere darkens near dusk; apply restrained boost
			// so golden hour preserves directional warmth and twilight stays atmospheric without blacking out.
			const float TargetSkyIntensity = FMath::Lerp(
				ActiveProfile->NightSkyLightIntensity,
				ActiveProfile->BaseSkyLightIntensity * InVisual.SkyLightIntensityScale,
				DaylightAlpha) + GoldenHourAlpha * 0.14f + TwilightAlpha * 0.26f + FlashAlpha * 0.48f;
			SkyComp->SetIntensity(TargetSkyIntensity);
			SkyComp->SetIndirectLightingIntensity(FMath::Lerp(0.85f, InVisual.SkyLightIndirectIntensity, DaylightAlpha));

			const FLinearColor NightTint(0.42f, 0.54f, 0.78f, 1.0f);
			const FLinearColor TwilightTint(0.74f, 0.72f, 0.94f, 1.0f);
			const FLinearColor GoldenTint(1.06f, 0.96f, 0.86f, 1.0f);
			FLinearColor SkyColor = FMath::Lerp(NightTint, InVisual.SkyLightColorTint, DaylightAlpha);
			SkyColor = FMath::Lerp(SkyColor, TwilightTint, TwilightAlpha * 0.55f);
			SkyColor = FMath::Lerp(SkyColor, SkyColor * GoldenTint, GoldenHourAlpha * 0.45f);
			SkyComp->SetLightColor(FMath::Lerp(SkyColor, FLinearColor(0.88f, 0.94f, 1.0f, 1.0f), FlashAlpha * 0.65f));
			SkyComp->SetVolumetricScatteringIntensity(InVisual.SkyLightVolumetricScattering);

			// Non-black lower hemisphere simulates natural forest/meadow ground bounce under pine canopies (0 ms GPU cost).
			const FLinearColor NightBounce(0.008f, 0.012f, 0.022f, 1.0f);
			const FLinearColor TwilightBounce(0.024f, 0.028f, 0.042f, 1.0f);
			FLinearColor GroundBounce = FMath::Lerp(
				NightBounce,
				InVisual.LowerHemisphereBounceColor * FMath::Lerp(1.0f, 1.18f, GoldenHourAlpha),
				DaylightAlpha);
			GroundBounce = FMath::Lerp(GroundBounce, TwilightBounce, TwilightAlpha * 0.60f);
			if (!SkyComp->bLowerHemisphereIsBlack)
			{
				SkyComp->bLowerHemisphereIsBlack = true;
			}
			SkyComp->SetLowerHemisphereColor(GroundBounce);

			const bool bWantCloudAO = InVisual.CloudAmbientOcclusionStrength > 0.02f;
			if (static_cast<bool>(SkyComp->bCloudAmbientOcclusion) != bWantCloudAO ||
				FMath::Abs(SkyComp->CloudAmbientOcclusionStrength - InVisual.CloudAmbientOcclusionStrength) > 0.04f)
			{
				SkyComp->bCloudAmbientOcclusion = bWantCloudAO;
				SkyComp->CloudAmbientOcclusionStrength = InVisual.CloudAmbientOcclusionStrength;
				SkyComp->CloudAmbientOcclusionExtent = 60.0f;
				SkyComp->MarkRenderStateDirty();
			}
		}
	}

	// 3. SkyAtmosphere (forested Montana ground albedo, ozone blue-hour depth, luminous sunset sky).
	if (ASkyAtmosphere* AtmoActor = CachedSkyAtmosphere.Get())
	{
		if (USkyAtmosphereComponent* AtmoComp = AtmoActor->GetComponent())
		{
			if (FMath::Abs(AtmoComp->RayleighScatteringScale - InVisual.RayleighScatteringScale) > 0.0005f)
			{
				AtmoComp->SetRayleighScatteringScale(InVisual.RayleighScatteringScale);
			}
			if (FMath::Abs(AtmoComp->MieScatteringScale - InVisual.MieScatteringScale) > 0.0002f)
			{
				AtmoComp->SetMieScatteringScale(InVisual.MieScatteringScale);
			}
			if (FMath::Abs(AtmoComp->MieAnisotropy - InVisual.MieAnisotropy) > 0.005f)
			{
				AtmoComp->SetMieAnisotropy(InVisual.MieAnisotropy);
			}
			if (FMath::Abs(AtmoComp->OtherAbsorptionScale - InVisual.OtherAbsorptionScale) > 0.0001f)
			{
				AtmoComp->SetOtherAbsorptionScale(InVisual.OtherAbsorptionScale);
			}
			constexpr float TargetMultiScattering = 1.25f;
			if (FMath::Abs(AtmoComp->MultiScatteringFactor - TargetMultiScattering) > 0.02f)
			{
				AtmoComp->SetMultiScatteringFactor(TargetMultiScattering);
			}
			if (FMath::Abs(AtmoComp->AerialPespectiveViewDistanceScale - InVisual.AerialPerspectiveScale) > 0.02f)
			{
				AtmoComp->SetAerialPespectiveViewDistanceScale(InVisual.AerialPerspectiveScale);
			}
			const FLinearColor ForestGround(0.36f, 0.42f, 0.29f, 1.0f);
			const FLinearColor SnowGround(0.76f, 0.80f, 0.86f, 1.0f);
			const FColor TargetGroundAlbedo = FMath::Lerp(ForestGround, SnowGround, CurrentSnapshot.SnowAccumulation).ToFColor(true);
			if (FMath::Abs(static_cast<int32>(AtmoComp->GroundAlbedo.R) - static_cast<int32>(TargetGroundAlbedo.R)) > 4 ||
				FMath::Abs(static_cast<int32>(AtmoComp->GroundAlbedo.G) - static_cast<int32>(TargetGroundAlbedo.G)) > 4)
			{
				AtmoComp->SetGroundAlbedo(TargetGroundAlbedo);
			}

			// Keep SkyAtmosphere full brightness through golden hour, then fall off sharply at night so
			// OwnedMoonLight does not turn the midnight sky into a bright blue daytime dome.
			const float SkyAtmoDayAlpha = FMath::SmoothStep(-5.0f, 2.5f, SunElev);
			const FLinearColor NightSkyLum(0.035f, 0.055f, 0.105f, 1.0f);
			const FLinearColor TwilightSkyLum(0.88f, 0.78f, 0.96f, 1.0f);
			FLinearColor TargetSkyLum = FMath::Lerp(NightSkyLum, FLinearColor::White, SkyAtmoDayAlpha);
			TargetSkyLum = FMath::Lerp(TargetSkyLum, TwilightSkyLum, TwilightAlpha * 0.42f);
			if (!AtmoComp->SkyLuminanceFactor.Equals(TargetSkyLum, 0.02f))
			{
				AtmoComp->SetSkyLuminanceFactor(TargetSkyLum);
			}
		}
	}

	// 4. Volumetric Clouds + MI_MontanaOvercastCloud MID (sculpted cumulus, silver lining, and storm decks).
	if (AVolumetricCloud* CloudActor = CachedVolumetricCloud.Get())
	{
		if (UVolumetricCloudComponent* CloudComp = CloudActor->FindComponentByClass<UVolumetricCloudComponent>())
		{
			const float DatumAltitudeKm = FMath::Max(0.0f, ActiveProfile->ElevationDatumZCm / 100000.0f);
			const float TargetBottomKm = DatumAltitudeKm + InVisual.CloudBottomAltitudeKm;
			if (FMath::Abs(CloudComp->LayerBottomAltitude - TargetBottomKm) > 0.02f)
			{
				CloudComp->SetLayerBottomAltitude(TargetBottomKm);
			}
			if (FMath::Abs(CloudComp->LayerHeight - InVisual.CloudLayerHeightKm) > 0.02f)
			{
				CloudComp->SetLayerHeight(InVisual.CloudLayerHeightKm);
			}
		}
	}

	if (CloudMID)
	{
		CloudMID->SetScalarParameterValue(
			HuntWeatherInternal::CloudParam_GlobalCoverage,
			HuntWeatherInternal::ComputeCloudMaterialCoverage(InVisual.CloudCoverage));
		CloudMID->SetScalarParameterValue(HuntWeatherInternal::CloudParam_GlobalDensity, InVisual.CloudDensity);
		CloudMID->SetScalarParameterValue(HuntWeatherInternal::CloudParam_StormClouds, InVisual.StormCloudFactor);

		// Warm cloud tops/undersides during golden hour and gently dim cloud albedo under moonlight.
		FLinearColor EffectiveCloudAlbedo = InVisual.CloudAlbedoColor;
		EffectiveCloudAlbedo = FMath::Lerp(
			EffectiveCloudAlbedo,
			FLinearColor(
				FMath::Min(1.0f, EffectiveCloudAlbedo.R * 1.06f),
				EffectiveCloudAlbedo.G * 0.94f,
				EffectiveCloudAlbedo.B * 0.84f,
				EffectiveCloudAlbedo.A),
			GoldenHourAlpha * 0.55f);
		EffectiveCloudAlbedo = FMath::Lerp(
			EffectiveCloudAlbedo,
			FLinearColor(0.24f, 0.30f, 0.42f, EffectiveCloudAlbedo.A),
			MoonNightAlpha * 0.82f);
		CloudMID->SetVectorParameterValue(HuntWeatherInternal::CloudParam_AlbedoColor, EffectiveCloudAlbedo);

		CloudMID->SetVectorParameterValue(HuntWeatherInternal::CloudParam_CloudType, InVisual.CloudTypeWeights);

		FLinearColor EffectivePhase = InVisual.CloudPhaseControls;
		EffectivePhase.R = FMath::Clamp(EffectivePhase.R + GoldenHourAlpha * 0.08f, 0.0f, 0.88f);
		CloudMID->SetVectorParameterValue(HuntWeatherInternal::CloudParam_PhaseControls, EffectivePhase);

		CloudMID->SetVectorParameterValue(HuntWeatherInternal::CloudParam_MultiscatterControls, InVisual.CloudMultiscatterControls);
		CloudMID->SetVectorParameterValue(HuntWeatherInternal::CloudParam_NoiseStrength, InVisual.CloudNoiseStrength);

		const float CloudWindSpeedScale = FMath::Clamp(CurrentSnapshot.WindSpeedMps * 0.08f, 0.05f, 1.6f);
		CloudMID->SetVectorParameterValue(
			HuntWeatherInternal::CloudParam_WindControls,
			FLinearColor(
				static_cast<float>(CurrentSnapshot.WindDirection.X),
				static_cast<float>(CurrentSnapshot.WindDirection.Y),
				0.03f,
				CloudWindSpeedScale));

		CloudMID->SetVectorParameterValue(
			HuntWeatherInternal::CloudParam_LightningAnim,
			FLinearColor(FlashAlpha * 0.50f, 0.0f, FlashAlpha * 0.38f, 1.0f));
	}

	// 5. Exponential & Volumetric Fog (with dawn river-valley mist, restrained golden inscattering & moonlit haze).
	if (AExponentialHeightFog* FogActor = CachedHeightFog.Get())
	{
		if (UExponentialHeightFogComponent* FogComp = FogActor->GetComponent())
		{
			// Low-lying early-morning valley mist along the Big Hole River that burns off by mid-morning.
			const float TimeH = CurrentSnapshot.TimeOfDayHours;
			const float DawnWindow = FMath::SmoothStep(4.5f, 6.2f, TimeH) * (1.0f - FMath::SmoothStep(7.4f, 9.4f, TimeH));
			const float CalmAirFactor = 1.0f - FMath::SmoothStep(3.0f, 9.0f, CurrentSnapshot.WindSpeedMps);
			const float DawnMistAlpha = DawnWindow * CalmAirFactor * (1.0f - CurrentSnapshot.RainIntensity);

			FogComp->SetFogDensity(InVisual.FogDensity);
			FogComp->SetSecondFogDensity(InVisual.SecondFogDensity + DawnMistAlpha * 0.0055f);
			FogComp->SetSecondFogHeightFalloff(FMath::Lerp(0.045f, 0.072f, DawnMistAlpha));
			FogComp->SetFogHeightFalloff(InVisual.FogHeightFalloff);
			FogComp->SetFogMaxOpacity(InVisual.FogMaxOpacity);
			FogComp->SetStartDistance(InVisual.FogStartDistance);
			FogComp->SetVolumetricFogExtinctionScale(InVisual.VolumetricFogExtinctionScale + DawnMistAlpha * 0.25f);
			FogComp->SetVolumetricFogScatteringDistribution(InVisual.VolumetricFogScatteringDistribution);
			FogComp->SetVolumetricFogDistance(InVisual.VolumetricFogDistance);
			FogComp->SetVolumetricFogAlbedo(InVisual.FogAlbedoColor.ToFColor(true));

			const FLinearColor NightFogScale(0.32f, 0.42f, 0.60f, 1.0f);
			const FLinearColor DayFogScale(1.0f, 1.0f, 1.0f, 1.0f);
			FogComp->SetSkyAtmosphereAmbientContributionColorScale(FMath::Lerp(NightFogScale, DayFogScale, DaylightAlpha));

			const float DirScatterStrength = ClearSkyAlpha * SunDayAlpha * (0.18f + GoldenHourAlpha * 0.65f);
			const FLinearColor SunScatterColor = FMath::Lerp(
				FLinearColor(0.84f, 0.90f, 0.97f, 1.0f),
				FLinearColor(1.0f, 0.75f, 0.46f, 1.0f),
				GoldenHourAlpha) * DirScatterStrength;
			FogComp->SetDirectionalInscatteringColor(SunScatterColor);
			FogComp->SetDirectionalInscatteringExponent(FMath::Lerp(10.0f, 6.2f, GoldenHourAlpha));
			FogComp->SetDirectionalInscatteringStartDistance(FMath::Lerp(5500.0f, 3400.0f, GoldenHourAlpha));
		}
	}

	// 6. Directional Wind Source.
	if (AWindDirectionalSource* WindActor = CachedWindSource.Get())
	{
		WindActor->SetActorRotation(CurrentSnapshot.WindDirection.Rotation());
		if (UWindDirectionalSourceComponent* WindComp = WindActor->GetComponent())
		{
			const float StrengthNorm = FMath::Clamp(CurrentSnapshot.WindSpeedMps / 10.0f, 0.0f, 2.5f);
			WindComp->SetStrength(StrengthNorm);
			WindComp->SetSpeed(FMath::Clamp(CurrentSnapshot.WindSpeedMps * 0.15f, 0.0f, 3.0f));
			WindComp->SetMinimumGustAmount(FMath::Clamp(0.2f * StrengthNorm, 0.0f, 1.0f));
			WindComp->SetMaximumGustAmount(FMath::Clamp(0.6f * StrengthNorm + CurrentSnapshot.GustFactor * 0.4f, 0.0f, 2.0f));
		}
	}

	// 7. Filmic PostProcess, Histogram Auto-Exposure, Local Exposure (forest shadow rescue), and Natural Color Grading.
	if (UPostProcessComponent* PPComp = RuntimePostProcessComponent.Get())
	{
		FPostProcessSettings& PP = PPComp->Settings;

		// Histogram exposure with 94% high-percentile cutoff ignores small bright sky gaps between conifers,
		// preventing dense forests from crushing to black while accommodating bright sun (+14 EV) and readable twilight (-3.8 EV).
		PP.bOverride_AutoExposureMethod = true;
		PP.AutoExposureMethod = EAutoExposureMethod::AEM_Histogram;
		PP.bOverride_AutoExposureLowPercent = true;
		PP.AutoExposureLowPercent = 58.0f;
		PP.bOverride_AutoExposureHighPercent = true;
		PP.AutoExposureHighPercent = 94.0f;

		// Keep MinBrightness floor higher at night (-1.55 EV) so camera exposure stops adapting down,
		// ensuring moonlit night looks genuinely dark & atmospheric instead of washed-out grey daylight.
		PP.bOverride_AutoExposureMinBrightness = true;
		PP.AutoExposureMinBrightness = FMath::Lerp(-1.55f, -2.20f, DaylightAlpha) - TwilightAlpha * 0.45f;
		PP.bOverride_AutoExposureMaxBrightness = true;
		PP.AutoExposureMaxBrightness = 14.0f;
		PP.bOverride_AutoExposureSpeedUp = true;
		PP.AutoExposureSpeedUp = 2.8f;
		PP.bOverride_AutoExposureSpeedDown = true;
		PP.AutoExposureSpeedDown = 2.2f;
		PP.bOverride_AutoExposureBias = true;
		PP.AutoExposureBias =
			0.34f +
			InVisual.ExposureBiasOffset +
			GoldenHourAlpha * 0.08f +
			TwilightAlpha * 0.02f -
			MoonNightAlpha * 0.62f;

		// Local Exposure preserves sunlit cloud detail and dense pine shadow legibility simultaneously.
		PP.bOverride_LocalExposureHighlightContrastScale = true;
		PP.LocalExposureHighlightContrastScale = InVisual.LocalExposureHighlightContrast;
		PP.bOverride_LocalExposureShadowContrastScale = true;
		PP.LocalExposureShadowContrastScale = FMath::Lerp(0.84f, InVisual.LocalExposureShadowContrast, DaylightAlpha);
		PP.bOverride_LocalExposureDetailStrength = true;
		PP.LocalExposureDetailStrength = 1.05f;

		// Natural filmic bloom & subtle wilderness vignette.
		PP.bOverride_BloomIntensity = true;
		PP.BloomIntensity = InVisual.BloomIntensity + GoldenHourAlpha * 0.14f;
		PP.bOverride_BloomThreshold = true;
		PP.BloomThreshold = 1.25f;
		PP.bOverride_VignetteIntensity = true;
		PP.VignetteIntensity = 0.16f;

		// Refined ACES filmic curve: softer toe keeps deep conifer shadows & twilight foreground open without crushed blacks.
		PP.bOverride_FilmSlope = true;
		PP.FilmSlope = 0.86f;
		PP.bOverride_FilmToe = true;
		PP.FilmToe = 0.48f;
		PP.bOverride_FilmShoulder = true;
		PP.FilmShoulder = 0.26f;

		// Subtle documentary color grading responding to time of day & weather (natural scotopic desaturation at night).
		PP.bOverride_WhiteTemp = true;
		PP.WhiteTemp = FMath::Lerp(5750.0f, InVisual.WhiteTempK + GoldenHourAlpha * 340.0f, DaylightAlpha);

		PP.bOverride_ColorSaturation = true;
		const float EffectiveSat = InVisual.SaturationScale * FMath::Lerp(0.74f, 1.0f, DaylightAlpha);
		PP.ColorSaturation = FVector4(EffectiveSat, EffectiveSat, EffectiveSat, 1.0f);

		PP.bOverride_ColorContrast = true;
		PP.ColorContrast = FVector4(InVisual.ContrastScale, InVisual.ContrastScale, InVisual.ContrastScale, 1.0f);

		// Slightly cool forest shadows & gentle golden-hour highlight warmth.
		PP.bOverride_ColorGainShadows = true;
		const FLinearColor ShadowGain = FMath::Lerp(
			FLinearColor(0.92f, 0.96f, 1.04f, 1.0f),
			FLinearColor(0.98f, 1.00f, 1.03f, 1.0f),
			DaylightAlpha);
		PP.ColorGainShadows = FVector4(ShadowGain.R, ShadowGain.G, ShadowGain.B, 1.0f);

		PP.bOverride_ColorGainHighlights = true;
		const FLinearColor HighlightGain = FMath::Lerp(
			FLinearColor(1.0f, 1.0f, 1.0f, 1.0f),
			FLinearColor(1.05f, 1.01f, 0.94f, 1.0f),
			GoldenHourAlpha);
		PP.ColorGainHighlights = FVector4(HighlightGain.R, HighlightGain.G, HighlightGain.B, 1.0f);
	}

	// 8. Push Material Parameter Collections (Weather, MontanaFog, and all 3 Foliage Wind MPCs).
	PushMaterialParameterCollections(InVisual);

	// 9. Update camera-following Niagara precipitation and environmental audio beds.
	UpdatePrecipitationAndAudio(InDeltaSeconds, InVisual);
}

void UHuntWeatherSubsystem::PushMaterialParameterCollections(const FHuntWeatherVisualSettings& InVisual)
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	EnsureMPCsLoaded();

	// Exact angle convention verified in PN_WindAnimation: Divide(WindDirection, 360) -> (Cos, Sin) = (Dir.X, Dir.Y).
	const float FoliageWindAngleDeg = HuntWeatherInternal::WrapDegrees360(
		FMath::RadiansToDegrees(FMath::Atan2(
			static_cast<float>(CurrentSnapshot.WindDirection.Y),
			static_cast<float>(CurrentSnapshot.WindDirection.X))));
	const float FoliageWindStrength = FMath::Clamp(CurrentSnapshot.WindSpeedMps / 4.5f, 0.05f, 3.2f);

	auto WriteFoliageWindMPC = [World, FoliageWindAngleDeg, FoliageWindStrength](UMaterialParameterCollection* InMPC)
	{
		if (!InMPC)
		{
			return;
		}
		if (UMaterialParameterCollectionInstance* Inst = World->GetParameterCollectionInstance(InMPC))
		{
			Inst->SetScalarParameterValue(HuntWeatherInternal::MPCParam_WindDirection, FoliageWindAngleDeg);
			Inst->SetScalarParameterValue(HuntWeatherInternal::MPCParam_WindStrength, FoliageWindStrength);
		}
	};

	WriteFoliageWindMPC(GrassWindMPC);
	WriteFoliageWindMPC(SpruceWindMPC);
	WriteFoliageWindMPC(FoliageWindMPC);

	if (MontanaFogMPC)
	{
		if (UMaterialParameterCollectionInstance* FogInst = World->GetParameterCollectionInstance(MontanaFogMPC))
		{
			FogInst->SetVectorParameterValue(
				HuntWeatherInternal::FogMPC_WindDirection,
				FLinearColor(
					static_cast<float>(CurrentSnapshot.WindDirection.X),
					static_cast<float>(CurrentSnapshot.WindDirection.Y),
					0.0f,
					1.0f));
			FogInst->SetScalarParameterValue(
				HuntWeatherInternal::FogMPC_WindSpeed,
				FMath::Clamp(CurrentSnapshot.WindSpeedMps * 0.09f, 0.05f, 1.8f));
			FogInst->SetScalarParameterValue(
				HuntWeatherInternal::FogMPC_DriftSpeed,
				FMath::Clamp(CurrentSnapshot.WindSpeedMps * 0.07f, 0.04f, 1.4f));
			FogInst->SetScalarParameterValue(HuntWeatherInternal::FogMPC_GroundFogDensity, InVisual.GroundFogDensity);
			FogInst->SetScalarParameterValue(HuntWeatherInternal::FogMPC_LocalFogIntensity, InVisual.LocalFogIntensityScale);
			FogInst->SetVectorParameterValue(HuntWeatherInternal::FogMPC_AlbedoColor, InVisual.FogAlbedoColor);
		}
	}

	if (WeatherMPC)
	{
		if (UMaterialParameterCollectionInstance* WeatherInst = World->GetParameterCollectionInstance(WeatherMPC))
		{
			WeatherInst->SetVectorParameterValue(
				HuntWeatherInternal::MPCParam_WindDirection,
				FLinearColor(
					static_cast<float>(CurrentSnapshot.WindDirection.X),
					static_cast<float>(CurrentSnapshot.WindDirection.Y),
					0.0f,
					1.0f));
			WeatherInst->SetVectorParameterValue(
				HuntWeatherInternal::MPCParam_WindVelocity,
				FLinearColor(
					static_cast<float>(CurrentSnapshot.WindVelocityMps.X),
					static_cast<float>(CurrentSnapshot.WindVelocityMps.Y),
					static_cast<float>(CurrentSnapshot.WindVelocityMps.Z),
					CurrentSnapshot.WindSpeedMps));
			WeatherInst->SetScalarParameterValue(HuntWeatherInternal::MPCParam_WindStrength, FoliageWindStrength);
			WeatherInst->SetScalarParameterValue(HuntWeatherInternal::MPCParam_RainIntensity, CurrentSnapshot.RainIntensity);
			WeatherInst->SetScalarParameterValue(HuntWeatherInternal::MPCParam_SnowIntensity, CurrentSnapshot.SnowIntensity);
			WeatherInst->SetScalarParameterValue(HuntWeatherInternal::MPCParam_SurfaceWetness, CurrentSnapshot.SurfaceWetness);
			WeatherInst->SetScalarParameterValue(HuntWeatherInternal::MPCParam_SnowAccumulation, CurrentSnapshot.SnowAccumulation);
			WeatherInst->SetScalarParameterValue(HuntWeatherInternal::MPCParam_CloudCoverage, CurrentSnapshot.CloudCoverage);
			WeatherInst->SetScalarParameterValue(HuntWeatherInternal::MPCParam_FogDensity, CurrentSnapshot.FogDensity);
			WeatherInst->SetScalarParameterValue(HuntWeatherInternal::MPCParam_LightningFlash, CurrentSnapshot.LightningFlashAlpha);
			WeatherInst->SetScalarParameterValue(HuntWeatherInternal::MPCParam_TemperatureC, CurrentSnapshot.TemperatureC);
			WeatherInst->SetScalarParameterValue(HuntWeatherInternal::MPCParam_TimeOfDay, CurrentSnapshot.TimeOfDayHours);

			const float DayBrightness = FMath::SmoothStep(-5.0f, 14.0f, CurrentSnapshot.SunElevationDeg);
			const float CloudDim = FMath::Lerp(1.0f, 0.58f, CurrentSnapshot.CloudCoverage);
			const float PrecipLum = FMath::Lerp(0.08f, 0.52f * CloudDim, DayBrightness) + CurrentSnapshot.LightningFlashAlpha * 0.45f;
			const FLinearColor PrecipTint(
				InVisual.FogAlbedoColor.R * PrecipLum,
				InVisual.FogAlbedoColor.G * PrecipLum,
				InVisual.FogAlbedoColor.B * PrecipLum,
				1.0f);
			WeatherInst->SetVectorParameterValue(HuntWeatherInternal::MPCParam_PrecipitationTint, PrecipTint);
		}
	}
}

void UHuntWeatherSubsystem::UpdatePrecipitationAndAudio(float InDeltaSeconds, const FHuntWeatherVisualSettings& InVisual)
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	// Track active player camera for precipitation emitter anchoring & throttled shelter probe.
	FVector ViewLocation = FVector::ZeroVector;
	FRotator ViewRotation = FRotator::ZeroRotator;
	bool bHasPlayerView = false;
	if (const APlayerController* PC = World->GetFirstPlayerController())
	{
		PC->GetPlayerViewPoint(ViewLocation, ViewRotation);
		bHasPlayerView = true;
	}

	if (bHasPlayerView)
	{
		ShelterProbeTimer -= InDeltaSeconds;
		if (ShelterProbeTimer <= 0.0f)
		{
			ShelterProbeTimer = 0.25f;
			CachedPlayerShelterFactor = MeasureOverheadShelterAtLocation(ViewLocation);
		}

		if (AActor* Rig = RuntimeRigActor.Get())
		{
			const FVector Forward2D = FVector(ViewRotation.Vector().X, ViewRotation.Vector().Y, 0.0).GetSafeNormal();
			const FVector EmitterPos = ViewLocation + Forward2D * 380.0 + FVector(0.0, 0.0, 320.0);
			// Align precipitation emitter yaw with global wind direction so wind-slanted rain/snow matches the wind vector.
			const FRotator EmitterRot(0.0, CurrentSnapshot.WindDirection.Rotation().Yaw, 0.0);
			Rig->SetActorLocationAndRotation(EmitterPos, EmitterRot, false, nullptr, ETeleportType::TeleportPhysics);
		}
	}

	const float ShelterDamping = FMath::Lerp(1.0f, 0.20f, CachedPlayerShelterFactor);

	// Rain Niagara emitter.
	if (UNiagaraComponent* RainComp = RainNiagaraComponent.Get())
	{
		const bool bShouldEmitRain = (InVisual.RainIntensity > 0.01f);
		if (bShouldEmitRain)
		{
			if (!RainComp->IsActive())
			{
				RainComp->Activate(false);
			}
			const float SpawnRate = FMath::Lerp(90.0f, 850.0f, InVisual.RainIntensity) * ShelterDamping;
			const FVector FallVel = CurrentSnapshot.WindVelocityCmPerSec * 0.45 + FVector(0.0, 0.0, -1350.0);
			RainComp->SetFloatParameter(HuntWeatherInternal::NiagaraParam_SpawnRate, SpawnRate);
			RainComp->SetVectorParameter(HuntWeatherInternal::NiagaraParam_WindVelocity, FallVel);
			RainComp->SetFloatParameter(HuntWeatherInternal::NiagaraParam_Opacity, FMath::Lerp(0.18f, 0.48f, InVisual.RainIntensity));
		}
		else if (RainComp->IsActive())
		{
			RainComp->SetFloatParameter(HuntWeatherInternal::NiagaraParam_SpawnRate, 0.0f);
			RainComp->Deactivate();
		}
	}

	// Snow Niagara emitter.
	if (UNiagaraComponent* SnowComp = SnowNiagaraComponent.Get())
	{
		const bool bShouldEmitSnow = (InVisual.SnowIntensity > 0.01f);
		if (bShouldEmitSnow)
		{
			if (!SnowComp->IsActive())
			{
				SnowComp->Activate(false);
			}
			const float SpawnRate = FMath::Lerp(70.0f, 480.0f, InVisual.SnowIntensity) * ShelterDamping;
			const FVector DriftVel = CurrentSnapshot.WindVelocityCmPerSec * 0.30 + FVector(0.0, 0.0, -110.0);
			SnowComp->SetFloatParameter(HuntWeatherInternal::NiagaraParam_SpawnRate, SpawnRate);
			SnowComp->SetVectorParameter(HuntWeatherInternal::NiagaraParam_WindVelocity, DriftVel);
			SnowComp->SetFloatParameter(HuntWeatherInternal::NiagaraParam_Opacity, FMath::Lerp(0.35f, 0.78f, InVisual.SnowIntensity));
		}
		else if (SnowComp->IsActive())
		{
			SnowComp->SetFloatParameter(HuntWeatherInternal::NiagaraParam_SpawnRate, 0.0f);
			SnowComp->Deactivate();
		}
	}

	// Smoothly crossfade weather ambient audio beds.
	const float AudioShelterScale = FMath::Lerp(1.0f, 0.48f, CachedPlayerShelterFactor);
	auto DriveAudioBed = [AudioShelterScale](const TWeakObjectPtr<UAudioComponent>& WeakComp, float TargetVolume, float TargetPitch)
	{
		UAudioComponent* Comp = WeakComp.Get();
		if (!Comp)
		{
			return;
		}
		const float EffectiveVol = TargetVolume * AudioShelterScale;
		if (EffectiveVol > 0.015f)
		{
			if (!Comp->IsPlaying())
			{
				Comp->Play();
			}
			Comp->SetVolumeMultiplier(EffectiveVol);
			Comp->SetPitchMultiplier(FMath::Clamp(TargetPitch, 0.65f, 1.45f));
		}
		else if (Comp->IsPlaying())
		{
			Comp->SetVolumeMultiplier(0.001f);
			Comp->Stop();
		}
	};

	const float WindNorm = FMath::Clamp(CurrentSnapshot.WindSpeedMps / 15.0f, 0.0f, 1.0f);
	const float CalmWindVol = FMath::Clamp(WindNorm * 0.55f * (1.0f - FMath::SmoothStep(0.45f, 0.85f, WindNorm)), 0.0f, 0.45f);
	const float StrongWindVol = FMath::SmoothStep(0.30f, 0.95f, WindNorm) * 0.65f;
	DriveAudioBed(WindCalmAudioComponent, CalmWindVol, 0.92f + WindNorm * 0.18f);
	DriveAudioBed(WindStrongAudioComponent, StrongWindVol, 0.88f + WindNorm * 0.28f + CurrentSnapshot.GustFactor * 0.08f);

	const float Rain = CurrentSnapshot.RainIntensity;
	const float LightRainVol = FMath::SmoothStep(0.02f, 0.45f, Rain) * (1.0f - FMath::SmoothStep(0.55f, 0.95f, Rain)) * 0.55f;
	const float HeavyRainVol = FMath::SmoothStep(0.40f, 0.95f, Rain) * 0.72f;
	DriveAudioBed(RainLightAudioComponent, LightRainVol, 0.96f + Rain * 0.08f);
	DriveAudioBed(RainHeavyAudioComponent, HeavyRainVol, 0.92f + Rain * 0.12f);
}
