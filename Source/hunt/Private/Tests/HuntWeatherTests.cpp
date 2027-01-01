// Copyright Epic Games, Inc. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS && !UE_BUILD_SHIPPING

#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Weapons/HuntBallistics.h"
#include "Weather/HuntWeatherProfile.h"
#include "Weather/HuntWeatherSubsystem.h"

#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

namespace
{
	UWorld* CreateHeadlessWeatherTestWorld(const TCHAR* InName)
	{
		UWorld::InitializationValues IVS;
		IVS.AllowAudioPlayback(false)
			.CreatePhysicsScene(false)
			.RequiresHitProxies(false)
			.CreateNavigation(false)
			.CreateAISystem(false)
			.ShouldSimulatePhysics(false)
			.SetTransactional(false);
		return UWorld::CreateWorld(EWorldType::Game, false, FName(InName), nullptr, false, ERHIFeatureLevel::Num, &IVS);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FHuntWeatherSimulationTest,
	"Hunt.Weather.Simulation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FHuntWeatherSimulationTest::RunTest(const FString& Parameters)
{
	// 1. Validate profile defaults, helpers, and editor validation.
	UHuntWeatherProfile* Profile = NewObject<UHuntWeatherProfile>();
	TestNotNull(TEXT("Default weather profile created"), Profile);
	TestEqual(TEXT("Eight Montana weather presets populated"), Profile->Presets.Num(), 8);
	TestTrue(TEXT("Afternoon warmer than pre-dawn"),
		Profile->EvaluateBaseDiurnalTemperatureC(15.0f) > Profile->EvaluateBaseDiurnalTemperatureC(5.0f) + 8.0f);

	EHuntWeatherType Parsed = EHuntWeatherType::Clear;
	TestTrue(TEXT("Parse Thunderstorm alias"), HuntWeather::TryParseWeatherType(TEXT("storm"), Parsed) && Parsed == EHuntWeatherType::Thunderstorm);
	TestTrue(TEXT("Parse Snow"), HuntWeather::TryParseWeatherType(TEXT("Snow"), Parsed) && Parsed == EHuntWeatherType::Snow);
	TestFalse(TEXT("Reject invalid weather string"), HuntWeather::TryParseWeatherType(TEXT("MeteorShower"), Parsed));
	TestEqual(TEXT("Compass North"), FString(HuntWeather::CompassLabelFromAzimuth(5.0f)), FString(TEXT("N")));
	TestEqual(TEXT("Compass East"), FString(HuntWeather::CompassLabelFromAzimuth(92.0f)), FString(TEXT("E")));

#if WITH_EDITOR
	{
		FDataValidationContext ValidCtx;
		TestEqual(TEXT("Default profile passes IsDataValid"), Profile->IsDataValid(ValidCtx), EDataValidationResult::Valid);

		UHuntWeatherProfile* EmptyProfile = NewObject<UHuntWeatherProfile>();
		EmptyProfile->Presets.Reset();
		FDataValidationContext InvalidCtx;
		TestEqual(TEXT("Empty profile rejected by IsDataValid"), EmptyProfile->IsDataValid(InvalidCtx), EDataValidationResult::Invalid);
	}
#endif

	// 2. Exercise UHuntWeatherSubsystem inside an isolated headless game world.
	UWorld* TestWorld = CreateHeadlessWeatherTestWorld(TEXT("HuntWeatherSimWorldA"));
	if (!TestNotNull(TEXT("Isolated test world created"), TestWorld))
	{
		return false;
	}
	ON_SCOPE_EXIT
	{
		TestWorld->DestroyWorld(false);
	};

	UHuntWeatherSubsystem* Sub = TestWorld->GetSubsystem<UHuntWeatherSubsystem>();
	if (!TestNotNull(TEXT("Weather subsystem created for game world"), Sub))
	{
		return false;
	}
	Sub->SetPresentationEnabled(false);
	Sub->SetWeatherProfile(Profile, true);

	// 3. Verify smooth weather transition blending.
	Sub->SetDynamicWeatherEnabled(false);
	Sub->SetWeather(EHuntWeatherType::Clear, 0.0f);
	const float ClearVis = Sub->GetWeatherSnapshot().VisibilityMeters;
	Sub->SetWeather(EHuntWeatherType::HeavyRain, 60.0f);
	Sub->AdvanceSimulation(30.0f);
	{
		const FHuntWeatherSnapshot& Mid = Sub->GetWeatherSnapshot();
		TestEqual(TEXT("Still transitioning from Clear"), Mid.CurrentWeather, EHuntWeatherType::Clear);
		TestEqual(TEXT("Targeting HeavyRain"), Mid.TargetWeather, EHuntWeatherType::HeavyRain);
		TestTrue(TEXT("Mid-transition alpha near 0.5"), FMath::IsNearlyEqual(Mid.TransitionAlpha, 0.5f, 0.02f));
		TestTrue(TEXT("Mid-transition rain partially active"), Mid.RainIntensity > 0.2f && Mid.RainIntensity < 0.7f);
		TestTrue(TEXT("Mid-transition visibility lower than Clear"), Mid.VisibilityMeters < ClearVis);
	}
	Sub->AdvanceSimulation(35.0f);
	{
		const FHuntWeatherSnapshot& Done = Sub->GetWeatherSnapshot();
		TestEqual(TEXT("Transition completed into HeavyRain"), Done.CurrentWeather, EHuntWeatherType::HeavyRain);
		TestTrue(TEXT("HeavyRain rain intensity high"), Done.RainIntensity > 0.75f);
		TestTrue(TEXT("HeavyRain ambient noise masking high"), Done.AmbientNoiseLevel > 0.65f);
		TestTrue(TEXT("HeavyRain track washout active"), Done.TrackWashoutRatePerSec > 0.001f);
	}

	// 4. Verify solar & lunar astronomy (day vs night, opposite moon arc, & midnight day rollover).
	Sub->SetTimeProgressionEnabled(true);
	Sub->SetTimeOfDay(12.5f, 3600.0f); // 1 real second = 1 game hour
	TestTrue(TEXT("Solar noon above horizon"), Sub->GetWeatherSnapshot().SunElevationDeg > 30.0f);
	TestTrue(TEXT("Moon below horizon at solar noon"), Sub->GetWeatherSnapshot().MoonElevationDeg < -10.0f);
	TestFalse(TEXT("Solar noon is daytime"), Sub->GetWeatherSnapshot().bIsNight);
	Sub->AdvanceSimulation(12.0f); // -> 00:30 next day
	TestTrue(TEXT("Midnight below horizon"), Sub->GetWeatherSnapshot().SunElevationDeg < -15.0f);
	TestTrue(TEXT("Moon above horizon near midnight"), Sub->GetWeatherSnapshot().MoonElevationDeg > 25.0f);
	TestTrue(TEXT("Midnight is night"), Sub->GetWeatherSnapshot().bIsNight);
	TestEqual(TEXT("Day number incremented across midnight"), Sub->GetWeatherSnapshot().DayNumber, 2);

	// 5. Verify elevation temperature lapse rate & ridge wind shear.
	Sub->SetTimeProgressionEnabled(false);
	Sub->SetTimeOfDay(14.0f, 0.0f);
	Sub->SetWeather(EHuntWeatherType::PartlyCloudy, 0.0f);
	FHuntLocalWeatherQueryResult ValleyLocal;
	FHuntLocalWeatherQueryResult RidgeLocal;
	Sub->QueryWeatherAtLocation(FVector(0.0, 0.0, Profile->ElevationDatumZCm), ValleyLocal, false);
	Sub->QueryWeatherAtLocation(FVector(0.0, 0.0, Profile->ElevationDatumZCm + 100000.0), RidgeLocal, false);
	TestTrue(TEXT("1000 m higher ridge is ~6.5 C colder"),
		FMath::IsNearlyEqual(ValleyLocal.TemperatureC - RidgeLocal.TemperatureC, Profile->TemperatureLapseRateCPerKm, 0.1f));
	TestTrue(TEXT("Wind velocity is non-zero in PartlyCloudy"), ValleyLocal.LocalWindSpeedMps > 1.0f);

	// 6. Verify surface wetness accumulation & drying, and snow accumulation & melting.
	Sub->SetWeather(EHuntWeatherType::Clear, 0.0f);
	TestTrue(TEXT("Clear starts dry"), Sub->GetWeatherSnapshot().SurfaceWetness < 0.05f);
	Sub->SetWeather(EHuntWeatherType::HeavyRain, 10.0f);
	for (int32 Step = 0; Step < 25; ++Step)
	{
		Sub->AdvanceSimulation(4.0f);
	}
	const float SoakedWetness = Sub->GetWeatherSnapshot().SurfaceWetness;
	TestTrue(TEXT("Surface becomes wet during HeavyRain"), SoakedWetness > 0.6f);

	Sub->SetWeather(EHuntWeatherType::Clear, 1.0f);
	for (int32 Step = 0; Step < 80; ++Step)
	{
		Sub->AdvanceSimulation(5.0f);
	}
	TestTrue(TEXT("Surface dries during Clear weather"), Sub->GetWeatherSnapshot().SurfaceWetness < SoakedWetness - 0.3f);

	Sub->SetTimeOfDay(5.0f, 0.0f); // Cold pre-dawn so snow is sub-zero
	Sub->SetWeather(EHuntWeatherType::Snow, 1.0f);
	for (int32 Step = 0; Step < 30; ++Step)
	{
		Sub->AdvanceSimulation(5.0f);
	}
	const float SnowCover = Sub->GetWeatherSnapshot().SnowAccumulation;
	TestTrue(TEXT("Snow accumulates below freezing"), SnowCover > 0.35f);

	Sub->SetTimeOfDay(15.0f, 0.0f); // Warm afternoon melts snow
	Sub->SetWeather(EHuntWeatherType::Clear, 1.0f);
	for (int32 Step = 0; Step < 60; ++Step)
	{
		Sub->AdvanceSimulation(5.0f);
	}
	TestTrue(TEXT("Snow melts above freezing"), Sub->GetWeatherSnapshot().SnowAccumulation < SnowCover - 0.2f);

	// 7. Verify lightning flash envelope & physical speed-of-sound thunder delay.
	const float StrikeDistM = 686.0f; // 686 m / 343 m/s = exactly 2.0 s
	Sub->TriggerLightningStrike(StrikeDistM, 90.0f);
	TestTrue(TEXT("Lightning flash active immediately"), Sub->GetWeatherSnapshot().LightningFlashAlpha > 0.2f);
	TestEqual(TEXT("One pending thunder queued"), Sub->GetPendingThunderCount(), 1);
	Sub->AdvanceSimulation(0.7f);
	TestTrue(TEXT("Lightning flash decayed after 0.7 s"), Sub->GetWeatherSnapshot().LightningFlashAlpha < 0.01f);
	TestEqual(TEXT("Thunder still traveling at 0.7 s"), Sub->GetPendingThunderCount(), 1);
	Sub->AdvanceSimulation(1.5f);
	TestEqual(TEXT("Thunder arrived and cleared after 2.2 s"), Sub->GetPendingThunderCount(), 0);

	// 8. Verify versioned Save/Load state round-trip and schema rejection.
	Sub->SetWeather(EHuntWeatherType::Fog, 40.0f);
	Sub->AdvanceSimulation(16.0f);
	const float PreSaveVisualAlpha = Sub->GetWeatherSnapshot().TransitionAlpha;
	const FHuntWeatherSaveState Saved = Sub->ExportSaveState();
	TestEqual(TEXT("Save state schema version matches"), Saved.SchemaVersion, FHuntWeatherSaveState::CurrentSchemaVersion);

	FHuntWeatherSaveState BadState = Saved;
	BadState.SchemaVersion = 999;
	AddExpectedMessage(TEXT("Rejected FHuntWeatherSaveState"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
	TestFalse(TEXT("Reject unsupported save schema version"), Sub->ImportSaveState(BadState));

	Sub->SetWeather(EHuntWeatherType::Clear, 0.0f);
	Sub->SetTimeOfDay(2.0f, 0.0f);
	TestTrue(TEXT("Import valid save state succeeds"), Sub->ImportSaveState(Saved));
	TestEqual(TEXT("Restored target weather"), Sub->GetWeatherSnapshot().TargetWeather, Saved.TargetWeather);
	TestTrue(TEXT("Restored time of day"), FMath::IsNearlyEqual(Sub->GetWeatherSnapshot().TimeOfDayHours, Saved.TimeOfDayHours, 0.01f));
	TestTrue(TEXT("Restored transition alpha exactly"), FMath::IsNearlyEqual(Sub->GetWeatherSnapshot().TransitionAlpha, PreSaveVisualAlpha, 0.001f));

	// 9. Verify deterministic Markov weather progression across identical seeds.
	auto RunDeterministicSequence = [Profile](const TCHAR* InWorldName, int32 InSeed, TArray<EHuntWeatherType>& OutHistory)
	{
		UWorld* W = CreateHeadlessWeatherTestWorld(InWorldName);
		ON_SCOPE_EXIT { if (W) W->DestroyWorld(false); };
		UHuntWeatherSubsystem* S = W ? W->GetSubsystem<UHuntWeatherSubsystem>() : nullptr;
		if (!S) return;
		S->SetPresentationEnabled(false);
		S->SetWeatherProfile(Profile, true);
		S->SetRandomSeed(InSeed);
		S->SetDynamicWeatherEnabled(true);
		S->SetWeather(EHuntWeatherType::PartlyCloudy, 0.0f);
		for (int32 Step = 0; Step < 180; ++Step)
		{
			S->AdvanceSimulation(15.0f);
			OutHistory.Add(S->GetWeatherSnapshot().CurrentWeather);
		}
	};

	TArray<EHuntWeatherType> RunA, RunB;
	RunDeterministicSequence(TEXT("HuntWeatherDetWorldA"), 77123, RunA);
	RunDeterministicSequence(TEXT("HuntWeatherDetWorldB"), 77123, RunB);
	TestEqual(TEXT("Deterministic sequences match in length"), RunA.Num(), RunB.Num());
	TestTrue(TEXT("Deterministic sequences produce identical weather states"), RunA == RunB);
	const bool bChangedAtLeastOnce = RunA.ContainsByPredicate([](EHuntWeatherType T) { return T != EHuntWeatherType::PartlyCloudy; });
	TestTrue(TEXT("Dynamic Markov weather progressed to new states"), bChangedAtLeastOnce);

	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FHuntWeatherBallisticsWindTest,
	"Hunt.Weather.BallisticsWind",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FHuntWeatherBallisticsWindTest::RunTest(const FString& Parameters)
{
	auto Simulate = [](const FVector& InWindMps) -> FHuntFlight
	{
		FHuntFlight Flight;
		Flight.VelocityMps = FVector(760.0, 0.0, 0.0);
		for (int32 Step = 0; Step < 96; ++Step) // 0.8 seconds (~500 m)
		{
			Flight.Advance(1.0 / 120.0, -9.81, 0.00085, InWindMps);
		}
		return Flight;
	};

	FHuntFlight DefaultCall;
	DefaultCall.VelocityMps = FVector(760.0, 0.0, 0.0);
	for (int32 Step = 0; Step < 96; ++Step)
	{
		DefaultCall.Advance(1.0 / 120.0, -9.81, 0.00085);
	}

	const FHuntFlight Calm = Simulate(FVector::ZeroVector);
	TestTrue(TEXT("Default Advance matches zero-wind Advance"),
		DefaultCall.PositionCm.Equals(Calm.PositionCm, 1e-4) && DefaultCall.VelocityMps.Equals(Calm.VelocityMps, 1e-4));

	const FHuntFlight RightCrosswind = Simulate(FVector(0.0, 10.0, 0.0));
	const FHuntFlight LeftCrosswind = Simulate(FVector(0.0, -10.0, 0.0));
	// Realistic 10 m/s crosswind at ~500 m drifts a .30-06 bullet roughly 100..250 cm laterally.
	TestTrue(TEXT("Right crosswind drifts bullet in +Y"), RightCrosswind.PositionCm.Y > 80.0 && RightCrosswind.PositionCm.Y < 400.0);
	TestTrue(TEXT("Symmetric left/right crosswind deflection"),
		FMath::IsNearlyEqual(RightCrosswind.PositionCm.Y, -LeftCrosswind.PositionCm.Y, 0.05));

	const FHuntFlight Headwind = Simulate(FVector(-12.0, 0.0, 0.0));
	const FHuntFlight Tailwind = Simulate(FVector(12.0, 0.0, 0.0));
	TestTrue(TEXT("Headwind shortens travel distance"), Headwind.PositionCm.X < Calm.PositionCm.X - 50.0);
	TestTrue(TEXT("Tailwind extends travel distance"), Tailwind.PositionCm.X > Calm.PositionCm.X + 50.0);

	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FHuntWeatherWorldIntegrationTest,
	"Hunt.Weather.WorldIntegration",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FHuntWeatherWorldIntegrationTest::RunTest(const FString& Parameters)
{
	UWorld* GameWorld = nullptr;
	for (const FWorldContext& Context : GEngine->GetWorldContexts())
	{
		if (Context.World() && Context.World()->IsGameWorld())
		{
			GameWorld = Context.World();
			break;
		}
	}

	if (!TestNotNull(TEXT("Active game world available"), GameWorld))
	{
		return false;
	}

	UHuntWeatherSubsystem* Weather = GameWorld->GetSubsystem<UHuntWeatherSubsystem>();
	if (!TestNotNull(TEXT("Weather subsystem active in game world"), Weather))
	{
		return false;
	}

	const FHuntWeatherSaveState OriginalState = Weather->ExportSaveState();
	ON_SCOPE_EXIT
	{
		Weather->ClearWindOverride();
		Weather->ImportSaveState(OriginalState);
	};

	Weather->SetDynamicWeatherEnabled(false);
	Weather->SetWeather(EHuntWeatherType::Clear, 0.0f);
	const float ClearVis = Weather->GetWeatherSnapshot().VisibilityMeters;
	const float ClearNoise = Weather->GetWeatherSnapshot().AmbientNoiseLevel;

	Weather->SetWeather(EHuntWeatherType::Fog, 0.0f);
	TestTrue(TEXT("Fog sharply reduces visibility"), Weather->GetWeatherSnapshot().VisibilityMeters < ClearVis * 0.25f);

	Weather->SetWeather(EHuntWeatherType::Thunderstorm, 0.0f);
	TestTrue(TEXT("Thunderstorm increases ambient noise masking"), Weather->GetWeatherSnapshot().AmbientNoiseLevel > ClearNoise + 0.5f);
	TestTrue(TEXT("Thunderstorm has full rain intensity"), Weather->GetWeatherSnapshot().RainIntensity > 0.9f);

	Weather->TriggerLightningStrike(500.0f, 45.0f);
	TestTrue(TEXT("Lightning strike lights snapshot"), Weather->GetWeatherSnapshot().LightningFlashAlpha > 0.1f);

	Weather->SetWeather(EHuntWeatherType::Snow, 0.0f);
	TestTrue(TEXT("Snow enables snowfall intensity"), Weather->GetWeatherSnapshot().SnowIntensity > 0.5f);

	// Verify Foliage Wind MPC synchronization if present in project content.
	if (UMaterialParameterCollection* WindMPC = LoadObject<UMaterialParameterCollection>(
		nullptr, TEXT("/Game/PN_GrassLibrary/Materials/PN_WindParameters.PN_WindParameters")))
	{
		Weather->SetWindOverride(9.0f, 180.0f);
		if (UMaterialParameterCollectionInstance* Inst = GameWorld->GetParameterCollectionInstance(WindMPC))
		{
			float StrengthVal = 0.0f;
			TestTrue(TEXT("PN_WindParameters WindStrength readable"), Inst->GetScalarParameterValue(TEXT("WindStrength"), StrengthVal));
			TestTrue(TEXT("PN_WindParameters WindStrength updated to ~2.0"), StrengthVal > 1.5f);
		}
	}

	return !HasAnyErrors();
}

#endif
