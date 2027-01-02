// Copyright Epic Games, Inc. All Rights Reserved.

#include "Wildlife/HuntWildlifeSubsystem.h"

#include "Character/HuntCharacter.h"
#include "Components/CapsuleComponent.h"
#include "Debug/HuntDebugSettings.h"
#include "Debug/HuntLogChannels.h"
#include "DrawDebugHelpers.h"
#include "Engine/Engine.h"
#include "Engine/HitResult.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Water/HuntWaterSubsystem.h"
#include "Weather/HuntWeatherSubsystem.h"
#include "Wildlife/HuntAnimalCharacter.h"
#include "Wildlife/HuntRoeDeerAIComponent.h"

namespace
{
#if HUNT_WITH_DEBUG
	UHuntWildlifeSubsystem* ResolveWildlifeSubsystemForConsole(UWorld* InWorld)
	{
		if (InWorld && InWorld->IsGameWorld())
		{
			return InWorld->GetSubsystem<UHuntWildlifeSubsystem>();
		}

		if (GEngine)
		{
			for (const FWorldContext& Ctx : GEngine->GetWorldContexts())
			{
				if (Ctx.World() && Ctx.World()->IsGameWorld())
				{
					return Ctx.World()->GetSubsystem<UHuntWildlifeSubsystem>();
				}
			}
		}

		return nullptr;
	}

	static FAutoConsoleCommandWithWorldAndArgs CmdWildlifeSpawnRoeDeer(
		TEXT("hunt.AI.SpawnRoeDeer"),
		TEXT("Usage: hunt.AI.SpawnRoeDeer [Count=1..6] [DistanceMeters=35]"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& InArgs, UWorld* InWorld)
		{
			UHuntWildlifeSubsystem* Sub = ResolveWildlifeSubsystemForConsole(InWorld);
			if (!Sub)
			{
				UE_LOG(LogHuntAI, Warning, TEXT("hunt.AI.SpawnRoeDeer requires an active game world."));
				return;
			}

			const int32 Count = InArgs.Num() >= 1 ? FMath::Clamp(FCString::Atoi(*InArgs[0]), 1, 6) : 1;
			const float DistanceMeters = InArgs.Num() >= 2 ? FMath::Clamp(FCString::Atof(*InArgs[1]), 10.0f, 250.0f) : 35.0f;
			const int32 Spawned = Sub->SpawnWildRoeDeerGroup(Count, DistanceMeters);
			UE_LOG(LogHuntAI, Log, TEXT("Spawned %d wild roe deer at ~%.1f m."), Spawned, DistanceMeters);
		}));

	static FAutoConsoleCommandWithWorldAndArgs CmdWildlifeStatus(
		TEXT("hunt.AI.Status"),
		TEXT("Logs active wildlife AI states and sensory telemetry to LogHuntAI."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld* InWorld)
		{
			UHuntWildlifeSubsystem* Sub = ResolveWildlifeSubsystemForConsole(InWorld);
			if (!Sub)
			{
				return;
			}

			FVector RefLoc = FVector::ZeroVector;
			if (const UWorld* World = Sub->GetWorld())
			{
				if (const APlayerController* PC = World->GetFirstPlayerController())
				{
					if (const APawn* Pawn = PC->GetPawn())
					{
						RefLoc = Pawn->GetActorLocation();
					}
				}
			}

			UE_LOG(LogHuntAI, Log, TEXT("%s"), *Sub->BuildDebugSummaryString(RefLoc));

			TArray<AHuntAnimalCharacter*> NearbyAnimals;
			Sub->GetAnimalsInRadius(RefLoc, 500000.0f, NearbyAnimals);
			for (const AHuntAnimalCharacter* Animal : NearbyAnimals)
			{
				if (!Animal)
				{
					continue;
				}
				const float DistM = static_cast<float>(FVector::Dist2D(RefLoc, Animal->GetActorLocation())) * 0.01f;
				if (const UHuntRoeDeerAIComponent* Brain = Animal->GetRoeDeerAI())
				{
					UE_LOG(LogHuntAI, Log, TEXT("  [%.1fm] %s: %s"), DistM, *Animal->GetName(), *Brain->BuildDebugSummaryString());
				}
			}
		}));

	static FAutoConsoleCommandWithWorldAndArgs CmdWildlifeStimulus(
		TEXT("hunt.AI.TriggerStimulus"),
		TEXT("Usage: hunt.AI.TriggerStimulus <Gunshot|Noise|AlarmBark|Thunder>"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& InArgs, UWorld* InWorld)
		{
			UHuntWildlifeSubsystem* Sub = ResolveWildlifeSubsystemForConsole(InWorld);
			if (!Sub || InArgs.IsEmpty())
			{
				UE_LOG(LogHuntAI, Warning, TEXT("Usage: hunt.AI.TriggerStimulus <Gunshot|Noise|AlarmBark|Thunder>"));
				return;
			}

			AActor* SourceActor = nullptr;
			FVector Origin = FVector::ZeroVector;
			if (const UWorld* World = Sub->GetWorld())
			{
				if (const APlayerController* PC = World->GetFirstPlayerController())
				{
					if (APawn* Pawn = PC->GetPawn())
					{
						SourceActor = Pawn;
						Origin = Pawn->GetActorLocation();
					}
				}
			}

			const FString KindText = InArgs[0].TrimStartAndEnd();
			if (KindText.Equals(TEXT("Gunshot"), ESearchCase::IgnoreCase))
			{
				Sub->EmitSimpleStimulus(Origin, EHuntStimulusKind::Gunshot, 1.0f, 80000.0f, SourceActor);
			}
			else if (KindText.Equals(TEXT("AlarmBark"), ESearchCase::IgnoreCase))
			{
				Sub->EmitSimpleStimulus(Origin, EHuntStimulusKind::AlarmBark, 0.85f, 22000.0f, SourceActor);
			}
			else if (KindText.Equals(TEXT("Thunder"), ESearchCase::IgnoreCase))
			{
				Sub->EmitSimpleStimulus(Origin, EHuntStimulusKind::Thunder, 0.85f, 150000.0f, nullptr);
			}
			else
			{
				Sub->EmitSimpleStimulus(Origin, EHuntStimulusKind::Footstep, 0.80f, 10000.0f, SourceActor);
			}
		}));
#endif
}

bool UHuntWildlifeSubsystem::ShouldCreateSubsystem(UObject* InOuter) const
{
	if (!Super::ShouldCreateSubsystem(InOuter))
	{
		return false;
	}

	const UWorld* World = Cast<UWorld>(InOuter);
	return World && World->IsGameWorld();
}

void UHuntWildlifeSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	SimulationTimeSeconds = 0.0;
	NextStimulusSequenceId = 1;
	PlayerAcousticTimer = 0.0f;
	ScentSampleTimer = 0.0f;
	NextGroupId = 1;
	bBoundToWeatherLightning = false;
	bWasPlayerInAir = false;

	RegisteredAnimals.Reset();
	ExplicitThreatActors.Reset();
	ActiveStimuli.Reset();
	ScentTrailNodes.Reset();
	LastScentDropLocations.Reset();
	LastScentDropTimes.Reset();
}

void UHuntWildlifeSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);

	if (UHuntWeatherSubsystem* WeatherSub = InWorld.GetSubsystem<UHuntWeatherSubsystem>())
	{
		WeatherSub->OnLightningStrike.AddUniqueDynamic(this, &ThisClass::HandleWeatherLightningStrike);
		bBoundToWeatherLightning = true;
	}
}

void UHuntWildlifeSubsystem::Deinitialize()
{
	if (bBoundToWeatherLightning)
	{
		if (UWorld* World = GetWorld())
		{
			if (UHuntWeatherSubsystem* WeatherSub = World->GetSubsystem<UHuntWeatherSubsystem>())
			{
				WeatherSub->OnLightningStrike.RemoveDynamic(this, &ThisClass::HandleWeatherLightningStrike);
			}
		}
		bBoundToWeatherLightning = false;
	}

	RegisteredAnimals.Reset();
	ExplicitThreatActors.Reset();
	ActiveStimuli.Reset();
	ScentTrailNodes.Reset();
	LastScentDropLocations.Reset();
	LastScentDropTimes.Reset();

	Super::Deinitialize();
}

void UHuntWildlifeSubsystem::Tick(float InDeltaTime)
{
	Super::Tick(InDeltaTime);

	if (InDeltaTime <= 0.0f)
	{
		return;
	}

	AdvanceSimulation(FMath::Min(InDeltaTime, 0.25f));

#if HUNT_WITH_DEBUG
	if (UHuntDebugSettings::GetWildlifeAIDebugLevel() >= 2)
	{
		DrawDebugWorldOverlay();
	}
#endif
}

TStatId UHuntWildlifeSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UHuntWildlifeSubsystem, STATGROUP_Tickables);
}

bool UHuntWildlifeSubsystem::IsTickable() const
{
	const UWorld* World = GetWorld();
	return World && World->IsGameWorld() && !IsTemplate();
}

void UHuntWildlifeSubsystem::AdvanceSimulation(float InDeltaSeconds)
{
	const float SafeDelta = FMath::Max(0.0f, InDeltaSeconds);
	SimulationTimeSeconds += static_cast<double>(SafeDelta);

	UpdatePlayerAcousticsAndScent(SafeDelta);
	PruneExpiredData();
}

void UHuntWildlifeSubsystem::RegisterAnimal(AHuntAnimalCharacter* InAnimal)
{
	if (!IsValid(InAnimal))
	{
		return;
	}

	for (const TWeakObjectPtr<AHuntAnimalCharacter>& Existing : RegisteredAnimals)
	{
		if (Existing.Get() == InAnimal)
		{
			return;
		}
	}

	RegisteredAnimals.Add(InAnimal);
}

void UHuntWildlifeSubsystem::UnregisterAnimal(AHuntAnimalCharacter* InAnimal)
{
	RegisteredAnimals.RemoveAll([InAnimal](const TWeakObjectPtr<AHuntAnimalCharacter>& InEntry)
	{
		return !InEntry.IsValid() || InEntry.Get() == InAnimal;
	});
}

void UHuntWildlifeSubsystem::RegisterThreatActor(AActor* InThreatActor)
{
	if (!IsValid(InThreatActor))
	{
		return;
	}

	for (const TWeakObjectPtr<AActor>& Existing : ExplicitThreatActors)
	{
		if (Existing.Get() == InThreatActor)
		{
			return;
		}
	}

	ExplicitThreatActors.Add(InThreatActor);
}

void UHuntWildlifeSubsystem::UnregisterThreatActor(AActor* InThreatActor)
{
	ExplicitThreatActors.RemoveAll([InThreatActor](const TWeakObjectPtr<AActor>& InEntry)
	{
		return !InEntry.IsValid() || InEntry.Get() == InThreatActor;
	});
}

int32 UHuntWildlifeSubsystem::AllocateGroupId()
{
	return NextGroupId++;
}

void UHuntWildlifeSubsystem::EmitStimulus(const FHuntWildlifeStimulus& InStimulus)
{
	FHuntWildlifeStimulus Recorded = InStimulus;
	Recorded.TimestampSeconds = SimulationTimeSeconds;
	Recorded.SequenceId = NextStimulusSequenceId++;
	Recorded.Intensity = FMath::Clamp(Recorded.Intensity, 0.0f, 2.0f);
	Recorded.MaxRangeCm = FMath::Max(50.0f, Recorded.MaxRangeCm);

	if (ActiveStimuli.Num() >= MaxActiveStimuli)
	{
		ActiveStimuli.RemoveAt(0);
	}
	ActiveStimuli.Add(Recorded);

	if (IsUrgentStimulusKind(Recorded.Kind))
	{
		PushUrgentStimulusImmediate(Recorded);
	}
}

void UHuntWildlifeSubsystem::EmitSimpleStimulus(
	const FVector& InWorldLocation,
	EHuntStimulusKind InKind,
	float InIntensity,
	float InMaxRangeCm,
	AActor* InSourceActor,
	FVector InDirection,
	int32 InSourceGroupId)
{
	FHuntWildlifeStimulus Stimulus;
	Stimulus.WorldLocation = InWorldLocation;
	Stimulus.Direction = InDirection;
	Stimulus.SourceActor = InSourceActor;
	Stimulus.Kind = InKind;
	Stimulus.Intensity = InIntensity;
	Stimulus.MaxRangeCm = InMaxRangeCm;
	Stimulus.SourceGroupId = InSourceGroupId;
	EmitStimulus(Stimulus);
}

void UHuntWildlifeSubsystem::NotifyBulletTrajectorySegment(
	const FVector& InSegmentStartCm,
	const FVector& InSegmentEndCm,
	AActor* InInstigator)
{
	if (RegisteredAnimals.IsEmpty())
	{
		return;
	}

	constexpr float NearMissRadiusCm = 1400.0f;
	const FVector FlightDir = (InSegmentEndCm - InSegmentStartCm).GetSafeNormal();
	const FBox SegmentBounds(
		InSegmentStartCm.ComponentMin(InSegmentEndCm) - FVector(NearMissRadiusCm),
		InSegmentStartCm.ComponentMax(InSegmentEndCm) + FVector(NearMissRadiusCm));

	for (const TWeakObjectPtr<AHuntAnimalCharacter>& AnimalPtr : RegisteredAnimals)
	{
		AHuntAnimalCharacter* Animal = AnimalPtr.Get();
		if (!IsValid(Animal))
		{
			continue;
		}

		const FVector AnimalLoc = Animal->GetActorLocation();
		if (!SegmentBounds.IsInside(AnimalLoc))
		{
			continue;
		}

		const FVector ClosestPt = FMath::ClosestPointOnSegment(AnimalLoc, InSegmentStartCm, InSegmentEndCm);
		const float DistCm = static_cast<float>(FVector::Dist(AnimalLoc, ClosestPt));
		if (DistCm <= NearMissRadiusCm)
		{
			const float Proximity = 1.0f - FMath::Clamp(DistCm / NearMissRadiusCm, 0.0f, 1.0f);
			FHuntWildlifeStimulus NearMiss;
			NearMiss.WorldLocation = ClosestPt;
			NearMiss.Direction = FlightDir;
			NearMiss.SourceActor = InInstigator;
			NearMiss.Kind = EHuntStimulusKind::BulletNearMiss;
			NearMiss.Intensity = FMath::Lerp(0.85f, 1.4f, Proximity);
			NearMiss.MaxRangeCm = 3500.0f;
			NearMiss.TimestampSeconds = SimulationTimeSeconds;

			if (UHuntRoeDeerAIComponent* Brain = Animal->GetRoeDeerAI())
			{
				Brain->ReceiveStimulus(NearMiss);
			}
		}
	}
}

float UHuntWildlifeSubsystem::SampleScentAtLocation(
	const FVector& InReceiverLocation,
	const FHuntWildlifeOlfactionConfig& InConfig,
	FVector& OutScentOriginLocation,
	TWeakObjectPtr<AActor>& OutSourceActor) const
{
	float BestIntensity = 0.0f;
	OutScentOriginLocation = FVector::ZeroVector;
	OutSourceActor.Reset();

	TArray<AActor*> Threats;
	GetActiveThreatActors(Threats);

	// 1. Evaluate active threat actors directly (live body scent plume).
	for (AActor* Threat : Threats)
	{
		if (!IsValid(Threat))
		{
			continue;
		}

		const FVector ThreatLoc = Threat->GetActorLocation();
		const float Score = EvaluateSingleScentSource(ThreatLoc, InReceiverLocation, 1.0f, InConfig);
		if (Score > BestIntensity)
		{
			BestIntensity = Score;
			OutScentOriginLocation = ThreatLoc;
			OutSourceActor = Threat;
		}
	}

	// 2. Evaluate lingering scent trail packets left behind by moving threats.
	const float MaxLifetime = FMath::Max(1.0f, InConfig.ScentTrailLifetimeSeconds);
	for (const FHuntScentTrailNode& Node : ScentTrailNodes)
	{
		const float AgeSec = static_cast<float>(SimulationTimeSeconds - Node.TimestampSeconds);
		if (AgeSec < 0.0f || AgeSec > MaxLifetime)
		{
			continue;
		}

		const float AgeDecay = FMath::Square(1.0f - (AgeSec / MaxLifetime));
		const float NodeStrength = Node.BaseStrength * AgeDecay * 0.72f;
		if (NodeStrength <= 0.04f)
		{
			continue;
		}

		const float Score = EvaluateSingleScentSource(Node.WorldLocation, InReceiverLocation, NodeStrength, InConfig);
		if (Score > BestIntensity)
		{
			BestIntensity = Score;
			OutScentOriginLocation = Node.WorldLocation;
			OutSourceActor = Node.SourceActor;
		}
	}

	return FMath::Clamp(BestIntensity, 0.0f, 1.0f);
}

float UHuntWildlifeSubsystem::EvaluateSingleScentSource(
	const FVector& InSourceLocation,
	const FVector& InReceiverLocation,
	float InBaseStrength,
	const FHuntWildlifeOlfactionConfig& InConfig) const
{
	if (InBaseStrength <= KINDA_SMALL_NUMBER)
	{
		return 0.0f;
	}

	const FVector SourceToReceiver2D(
		InReceiverLocation.X - InSourceLocation.X,
		InReceiverLocation.Y - InSourceLocation.Y,
		0.0);
	const float DistMeters = static_cast<float>(SourceToReceiver2D.Size()) * 0.01f;
	const float VerticalDeltaMeters = FMath::Abs(static_cast<float>(InReceiverLocation.Z - InSourceLocation.Z)) * 0.01f;

	// Steep vertical separation weakens ground-hugging scent plumes.
	if (DistMeters > InConfig.MaxDownwindScentRangeMeters * 1.15f || VerticalDeltaMeters > 45.0f)
	{
		return 0.0f;
	}

	FVector WindDriftMps = FVector::ZeroVector;
	float ConeHalfAngleDeg = 32.0f;
	float RainIntensity = 0.0f;
	float DispersionScale = 1.0f;

	if (const UWorld* World = GetWorld())
	{
		if (const UHuntWeatherSubsystem* WeatherSub = World->GetSubsystem<UHuntWeatherSubsystem>())
		{
			WindDriftMps = WeatherSub->GetScentDriftVectorAtLocation(InSourceLocation, ConeHalfAngleDeg);
			const FHuntWeatherSnapshot& Snap = WeatherSub->GetWeatherSnapshot();
			RainIntensity = Snap.RainIntensity;
			DispersionScale = FMath::Clamp(Snap.ScentDispersionScale, 0.4f, 3.0f);
		}
	}

	const float RainRetention = 1.0f - FMath::Clamp(RainIntensity * InConfig.RainWashoutWeight, 0.0f, 0.85f);
	const float VerticalScale = FMath::Clamp(1.0f - (VerticalDeltaMeters / 50.0f) * 0.45f, 0.35f, 1.0f);

	const FVector WindDir2D = FVector(WindDriftMps.X, WindDriftMps.Y, 0.0).GetSafeNormal();
	const float WindSpeedMps = static_cast<float>(FVector(WindDriftMps.X, WindDriftMps.Y, 0.0).Size());
	const FVector ToReceiverDir = SourceToReceiver2D.GetSafeNormal();

	// Calm-air local diffusion bubble shrinks strongly on the upwind side once breeze picks up.
	float CalmBubbleRadiusM = InConfig.CalmAirScentRadiusMeters * RainRetention;
	if (WindSpeedMps > 0.25f && !ToReceiverDir.IsNearlyZero())
	{
		const float Alignment = static_cast<float>(FVector::DotProduct(ToReceiverDir, WindDir2D));
		if (Alignment < 0.0f)
		{
			const float WindPushAlpha = FMath::Clamp(WindSpeedMps / 3.5f, 0.0f, 1.0f);
			CalmBubbleRadiusM *= FMath::Lerp(1.0f, 0.16f, WindPushAlpha * (-Alignment));
		}
	}

	float CalmSignal = 0.0f;
	if (DistMeters < CalmBubbleRadiusM && CalmBubbleRadiusM > KINDA_SMALL_NUMBER)
	{
		const float Norm = 1.0f - (DistMeters / CalmBubbleRadiusM);
		CalmSignal = Norm * Norm * 0.88f;
	}

	// Wind-transported downwind plume.
	float PlumeSignal = 0.0f;
	if (WindSpeedMps > 0.25f && !ToReceiverDir.IsNearlyZero())
	{
		const float Dot = FMath::Clamp(static_cast<float>(FVector::DotProduct(ToReceiverDir, WindDir2D)), -1.0f, 1.0f);
		const float AngleDeg = FMath::RadiansToDegrees(FMath::Acos(Dot));
		const float EffectiveHalfAngle = FMath::Clamp(ConeHalfAngleDeg, 10.0f, 55.0f);

		if (AngleDeg <= EffectiveHalfAngle)
		{
			const float OptimalWind = FMath::Max(0.5f, InConfig.OptimalWindSpeedMps);
			const float RampUp = FMath::Clamp(WindSpeedMps / OptimalWind, 0.0f, 1.0f);
			const float ExcessWind = FMath::Max(0.0f, WindSpeedMps - OptimalWind);
			const float HighWindSpan = FMath::Max(2.0f, InConfig.HighDispersionWindSpeedMps - OptimalWind);
			const float TurbulenceLoss = FMath::Lerp(1.0f, 0.65f, FMath::Clamp(ExcessWind / HighWindSpan, 0.0f, 1.0f));
			const float DispersionModifier = FMath::Clamp(1.0f / FMath::Sqrt(DispersionScale), 0.52f, 1.25f);

			const float EffectiveRangeM = FMath::Lerp(
				InConfig.CalmAirScentRadiusMeters,
				InConfig.MaxDownwindScentRangeMeters,
				RampUp) * TurbulenceLoss * DispersionModifier * RainRetention;

			if (DistMeters < EffectiveRangeM && EffectiveRangeM > KINDA_SMALL_NUMBER)
			{
				const float DistNorm = 1.0f - (DistMeters / EffectiveRangeM);
				const float DistCurve = FMath::Pow(DistNorm, 1.25f);
				const float AngleNorm = AngleDeg / EffectiveHalfAngle;
				const float AngleCurve = FMath::Cos(HALF_PI * AngleNorm);
				PlumeSignal = DistCurve * AngleCurve;
			}
		}
	}

	const float Combined = FMath::Max(CalmSignal, PlumeSignal) * InBaseStrength * VerticalScale;
	return FMath::Clamp(Combined, 0.0f, 1.0f);
}

void UHuntWildlifeSubsystem::GetActiveThreatActors(TArray<AActor*>& OutThreats) const
{
	OutThreats.Reset();

	if (const UWorld* World = GetWorld())
	{
		if (const APlayerController* PC = World->GetFirstPlayerController())
		{
			if (APawn* PlayerPawn = PC->GetPawn())
			{
				if (IsValid(PlayerPawn))
				{
					OutThreats.Add(PlayerPawn);
				}
			}
		}
	}

	for (const TWeakObjectPtr<AActor>& ExplicitActor : ExplicitThreatActors)
	{
		if (AActor* Actor = ExplicitActor.Get())
		{
			if (IsValid(Actor))
			{
				OutThreats.AddUnique(Actor);
			}
		}
	}
}

void UHuntWildlifeSubsystem::QueryStimuliNearLocation(
	const FVector& InLocation,
	float InMaxRangeCm,
	uint64 InLastProcessedSequenceId,
	TArray<FHuntWildlifeStimulus>& OutStimuli) const
{
	OutStimuli.Reset();

	for (const FHuntWildlifeStimulus& Entry : ActiveStimuli)
	{
		if (Entry.SequenceId <= InLastProcessedSequenceId)
		{
			continue;
		}

		const float AllowedRange = FMath::Min(InMaxRangeCm, Entry.MaxRangeCm);
		if (FVector::DistSquared(InLocation, Entry.WorldLocation) <= FMath::Square(AllowedRange))
		{
			OutStimuli.Add(Entry);
		}
	}
}

void UHuntWildlifeSubsystem::GetGroupMembers(
	int32 InGroupId,
	TArray<AHuntAnimalCharacter*>& OutMembers,
	const AActor* InExcludeActor) const
{
	OutMembers.Reset();
	if (InGroupId == INDEX_NONE)
	{
		return;
	}

	for (const TWeakObjectPtr<AHuntAnimalCharacter>& AnimalPtr : RegisteredAnimals)
	{
		AHuntAnimalCharacter* Animal = AnimalPtr.Get();
		if (!IsValid(Animal) || Animal == InExcludeActor)
		{
			continue;
		}

		const UHuntRoeDeerAIComponent* Brain = Animal->GetRoeDeerAI();
		if (Brain && Brain->GetGroupId() == InGroupId)
		{
			OutMembers.Add(Animal);
		}
	}
}

void UHuntWildlifeSubsystem::GetAnimalsInRadius(
	const FVector& InLocation,
	float InRadiusCm,
	TArray<AHuntAnimalCharacter*>& OutAnimals,
	const AActor* InExcludeActor) const
{
	OutAnimals.Reset();
	const double RadiusSq = FMath::Square(static_cast<double>(FMath::Max(0.0f, InRadiusCm)));

	for (const TWeakObjectPtr<AHuntAnimalCharacter>& AnimalPtr : RegisteredAnimals)
	{
		AHuntAnimalCharacter* Animal = AnimalPtr.Get();
		if (!IsValid(Animal) || Animal == InExcludeActor)
		{
			continue;
		}

		if (FVector::DistSquared(InLocation, Animal->GetActorLocation()) <= RadiusSq)
		{
			OutAnimals.Add(Animal);
		}
	}
}

AHuntAnimalCharacter* UHuntWildlifeSubsystem::FindNearestAnimal(const FVector& InLocation, float& OutDistanceCm) const
{
	AHuntAnimalCharacter* Nearest = nullptr;
	double BestDistSq = TNumericLimits<double>::Max();

	for (const TWeakObjectPtr<AHuntAnimalCharacter>& AnimalPtr : RegisteredAnimals)
	{
		AHuntAnimalCharacter* Animal = AnimalPtr.Get();
		if (!IsValid(Animal))
		{
			continue;
		}

		const double DistSq = FVector::DistSquared(InLocation, Animal->GetActorLocation());
		if (DistSq < BestDistSq)
		{
			BestDistSq = DistSq;
			Nearest = Animal;
		}
	}

	OutDistanceCm = Nearest ? static_cast<float>(FMath::Sqrt(BestDistSq)) : -1.0f;
	return Nearest;
}

int32 UHuntWildlifeSubsystem::GetRegisteredAnimalCount() const
{
	int32 Count = 0;
	for (const TWeakObjectPtr<AHuntAnimalCharacter>& AnimalPtr : RegisteredAnimals)
	{
		if (AnimalPtr.IsValid())
		{
			++Count;
		}
	}
	return Count;
}

int32 UHuntWildlifeSubsystem::SpawnWildRoeDeerGroup(int32 InCount, float InDistanceMeters, const FVector* InOriginOverride)
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return 0;
	}

	FVector BaseLocation = FVector::ZeroVector;
	FVector ForwardDir = FVector::ForwardVector;

	if (InOriginOverride)
	{
		BaseLocation = *InOriginOverride;
	}
	else if (const APlayerController* PC = World->GetFirstPlayerController())
	{
		if (const APawn* Pawn = PC->GetPawn())
		{
			BaseLocation = Pawn->GetActorLocation();
			ForwardDir = Pawn->GetActorForwardVector().GetSafeNormal2D();
			if (ForwardDir.IsNearlyZero())
			{
				ForwardDir = FVector::ForwardVector;
			}
		}
	}

	UClass* SpawnClass = LoadClass<AHuntAnimalCharacter>(
		nullptr,
		TEXT("/Game/Wildlife/RoeDeer/BP_HuntRoeDeer.BP_HuntRoeDeer_C"));
	if (!SpawnClass)
	{
		SpawnClass = AHuntAnimalCharacter::StaticClass();
	}

	const int32 ClampedCount = FMath::Clamp(InCount, 1, 6);
	const int32 GroupId = (ClampedCount > 1) ? AllocateGroupId() : INDEX_NONE;
	const FVector GroupCenter = BaseLocation + ForwardDir * (InDistanceMeters * 100.0f);
	const FVector RightDir = FVector::CrossProduct(FVector::UpVector, ForwardDir).GetSafeNormal();

	int32 SpawnedCount = 0;
	for (int32 Index = 0; Index < ClampedCount; ++Index)
	{
		const float AngleRad = (ClampedCount > 1)
			? (UE_TWO_PI * static_cast<float>(Index) / static_cast<float>(ClampedCount))
			: 0.0f;
		const float OffsetDistCm = (ClampedCount > 1) ? 750.0f : 0.0f;
		FVector SpawnLoc = GroupCenter
			+ ForwardDir * (FMath::Cos(AngleRad) * OffsetDistCm)
			+ RightDir * (FMath::Sin(AngleRad) * OffsetDistCm);

		// Snap cleanly onto ground when a physics scene is present.
		if (World->GetPhysicsScene())
		{
			FHitResult GroundHit;
			const FVector TraceStart = SpawnLoc + FVector(0.0, 0.0, 3000.0);
			const FVector TraceEnd = SpawnLoc - FVector(0.0, 0.0, 6000.0);
			FCollisionQueryParams Params(SCENE_QUERY_STAT(HuntWildlifeSpawnGround), false);
			if (World->LineTraceSingleByChannel(GroundHit, TraceStart, TraceEnd, ECC_WorldStatic, Params))
			{
				SpawnLoc.Z = GroundHit.ImpactPoint.Z + 56.0;
			}
		}

		const FRotator SpawnRot(0.0, FMath::Fmod(AngleRad * 57.2958f + 120.0f, 360.0f), 0.0);
		FActorSpawnParameters SpawnParams;
		SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;

		if (AHuntAnimalCharacter* Deer = World->SpawnActor<AHuntAnimalCharacter>(SpawnClass, SpawnLoc, SpawnRot, SpawnParams))
		{
			Deer->SetBehaviorMode(EHuntAnimalBehaviorMode::WildAI);
			if (UHuntRoeDeerAIComponent* Brain = Deer->GetRoeDeerAI())
			{
				Brain->SetGroupId(GroupId);
				Brain->SetHomeAnchorLocation(GroupCenter);
			}
			++SpawnedCount;
		}
	}

	return SpawnedCount;
}

FString UHuntWildlifeSubsystem::BuildDebugSummaryString(const FVector& InReferenceLocation) const
{
	const int32 TotalCount = GetRegisteredAnimalCount();
	float NearestDistCm = -1.0f;
	const AHuntAnimalCharacter* Nearest = FindNearestAnimal(InReferenceLocation, NearestDistCm);

	if (!Nearest)
	{
		return FString::Printf(TEXT("[Hunt AI] Wildlife: %d active | Stimuli: %d | ScentNodes: %d"),
			TotalCount, ActiveStimuli.Num(), ScentTrailNodes.Num());
	}

	const UHuntRoeDeerAIComponent* Brain = Nearest->GetRoeDeerAI();
	if (!Brain)
	{
		return FString::Printf(TEXT("[Hunt AI] Wildlife: %d | Nearest: %s (%.1f m)"),
			TotalCount, *Nearest->GetName(), NearestDistCm * 0.01f);
	}

	return FString::Printf(
		TEXT("[Hunt AI] Wildlife: %d | Nearest: %s (%.1f m) | %s"),
		TotalCount,
		*Nearest->GetName(),
		NearestDistCm * 0.01f,
		*Brain->BuildDebugSummaryString());
}

void UHuntWildlifeSubsystem::HandleWeatherLightningStrike(
	const FVector& InStrikeWorldLocation,
	float InIntensity,
	float InThunderDelaySeconds)
{
	// Thunder startles nearby roe deer; close strikes raise immediate vigilance or flight.
	const float RangeCm = FMath::Lerp(80000.0f, 180000.0f, FMath::Clamp(InIntensity, 0.2f, 1.0f));
	const float StartleIntensity = FMath::Clamp(InIntensity * (1.0f - FMath::Clamp(InThunderDelaySeconds / 8.0f, 0.0f, 0.7f)), 0.25f, 1.0f);
	EmitSimpleStimulus(InStrikeWorldLocation, EHuntStimulusKind::Thunder, StartleIntensity, RangeCm, nullptr);
}

void UHuntWildlifeSubsystem::UpdatePlayerAcousticsAndScent(float InDeltaSeconds)
{
	TArray<AActor*> Threats;
	GetActiveThreatActors(Threats);

	// 1. Drop periodic lingering scent trail nodes behind active threats.
	ScentSampleTimer += InDeltaSeconds;
	if (ScentSampleTimer >= 1.25f)
	{
		ScentSampleTimer = 0.0f;
		for (AActor* Threat : Threats)
		{
			if (!IsValid(Threat))
			{
				continue;
			}

			const FVector Loc = Threat->GetActorLocation();
			const FVector* PrevLoc = LastScentDropLocations.Find(Threat);
			const double* PrevTime = LastScentDropTimes.Find(Threat);
			const bool bMovedEnough = !PrevLoc || FVector::DistSquared2D(*PrevLoc, Loc) >= FMath::Square(320.0);
			const bool bIntervalElapsed = !PrevTime || (SimulationTimeSeconds - *PrevTime) >= 4.0;

			if (bMovedEnough || bIntervalElapsed)
			{
				FHuntScentTrailNode Node;
				Node.WorldLocation = Loc;
				Node.TimestampSeconds = SimulationTimeSeconds;
				Node.BaseStrength = 1.0f;
				Node.SourceActor = Threat;

				if (ScentTrailNodes.Num() >= MaxScentTrailNodes)
				{
					ScentTrailNodes.RemoveAt(0);
				}
				ScentTrailNodes.Add(Node);

				LastScentDropLocations.Add(Threat, Loc);
				LastScentDropTimes.Add(Threat, SimulationTimeSeconds);
			}
		}
	}

	// 2. Emit periodic player footstep/splash/landing stimuli calibrated to gait and ground wetness.
	const UWorld* World = GetWorld();
	const APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	AHuntCharacter* PlayerChar = PC ? Cast<AHuntCharacter>(PC->GetPawn()) : nullptr;
	if (!IsValid(PlayerChar))
	{
		bWasPlayerInAir = false;
		return;
	}

	const EHuntGait CurrentGait = PlayerChar->GetCurrentGait();
	const bool bInAirNow = (CurrentGait == EHuntGait::InAir);
	const UHuntWeatherSubsystem* WeatherSub = World->GetSubsystem<UHuntWeatherSubsystem>();
	const float GroundNoiseScale = WeatherSub
		? WeatherSub->GetFootstepNoiseScaleAtLocation(PlayerChar->GetActorLocation())
		: 1.0f;

	// Detect hard jump landing thud immediately.
	if (bWasPlayerInAir && !bInAirNow)
	{
		const bool bWetLanding = PlayerChar->GetWaterState() != EHuntWaterState::Dry;
		EmitSimpleStimulus(
			PlayerChar->GetActorLocation(),
			bWetLanding ? EHuntStimulusKind::WaterSplash : EHuntStimulusKind::Footstep,
			bWetLanding ? 0.90f : 0.78f * GroundNoiseScale,
			(bWetLanding ? 11500.0f : 9500.0f) * GroundNoiseScale,
			PlayerChar);
	}
	bWasPlayerInAir = bInAirNow;

	PlayerAcousticTimer += InDeltaSeconds;
	if (PlayerAcousticTimer < 0.42f)
	{
		return;
	}
	PlayerAcousticTimer = 0.0f;

	const float HorizontalSpeed = static_cast<float>(PlayerChar->GetVelocity().Size2D());
	if (HorizontalSpeed < 22.0f || bInAirNow)
	{
		return;
	}

	EHuntStimulusKind Kind = EHuntStimulusKind::Footstep;
	float Intensity = 0.42f;
	float RangeCm = 6200.0f;

	switch (CurrentGait)
	{
	case EHuntGait::QuietWalk:
		Intensity = 0.18f;
		RangeCm = 2400.0f;
		break;
	case EHuntGait::Crouched:
		Intensity = 0.22f;
		RangeCm = 2800.0f;
		break;
	case EHuntGait::Walk:
		Intensity = 0.48f;
		RangeCm = 6200.0f;
		break;
	case EHuntGait::Sprint:
		Intensity = 0.88f;
		RangeCm = 13500.0f;
		break;
	case EHuntGait::Wading:
	case EHuntGait::Swimming:
		Kind = EHuntStimulusKind::WaterSplash;
		Intensity = FMath::Clamp(HorizontalSpeed / 260.0f, 0.35f, 0.92f);
		RangeCm = FMath::Lerp(6000.0f, 12500.0f, Intensity);
		break;
	default:
		return;
	}

	const float AppliedNoiseScale = (Kind == EHuntStimulusKind::WaterSplash) ? 1.0f : GroundNoiseScale;
	EmitSimpleStimulus(
		PlayerChar->GetActorLocation(),
		Kind,
		FMath::Clamp(Intensity * AppliedNoiseScale, 0.05f, 1.0f),
		RangeCm * AppliedNoiseScale,
		PlayerChar);
}

void UHuntWildlifeSubsystem::PruneExpiredData()
{
	RegisteredAnimals.RemoveAll([](const TWeakObjectPtr<AHuntAnimalCharacter>& InEntry)
	{
		return !InEntry.IsValid();
	});

	ExplicitThreatActors.RemoveAll([](const TWeakObjectPtr<AActor>& InEntry)
	{
		return !InEntry.IsValid();
	});

	ActiveStimuli.RemoveAll([this](const FHuntWildlifeStimulus& InEntry)
	{
		return (SimulationTimeSeconds - InEntry.TimestampSeconds) > StimulusRetentionSeconds;
	});

	ScentTrailNodes.RemoveAll([this](const FHuntScentTrailNode& InNode)
	{
		return (SimulationTimeSeconds - InNode.TimestampSeconds) > 65.0;
	});
}

void UHuntWildlifeSubsystem::PushUrgentStimulusImmediate(const FHuntWildlifeStimulus& InStimulus)
{
	const double MaxRangeSq = FMath::Square(static_cast<double>(InStimulus.MaxRangeCm));

	for (const TWeakObjectPtr<AHuntAnimalCharacter>& AnimalPtr : RegisteredAnimals)
	{
		AHuntAnimalCharacter* Animal = AnimalPtr.Get();
		if (!IsValid(Animal) || Animal == InStimulus.SourceActor.Get())
		{
			continue;
		}

		if (FVector::DistSquared(Animal->GetActorLocation(), InStimulus.WorldLocation) > MaxRangeSq)
		{
			continue;
		}

		if (UHuntRoeDeerAIComponent* Brain = Animal->GetRoeDeerAI())
		{
			Brain->ReceiveStimulus(InStimulus);
		}
	}
}

bool UHuntWildlifeSubsystem::IsUrgentStimulusKind(EHuntStimulusKind InKind) const
{
	switch (InKind)
	{
	case EHuntStimulusKind::Gunshot:
	case EHuntStimulusKind::BulletImpact:
	case EHuntStimulusKind::BulletNearMiss:
	case EHuntStimulusKind::AlarmBark:
	case EHuntStimulusKind::VisualFlee:
	case EHuntStimulusKind::Thunder:
	case EHuntStimulusKind::PhysicalImpact:
	case EHuntStimulusKind::BoltAction:
		return true;
	default:
		return false;
	}
}

void UHuntWildlifeSubsystem::DrawDebugWorldOverlay() const
{
#if HUNT_WITH_DEBUG
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	// Draw downwind scent cone from player.
	if (const APlayerController* PC = World->GetFirstPlayerController())
	{
		if (const APawn* PlayerPawn = PC->GetPawn())
		{
			const FVector Origin = PlayerPawn->GetActorLocation() + FVector(0.0, 0.0, 40.0);
			if (const UHuntWeatherSubsystem* WeatherSub = World->GetSubsystem<UHuntWeatherSubsystem>())
			{
				float ConeHalfAngleDeg = 22.0f;
				const FVector Drift = WeatherSub->GetScentDriftVectorAtLocation(Origin, ConeHalfAngleDeg);
				const FVector WindDir = FVector(Drift.X, Drift.Y, 0.0).GetSafeNormal();
				const float WindSpeed = static_cast<float>(FVector(Drift.X, Drift.Y, 0.0).Size());
				if (WindSpeed > 0.25f && !WindDir.IsNearlyZero())
				{
					const float DrawLengthCm = FMath::Lerp(2500.0f, 12000.0f, FMath::Clamp(WindSpeed / 5.0f, 0.0f, 1.0f));
					const FVector LeftEdge = WindDir.RotateAngleAxis(-ConeHalfAngleDeg, FVector::UpVector);
					const FVector RightEdge = WindDir.RotateAngleAxis(ConeHalfAngleDeg, FVector::UpVector);
					DrawDebugLine(World, Origin, Origin + WindDir * DrawLengthCm, FColor(80, 210, 255), false, 0.0f, 0, 2.5f);
					DrawDebugLine(World, Origin, Origin + LeftEdge * DrawLengthCm, FColor(60, 160, 220), false, 0.0f, 0, 1.5f);
					DrawDebugLine(World, Origin, Origin + RightEdge * DrawLengthCm, FColor(60, 160, 220), false, 0.0f, 0, 1.5f);
				}
			}
		}
	}

	// Draw per-animal AI state and sensory telemetry.
	for (const TWeakObjectPtr<AHuntAnimalCharacter>& AnimalPtr : RegisteredAnimals)
	{
		if (const AHuntAnimalCharacter* Animal = AnimalPtr.Get())
		{
			if (const UHuntRoeDeerAIComponent* Brain = Animal->GetRoeDeerAI())
			{
				Brain->DrawDebugInfo(World, 0.0f);
			}
		}
	}
#endif
}
