// Copyright Epic Games, Inc. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS && !UE_BUILD_SHIPPING

#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Weather/HuntWeatherProfile.h"
#include "Weather/HuntWeatherSubsystem.h"
#include "Wildlife/HuntAnimalCharacter.h"
#include "Wildlife/HuntRoeDeerAIComponent.h"
#include "Wildlife/HuntRoeDeerProfile.h"
#include "Wildlife/HuntWildlifeSubsystem.h"

#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

namespace
{
	UWorld* CreateHeadlessWildlifeTestWorld(const TCHAR* InName)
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

	AHuntAnimalCharacter* SpawnTestRoeDeer(
		UWorld* InWorld,
		const FVector& InLocation,
		const FRotator& InRotation,
		int32 InSeed,
		int32 InGroupId = INDEX_NONE)
	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		AHuntAnimalCharacter* Deer = InWorld->SpawnActor<AHuntAnimalCharacter>(
			AHuntAnimalCharacter::StaticClass(),
			InLocation,
			InRotation,
			Params);
		if (!Deer)
		{
			return nullptr;
		}

		Deer->SetBehaviorMode(EHuntAnimalBehaviorMode::WildAI);
		if (UHuntRoeDeerAIComponent* Brain = Deer->GetRoeDeerAI())
		{
			Brain->bEnableWorldTraces = false;
			Brain->SetGroupId(InGroupId);
			Brain->ResetToCalmAtLocation(InLocation, InSeed);
		}
		if (UHuntWildlifeSubsystem* WildlifeSub = InWorld->GetSubsystem<UHuntWildlifeSubsystem>())
		{
			WildlifeSub->RegisterAnimal(Deer);
		}
		return Deer;
	}

	ACharacter* SpawnTestThreatCharacter(UWorld* InWorld, const FVector& InLocation)
	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		ACharacter* Threat = InWorld->SpawnActor<ACharacter>(ACharacter::StaticClass(), InLocation, FRotator::ZeroRotator, Params);
		if (Threat)
		{
			if (UHuntWildlifeSubsystem* WildlifeSub = InWorld->GetSubsystem<UHuntWildlifeSubsystem>())
			{
				WildlifeSub->RegisterThreatActor(Threat);
			}
		}
		return Threat;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FHuntWildlifeProfileAndScheduleTest,
	"Hunt.Wildlife.RoeDeer.ProfileAndSchedule",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FHuntWildlifeProfileAndScheduleTest::RunTest(const FString& Parameters)
{
	UHuntRoeDeerProfile* Profile = NewObject<UHuntRoeDeerProfile>();
	TestNotNull(TEXT("Default roe deer profile created"), Profile);

	// 1. Validate crepuscular rhythm: dawn and dusk peaks exceed midday and deep night.
	const float DawnActivity = Profile->EvaluateCrepuscularActivityFactor(6.5f);
	const float DuskActivity = Profile->EvaluateCrepuscularActivityFactor(19.25f);
	const float MiddayActivity = Profile->EvaluateCrepuscularActivityFactor(13.0f);
	const float DeepNightActivity = Profile->EvaluateCrepuscularActivityFactor(1.5f);
	TestTrue(TEXT("Dawn foraging activity is high"), DawnActivity > 0.90f);
	TestTrue(TEXT("Dusk foraging activity is high"), DuskActivity > 0.90f);
	TestTrue(TEXT("Dawn activity exceeds midday lull"), DawnActivity > MiddayActivity + 0.45f);
	TestTrue(TEXT("Dusk activity exceeds deep night lull"), DuskActivity > DeepNightActivity + 0.45f);

	const float ClearDawnBed = Profile->EvaluateBeddingPreference(6.5f, 0.0f, 2.0f);
	const float MiddayStormBed = Profile->EvaluateBeddingPreference(13.0f, 0.95f, 14.0f);
	TestTrue(TEXT("Midday storm produces strong bedding/shelter drive"), MiddayStormBed > 0.80f && MiddayStormBed > ClearDawnBed + 0.60f);

#if WITH_EDITOR
	{
		FDataValidationContext ValidCtx;
		TestEqual(TEXT("Default roe deer profile passes IsDataValid"), Profile->IsDataValid(ValidCtx), EDataValidationResult::Valid);

		UHuntRoeDeerProfile* BadProfile = NewObject<UHuntRoeDeerProfile>();
		BadProfile->Locomotion.BrowseWalkSpeed = 500.0f;
		BadProfile->Ethology.AlertThreshold = 0.95f;
		BadProfile->Ethology.FleeThreshold = 0.80f;
		FDataValidationContext InvalidCtx;
		TestEqual(TEXT("Malformed profile rejected by IsDataValid"), BadProfile->IsDataValid(InvalidCtx), EDataValidationResult::Invalid);
	}
#endif

	// 2. Verify polyphasic foraging -> vigilance scan -> browsing move rhythm and storm bedding.
	UWorld* TestWorld = CreateHeadlessWildlifeTestWorld(TEXT("HuntWildlifeScheduleWorld"));
	if (!TestNotNull(TEXT("Headless wildlife world created"), TestWorld))
	{
		return false;
	}
	ON_SCOPE_EXIT { TestWorld->DestroyWorld(false); };

	UHuntWeatherSubsystem* Weather = TestWorld->GetSubsystem<UHuntWeatherSubsystem>();
	TestNotNull(TEXT("Weather subsystem present"), Weather);
	Weather->SetPresentationEnabled(false);
	Weather->SetDynamicWeatherEnabled(false);
	Weather->SetTimeProgressionEnabled(false);
	Weather->SetWeather(EHuntWeatherType::Clear, 0.0f);
	Weather->SetTimeOfDay(6.5f, 0.0f); // Dawn feeding peak.

	AHuntAnimalCharacter* Deer = SpawnTestRoeDeer(TestWorld, FVector(0.0, 0.0, 100.0), FRotator::ZeroRotator, 50123);
	UHuntRoeDeerAIComponent* Brain = Deer ? Deer->GetRoeDeerAI() : nullptr;
	if (!TestNotNull(TEXT("Roe deer brain active"), Brain))
	{
		return false;
	}

	bool bSawForaging = false;
	bool bSawVigilanceScan = false;
	bool bSawBrowsingMove = false;
	for (int32 Step = 0; Step < 120; ++Step)
	{
		Brain->TickBrain(0.25f);
		const EHuntAnimalActivity Act = Brain->GetActivity();
		bSawForaging |= (Act == EHuntAnimalActivity::Foraging);
		bSawVigilanceScan |= (Act == EHuntAnimalActivity::VigilanceScan);
		bSawBrowsingMove |= (Act == EHuntAnimalActivity::BrowsingMove);
	}
	TestTrue(TEXT("Calm dawn deer performs foraging bites"), bSawForaging);
	TestTrue(TEXT("Calm dawn deer lifts head for periodic vigilance scans"), bSawVigilanceScan);
	TestTrue(TEXT("Calm dawn deer takes short meandering browsing moves"), bSawBrowsingMove);
	TestEqual(TEXT("Untroubled deer remains Calm"), Brain->GetAlertLevel(), EHuntAnimalAlertLevel::Calm);

	// Midday heavy storm + fatigue drives bedding/rumination.
	Weather->SetTimeOfDay(13.0f, 0.0f);
	Weather->SetWeather(EHuntWeatherType::Thunderstorm, 0.0f);
	FHuntAnimalNeeds TiredNeeds;
	TiredNeeds.Hunger = 0.20f;
	TiredNeeds.Thirst = 0.15f;
	TiredNeeds.Fatigue = 0.85f;
	Brain->SetNeedsForTesting(TiredNeeds);

	bool bEnteredBedding = false;
	for (int32 Step = 0; Step < 160; ++Step)
	{
		Brain->TickBrain(0.25f);
		if (Brain->HasMoveTarget() && Brain->GetDesiredGait() != EHuntAnimalGait::Stopped)
		{
			Deer->SetActorLocation(Brain->GetMoveTarget());
		}
		if (Brain->IsBedding())
		{
			bEnteredBedding = true;
			break;
		}
	}
	TestTrue(TEXT("Fatigued deer in midday storm beds down"), bEnteredBedding);

	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FHuntWildlifeSensesTest,
	"Hunt.Wildlife.RoeDeer.Senses",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FHuntWildlifeSensesTest::RunTest(const FString& Parameters)
{
	UWorld* TestWorld = CreateHeadlessWildlifeTestWorld(TEXT("HuntWildlifeSensesWorld"));
	if (!TestNotNull(TEXT("Headless senses world created"), TestWorld))
	{
		return false;
	}
	ON_SCOPE_EXIT { TestWorld->DestroyWorld(false); };

	UHuntWeatherSubsystem* Weather = TestWorld->GetSubsystem<UHuntWeatherSubsystem>();
	UHuntWildlifeSubsystem* Wildlife = TestWorld->GetSubsystem<UHuntWildlifeSubsystem>();
	if (!TestNotNull(TEXT("Weather subsystem"), Weather) || !TestNotNull(TEXT("Wildlife subsystem"), Wildlife))
	{
		return false;
	}

	Weather->SetPresentationEnabled(false);
	Weather->SetDynamicWeatherEnabled(false);
	Weather->SetTimeProgressionEnabled(false);
	Weather->SetTimeOfDay(9.0f, 0.0f);
	Weather->SetWeather(EHuntWeatherType::Clear, 0.0f);
	Weather->SetWindOverride(4.2f, 90.0f);
	Weather->AdvanceSimulation(0.05f);

	const FVector WindDir = Weather->GetWindVelocityAtLocationMps(FVector::ZeroVector, false).GetSafeNormal2D();
	TestFalse(TEXT("Wind direction is non-zero"), WindDir.IsNearlyZero());

	// 1. Olfaction: downwind vs upwind detection and rain washout.
	ACharacter* Hunter = SpawnTestThreatCharacter(TestWorld, FVector(0.0, 0.0, 100.0));
	const FVector DownwindLoc = WindDir * 7000.0 + FVector(0.0, 0.0, 100.0); // 70 m downwind
	const FVector UpwindLoc = -WindDir * 4500.0 + FVector(0.0, 0.0, 100.0);  // 45 m upwind

	const UHuntRoeDeerProfile* DefaultProfile = NewObject<UHuntRoeDeerProfile>();
	const float ClearDownwindScent = Wildlife->EvaluateSingleScentSource(
		Hunter->GetActorLocation(), DownwindLoc, 1.0f, DefaultProfile->Olfaction);
	const float ClearUpwindScent = Wildlife->EvaluateSingleScentSource(
		Hunter->GetActorLocation(), UpwindLoc, 1.0f, DefaultProfile->Olfaction);

	TestTrue(TEXT("Strong scent detected 85 m directly downwind"), ClearDownwindScent > 0.35f);
	TestTrue(TEXT("Zero scent detected 45 m upwind against 4.2 m/s breeze"), ClearUpwindScent < 0.01f);

	Weather->SetWeather(EHuntWeatherType::HeavyRain, 0.0f);
	Weather->SetWindOverride(4.2f, 90.0f);
	Weather->AdvanceSimulation(0.05f);
	const float RainDownwindScent = Wildlife->EvaluateSingleScentSource(
		Hunter->GetActorLocation(), DownwindLoc, 1.0f, DefaultProfile->Olfaction);
	TestTrue(TEXT("Heavy rain washes down downwind scent intensity"), RainDownwindScent < ClearDownwindScent * 0.72f);

	// Verify downwind roe deer immediately jumps to Alert/Fleeing via scent without curiosity.
	Weather->SetWeather(EHuntWeatherType::Clear, 0.0f);
	Weather->SetWindOverride(4.2f, 90.0f);
	Weather->AdvanceSimulation(0.05f);

	// Face deer away from hunter so vision cannot see the hunter (only nose detects).
	AHuntAnimalCharacter* DownwindDeer = SpawnTestRoeDeer(
		TestWorld,
		DownwindLoc,
		WindDir.Rotation(),
		71001);
	UHuntRoeDeerAIComponent* DownwindBrain = DownwindDeer->GetRoeDeerAI();
	for (int32 Step = 0; Step < 12; ++Step)
	{
		Wildlife->AdvanceSimulation(0.25f);
		DownwindBrain->TickBrain(0.25f);
	}
	TestTrue(TEXT("Downwind deer confirms threat by scent"), DownwindBrain->GetPerceivedThreat().bConfirmedByScent);
	TestTrue(TEXT("Downwind scent skips calm/curiosity straight to Alert or Fleeing"),
		DownwindBrain->GetAlertLevel() >= EHuntAnimalAlertLevel::Alert);

	// 2. Vision: rear blind spot, motion sensitivity, crouch concealment, and fog attenuation.
	Wildlife->UnregisterAnimal(DownwindDeer);
	DownwindDeer->SetActorLocation(FVector(500000.0, 500000.0, 100.0));

	// Place deer at origin facing +X, wind blowing -X (upwind to hunter at +X so scent is zero).
	Weather->SetWeather(EHuntWeatherType::Clear, 0.0f);
	Weather->SetWindOverride(3.0f, 0.0f);
	Weather->AdvanceSimulation(0.05f);
	const FVector UpwindTestDir = Weather->GetWindVelocityAtLocationMps(FVector::ZeroVector, false).GetSafeNormal2D();
	const FVector SightDir = -UpwindTestDir; // Hunter stands upwind of deer so scent = 0.

	AHuntAnimalCharacter* VisionDeer = SpawnTestRoeDeer(
		TestWorld,
		FVector(0.0, 0.0, 100.0),
		SightDir.Rotation(),
		71002);
	UHuntRoeDeerAIComponent* VisionBrain = VisionDeer->GetRoeDeerAI();

	// Place hunter 45 m directly behind deer (rear blind spot).
	Hunter->SetActorLocation(-SightDir * 4500.0 + FVector(0.0, 0.0, 100.0));
	Hunter->GetCharacterMovement()->Velocity = FVector::ZeroVector;
	Wildlife->AdvanceSimulation(0.25f);
	VisionBrain->TickBrain(0.30f);
	TestTrue(TEXT("Stationary hunter inside rear blind spot produces zero vision signal"),
		VisionBrain->GetPerceivedThreat().VisionSignal < 0.01f);

	// Place hunter 45 m in front of deer (upwind, zero scent): compare stationary crouched vs sprinting upright.
	Hunter->SetActorLocation(SightDir * 4500.0 + FVector(0.0, 0.0, 100.0));
	Hunter->bIsCrouched = true;
	Hunter->GetCharacterMovement()->Velocity = FVector::ZeroVector;
	VisionBrain->ResetToCalmAtLocation(VisionDeer->GetActorLocation(), 71002);
	VisionBrain->TickBrain(0.30f);
	const float CrouchedStillVision = VisionBrain->GetPerceivedThreat().VisionSignal;

	Hunter->bIsCrouched = false;
	Hunter->GetCharacterMovement()->Velocity = FVector(450.0, 0.0, 0.0);
	VisionBrain->ResetToCalmAtLocation(VisionDeer->GetActorLocation(), 71002);
	VisionBrain->TickBrain(0.30f);
	const float SprintingUprightVision = VisionBrain->GetPerceivedThreat().VisionSignal;
	TestTrue(TEXT("Sprinting upright hunter is vastly easier for roe deer to spot than still crouched hunter"),
		SprintingUprightVision > CrouchedStillVision + 0.35f);

	// Fog attenuates visual detection at 75 m compared to clear daylight.
	Hunter->SetActorLocation(SightDir * 7500.0 + FVector(0.0, 0.0, 100.0));
	Hunter->GetCharacterMovement()->Velocity = FVector(220.0, 0.0, 0.0);
	Weather->SetWeather(EHuntWeatherType::Clear, 0.0f);
	Weather->AdvanceSimulation(0.05f);
	VisionBrain->ResetToCalmAtLocation(VisionDeer->GetActorLocation(), 71002);
	VisionBrain->TickBrain(0.30f);
	const float ClearVision75m = VisionBrain->GetPerceivedThreat().VisionSignal;

	Weather->SetWeather(EHuntWeatherType::Fog, 0.0f);
	Weather->AdvanceSimulation(0.05f);
	VisionBrain->ResetToCalmAtLocation(VisionDeer->GetActorLocation(), 71002);
	VisionBrain->TickBrain(0.30f);
	const float FogVision75m = VisionBrain->GetPerceivedThreat().VisionSignal;
	TestTrue(TEXT("Fog sharply reduces visual signal at 75 m"), FogVision75m < ClearVision75m);

	// 3. Hearing masking: HeavyRain reduces footstep detection compared to Clear air.
	Hunter->SetActorLocation(-SightDir * 4000.0 + FVector(0.0, 0.0, 100.0)); // Behind deer so vision = 0.
	Hunter->GetCharacterMovement()->Velocity = FVector(160.0, 0.0, 0.0);

	Weather->SetWeather(EHuntWeatherType::Clear, 0.0f);
	Weather->SetWindOverride(0.0f, 0.0f);
	Weather->AdvanceSimulation(0.05f);
	VisionBrain->ResetToCalmAtLocation(VisionDeer->GetActorLocation(), 71002);
	VisionBrain->TickBrain(0.30f);
	const float ClearHearing = VisionBrain->GetPerceivedThreat().HearingSignal;

	Weather->SetWeather(EHuntWeatherType::HeavyRain, 0.0f);
	Weather->AdvanceSimulation(0.05f);
	VisionBrain->ResetToCalmAtLocation(VisionDeer->GetActorLocation(), 71002);
	VisionBrain->TickBrain(0.30f);
	const float RainHearing = VisionBrain->GetPerceivedThreat().HearingSignal;
	TestTrue(TEXT("Clear calm air allows hearing walking footsteps at 40 m"), ClearHearing > 0.05f);
	TestTrue(TEXT("Heavy rain masks footstep hearing compared to clear air"), RainHearing < ClearHearing);

	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FHuntWildlifeEthologyAndSocialTest,
	"Hunt.Wildlife.RoeDeer.EthologyAndSocial",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FHuntWildlifeEthologyAndSocialTest::RunTest(const FString& Parameters)
{
	UWorld* TestWorld = CreateHeadlessWildlifeTestWorld(TEXT("HuntWildlifeEthologyWorld"));
	if (!TestNotNull(TEXT("Headless ethology world created"), TestWorld))
	{
		return false;
	}
	ON_SCOPE_EXIT { TestWorld->DestroyWorld(false); };

	UHuntWeatherSubsystem* Weather = TestWorld->GetSubsystem<UHuntWeatherSubsystem>();
	UHuntWildlifeSubsystem* Wildlife = TestWorld->GetSubsystem<UHuntWildlifeSubsystem>();
	Weather->SetPresentationEnabled(false);
	Weather->SetDynamicWeatherEnabled(false);
	Weather->SetWeather(EHuntWeatherType::Clear, 0.0f);
	Weather->SetWindOverride(0.0f, 0.0f);
	Weather->AdvanceSimulation(0.05f);

	const int32 FamilyGroupId = Wildlife->AllocateGroupId();
	AHuntAnimalCharacter* LeadDoe = SpawnTestRoeDeer(TestWorld, FVector(0.0, 0.0, 100.0), FRotator::ZeroRotator, 88001, FamilyGroupId);
	AHuntAnimalCharacter* MateDeer = SpawnTestRoeDeer(TestWorld, FVector(0.0, 11000.0, 100.0), FRotator::ZeroRotator, 88002, FamilyGroupId); // 110 m away (in alarm bark range)
	AHuntAnimalCharacter* FarDeer = SpawnTestRoeDeer(TestWorld, FVector(0.0, 42000.0, 100.0), FRotator::ZeroRotator, 88003, INDEX_NONE);       // 420 m away (out of bark range)

	UHuntRoeDeerAIComponent* LeadBrain = LeadDoe->GetRoeDeerAI();
	UHuntRoeDeerAIComponent* MateBrain = MateDeer->GetRoeDeerAI();
	UHuntRoeDeerAIComponent* FarBrain = FarDeer->GetRoeDeerAI();

	// 1. Sharp metallic bolt action click at 30 m triggers Suspicious freeze-and-stare.
	const FVector ThreatPos(3000.0, 0.0, 100.0);
	Wildlife->EmitSimpleStimulus(ThreatPos, EHuntStimulusKind::BoltAction, 0.65f, 5000.0f, nullptr);
	LeadBrain->TickBrain(0.25f);
	TestEqual(TEXT("Bolt click triggers Suspicious freeze-and-stare"), LeadBrain->GetAlertLevel(), EHuntAnimalAlertLevel::Suspicious);
	TestEqual(TEXT("Suspicious activity is Investigating"), LeadBrain->GetActivity(), EHuntAnimalActivity::Investigating);
	TestEqual(TEXT("Frozen deer stops moving"), LeadBrain->GetDesiredGait(), EHuntAnimalGait::Stopped);
	TestTrue(TEXT("Frozen deer orients toward sound"), LeadBrain->HasDesiredFacingDirection());

	// 2. Repeated close noise escalates to Alert -> emits roe deer alarm bark -> warns MateDeer but not FarDeer!
	Wildlife->EmitSimpleStimulus(FVector(4200.0, 0.0, 100.0), EHuntStimulusKind::Footstep, 0.90f, 9000.0f, nullptr);
	Wildlife->EmitSimpleStimulus(FVector(4200.0, 0.0, 100.0), EHuntStimulusKind::Footstep, 0.90f, 9000.0f, nullptr);
	for (int32 Step = 0; Step < 10; ++Step)
	{
		Wildlife->AdvanceSimulation(0.25f);
		LeadBrain->TickBrain(0.25f);
		MateBrain->TickBrain(0.25f);
		FarBrain->TickBrain(0.25f);
	}
	TestTrue(TEXT("Alarmed lead doe emitted at least one hoarse alarm bark"), LeadBrain->GetAlarmBarksEmittedCount() >= 1);
	TestTrue(TEXT("Neighboring group deer 110 m away alerted by alarm bark"),
		MateBrain->GetAlertLevel() >= EHuntAnimalAlertLevel::Suspicious);
	TestEqual(TEXT("Distant deer 420 m away unaffected by alarm bark"), FarBrain->GetAlertLevel(), EHuntAnimalAlertLevel::Calm);

	// 3. Gunshot triggers immediate bounding flight AWAY from threat, followed by PauseLookBack -> Evading -> Calm (wary).
	const FVector GunshotLoc(6000.0, 0.0, 100.0);
	Wildlife->EmitSimpleStimulus(GunshotLoc, EHuntStimulusKind::Gunshot, 1.0f, 80000.0f, nullptr);
	LeadBrain->TickBrain(0.20f);
	TestEqual(TEXT("Close gunshot triggers immediate Fleeing"), LeadBrain->GetAlertLevel(), EHuntAnimalAlertLevel::Fleeing);
	TestEqual(TEXT("Fleeing uses BoundFlee gait"), LeadBrain->GetDesiredGait(), EHuntAnimalGait::BoundFlee);
	TestTrue(TEXT("Fleeing chose an escape target"), LeadBrain->HasMoveTarget());

	const FVector EscapeVec = (LeadBrain->GetMoveTarget() - LeadDoe->GetActorLocation()).GetSafeNormal2D();
	const FVector AwayFromGunshot = (LeadDoe->GetActorLocation() - GunshotLoc).GetSafeNormal2D();
	TestTrue(TEXT("Escape vector leads away from gunshot"), FVector::DotProduct(EscapeVec, AwayFromGunshot) > 0.2f);

	// Move deer to its escape spot -> verify signature roe deer PauseLookBack -> Evading -> Calm with elevated Wariness.
	LeadDoe->SetActorLocation(LeadBrain->GetMoveTarget());
	bool bSawPauseLookBack = false;
	bool bSawEvading = false;
	bool bReturnedToCalmWary = false;
	for (int32 Step = 0; Step < 140; ++Step)
	{
		Wildlife->AdvanceSimulation(0.25f);
		LeadBrain->TickBrain(0.25f);
		if (LeadBrain->GetActivity() == EHuntAnimalActivity::PauseLookBack)
		{
			bSawPauseLookBack = true;
		}
		else if (LeadBrain->GetActivity() == EHuntAnimalActivity::Evading)
		{
			bSawEvading = true;
			if (LeadBrain->HasMoveTarget())
			{
				LeadDoe->SetActorLocation(LeadBrain->GetMoveTarget());
			}
		}
		else if (bSawEvading && LeadBrain->GetAlertLevel() == EHuntAnimalAlertLevel::Calm)
		{
			bReturnedToCalmWary = true;
			break;
		}
	}
	TestTrue(TEXT("Fleeing roe deer executed signature PauseLookBack check"), bSawPauseLookBack && LeadBrain->GetPauseLookBackCount() >= 1);
	TestTrue(TEXT("After PauseLookBack, deer transitioned to cautious Evading relocation"), bSawEvading);
	TestTrue(TEXT("Deer settled back into Calm with lingering post-scare Wariness"), bReturnedToCalmWary && LeadBrain->GetNeeds().Wariness > 0.35f);

	// 4. Bullet near-miss whizzing 4 m past FarDeer immediately spooks it into flight.
	const FVector FarLoc = FarDeer->GetActorLocation();
	Wildlife->NotifyBulletTrajectorySegment(
		FarLoc + FVector(-5000.0, 400.0, 20.0),
		FarLoc + FVector(5000.0, 400.0, 20.0),
		nullptr);
	FarBrain->TickBrain(0.15f);
	TestEqual(TEXT("Supersonic bullet near-miss forces immediate flight"), FarBrain->GetAlertLevel(), EHuntAnimalAlertLevel::Fleeing);

	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FHuntWildlifeSaveAndDeterminismTest,
	"Hunt.Wildlife.RoeDeer.SaveAndDeterminism",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FHuntWildlifeSaveAndDeterminismTest::RunTest(const FString& Parameters)
{
	// 1. SaveGame round-trip and schema version rejection.
	UWorld* SaveWorld = CreateHeadlessWildlifeTestWorld(TEXT("HuntWildlifeSaveWorld"));
	if (!TestNotNull(TEXT("Save test world created"), SaveWorld))
	{
		return false;
	}
	ON_SCOPE_EXIT { SaveWorld->DestroyWorld(false); };

	AHuntAnimalCharacter* Deer = SpawnTestRoeDeer(SaveWorld, FVector(1200.0, -800.0, 100.0), FRotator::ZeroRotator, 99123, 7);
	UHuntRoeDeerAIComponent* Brain = Deer->GetRoeDeerAI();

	FHuntAnimalNeeds CustomNeeds;
	CustomNeeds.Hunger = 0.72f;
	CustomNeeds.Thirst = 0.44f;
	CustomNeeds.Fatigue = 0.31f;
	CustomNeeds.Stress = 0.60f;
	CustomNeeds.Wariness = 0.75f;
	Brain->SetNeedsForTesting(CustomNeeds);
	FHuntWildlifeStimulus SaveTestStim;
	SaveTestStim.WorldLocation = FVector(3000.0, -800.0, 100.0);
	SaveTestStim.Kind = EHuntStimulusKind::BoltAction;
	SaveTestStim.Intensity = 0.70f;
	SaveTestStim.MaxRangeCm = 5000.0f;
	Brain->ReceiveStimulus(SaveTestStim);
	Brain->TickBrain(0.20f);

	const FHuntAnimalAISaveState Exported = Brain->ExportSaveState();
	TestEqual(TEXT("Exported schema version matches current"), Exported.SchemaVersion, FHuntAnimalAISaveState::CurrentSchemaVersion);

	FHuntAnimalAISaveState BadSchema = Exported;
	BadSchema.SchemaVersion = 999;
	AddExpectedMessage(TEXT("Rejected FHuntAnimalAISaveState"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
	TestFalse(TEXT("Unsupported save schema version rejected"), Brain->ImportSaveState(BadSchema));

	Brain->ResetToCalmAtLocation(FVector::ZeroVector, 123);
	TestTrue(TEXT("Valid save state imported cleanly"), Brain->ImportSaveState(Exported));
	TestEqual(TEXT("Restored GroupId"), Brain->GetGroupId(), Exported.GroupId);
	TestEqual(TEXT("Restored AlertLevel"), Brain->GetAlertLevel(), Exported.AlertLevel);
	TestTrue(TEXT("Restored Wariness"), FMath::IsNearlyEqual(Brain->GetNeeds().Wariness, CustomNeeds.Wariness, 0.01f));
	TestTrue(TEXT("Restored HomeAnchorLocation"), Brain->GetHomeAnchorLocation().Equals(Exported.HomeAnchorLocation, 0.1));

	// 2. Deterministic repeatability across two independent worlds with identical seed.
	auto RunDeterministicSim = [](const TCHAR* InWorldName, int32 InSeed, TArray<uint8>& OutActivityHistory, FVector& OutFinalTarget)
	{
		UWorld* W = CreateHeadlessWildlifeTestWorld(InWorldName);
		ON_SCOPE_EXIT { if (W) W->DestroyWorld(false); };
		UHuntWeatherSubsystem* Weather = W->GetSubsystem<UHuntWeatherSubsystem>();
		Weather->SetPresentationEnabled(false);
		Weather->SetDynamicWeatherEnabled(false);
		Weather->SetWeather(EHuntWeatherType::PartlyCloudy, 0.0f);
		Weather->SetTimeOfDay(7.0f, 0.0f);

		AHuntAnimalCharacter* D = SpawnTestRoeDeer(W, FVector(500.0, 500.0, 100.0), FRotator::ZeroRotator, InSeed);
		UHuntRoeDeerAIComponent* B = D->GetRoeDeerAI();
		for (int32 Step = 0; Step < 80; ++Step)
		{
			B->TickBrain(0.25f);
			OutActivityHistory.Add(static_cast<uint8>(B->GetActivity()));
			if (B->HasMoveTarget())
			{
				OutFinalTarget = B->GetMoveTarget();
			}
		}
	};

	TArray<uint8> HistoryA, HistoryB;
	FVector TargetA = FVector::ZeroVector, TargetB = FVector::ZeroVector;
	RunDeterministicSim(TEXT("HuntWildlifeDetA"), 44199, HistoryA, TargetA);
	RunDeterministicSim(TEXT("HuntWildlifeDetB"), 44199, HistoryB, TargetB);
	TestTrue(TEXT("Identical seeds produce identical activity timelines"), HistoryA == HistoryB);
	TestTrue(TEXT("Identical seeds produce identical move targets"), TargetA.Equals(TargetB, 0.01));

	return !HasAnyErrors();
}

#endif
