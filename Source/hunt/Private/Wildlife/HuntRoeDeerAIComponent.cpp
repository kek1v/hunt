// Copyright Epic Games, Inc. All Rights Reserved.

#include "Wildlife/HuntRoeDeerAIComponent.h"

#include "Character/HuntCharacter.h"
#include "Debug/HuntLogChannels.h"
#include "DrawDebugHelpers.h"
#include "Engine/HitResult.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundBase.h"
#include "Water/HuntWaterSubsystem.h"
#include "Weather/HuntWeatherSubsystem.h"
#include "Wildlife/HuntAnimalCharacter.h"
#include "Wildlife/HuntWildlifeSubsystem.h"

UHuntRoeDeerAIComponent::UHuntRoeDeerAIComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

void UHuntRoeDeerAIComponent::BeginPlay()
{
	Super::BeginPlay();
	EnsureInitialized();
}

void UHuntRoeDeerAIComponent::EndPlay(const EEndPlayReason::Type InEndPlayReason)
{
	Super::EndPlay(InEndPlayReason);
}

void UHuntRoeDeerAIComponent::EnsureProfileLoaded() const
{
	if (SpeciesProfile)
	{
		return;
	}

	if (!RuntimeDefaultProfile)
	{
		RuntimeDefaultProfile = NewObject<UHuntRoeDeerProfile>(GetTransientPackage(), NAME_None, RF_Transient);
		if (RuntimeDefaultProfile)
		{
			RuntimeDefaultProfile->PopulateDefaultRoeDeerSettings();
		}
	}
}

UHuntRoeDeerProfile* UHuntRoeDeerAIComponent::GetSpeciesProfile() const
{
	EnsureProfileLoaded();
	return SpeciesProfile ? SpeciesProfile.Get() : RuntimeDefaultProfile.Get();
}

void UHuntRoeDeerAIComponent::SetSpeciesProfile(UHuntRoeDeerProfile* InProfile)
{
	SpeciesProfile = InProfile;
}

void UHuntRoeDeerAIComponent::SetHomeAnchorLocation(const FVector& InLocation)
{
	HomeAnchorLocation = InLocation;
}

void UHuntRoeDeerAIComponent::EnsureInitialized()
{
	if (bInitialized)
	{
		return;
	}

	EnsureProfileLoaded();
	const AActor* OwnerActor = GetOwner();
	const FVector OwnerLoc = OwnerActor ? OwnerActor->GetActorLocation() : FVector::ZeroVector;

	if (bUseSpawnLocationAsHomeAnchor && HomeAnchorLocation.IsNearlyZero())
	{
		HomeAnchorLocation = OwnerLoc;
	}

	int32 EffectiveSeed = RandomSeed;
	if (EffectiveSeed == 0)
	{
		const int32 QuantX = FMath::RoundToInt(OwnerLoc.X * 0.01);
		const int32 QuantY = FMath::RoundToInt(OwnerLoc.Y * 0.01);
		const uint32 NameHash = OwnerActor ? GetTypeHash(OwnerActor->GetFName()) : 0x51A7u;
		EffectiveSeed = static_cast<int32>((static_cast<uint32>(QuantX) * 73856093u)
			^ (static_cast<uint32>(QuantY) * 19349663u)
			^ NameHash);
		if (EffectiveSeed == 0)
		{
			EffectiveSeed = 204811;
		}
	}

	BrainRng.Initialize(EffectiveSeed);
	GenerateTemperamentFromRng();

	BrainTimeSeconds = 0.0;
	LastProcessedStimulusSequenceId = 0;
	AlertLevel = EHuntAnimalAlertLevel::Calm;
	Activity = EHuntAnimalActivity::Foraging;
	DesiredGait = EHuntAnimalGait::Stopped;
	PerceivedThreat.Reset();
	DangerZones.Reset();

	Needs.Hunger = BrainRng.FRandRange(0.35f, 0.68f);
	Needs.Thirst = BrainRng.FRandRange(0.15f, 0.45f);
	Needs.Fatigue = BrainRng.FRandRange(0.12f, 0.40f);
	Needs.Stress = 0.0f;
	Needs.Wariness = 0.0f;

	StateTimerSeconds = 0.0f;
	const UHuntRoeDeerProfile* Profile = GetSpeciesProfile();
	StateDurationSeconds = Profile
		? BrainRng.FRandRange(Profile->Schedule.ForageBiteMinSeconds, Profile->Schedule.ForageBiteMaxSeconds)
		: 5.0f;
	SensoryAccumulatedSeconds = BrainRng.FRandRange(0.0f, 0.2f); // Stagger initial sensory probes across herd.
	LastProgressCheckLocation = OwnerLoc;

	bInitialized = true;
}

void UHuntRoeDeerAIComponent::GenerateTemperamentFromRng()
{
	Temperament.Boldness = FMath::Clamp(BrainRng.FRandRange(0.22f, 0.78f), 0.0f, 1.0f);
	Temperament.Curiosity = FMath::Clamp(BrainRng.FRandRange(0.20f, 0.75f), 0.0f, 1.0f);
	Temperament.VigilanceBias = FMath::Clamp(BrainRng.FRandRange(0.25f, 0.80f), 0.0f, 1.0f);
	Temperament.SocialCohesion = FMath::Clamp(BrainRng.FRandRange(0.40f, 0.85f), 0.0f, 1.0f);
	Temperament.HomeRangeRadiusCm = BrainRng.FRandRange(18000.0f, 32000.0f);
}

void UHuntRoeDeerAIComponent::ResetToCalmAtLocation(const FVector& InAnchorLocation, int32 InRandomSeed)
{
	HomeAnchorLocation = InAnchorLocation;
	if (InRandomSeed != 0)
	{
		RandomSeed = InRandomSeed;
	}
	bInitialized = false;
	bHasMoveTarget = false;
	bHasDesiredFacing = false;
	bHasHeadLookTarget = false;
	bHasKnownWaterSpot = false;
	bIsDeepResting = false;
	bIsChewingCud = false;
	bRecentlyBarked = false;
	bPendingCoverEdgeScan = false;
	RemainingAlarmBarks = 0;
	ConsecutiveForageBites = 0;
	ConsecutiveFleeBursts = 0;
	AlarmBarksEmittedTotal = 0;
	PauseLookBackCountTotal = 0;

	EnsureInitialized();
}

void UHuntRoeDeerAIComponent::TickBrain(float InDeltaSeconds)
{
	EnsureInitialized();

	if (InDeltaSeconds <= 0.0f)
	{
		return;
	}

	const float SafeDelta = FMath::Min(InDeltaSeconds, 0.5f);
	BrainTimeSeconds += static_cast<double>(SafeDelta);
	StateTimerSeconds += SafeDelta;

	if (BarkVisualPulseTimer > 0.0f)
	{
		BarkVisualPulseTimer = FMath::Max(0.0f, BarkVisualPulseTimer - SafeDelta);
		bRecentlyBarked = (BarkVisualPulseTimer > 0.0f);
	}

	// 1. Staggered sensory perception (budgeted by proximity and alert tier).
	SensoryAccumulatedSeconds += SafeDelta;
	const float TargetSensoryInterval = ComputeSensoryIntervalSeconds();
	if (SensoryAccumulatedSeconds >= TargetSensoryInterval)
	{
		const float SensoryDt = SensoryAccumulatedSeconds;
		SensoryAccumulatedSeconds = 0.0f;
		UpdateSenses(SensoryDt);
	}

	// 2. Needs progression, danger zone decay, and awareness escalation/decay.
	UpdateNeedsAndMemory(SafeDelta);
	UpdateAlertEscalation(SafeDelta);

	// 3. Behavioral state machine driving movement targets, gaits, scans, barks, and flight.
	UpdateBehaviorStateMachine(SafeDelta);
}

void UHuntRoeDeerAIComponent::ReceiveStimulus(const FHuntWildlifeStimulus& InStimulus)
{
	EnsureInitialized();
	ApplyStimulusEffect(InStimulus);
}

void UHuntRoeDeerAIComponent::NotifyProjectileHit(
	const FVector& InHitLocation,
	const FVector& InShotDirection,
	AActor* InInstigator)
{
	EnsureInitialized();

	FHuntWildlifeStimulus ImpactStim;
	ImpactStim.WorldLocation = InHitLocation;
	ImpactStim.Direction = InShotDirection;
	ImpactStim.SourceActor = InInstigator;
	ImpactStim.Kind = EHuntStimulusKind::PhysicalImpact;
	ImpactStim.Intensity = 1.6f;
	ImpactStim.MaxRangeCm = 5000.0f;
	ApplyStimulusEffect(ImpactStim);
}

float UHuntRoeDeerAIComponent::ComputeSensoryIntervalSeconds() const
{
	if (AlertLevel != EHuntAnimalAlertLevel::Calm)
	{
		return 0.14f;
	}

	const AActor* OwnerActor = GetOwner();
	const UWorld* World = GetWorld();
	const UHuntWildlifeSubsystem* WildlifeSub = World ? World->GetSubsystem<UHuntWildlifeSubsystem>() : nullptr;
	if (!OwnerActor || !WildlifeSub)
	{
		return 0.25f;
	}

	TArray<AActor*> Threats;
	WildlifeSub->GetActiveThreatActors(Threats);
	if (Threats.IsEmpty())
	{
		return 0.55f;
	}

	double MinDistSq = TNumericLimits<double>::Max();
	const FVector OwnerLoc = OwnerActor->GetActorLocation();
	for (const AActor* Threat : Threats)
	{
		if (IsValid(Threat))
		{
			MinDistSq = FMath::Min(MinDistSq, FVector::DistSquared(OwnerLoc, Threat->GetActorLocation()));
		}
	}

	if (MinDistSq <= FMath::Square(18000.0))
	{
		return 0.20f;
	}
	if (MinDistSq <= FMath::Square(45000.0))
	{
		return 0.50f;
	}
	return 1.25f;
}

void UHuntRoeDeerAIComponent::UpdateSenses(float InSensoryDeltaSeconds)
{
	const UHuntRoeDeerProfile* Profile = GetSpeciesProfile();
	const AActor* OwnerActor = GetOwner();
	const UWorld* World = GetWorld();
	if (!Profile || !OwnerActor || !World)
	{
		return;
	}

	const UHuntWildlifeSubsystem* WildlifeSub = World->GetSubsystem<UHuntWildlifeSubsystem>();
	TArray<AActor*> Threats;
	if (WildlifeSub)
	{
		WildlifeSub->GetActiveThreatActors(Threats);
	}

	// 1. Vision.
	float VisionSignal = 0.0f;
	FVector VisionLoc = FVector::ZeroVector;
	TWeakObjectPtr<AActor> VisionActor;
	EvaluateVision(Threats, VisionSignal, VisionLoc, VisionActor);

	// 2. Continuous movement hearing.
	float HearingSignal = 0.0f;
	FVector HearingLoc = FVector::ZeroVector;
	TWeakObjectPtr<AActor> HearingActor;
	EvaluateContinuousHearing(Threats, HearingSignal, HearingLoc, HearingActor);

	// 3. Olfaction (wind-borne scent plume + lingering trail).
	float ScentSignal = 0.0f;
	FVector ScentLoc = FVector::ZeroVector;
	TWeakObjectPtr<AActor> ScentActor;
	if (WildlifeSub)
	{
		ScentSignal = WildlifeSub->SampleScentAtLocation(
			OwnerActor->GetActorLocation(),
			Profile->Olfaction,
			ScentLoc,
			ScentActor);
	}

	// 4. Visual social contagion from neighboring conspecifics.
	float SocialSignal = 0.0f;
	FVector SocialThreatLoc = FVector::ZeroVector;
	TWeakObjectPtr<AActor> SocialSource;
	EvaluateSocialVisualContagion(SocialSignal, SocialThreatLoc, SocialSource);

	// Decay instantaneous discrete hearing residue slightly before merging fresh scans.
	PerceivedThreat.VisionSignal = VisionSignal;
	PerceivedThreat.HearingSignal = FMath::Max(HearingSignal, PerceivedThreat.HearingSignal * FMath::Exp(-1.6f * InSensoryDeltaSeconds));
	PerceivedThreat.ScentSignal = ScentSignal;
	PerceivedThreat.SocialSignal = FMath::Max(SocialSignal, PerceivedThreat.SocialSignal * FMath::Exp(-1.2f * InSensoryDeltaSeconds));

	// 5. Consume non-urgent buffered world stimuli emitted since last check (each applies its own impulse directly).
	ProcessBufferedStimuli();

	// 6. Fuse continuous sensory channels into unified awareness without double-counting decaying discrete impulses.
	const float ShynessGainScale = FMath::Lerp(1.22f, 0.85f, Temperament.Boldness) * (1.0f + Needs.Wariness * 0.35f);

	const float VisionGain = VisionSignal * Profile->Vision.MaxAwarenessGainPerSec;
	const float HearingGain = HearingSignal * Profile->Hearing.MaxAwarenessGainPerSec;
	const float ScentGain = ScentSignal * Profile->Olfaction.MaxAwarenessGainPerSec;
	const float SocialGain = SocialSignal * 0.95f;

	// Multi-modal confirmation bonus: when 2+ senses agree, wild prey confirms threat rapidly.
	int32 ActiveChannels = 0;
	ActiveChannels += (VisionSignal > 0.12f) ? 1 : 0;
	ActiveChannels += (PerceivedThreat.HearingSignal > 0.12f) ? 1 : 0;
	ActiveChannels += (ScentSignal > 0.12f) ? 1 : 0;
	ActiveChannels += (PerceivedThreat.SocialSignal > 0.15f) ? 1 : 0;
	const float SynergyMultiplier = (ActiveChannels >= 2) ? 1.38f : 1.0f;

	const float PeakRate = FMath::Max(FMath::Max(VisionGain, HearingGain), FMath::Max(ScentGain, SocialGain));
	if (PeakRate > 0.01f)
	{
		PerceivedThreat.Awareness = FMath::Clamp(
			PerceivedThreat.Awareness + PeakRate * SynergyMultiplier * ShynessGainScale * InSensoryDeltaSeconds,
			0.0f,
			1.0f);
		PerceivedThreat.LastPerceivedTimeSeconds = BrainTimeSeconds;

		// Determine dominant channel and best-known threat location.
		EHuntSensoryChannel BestChannel = EHuntSensoryChannel::None;
		float BestRate = 0.0f;
		FVector BestLoc = PerceivedThreat.LastKnownLocation;
		TWeakObjectPtr<AActor> BestActor = PerceivedThreat.SourceActor;

		if (ScentGain >= BestRate && ScentSignal > 0.05f)
		{
			BestRate = ScentGain;
			BestChannel = EHuntSensoryChannel::Smell;
			BestLoc = ScentLoc;
			BestActor = ScentActor;
		}
		if (VisionGain > BestRate && VisionSignal > 0.05f)
		{
			BestRate = VisionGain;
			BestChannel = EHuntSensoryChannel::Vision;
			BestLoc = VisionLoc;
			BestActor = VisionActor;
		}
		if (HearingGain > BestRate && HearingSignal > 0.05f)
		{
			BestRate = HearingGain;
			BestChannel = EHuntSensoryChannel::Hearing;
			BestLoc = HearingLoc;
			BestActor = HearingActor;
		}
		if (SocialGain > BestRate && SocialSignal > 0.05f)
		{
			BestRate = SocialGain;
			BestChannel = EHuntSensoryChannel::SocialAlarm;
			BestLoc = SocialThreatLoc;
			BestActor = SocialSource;
		}

		if (BestChannel != EHuntSensoryChannel::None)
		{
			PerceivedThreat.DominantChannel = BestChannel;
			if (!BestLoc.IsNearlyZero())
			{
				PerceivedThreat.LastKnownLocation = BestLoc;
				const FVector ToThreat2D(
					BestLoc.X - OwnerActor->GetActorLocation().X,
					BestLoc.Y - OwnerActor->GetActorLocation().Y,
					0.0);
				if (!ToThreat2D.IsNearlyZero())
				{
					PerceivedThreat.ThreatDirection = ToThreat2D.GetSafeNormal();
				}
			}
			if (BestActor.IsValid())
			{
				PerceivedThreat.SourceActor = BestActor;
			}
		}

		// Authentic roe deer rule: strong downwind human scent skips curiosity and drives rapid alarm/flight.
		if (PerceivedThreat.ScentSignal >= Profile->Olfaction.ConfirmedScentThreshold)
		{
			PerceivedThreat.bConfirmedByScent = true;
			PerceivedThreat.Awareness = FMath::Max(
				PerceivedThreat.Awareness,
				FMath::Lerp(Profile->Ethology.AlertThreshold, Profile->Ethology.FleeThreshold,
					FMath::Clamp((PerceivedThreat.ScentSignal - Profile->Olfaction.ConfirmedScentThreshold) / 0.45f, 0.0f, 1.0f)));
		}
	}
}

void UHuntRoeDeerAIComponent::EvaluateVision(
	const TArray<AActor*>& InThreats,
	float& OutBestSignal,
	FVector& OutLocation,
	TWeakObjectPtr<AActor>& OutActor) const
{
	OutBestSignal = 0.0f;
	OutLocation = FVector::ZeroVector;
	OutActor.Reset();

	const UHuntRoeDeerProfile* Profile = GetSpeciesProfile();
	const AActor* OwnerActor = GetOwner();
	const UWorld* World = GetWorld();
	if (!Profile || !OwnerActor || !World || InThreats.IsEmpty())
	{
		return;
	}

	const FVector OwnerLoc = OwnerActor->GetActorLocation();
	const FVector EyeLoc = OwnerLoc + FVector(0.0, 0.0, Profile->Vision.EyeHeightAboveCenterCm);
	const FVector Forward2D = OwnerActor->GetActorForwardVector().GetSafeNormal2D();

	// Weather visibility & nocturnal modulation.
	float WeatherVisMeters = 1000.0f;
	bool bIsNight = false;
	if (const UHuntWeatherSubsystem* WeatherSub = World->GetSubsystem<UHuntWeatherSubsystem>())
	{
		WeatherVisMeters = WeatherSub->GetVisibilityDistanceMetersAtLocation(OwnerLoc);
		bIsNight = WeatherSub->GetWeatherSnapshot().bIsNight;
	}

	float PostureRangeScale = 1.0f;
	if (Activity == EHuntAnimalActivity::Foraging || Activity == EHuntAnimalActivity::Drinking)
	{
		PostureRangeScale = Profile->Vision.GrazingPostureRangeScale;
	}
	else if (Activity == EHuntAnimalActivity::Bedding)
	{
		PostureRangeScale = Profile->Vision.BeddingPostureRangeScale * (bIsDeepResting ? 0.65f : 1.0f);
	}
	else if (Activity == EHuntAnimalActivity::VigilanceScan
		|| Activity == EHuntAnimalActivity::Investigating
		|| Activity == EHuntAnimalActivity::AlarmBarking
		|| Activity == EHuntAnimalActivity::PauseLookBack)
	{
		PostureRangeScale = 1.15f;
	}

	const float NightScale = bIsNight ? Profile->Vision.NightVisionRangeScale : 1.0f;
	// Atmospheric visibility contrast reduction (Koschmieder attenuation in fog/heavy rain/snow).
	const float AtmosphericRangeScale = FMath::Clamp(WeatherVisMeters / 350.0f, 0.25f, 1.0f);
	const float BaseRangeM = FMath::Min(Profile->Vision.BaseVisionRangeMeters * AtmosphericRangeScale, WeatherVisMeters) * PostureRangeScale * NightScale;
	if (BaseRangeM <= 1.0f)
	{
		return;
	}

	for (AActor* Threat : InThreats)
	{
		if (!IsValid(Threat) || Threat == OwnerActor)
		{
			continue;
		}

		const FVector ThreatLoc = Threat->GetActorLocation();
		const FVector ToThreat = ThreatLoc - OwnerLoc;
		const float DistMeters = static_cast<float>(ToThreat.Size()) * 0.01f;
		if (DistMeters <= 0.1f)
		{
			OutBestSignal = 1.0f;
			OutLocation = ThreatLoc;
			OutActor = Threat;
			return;
		}

		// Check panoramic ungulate FOV (binocular center + wide monocular lateral vision, rear blind spot).
		const FVector ToThreatDir2D = FVector(ToThreat.X, ToThreat.Y, 0.0).GetSafeNormal();
		float Acuity = 1.0f;
		if (!Forward2D.IsNearlyZero() && !ToThreatDir2D.IsNearlyZero())
		{
			const float Dot = FMath::Clamp(static_cast<float>(FVector::DotProduct(Forward2D, ToThreatDir2D)), -1.0f, 1.0f);
			const float AngleDeg = FMath::RadiansToDegrees(FMath::Acos(Dot));
			if (AngleDeg > Profile->Vision.PeripheralHalfAngleDeg)
			{
				continue; // Inside rear blind spot.
			}
			if (AngleDeg > Profile->Vision.BinocularHalfAngleDeg)
			{
				const float Span = FMath::Max(1.0f, Profile->Vision.PeripheralHalfAngleDeg - Profile->Vision.BinocularHalfAngleDeg);
				const float PeriphNorm = FMath::Clamp((AngleDeg - Profile->Vision.BinocularHalfAngleDeg) / Span, 0.0f, 1.0f);
				Acuity = FMath::Lerp(Profile->Vision.PeripheralAcuityScale, 0.25f, PeriphNorm);
			}
		}

		// Motion and silhouette visibility multiplier (stationary crouched hunter is very hard to spot).
		const float TargetSpeed = static_cast<float>(Threat->GetVelocity().Size2D());
		float MotionMultiplier = Profile->Vision.StationaryTargetMultiplier;
		if (TargetSpeed >= 12.0f)
		{
			if (TargetSpeed <= 180.0f)
			{
				MotionMultiplier = FMath::Lerp(
					Profile->Vision.StationaryTargetMultiplier,
					1.0f,
					FMath::Clamp((TargetSpeed - 12.0f) / 140.0f, 0.0f, 1.0f));
			}
			else
			{
				MotionMultiplier = FMath::Lerp(
					1.0f,
					Profile->Vision.SprintingTargetMultiplier,
					FMath::Clamp((TargetSpeed - 180.0f) / 280.0f, 0.0f, 1.0f));
			}
		}

		float SilhouetteMultiplier = 1.0f;
		if (const ACharacter* ThreatChar = Cast<ACharacter>(Threat))
		{
			if (ThreatChar->bIsCrouched)
			{
				SilhouetteMultiplier = Profile->Vision.CrouchedSilhouetteMultiplier;
			}
		}

		const float EffectiveMaxRangeM = BaseRangeM * MotionMultiplier * SilhouetteMultiplier;
		if (DistMeters >= EffectiveMaxRangeM)
		{
			continue;
		}

		// Confirm unobstructed line of sight only after passing cheap FOV and range filters.
		const FVector TargetChestLoc = ThreatLoc + FVector(0.0, 0.0, SilhouetteMultiplier < 0.8f ? 25.0 : 50.0);
		if (!HasClearLineOfSight(EyeLoc, TargetChestLoc, Threat))
		{
			continue;
		}

		const float DistNorm = 1.0f - (DistMeters / EffectiveMaxRangeM);
		const float ContrastTransmittance = FMath::Exp(-1.8f * DistMeters / FMath::Max(WeatherVisMeters, 25.0f));
		const float Signal = FMath::Clamp(FMath::Pow(DistNorm, 1.15f) * Acuity * ContrastTransmittance * FMath::Min(1.35f, MotionMultiplier), 0.0f, 1.0f);
		if (Signal > OutBestSignal)
		{
			OutBestSignal = Signal;
			OutLocation = ThreatLoc;
			OutActor = Threat;
		}
	}
}

void UHuntRoeDeerAIComponent::EvaluateContinuousHearing(
	const TArray<AActor*>& InThreats,
	float& OutBestSignal,
	FVector& OutLocation,
	TWeakObjectPtr<AActor>& OutActor) const
{
	OutBestSignal = 0.0f;
	OutLocation = FVector::ZeroVector;
	OutActor.Reset();

	const UHuntRoeDeerProfile* Profile = GetSpeciesProfile();
	const AActor* OwnerActor = GetOwner();
	const UWorld* World = GetWorld();
	if (!Profile || !OwnerActor || !World || InThreats.IsEmpty())
	{
		return;
	}

	const FVector OwnerLoc = OwnerActor->GetActorLocation();

	float WeatherMasking = 0.0f;
	float FootstepGroundScale = 1.0f;
	if (const UHuntWeatherSubsystem* WeatherSub = World->GetSubsystem<UHuntWeatherSubsystem>())
	{
		WeatherMasking = WeatherSub->GetAmbientNoiseMaskingAtLocation(OwnerLoc, false);
		FootstepGroundScale = WeatherSub->GetFootstepNoiseScaleAtLocation(OwnerLoc);
	}

	float RiverMasking = 0.0f;
	if (const UHuntWaterSubsystem* WaterSub = World->GetSubsystem<UHuntWaterSubsystem>())
	{
		RiverMasking = WaterSub->GetRiverAmbientNoiseAtLocation(OwnerLoc);
	}

	const float MaskingAttenuation = FMath::Clamp(
		(1.0f - WeatherMasking * Profile->Hearing.WeatherNoiseMaskingWeight)
		* (1.0f - RiverMasking * Profile->Hearing.RiverNoiseMaskingWeight),
		0.15f,
		1.0f);

	for (AActor* Threat : InThreats)
	{
		if (!IsValid(Threat) || Threat == OwnerActor)
		{
			continue;
		}

		const float Speed2D = static_cast<float>(Threat->GetVelocity().Size2D());
		if (Speed2D < 20.0f)
		{
			continue;
		}

		float HearingRangeM = Profile->Hearing.WalkFootstepHearingRangeMeters;
		float LoudnessWeight = 0.65f;
		bool bWaterNoise = false;

		if (const AHuntCharacter* Hunter = Cast<AHuntCharacter>(Threat))
		{
			switch (Hunter->GetCurrentGait())
			{
			case EHuntGait::QuietWalk:
				HearingRangeM = Profile->Hearing.QuietWalkHearingRangeMeters;
				LoudnessWeight = 0.30f;
				break;
			case EHuntGait::Crouched:
				HearingRangeM = Profile->Hearing.CrouchedHearingRangeMeters;
				LoudnessWeight = 0.36f;
				break;
			case EHuntGait::Walk:
				HearingRangeM = Profile->Hearing.WalkFootstepHearingRangeMeters;
				LoudnessWeight = 0.68f;
				break;
			case EHuntGait::Sprint:
				HearingRangeM = Profile->Hearing.SprintHearingRangeMeters;
				LoudnessWeight = 1.10f;
				break;
			case EHuntGait::Wading:
			case EHuntGait::Swimming:
				HearingRangeM = FMath::Lerp(Profile->Hearing.WalkFootstepHearingRangeMeters, Profile->Hearing.SprintHearingRangeMeters, 0.72f);
				LoudnessWeight = 0.95f;
				bWaterNoise = true;
				break;
			default:
				continue;
			}
		}
		else
		{
			// Generic moving threat actor (e.g., headless test actor with velocity).
			const float SpeedAlpha = FMath::Clamp((Speed2D - 20.0f) / 420.0f, 0.0f, 1.0f);
			HearingRangeM = FMath::Lerp(Profile->Hearing.QuietWalkHearingRangeMeters, Profile->Hearing.SprintHearingRangeMeters, SpeedAlpha);
			LoudnessWeight = FMath::Lerp(0.35f, 1.05f, SpeedAlpha);
		}

		const float EffectiveRangeM = HearingRangeM * (bWaterNoise ? 1.0f : FootstepGroundScale) * MaskingAttenuation;
		const float DistMeters = static_cast<float>(FVector::Dist(OwnerLoc, Threat->GetActorLocation())) * 0.01f;
		if (DistMeters >= EffectiveRangeM || EffectiveRangeM <= 1.0f)
		{
			continue;
		}

		const float DistNorm = 1.0f - (DistMeters / EffectiveRangeM);
		const float Signal = FMath::Clamp(DistNorm * DistNorm * LoudnessWeight, 0.0f, 1.0f);
		if (Signal > OutBestSignal)
		{
			OutBestSignal = Signal;
			OutLocation = Threat->GetActorLocation();
			OutActor = Threat;
		}
	}
}

void UHuntRoeDeerAIComponent::EvaluateSocialVisualContagion(
	float& OutBestSignal,
	FVector& OutThreatLocation,
	TWeakObjectPtr<AActor>& OutSourceActor) const
{
	OutBestSignal = 0.0f;
	OutThreatLocation = FVector::ZeroVector;
	OutSourceActor.Reset();

	const UHuntRoeDeerProfile* Profile = GetSpeciesProfile();
	const AActor* OwnerActor = GetOwner();
	const UWorld* World = GetWorld();
	const UHuntWildlifeSubsystem* WildlifeSub = World ? World->GetSubsystem<UHuntWildlifeSubsystem>() : nullptr;
	if (!Profile || !OwnerActor || !WildlifeSub)
	{
		return;
	}

	TArray<AHuntAnimalCharacter*> Neighbors;
	WildlifeSub->GetAnimalsInRadius(
		OwnerActor->GetActorLocation(),
		Profile->Ethology.SocialVisualContagionRangeCm,
		Neighbors,
		OwnerActor);

	const FVector EyeLoc = OwnerActor->GetActorLocation() + FVector(0.0, 0.0, Profile->Vision.EyeHeightAboveCenterCm);

	for (AHuntAnimalCharacter* Neighbor : Neighbors)
	{
		if (!IsValid(Neighbor))
		{
			continue;
		}

		const UHuntRoeDeerAIComponent* NeighborBrain = Neighbor->GetRoeDeerAI();
		if (!NeighborBrain)
		{
			continue;
		}

		const EHuntAnimalAlertLevel NeighborAlert = NeighborBrain->GetAlertLevel();
		if (NeighborAlert < EHuntAnimalAlertLevel::Alert)
		{
			continue;
		}

		const float DistCm = static_cast<float>(FVector::Dist(OwnerActor->GetActorLocation(), Neighbor->GetActorLocation()));
		const float DistNorm = 1.0f - FMath::Clamp(DistCm / Profile->Ethology.SocialVisualContagionRangeCm, 0.0f, 1.0f);
		if (DistNorm <= 0.05f)
		{
			continue;
		}

		if (!HasClearLineOfSight(EyeLoc, Neighbor->GetActorLocation() + FVector(0.0, 0.0, 45.0), Neighbor))
		{
			continue;
		}

		const bool bSameGroup = (GroupId != INDEX_NONE && NeighborBrain->GetGroupId() == GroupId);
		const float BaseContagion = (NeighborAlert == EHuntAnimalAlertLevel::Fleeing) ? 0.92f : 0.45f;
		const float GroupBoost = bSameGroup ? 1.25f : 1.0f;
		const float Signal = FMath::Clamp(BaseContagion * (0.45f + 0.55f * DistNorm) * GroupBoost, 0.0f, 1.0f);

		if (Signal > OutBestSignal)
		{
			OutBestSignal = Signal;
			const FHuntPerceivedThreat& NeighborThreat = NeighborBrain->GetPerceivedThreat();
			OutThreatLocation = !NeighborThreat.LastKnownLocation.IsNearlyZero()
				? NeighborThreat.LastKnownLocation
				: Neighbor->GetActorLocation();
			OutSourceActor = NeighborThreat.SourceActor.IsValid() ? NeighborThreat.SourceActor : TWeakObjectPtr<AActor>(Neighbor);
		}
	}
}

void UHuntRoeDeerAIComponent::ProcessBufferedStimuli()
{
	const UWorld* World = GetWorld();
	const AActor* OwnerActor = GetOwner();
	const UHuntWildlifeSubsystem* WildlifeSub = World ? World->GetSubsystem<UHuntWildlifeSubsystem>() : nullptr;
	if (!OwnerActor || !WildlifeSub)
	{
		return;
	}

	TArray<FHuntWildlifeStimulus> NewStimuli;
	WildlifeSub->QueryStimuliNearLocation(
		OwnerActor->GetActorLocation(),
		85000.0f,
		LastProcessedStimulusSequenceId,
		NewStimuli);

	uint64 MaxSequenceId = LastProcessedStimulusSequenceId;
	for (const FHuntWildlifeStimulus& Stim : NewStimuli)
	{
		MaxSequenceId = FMath::Max(MaxSequenceId, Stim.SequenceId);
		// Urgent stimuli were already delivered immediately when emitted; process non-urgent footsteps/splashes here.
		if (Stim.Kind == EHuntStimulusKind::Footstep
			|| Stim.Kind == EHuntStimulusKind::BrushRustle
			|| Stim.Kind == EHuntStimulusKind::WaterSplash)
		{
			ApplyStimulusEffect(Stim);
		}
	}

	LastProcessedStimulusSequenceId = MaxSequenceId;
}

void UHuntRoeDeerAIComponent::ApplyStimulusEffect(const FHuntWildlifeStimulus& InStimulus)
{
	const UHuntRoeDeerProfile* Profile = GetSpeciesProfile();
	const AActor* OwnerActor = GetOwner();
	const UWorld* World = GetWorld();
	if (!Profile || !OwnerActor || InStimulus.SourceActor.Get() == OwnerActor)
	{
		return;
	}

	const FVector OwnerLoc = OwnerActor->GetActorLocation();
	const float DistCm = static_cast<float>(FVector::Dist(OwnerLoc, InStimulus.WorldLocation));

	// Compute acoustic masking for sound-based stimuli.
	float AcousticScale = 1.0f;
	if (World && InStimulus.Kind != EHuntStimulusKind::PhysicalImpact && InStimulus.Kind != EHuntStimulusKind::BulletNearMiss)
	{
		float WeatherMask = 0.0f;
		float RiverMask = 0.0f;
		if (const UHuntWeatherSubsystem* WeatherSub = World->GetSubsystem<UHuntWeatherSubsystem>())
		{
			WeatherMask = WeatherSub->GetAmbientNoiseMaskingAtLocation(OwnerLoc, false);
		}
		if (const UHuntWaterSubsystem* WaterSub = World->GetSubsystem<UHuntWaterSubsystem>())
		{
			RiverMask = WaterSub->GetRiverAmbientNoiseAtLocation(OwnerLoc);
		}

		// Gunshots punch through ambient noise much better than footsteps.
		const float MaskWeight = (InStimulus.Kind == EHuntStimulusKind::Gunshot) ? 0.30f : 1.0f;
		AcousticScale = FMath::Clamp(
			(1.0f - WeatherMask * Profile->Hearing.WeatherNoiseMaskingWeight * MaskWeight)
			* (1.0f - RiverMask * Profile->Hearing.RiverNoiseMaskingWeight * MaskWeight),
			0.18f,
			1.0f);
	}

	const float EffectiveMaxRangeCm = InStimulus.MaxRangeCm * AcousticScale;
	if (DistCm > EffectiveMaxRangeCm && InStimulus.Kind != EHuntStimulusKind::PhysicalImpact)
	{
		return;
	}

	const float DistNorm = (EffectiveMaxRangeCm > 1.0f)
		? FMath::Clamp(1.0f - (DistCm / EffectiveMaxRangeCm), 0.0f, 1.0f)
		: 1.0f;
	const float EffectiveStrength = FMath::Clamp(InStimulus.Intensity * FMath::Pow(DistNorm, 0.9f), 0.0f, 1.5f);

	auto UpdateThreatMeta = [this, &OwnerLoc, &InStimulus](EHuntSensoryChannel InChannel, const FVector& InLoc)
	{
		PerceivedThreat.DominantChannel = InChannel;
		PerceivedThreat.LastKnownLocation = InLoc;
		PerceivedThreat.LastPerceivedTimeSeconds = BrainTimeSeconds;
		const FVector ToStim2D(InLoc.X - OwnerLoc.X, InLoc.Y - OwnerLoc.Y, 0.0);
		if (!ToStim2D.IsNearlyZero())
		{
			PerceivedThreat.ThreatDirection = ToStim2D.GetSafeNormal();
		}
		if (InStimulus.SourceActor.IsValid())
		{
			PerceivedThreat.SourceActor = InStimulus.SourceActor;
		}
	};

	switch (InStimulus.Kind)
	{
	case EHuntStimulusKind::PhysicalImpact:
	case EHuntStimulusKind::BulletNearMiss:
		PerceivedThreat.Awareness = 1.0f;
		PerceivedThreat.bConfirmedByShock = true;
		Needs.Stress = 1.0f;
		Needs.Wariness = 1.0f;
		UpdateThreatMeta(EHuntSensoryChannel::Impact, InStimulus.SourceActor.IsValid() ? InStimulus.SourceActor->GetActorLocation() : InStimulus.WorldLocation);
		RecordDangerZone(PerceivedThreat.LastKnownLocation, 1.0f);
		EnterFleeBurst(PerceivedThreat.LastKnownLocation);
		break;

	case EHuntStimulusKind::Gunshot:
	{
		const float ClosePanicDistCm = FMath::Lerp(38000.0f, 26000.0f, Temperament.Boldness);
		const float AwarenessJump = (DistCm <= ClosePanicDistCm)
			? 1.0f
			: FMath::Clamp(0.45f + EffectiveStrength * 0.65f, 0.45f, 1.0f);
		PerceivedThreat.HearingSignal = FMath::Max(PerceivedThreat.HearingSignal, FMath::Clamp(EffectiveStrength, 0.4f, 1.0f));
		PerceivedThreat.Awareness = FMath::Max(PerceivedThreat.Awareness, AwarenessJump);
		PerceivedThreat.bConfirmedByShock = true;
		Needs.Stress = FMath::Max(Needs.Stress, AwarenessJump);
		Needs.Wariness = FMath::Max(Needs.Wariness, 0.80f);
		UpdateThreatMeta(EHuntSensoryChannel::Hearing, InStimulus.WorldLocation);
		RecordDangerZone(InStimulus.WorldLocation, 0.95f);

		if (PerceivedThreat.Awareness >= Profile->Ethology.FleeThreshold)
		{
			EnterFleeBurst(InStimulus.WorldLocation);
		}
		else if (AlertLevel < EHuntAnimalAlertLevel::Alert)
		{
			SetAlertLevel(EHuntAnimalAlertLevel::Alert);
		}
		break;
	}

	case EHuntStimulusKind::BulletImpact:
	{
		const float AwarenessJump = FMath::Clamp(0.55f + EffectiveStrength * 0.65f, 0.55f, 1.0f);
		PerceivedThreat.HearingSignal = FMath::Max(PerceivedThreat.HearingSignal, 0.85f);
		PerceivedThreat.Awareness = FMath::Max(PerceivedThreat.Awareness, AwarenessJump);
		PerceivedThreat.bConfirmedByShock = true;
		Needs.Stress = FMath::Max(Needs.Stress, 0.85f);
		UpdateThreatMeta(EHuntSensoryChannel::Impact, InStimulus.WorldLocation);
		RecordDangerZone(InStimulus.WorldLocation, 0.85f);

		if (DistCm < 5500.0f || PerceivedThreat.Awareness >= Profile->Ethology.FleeThreshold)
		{
			EnterFleeBurst(InStimulus.WorldLocation);
		}
		else
		{
			SetAlertLevel(EHuntAnimalAlertLevel::Alert);
		}
		break;
	}

	case EHuntStimulusKind::AlarmBark:
	{
		const bool bSameGroup = (GroupId != INDEX_NONE && InStimulus.SourceGroupId == GroupId);
		const float Contagion = FMath::Clamp(EffectiveStrength * (bSameGroup ? 1.25f : 0.95f), 0.25f, 1.0f);
		PerceivedThreat.SocialSignal = FMath::Max(PerceivedThreat.SocialSignal, Contagion);
		const float TargetAwareness = FMath::Lerp(Profile->Ethology.SuspiciousThreshold + 0.12f, Profile->Ethology.AlertThreshold + 0.22f, Contagion);
		PerceivedThreat.Awareness = FMath::Max(PerceivedThreat.Awareness, TargetAwareness);
		Needs.Wariness = FMath::Max(Needs.Wariness, 0.55f);

		// Point attention toward the threat direction reported by the barking conspecific if available.
		const FVector SuspectedLoc = !InStimulus.Direction.IsNearlyZero()
			? (InStimulus.WorldLocation + InStimulus.Direction.GetSafeNormal() * 2500.0)
			: InStimulus.WorldLocation;
		UpdateThreatMeta(EHuntSensoryChannel::SocialAlarm, SuspectedLoc);

		// If already alerted/wary and another deer barks close by, bolt to cover.
		if (AlertLevel == EHuntAnimalAlertLevel::Alert && (bSameGroup || DistCm < 6500.0f))
		{
			EnterFleeBurst(SuspectedLoc);
		}
		break;
	}

	case EHuntStimulusKind::VisualFlee:
	{
		const bool bSameGroup = (GroupId != INDEX_NONE && InStimulus.SourceGroupId == GroupId);
		if (DistCm <= Profile->Ethology.SocialVisualContagionRangeCm)
		{
			PerceivedThreat.SocialSignal = FMath::Max(PerceivedThreat.SocialSignal, bSameGroup ? 1.0f : 0.80f);
			PerceivedThreat.Awareness = FMath::Max(PerceivedThreat.Awareness, bSameGroup ? 0.96f : Profile->Ethology.AlertThreshold + 0.18f);
			Needs.Wariness = FMath::Max(Needs.Wariness, 0.70f);
			UpdateThreatMeta(EHuntSensoryChannel::SocialAlarm, InStimulus.WorldLocation);
			if (bSameGroup || PerceivedThreat.Awareness >= Profile->Ethology.FleeThreshold)
			{
				EnterFleeBurst(InStimulus.WorldLocation);
			}
		}
		break;
	}

	case EHuntStimulusKind::BoltAction:
	{
		// Sharp metallic bolt click immediately causes a roe deer within earshot to freeze and pinpoint the sound.
		const float ClickJump = FMath::Clamp(0.28f + EffectiveStrength * 0.42f, 0.28f, 0.78f);
		PerceivedThreat.HearingSignal = FMath::Max(PerceivedThreat.HearingSignal, EffectiveStrength);
		PerceivedThreat.Awareness = FMath::Max(PerceivedThreat.Awareness, ClickJump);
		UpdateThreatMeta(EHuntSensoryChannel::Hearing, InStimulus.WorldLocation);
		break;
	}

	case EHuntStimulusKind::Thunder:
	{
		// Close thunder startles a bedded or grazing deer into alert vigilance, rarely panic-bolting unless very close.
		if (EffectiveStrength > 0.20f)
		{
			Needs.Stress = FMath::Max(Needs.Stress, EffectiveStrength * 0.45f);
			Needs.Wariness = FMath::Max(Needs.Wariness, 0.30f);
			if (AlertLevel == EHuntAnimalAlertLevel::Calm)
			{
				PerceivedThreat.Awareness = FMath::Max(PerceivedThreat.Awareness, Profile->Ethology.SuspiciousThreshold + 0.06f);
				UpdateThreatMeta(EHuntSensoryChannel::WeatherThunder, InStimulus.WorldLocation);
			}
		}
		break;
	}

	case EHuntStimulusKind::Footstep:
	case EHuntStimulusKind::BrushRustle:
	case EHuntStimulusKind::WaterSplash:
	default:
	{
		const float Boost = EffectiveStrength * 0.34f;
		if (Boost > 0.02f)
		{
			PerceivedThreat.HearingSignal = FMath::Max(PerceivedThreat.HearingSignal, FMath::Clamp(EffectiveStrength, 0.0f, 1.0f));
			PerceivedThreat.Awareness = FMath::Clamp(PerceivedThreat.Awareness + Boost, 0.0f, 1.0f);
			UpdateThreatMeta(EHuntSensoryChannel::Hearing, InStimulus.WorldLocation);
		}
		break;
	}
	}
}

void UHuntRoeDeerAIComponent::UpdateNeedsAndMemory(float InDeltaSeconds)
{
	const UHuntRoeDeerProfile* Profile = GetSpeciesProfile();
	if (!Profile)
	{
		return;
	}

	// Biological need progression (scaled gently for real-time observation).
	if (Activity == EHuntAnimalActivity::Foraging || Activity == EHuntAnimalActivity::BrowsingMove)
	{
		Needs.Hunger = FMath::Clamp(Needs.Hunger - 0.018f * InDeltaSeconds, 0.0f, 1.0f);
		Needs.Fatigue = FMath::Clamp(Needs.Fatigue + 0.008f * InDeltaSeconds, 0.0f, 1.0f);
		Needs.Thirst = FMath::Clamp(Needs.Thirst + 0.004f * InDeltaSeconds, 0.0f, 1.0f);
	}
	else if (Activity == EHuntAnimalActivity::Drinking)
	{
		Needs.Thirst = FMath::Clamp(Needs.Thirst - 0.11f * InDeltaSeconds, 0.0f, 1.0f);
	}
	else if (Activity == EHuntAnimalActivity::Bedding)
	{
		Needs.Fatigue = FMath::Clamp(Needs.Fatigue - 0.016f * InDeltaSeconds, 0.0f, 1.0f);
		Needs.Hunger = FMath::Clamp(Needs.Hunger + 0.005f * InDeltaSeconds, 0.0f, 1.0f);
		Needs.Stress = FMath::Clamp(Needs.Stress - 0.035f * InDeltaSeconds, 0.0f, 1.0f);
	}
	else if (Activity == EHuntAnimalActivity::Fleeing || Activity == EHuntAnimalActivity::Evading)
	{
		Needs.Fatigue = FMath::Clamp(Needs.Fatigue + 0.025f * InDeltaSeconds, 0.0f, 1.0f);
		Needs.Thirst = FMath::Clamp(Needs.Thirst + 0.010f * InDeltaSeconds, 0.0f, 1.0f);
	}
	else
	{
		Needs.Hunger = FMath::Clamp(Needs.Hunger + 0.004f * InDeltaSeconds, 0.0f, 1.0f);
		Needs.Thirst = FMath::Clamp(Needs.Thirst + 0.002f * InDeltaSeconds, 0.0f, 1.0f);
		Needs.Fatigue = FMath::Clamp(Needs.Fatigue + 0.003f * InDeltaSeconds, 0.0f, 1.0f);
	}

	if (AlertLevel == EHuntAnimalAlertLevel::Calm)
	{
		Needs.Stress = FMath::Clamp(Needs.Stress - 0.025f * InDeltaSeconds, 0.0f, 1.0f);
		Needs.Wariness = FMath::Clamp(Needs.Wariness - Profile->Ethology.WarinessDecayPerSec * InDeltaSeconds, 0.0f, 1.0f);
	}

	// Expire old danger zone memories.
	DangerZones.RemoveAll([this](const FHuntDangerZoneMemory& InZone)
	{
		return BrainTimeSeconds >= InZone.ExpireTimeSeconds;
	});
}

void UHuntRoeDeerAIComponent::UpdateAlertEscalation(float InDeltaSeconds)
{
	const UHuntRoeDeerProfile* Profile = GetSpeciesProfile();
	if (!Profile)
	{
		return;
	}

	// Decay awareness smoothly when no fresh cues arrived recently.
	const double TimeSinceCue = BrainTimeSeconds - PerceivedThreat.LastPerceivedTimeSeconds;
	if (TimeSinceCue > 1.6)
	{
		const float WarinessSlowdown = FMath::Lerp(1.0f, 0.45f, Needs.Wariness);
		const float Decay = Profile->Ethology.AwarenessDecayPerSec * WarinessSlowdown * InDeltaSeconds;
		PerceivedThreat.Awareness = FMath::Max(0.0f, PerceivedThreat.Awareness - Decay);
		if (PerceivedThreat.Awareness < 0.08f)
		{
			PerceivedThreat.bConfirmedByScent = false;
			PerceivedThreat.bConfirmedByShock = false;
		}
	}

	// Thresholds tighten when shy or already wary after a prior scare.
	const float ThresholdScale = FMath::Lerp(0.84f, 1.14f, Temperament.Boldness) * FMath::Lerp(1.0f, 0.76f, Needs.Wariness);
	const float SuspiciousThresh = FMath::Clamp(Profile->Ethology.SuspiciousThreshold * ThresholdScale, 0.12f, 0.55f);
	const float AlertThresh = FMath::Clamp(Profile->Ethology.AlertThreshold * ThresholdScale, SuspiciousThresh + 0.12f, 0.85f);
	const float FleeThresh = FMath::Clamp(Profile->Ethology.FleeThreshold * ThresholdScale, AlertThresh + 0.10f, 0.98f);

	// While actively fleeing or performing pause-look-back, flight state machine owns de-escalation.
	if (AlertLevel == EHuntAnimalAlertLevel::Fleeing)
	{
		return;
	}

	if (PerceivedThreat.Awareness >= FleeThresh)
	{
		EnterFleeBurst(PerceivedThreat.LastKnownLocation);
		return;
	}

	if (PerceivedThreat.Awareness >= AlertThresh)
	{
		if (AlertLevel != EHuntAnimalAlertLevel::Alert)
		{
			SetAlertLevel(EHuntAnimalAlertLevel::Alert);
		}
		return;
	}

	if (PerceivedThreat.Awareness >= SuspiciousThresh)
	{
		if (AlertLevel == EHuntAnimalAlertLevel::Calm)
		{
			SetAlertLevel(EHuntAnimalAlertLevel::Suspicious);
		}
		else if (AlertLevel == EHuntAnimalAlertLevel::Alert && PerceivedThreat.Awareness < AlertThresh * 0.72f)
		{
			SetAlertLevel(EHuntAnimalAlertLevel::Suspicious);
		}
		return;
	}

	// Hysteresis return to Calm.
	if (AlertLevel != EHuntAnimalAlertLevel::Calm && PerceivedThreat.Awareness < SuspiciousThresh * 0.65f)
	{
		SetAlertLevel(EHuntAnimalAlertLevel::Calm);
	}
}

void UHuntRoeDeerAIComponent::UpdateBehaviorStateMachine(float InDeltaSeconds)
{
	switch (AlertLevel)
	{
	case EHuntAnimalAlertLevel::Calm:
		UpdateCalmBehavior(InDeltaSeconds);
		break;
	case EHuntAnimalAlertLevel::Suspicious:
		UpdateSuspiciousBehavior(InDeltaSeconds);
		break;
	case EHuntAnimalAlertLevel::Alert:
		UpdateAlertBehavior(InDeltaSeconds);
		break;
	case EHuntAnimalAlertLevel::Fleeing:
		if (Activity == EHuntAnimalActivity::PauseLookBack)
		{
			UpdatePauseLookBackBehavior(InDeltaSeconds);
		}
		else if (Activity == EHuntAnimalActivity::Evading)
		{
			UpdateEvadingBehavior(InDeltaSeconds);
		}
		else
		{
			UpdateFleeingBehavior(InDeltaSeconds);
		}
		break;
	default:
		UpdateCalmBehavior(InDeltaSeconds);
		break;
	}

	if (bHasMoveTarget && DesiredGait != EHuntAnimalGait::Stopped)
	{
		CheckMoveStallRecovery(InDeltaSeconds);
	}
	else
	{
		ProgressCheckTimer = 0.0f;
		StalledSeconds = 0.0f;
	}
}

void UHuntRoeDeerAIComponent::UpdateCalmBehavior(float InDeltaSeconds)
{
	const UHuntRoeDeerProfile* Profile = GetSpeciesProfile();
	const AActor* OwnerActor = GetOwner();
	if (!Profile || !OwnerActor)
	{
		return;
	}

	float TimeOfDayHours = 9.5f;
	float RainIntensity = 0.0f;
	float WindSpeedMps = 2.5f;
	float LocalShelterFactor = 0.0f;
	SampleLocalWeatherCoverAndConditions(TimeOfDayHours, RainIntensity, WindSpeedMps, LocalShelterFactor);

	const bool bInCoverNow = (LocalShelterFactor >= 0.35f);
	if (bWasInCover && !bInCoverNow && (Activity == EHuntAnimalActivity::BrowsingMove || Activity == EHuntAnimalActivity::Traveling))
	{
		// Wild roe deer hesitate at the woodland edge and scan the clearing before stepping out.
		bPendingCoverEdgeScan = true;
	}
	bWasInCover = bInCoverNow;

	if (bPendingCoverEdgeScan)
	{
		bPendingCoverEdgeScan = false;
		bHasMoveTarget = false;
		DesiredGait = EHuntAnimalGait::Stopped;
		bIsDeepResting = false;
		bIsChewingCud = false;
		SetActivity(EHuntAnimalActivity::VigilanceScan);
		StateDurationSeconds = BrainRng.FRandRange(2.4f, 4.4f);
		return;
	}

	const float CrepuscularActivity = Profile->EvaluateCrepuscularActivityFactor(TimeOfDayHours);
	const float BeddingPref = Profile->EvaluateBeddingPreference(TimeOfDayHours, RainIntensity, WindSpeedMps);
	const FVector OwnerLoc = OwnerActor->GetActorLocation();

	auto PickNextCalmActivity = [this, Profile, CrepuscularActivity, BeddingPref, RainIntensity, LocalShelterFactor]()
	{
		bIsDeepResting = false;
		bIsChewingCud = false;

		// 1. High bedding/rumination or severe rain shelter drive.
		const float EffectiveBedScore = Needs.Fatigue * 0.65f + BeddingPref * 0.70f + (RainIntensity >= Profile->Schedule.StormShelterRainThreshold ? 0.35f : 0.0f);
		const float EffectiveForageScore = Needs.Hunger * 0.70f + CrepuscularActivity * 0.65f;
		const float EffectiveDrinkScore = Needs.Thirst * 1.15f;

		if (EffectiveBedScore > EffectiveForageScore + 0.14f && EffectiveBedScore > 0.68f)
		{
			if (LocalShelterFactor >= 0.35f || !bEnableWorldTraces)
			{
				bHasMoveTarget = false;
				DesiredGait = EHuntAnimalGait::Stopped;
				SetActivity(EHuntAnimalActivity::Bedding);
				StateDurationSeconds = BrainRng.FRandRange(Profile->Schedule.BeddingMinSeconds, Profile->Schedule.BeddingMaxSeconds);
				// Bed facing downwind or open sightline so nose covers behind and eyes cover ahead.
				bHasDesiredFacing = true;
				DesiredFacingDirection = GetOwner()->GetActorForwardVector().GetSafeNormal2D();
				return;
			}

			FVector CoverSpot = FVector::ZeroVector;
			if (PickBeddingCoverTarget(CoverSpot))
			{
				CurrentMoveTarget = CoverSpot;
				bHasMoveTarget = true;
				bHasDesiredFacing = false;
				DesiredGait = EHuntAnimalGait::Walk;
				SetActivity(EHuntAnimalActivity::Traveling);
				StateDurationSeconds = 26.0f;
				return;
			}
		}

		// 2. Hydration drive -> travel to water edge if available.
		if (EffectiveDrinkScore > 0.78f)
		{
			FVector WaterSpot = FVector::ZeroVector;
			if (PickWaterAccessTarget(WaterSpot))
			{
				const float DistToWater = static_cast<float>(FVector::Dist2D(GetOwner()->GetActorLocation(), WaterSpot));
				if (DistToWater <= 220.0f)
				{
					bHasMoveTarget = false;
					DesiredGait = EHuntAnimalGait::Stopped;
					SetActivity(EHuntAnimalActivity::Drinking);
					StateDurationSeconds = BrainRng.FRandRange(Profile->Schedule.DrinkingMinSeconds, Profile->Schedule.DrinkingMaxSeconds);
					return;
				}
				CurrentMoveTarget = WaterSpot;
				bHasMoveTarget = true;
				bHasDesiredFacing = false;
				DesiredGait = EHuntAnimalGait::Walk;
				SetActivity(EHuntAnimalActivity::Traveling);
				StateDurationSeconds = 28.0f;
				return;
			}
		}

		// 3. Default concentrate-selector foraging rhythm: short browsing step -> nibble -> head-up scan.
		FVector NextPatch = FVector::ZeroVector;
		if (PickNextForageTarget(NextPatch))
		{
			CurrentMoveTarget = NextPatch;
			bHasMoveTarget = true;
			bHasDesiredFacing = false;
			DesiredGait = EHuntAnimalGait::BrowseWalk;
			SetActivity(EHuntAnimalActivity::BrowsingMove);
			StateDurationSeconds = 18.0f;
		}
		else
		{
			bHasMoveTarget = false;
			DesiredGait = EHuntAnimalGait::Stopped;
			SetActivity(EHuntAnimalActivity::Foraging);
			StateDurationSeconds = BrainRng.FRandRange(Profile->Schedule.ForageBiteMinSeconds, Profile->Schedule.ForageBiteMaxSeconds);
		}
	};

	switch (Activity)
	{
	case EHuntAnimalActivity::Foraging:
	{
		bHasMoveTarget = false;
		DesiredGait = EHuntAnimalGait::Stopped;
		bHasHeadLookTarget = false;
		bIsChewingCud = false;
		bIsDeepResting = false;

		// Wary roe deer shorten head-down foraging bouts to scan more frequently.
		const float EffectiveForageDuration = StateDurationSeconds * FMath::Lerp(1.0f, 0.55f, FMath::Max(Needs.Wariness, Temperament.VigilanceBias * 0.45f));
		if (StateTimerSeconds >= EffectiveForageDuration)
		{
			++ConsecutiveForageBites;
			SetActivity(EHuntAnimalActivity::VigilanceScan);
			StateDurationSeconds = BrainRng.FRandRange(Profile->Schedule.VigilanceScanMinSeconds, Profile->Schedule.VigilanceScanMaxSeconds)
				* FMath::Lerp(0.85f, 1.35f, FMath::Max(Needs.Wariness, Temperament.VigilanceBias));
			bIsChewingCud = BrainRng.FRand() < 0.65f;
			ScanSweepPhase = BrainRng.FRandRange(0.0f, UE_TWO_PI);
		}
		break;
	}

	case EHuntAnimalActivity::VigilanceScan:
	{
		bHasMoveTarget = false;
		DesiredGait = EHuntAnimalGait::Stopped;
		bIsDeepResting = false;

		// Gently sweep head left and right to scan surroundings and test air currents.
		ScanSweepPhase += InDeltaSeconds * 1.15f;
		const float SweepYawDeg = FMath::Sin(ScanSweepPhase) * 52.0f;
		const FVector Forward = OwnerActor->GetActorForwardVector().GetSafeNormal2D();
		const FVector LookDir = Forward.RotateAngleAxis(SweepYawDeg, FVector::UpVector);
		bHasHeadLookTarget = true;
		HeadLookTarget = OwnerLoc + LookDir * 2500.0 + FVector(0.0, 0.0, Profile->Vision.EyeHeightAboveCenterCm + 12.0f);

		if (StateTimerSeconds >= StateDurationSeconds)
		{
			bHasHeadLookTarget = false;
			bIsChewingCud = false;
			if (ConsecutiveForageBites >= 2)
			{
				ConsecutiveForageBites = 0;
				PickNextCalmActivity();
			}
			else
			{
				// Sometimes nibble once more nearby, otherwise take a short browsing step.
				if (BrainRng.FRand() < 0.35f && Needs.Hunger > 0.25f)
				{
					SetActivity(EHuntAnimalActivity::Foraging);
					StateDurationSeconds = BrainRng.FRandRange(Profile->Schedule.ForageBiteMinSeconds, Profile->Schedule.ForageBiteMaxSeconds);
				}
				else
				{
					PickNextCalmActivity();
				}
			}
		}
		break;
	}

	case EHuntAnimalActivity::BrowsingMove:
	{
		DesiredGait = EHuntAnimalGait::BrowseWalk;
		bHasHeadLookTarget = false;
		const float DistToTarget = static_cast<float>(FVector::Dist2D(OwnerLoc, CurrentMoveTarget));
		if (!bHasMoveTarget || DistToTarget <= 115.0f || StateTimerSeconds >= StateDurationSeconds)
		{
			bHasMoveTarget = false;
			DesiredGait = EHuntAnimalGait::Stopped;
			// Brief graze at the newly reached patch.
			SetActivity(EHuntAnimalActivity::Foraging);
			StateDurationSeconds = BrainRng.FRandRange(Profile->Schedule.ForageBiteMinSeconds, Profile->Schedule.ForageBiteMaxSeconds);
		}
		break;
	}

	case EHuntAnimalActivity::Traveling:
	{
		DesiredGait = EHuntAnimalGait::Walk;
		bHasHeadLookTarget = false;
		const float DistToTarget = static_cast<float>(FVector::Dist2D(OwnerLoc, CurrentMoveTarget));
		if (!bHasMoveTarget || DistToTarget <= 160.0f || StateTimerSeconds >= StateDurationSeconds)
		{
			bHasMoveTarget = false;
			DesiredGait = EHuntAnimalGait::Stopped;

			// If arrived near known water while thirsty, drink; if fatigued/stormy, bed down; else scan.
			if (bHasKnownWaterSpot && Needs.Thirst > 0.55f && FVector::Dist2D(OwnerLoc, KnownWaterLocation) <= 320.0f)
			{
				SetActivity(EHuntAnimalActivity::Drinking);
				StateDurationSeconds = BrainRng.FRandRange(Profile->Schedule.DrinkingMinSeconds, Profile->Schedule.DrinkingMaxSeconds);
			}
			else if (Needs.Fatigue > 0.45f || BeddingPref > 0.62f || RainIntensity >= Profile->Schedule.StormShelterRainThreshold)
			{
				SetActivity(EHuntAnimalActivity::Bedding);
				StateDurationSeconds = BrainRng.FRandRange(Profile->Schedule.BeddingMinSeconds, Profile->Schedule.BeddingMaxSeconds);
			}
			else
			{
				SetActivity(EHuntAnimalActivity::VigilanceScan);
				StateDurationSeconds = BrainRng.FRandRange(Profile->Schedule.VigilanceScanMinSeconds, Profile->Schedule.VigilanceScanMaxSeconds);
			}
		}
		break;
	}

	case EHuntAnimalActivity::Drinking:
	{
		bHasMoveTarget = false;
		DesiredGait = EHuntAnimalGait::Stopped;
		bHasHeadLookTarget = false;
		bIsDeepResting = false;
		if (StateTimerSeconds >= StateDurationSeconds)
		{
			// Always lift head and scan right after drinking (high vulnerability moment).
			SetActivity(EHuntAnimalActivity::VigilanceScan);
			StateDurationSeconds = BrainRng.FRandRange(2.8f, 5.0f);
		}
		break;
	}

	case EHuntAnimalActivity::Bedding:
	{
		bHasMoveTarget = false;
		DesiredGait = EHuntAnimalGait::Stopped;
		bHasHeadLookTarget = false;
		bIsChewingCud = (StateTimerSeconds < StateDurationSeconds * 0.6f);
		bIsDeepResting = (StateTimerSeconds >= StateDurationSeconds * 0.55f && Needs.Wariness < 0.25f);

		// Stand back up when rested/hungry or when dawn/dusk foraging peak arrives in calm weather.
		const bool bTimeToForage = (CrepuscularActivity > 0.72f && RainIntensity < Profile->Schedule.StormShelterRainThreshold && Needs.Hunger > 0.48f);
		if (StateTimerSeconds >= StateDurationSeconds || (bTimeToForage && StateTimerSeconds > 10.0f))
		{
			bIsDeepResting = false;
			bIsChewingCud = false;
			SetActivity(EHuntAnimalActivity::VigilanceScan);
			StateDurationSeconds = BrainRng.FRandRange(2.5f, 4.5f);
		}
		break;
	}

	default:
		// Any lingering non-calm activity cleanly resets to vigilance scan before resuming calm cycle.
		bHasMoveTarget = false;
		DesiredGait = EHuntAnimalGait::Stopped;
		SetActivity(EHuntAnimalActivity::VigilanceScan);
		StateDurationSeconds = BrainRng.FRandRange(Profile->Schedule.VigilanceScanMinSeconds, Profile->Schedule.VigilanceScanMaxSeconds);
		break;
	}
}

void UHuntRoeDeerAIComponent::UpdateSuspiciousBehavior(float InDeltaSeconds)
{
	const UHuntRoeDeerProfile* Profile = GetSpeciesProfile();
	const AActor* OwnerActor = GetOwner();
	if (!Profile || !OwnerActor)
	{
		return;
	}

	bIsDeepResting = false;
	bIsChewingCud = false;
	bHasMoveTarget = false;
	DesiredGait = EHuntAnimalGait::Stopped;

	if (Activity != EHuntAnimalActivity::Investigating)
	{
		SetActivity(EHuntAnimalActivity::Investigating);
		StateDurationSeconds = BrainRng.FRandRange(Profile->Ethology.FreezeStareMinSeconds, Profile->Ethology.FreezeStareMaxSeconds);
	}

	// Freeze-and-stare: lock head and rotate body toward the suspected cue.
	if (!PerceivedThreat.ThreatDirection.IsNearlyZero())
	{
		bHasDesiredFacing = true;
		DesiredFacingDirection = PerceivedThreat.ThreatDirection;
	}
	if (!PerceivedThreat.LastKnownLocation.IsNearlyZero())
	{
		bHasHeadLookTarget = true;
		HeadLookTarget = PerceivedThreat.LastKnownLocation + FVector(0.0, 0.0, 75.0);
	}

	// If scent confirms a human while suspicious, skip further curiosity and escalate immediately to Alert.
	if (PerceivedThreat.bConfirmedByScent)
	{
		SetAlertLevel(EHuntAnimalAlertLevel::Alert);
		return;
	}

	// Gentle inquisitive head-bob / ear-check: very shy deer slip away early if cue persists.
	if (StateTimerSeconds >= StateDurationSeconds && (BrainTimeSeconds - PerceivedThreat.LastPerceivedTimeSeconds) < 1.2)
	{
		if (Temperament.Boldness < 0.35f)
		{
			PerceivedThreat.Awareness = FMath::Max(PerceivedThreat.Awareness, Profile->Ethology.AlertThreshold + 0.05f);
			SetAlertLevel(EHuntAnimalAlertLevel::Alert);
		}
	}
}

void UHuntRoeDeerAIComponent::UpdateAlertBehavior(float InDeltaSeconds)
{
	const UHuntRoeDeerProfile* Profile = GetSpeciesProfile();
	const AActor* OwnerActor = GetOwner();
	if (!Profile || !OwnerActor)
	{
		return;
	}

	bIsDeepResting = false;
	bIsChewingCud = false;
	bHasMoveTarget = false;
	DesiredGait = EHuntAnimalGait::Stopped;

	if (Activity != EHuntAnimalActivity::AlarmBarking)
	{
		SetActivity(EHuntAnimalActivity::AlarmBarking);
		RemainingAlarmBarks = BrainRng.RandRange(Profile->Ethology.AlarmBarkMinCount, Profile->Ethology.AlarmBarkMaxCount);
		AlarmBarkCooldown = 0.25f;
	}

	if (!PerceivedThreat.ThreatDirection.IsNearlyZero())
	{
		bHasDesiredFacing = true;
		DesiredFacingDirection = PerceivedThreat.ThreatDirection;
	}
	if (!PerceivedThreat.LastKnownLocation.IsNearlyZero())
	{
		bHasHeadLookTarget = true;
		HeadLookTarget = PerceivedThreat.LastKnownLocation + FVector(0.0, 0.0, 80.0);
	}

	// Close flight initiation distance: roe deer will not stand barking if threat closes in.
	const float DistToThreatCm = !PerceivedThreat.LastKnownLocation.IsNearlyZero()
		? static_cast<float>(FVector::Dist2D(OwnerActor->GetActorLocation(), PerceivedThreat.LastKnownLocation))
		: 99999.0f;
	const float CloseFlightDistCm = FMath::Lerp(3200.0f, 1900.0f, Temperament.Boldness);

	if (DistToThreatCm <= CloseFlightDistCm
		|| PerceivedThreat.bConfirmedByShock
		|| (PerceivedThreat.bConfirmedByScent && PerceivedThreat.ScentSignal > 0.52f))
	{
		// Emit one sharp warning bark as it bolts.
		if (RemainingAlarmBarks > 0 && AlarmBarkCooldown <= 0.4f)
		{
			EmitAlarmBark();
		}
		EnterFleeBurst(PerceivedThreat.LastKnownLocation);
		return;
	}

	// Hoarse repeated alarm barks warning neighboring roe deer across the woodland.
	AlarmBarkCooldown -= InDeltaSeconds;
	if (AlarmBarkCooldown <= 0.0f)
	{
		if (RemainingAlarmBarks > 0)
		{
			EmitAlarmBark();
			--RemainingAlarmBarks;
			AlarmBarkCooldown = Profile->Ethology.AlarmBarkIntervalSeconds * BrainRng.FRandRange(0.82f, 1.22f);
		}
		else
		{
			// After warning barks, if threat is still sensed or confirmed by scent, bolt into cover.
			const bool bThreatStillActive = (BrainTimeSeconds - PerceivedThreat.LastPerceivedTimeSeconds) < 2.2;
			if (bThreatStillActive || PerceivedThreat.bConfirmedByScent)
			{
				EnterFleeBurst(PerceivedThreat.LastKnownLocation);
			}
		}
	}
}

void UHuntRoeDeerAIComponent::UpdateFleeingBehavior(float InDeltaSeconds)
{
	const UHuntRoeDeerProfile* Profile = GetSpeciesProfile();
	const AActor* OwnerActor = GetOwner();
	if (!Profile || !OwnerActor)
	{
		return;
	}

	bIsDeepResting = false;
	bIsChewingCud = false;
	bHasDesiredFacing = false;
	bHasHeadLookTarget = false;
	DesiredGait = EHuntAnimalGait::BoundFlee;

	const FVector OwnerLoc = OwnerActor->GetActorLocation();
	const float DistCoveredCm = static_cast<float>(FVector::Dist2D(FleeStartLocation, OwnerLoc));
	const float DistToTargetCm = bHasMoveTarget ? static_cast<float>(FVector::Dist2D(OwnerLoc, CurrentMoveTarget)) : 0.0f;
	const float DistFromThreatCm = !PerceivedThreat.LastKnownLocation.IsNearlyZero()
		? static_cast<float>(FVector::Dist2D(OwnerLoc, PerceivedThreat.LastKnownLocation))
		: 99999.0f;

	const bool bReachedEscapeSpot = !bHasMoveTarget || DistToTargetCm <= 260.0f;
	const bool bCoveredEnoughGround = DistCoveredCm >= FleeTargetBurstDistanceCm;
	const bool bTimedOutBurst = StateTimerSeconds >= 18.0f;

	if ((bReachedEscapeSpot || bCoveredEnoughGround || bTimedOutBurst) && (DistFromThreatCm >= 5000.0f || bTimedOutBurst))
	{
		// Signature roe deer behavior: pause briefly in cover / over a rise and look back toward the threat.
		bHasMoveTarget = false;
		DesiredGait = EHuntAnimalGait::Stopped;
		SetActivity(EHuntAnimalActivity::PauseLookBack);
		++PauseLookBackCountTotal;
		StateDurationSeconds = BrainRng.FRandRange(Profile->Ethology.PauseLookBackMinSeconds, Profile->Ethology.PauseLookBackMaxSeconds);

		const FVector LookBack2D(
			PerceivedThreat.LastKnownLocation.X - OwnerLoc.X,
			PerceivedThreat.LastKnownLocation.Y - OwnerLoc.Y,
			0.0);
		if (!LookBack2D.IsNearlyZero())
		{
			bHasDesiredFacing = true;
			DesiredFacingDirection = LookBack2D.GetSafeNormal();
			bHasHeadLookTarget = true;
			HeadLookTarget = PerceivedThreat.LastKnownLocation + FVector(0.0, 0.0, 85.0);
		}

		// Roe deer often emit one hoarse bark from the cover edge during their pause-and-look-back.
		if (ConsecutiveFleeBursts <= 1 && BrainRng.FRand() < 0.65f)
		{
			EmitAlarmBark();
		}
	}
}

void UHuntRoeDeerAIComponent::UpdatePauseLookBackBehavior(float InDeltaSeconds)
{
	const UHuntRoeDeerProfile* Profile = GetSpeciesProfile();
	const AActor* OwnerActor = GetOwner();
	if (!Profile || !OwnerActor)
	{
		return;
	}

	bHasMoveTarget = false;
	DesiredGait = EHuntAnimalGait::Stopped;

	const FVector OwnerLoc = OwnerActor->GetActorLocation();
	const float DistFromThreatCm = !PerceivedThreat.LastKnownLocation.IsNearlyZero()
		? static_cast<float>(FVector::Dist2D(OwnerLoc, PerceivedThreat.LastKnownLocation))
		: 99999.0f;

	// If hunter is still actively pursuing closely, visibly closing in, or scenting the deer strongly, bolt again!
	const bool bFreshVisualClose = PerceivedThreat.VisionSignal > 0.35f && DistFromThreatCm < 6500.0f;
	const bool bStrongScentHere = PerceivedThreat.ScentSignal > 0.48f;
	if ((bFreshVisualClose || bStrongScentHere) && ConsecutiveFleeBursts < 3 && StateTimerSeconds > 0.6f)
	{
		EnterFleeBurst(PerceivedThreat.LastKnownLocation);
		return;
	}

	if (StateTimerSeconds >= StateDurationSeconds)
	{
		// Break contact quietly: trot/walk deeper into timber sanctuary away from danger.
		FVector SanctuaryTarget = FVector::ZeroVector;
		if (PickEscapeTarget(
			PerceivedThreat.LastKnownLocation,
			Profile->Ethology.EvadeRelocateDistanceCm * 0.7f,
			Profile->Ethology.EvadeRelocateDistanceCm * 1.25f,
			SanctuaryTarget))
		{
			CurrentMoveTarget = SanctuaryTarget;
			bHasMoveTarget = true;
			bHasDesiredFacing = false;
			bHasHeadLookTarget = false;
			DesiredGait = EHuntAnimalGait::Trot;
			SetActivity(EHuntAnimalActivity::Evading);
			StateDurationSeconds = 18.0f;
		}
		else
		{
			PerceivedThreat.Awareness = FMath::Min(PerceivedThreat.Awareness, Profile->Ethology.SuspiciousThreshold * 0.5f);
			ConsecutiveFleeBursts = 0;
			SetAlertLevel(EHuntAnimalAlertLevel::Calm);
		}
	}
}

void UHuntRoeDeerAIComponent::UpdateEvadingBehavior(float InDeltaSeconds)
{
	const UHuntRoeDeerProfile* Profile = GetSpeciesProfile();
	const AActor* OwnerActor = GetOwner();
	if (!Profile || !OwnerActor)
	{
		return;
	}

	bHasDesiredFacing = false;
	bHasHeadLookTarget = false;
	DesiredGait = (StateTimerSeconds < 5.0f) ? EHuntAnimalGait::Trot : EHuntAnimalGait::Walk;

	// If threat suddenly surprises it again during evasion, bolt immediately.
	if (PerceivedThreat.bConfirmedByShock || PerceivedThreat.ScentSignal > 0.55f || PerceivedThreat.VisionSignal > 0.55f)
	{
		EnterFleeBurst(PerceivedThreat.LastKnownLocation);
		return;
	}

	const float DistToTargetCm = bHasMoveTarget
		? static_cast<float>(FVector::Dist2D(OwnerActor->GetActorLocation(), CurrentMoveTarget))
		: 0.0f;

	if (!bHasMoveTarget || DistToTargetCm <= 220.0f || StateTimerSeconds >= StateDurationSeconds)
	{
		bHasMoveTarget = false;
		DesiredGait = EHuntAnimalGait::Stopped;
		ConsecutiveFleeBursts = 0;
		PerceivedThreat.Awareness = FMath::Min(PerceivedThreat.Awareness, Profile->Ethology.SuspiciousThreshold * 0.5f);
		PerceivedThreat.bConfirmedByShock = false;
		SetAlertLevel(EHuntAnimalAlertLevel::Calm);
		SetActivity(EHuntAnimalActivity::VigilanceScan);
		StateDurationSeconds = BrainRng.FRandRange(3.2f, 5.8f);
	}
}

void UHuntRoeDeerAIComponent::SetAlertLevel(EHuntAnimalAlertLevel InNewLevel)
{
	if (AlertLevel == InNewLevel)
	{
		return;
	}

	const EHuntAnimalAlertLevel Previous = AlertLevel;
	AlertLevel = InNewLevel;

	if (InNewLevel == EHuntAnimalAlertLevel::Calm)
	{
		bHasDesiredFacing = false;
		bHasHeadLookTarget = false;
	}

	UE_LOG(LogHuntAI, Verbose, TEXT("%s AlertLevel: %s -> %s (Awareness=%.2f, Channel=%s)"),
		*GetNameSafe(GetOwner()),
		HuntWildlife::LexToString(Previous),
		HuntWildlife::LexToString(InNewLevel),
		PerceivedThreat.Awareness,
		HuntWildlife::LexToString(PerceivedThreat.DominantChannel));

	OnAlertLevelChanged.Broadcast(InNewLevel, Previous);
}

void UHuntRoeDeerAIComponent::SetActivity(EHuntAnimalActivity InNewActivity)
{
	if (Activity == InNewActivity)
	{
		return;
	}

	const EHuntAnimalActivity Previous = Activity;
	Activity = InNewActivity;
	StateTimerSeconds = 0.0f;
	OnActivityChanged.Broadcast(InNewActivity, Previous);
}

void UHuntRoeDeerAIComponent::EnterFleeBurst(const FVector& InThreatLocation)
{
	const UHuntRoeDeerProfile* Profile = GetSpeciesProfile();
	const AActor* OwnerActor = GetOwner();
	if (!Profile || !OwnerActor)
	{
		return;
	}

	const FVector OwnerLoc = OwnerActor->GetActorLocation();
	FVector EffectiveThreatLoc = InThreatLocation;
	if (EffectiveThreatLoc.IsNearlyZero())
	{
		EffectiveThreatLoc = OwnerLoc + OwnerActor->GetActorForwardVector() * 1500.0;
	}

	PerceivedThreat.LastKnownLocation = EffectiveThreatLoc;
	const FVector ToThreat2D(EffectiveThreatLoc.X - OwnerLoc.X, EffectiveThreatLoc.Y - OwnerLoc.Y, 0.0);
	if (!ToThreat2D.IsNearlyZero())
	{
		PerceivedThreat.ThreatDirection = ToThreat2D.GetSafeNormal();
	}

	Needs.Stress = 1.0f;
	Needs.Wariness = FMath::Max(Needs.Wariness, 0.80f);
	RecordDangerZone(EffectiveThreatLoc, 0.90f);

	FleeStartLocation = OwnerLoc;
	++ConsecutiveFleeBursts;
	FleeTargetBurstDistanceCm = BrainRng.FRandRange(
		Profile->Ethology.FleeBurstMinDistanceCm,
		Profile->Ethology.FleeBurstMaxDistanceCm);

	FVector EscapeTarget = FVector::ZeroVector;
	if (PickEscapeTarget(
		EffectiveThreatLoc,
		FleeTargetBurstDistanceCm * 0.85f,
		FleeTargetBurstDistanceCm * 1.15f,
		EscapeTarget))
	{
		CurrentMoveTarget = EscapeTarget;
		bHasMoveTarget = true;
	}
	else
	{
		// Fallback directly away from threat if every candidate trace failed.
		const FVector AwayDir = -PerceivedThreat.ThreatDirection.GetSafeNormal2D();
		CurrentMoveTarget = OwnerLoc + (AwayDir.IsNearlyZero() ? -OwnerActor->GetActorForwardVector() : AwayDir) * FleeTargetBurstDistanceCm;
		bHasMoveTarget = true;
	}

	bHasDesiredFacing = false;
	bHasHeadLookTarget = false;
	DesiredGait = EHuntAnimalGait::BoundFlee;
	SetAlertLevel(EHuntAnimalAlertLevel::Fleeing);
	SetActivity(EHuntAnimalActivity::Fleeing);

	// Alert nearby conspecifics visually that this roe deer has bolted.
	if (UWorld* World = GetWorld())
	{
		if (UHuntWildlifeSubsystem* WildlifeSub = World->GetSubsystem<UHuntWildlifeSubsystem>())
		{
			WildlifeSub->EmitSimpleStimulus(
				OwnerLoc,
				EHuntStimulusKind::VisualFlee,
				0.95f,
				Profile->Ethology.SocialVisualContagionRangeCm,
				GetOwner(),
				(CurrentMoveTarget - OwnerLoc).GetSafeNormal2D(),
				GroupId);
		}
	}
}

void UHuntRoeDeerAIComponent::EmitAlarmBark()
{
	const UHuntRoeDeerProfile* Profile = GetSpeciesProfile();
	AActor* OwnerActor = GetOwner();
	if (!Profile || !OwnerActor)
	{
		return;
	}

	const FVector BarkLoc = OwnerActor->GetActorLocation();
	bRecentlyBarked = true;
	BarkVisualPulseTimer = 0.65f;
	++AlarmBarksEmittedTotal;

	if (UWorld* World = GetWorld())
	{
		if (UHuntWildlifeSubsystem* WildlifeSub = World->GetSubsystem<UHuntWildlifeSubsystem>())
		{
			WildlifeSub->EmitSimpleStimulus(
				BarkLoc,
				EHuntStimulusKind::AlarmBark,
				0.90f,
				Profile->Ethology.AlarmBarkBroadcastRangeCm,
				OwnerActor,
				PerceivedThreat.ThreatDirection,
				GroupId);
		}

		if (Profile->AlarmBarkSound && !World->bIsTearingDown)
		{
			UGameplayStatics::PlaySoundAtLocation(
				World,
				Profile->AlarmBarkSound,
				BarkLoc + FVector(0.0, 0.0, 80.0),
				1.0f,
				BrainRng.FRandRange(0.93f, 1.07f));
		}
	}

	UE_LOG(LogHuntAI, Verbose, TEXT("%s emitted roe deer alarm bark #%d (GroupId=%d)"),
		*OwnerActor->GetName(), AlarmBarksEmittedTotal, GroupId);

	OnAlarmBark.Broadcast(BarkLoc, PerceivedThreat.ThreatDirection);
}

void UHuntRoeDeerAIComponent::RecordDangerZone(const FVector& InLocation, float InSeverity)
{
	const UHuntRoeDeerProfile* Profile = GetSpeciesProfile();
	if (!Profile || InLocation.IsNearlyZero())
	{
		return;
	}

	// Merge with an existing nearby danger zone if close.
	for (FHuntDangerZoneMemory& Zone : DangerZones)
	{
		if (FVector::DistSquared2D(Zone.WorldLocation, InLocation) <= FMath::Square(4000.0))
		{
			Zone.WorldLocation = FMath::Lerp(Zone.WorldLocation, InLocation, 0.5);
			Zone.Severity = FMath::Max(Zone.Severity, InSeverity);
			Zone.ExpireTimeSeconds = BrainTimeSeconds + static_cast<double>(Profile->Ethology.DangerZoneDurationSeconds);
			return;
		}
	}

	if (DangerZones.Num() >= 8)
	{
		DangerZones.RemoveAt(0);
	}

	FHuntDangerZoneMemory NewZone;
	NewZone.WorldLocation = InLocation;
	NewZone.RadiusCm = Profile->Ethology.DangerZoneRadiusCm;
	NewZone.Severity = FMath::Clamp(InSeverity, 0.1f, 1.0f);
	NewZone.ExpireTimeSeconds = BrainTimeSeconds + static_cast<double>(Profile->Ethology.DangerZoneDurationSeconds);
	DangerZones.Add(NewZone);
}

bool UHuntRoeDeerAIComponent::PickNextForageTarget(FVector& OutTarget)
{
	const UHuntRoeDeerProfile* Profile = GetSpeciesProfile();
	const AActor* OwnerActor = GetOwner();
	if (!Profile || !OwnerActor)
	{
		return false;
	}

	const FVector OwnerLoc = OwnerActor->GetActorLocation();
	const FVector Forward = OwnerActor->GetActorForwardVector().GetSafeNormal2D();

	// Compute soft home-range pull and family-group cohesion vector.
	FVector BiasVector = FVector::ZeroVector;
	const FVector ToHome = FVector(HomeAnchorLocation.X - OwnerLoc.X, HomeAnchorLocation.Y - OwnerLoc.Y, 0.0);
	const float DistFromHome = static_cast<float>(ToHome.Size());
	if (DistFromHome > Temperament.HomeRangeRadiusCm * 0.65f && DistFromHome > KINDA_SMALL_NUMBER)
	{
		const float PullStrength = FMath::Clamp((DistFromHome - Temperament.HomeRangeRadiusCm * 0.65f) / (Temperament.HomeRangeRadiusCm * 0.35f), 0.0f, 1.5f);
		BiasVector += (ToHome / DistFromHome) * PullStrength;
	}

	if (GroupId != INDEX_NONE)
	{
		if (const UWorld* World = GetWorld())
		{
			if (const UHuntWildlifeSubsystem* WildlifeSub = World->GetSubsystem<UHuntWildlifeSubsystem>())
			{
				TArray<AHuntAnimalCharacter*> GroupMates;
				WildlifeSub->GetGroupMembers(GroupId, GroupMates, OwnerActor);
				if (!GroupMates.IsEmpty())
				{
					FVector Centroid = FVector::ZeroVector;
					for (const AHuntAnimalCharacter* Mate : GroupMates)
					{
						Centroid += Mate->GetActorLocation();
					}
					Centroid /= static_cast<double>(GroupMates.Num());
					const FVector ToGroup(Centroid.X - OwnerLoc.X, Centroid.Y - OwnerLoc.Y, 0.0);
					const float GroupDist = static_cast<float>(ToGroup.Size());
					if (GroupDist > Profile->Ethology.GroupSpacingMaxCm && GroupDist > KINDA_SMALL_NUMBER)
					{
						BiasVector += (ToGroup / GroupDist) * Temperament.SocialCohesion * 1.1f;
					}
					else if (GroupDist < Profile->Ethology.GroupSpacingMinCm && GroupDist > KINDA_SMALL_NUMBER)
					{
						BiasVector -= (ToGroup / GroupDist) * 0.65f;
					}
				}
			}
		}
	}

	float BestScore = -TNumericLimits<float>::Max();
	bool bFoundAny = false;

	constexpr int32 CandidateCount = 7;
	for (int32 Index = 0; Index < CandidateCount; ++Index)
	{
		const float StepDist = BrainRng.FRandRange(Profile->Schedule.BrowseStepMinCm, Profile->Schedule.BrowseStepMaxCm);
		const float AngleDeg = BrainRng.FRandRange(-125.0f, 125.0f);
		FVector Dir = (!Forward.IsNearlyZero() ? Forward : FVector::ForwardVector).RotateAngleAxis(AngleDeg, FVector::UpVector);
		if (!BiasVector.IsNearlyZero())
		{
			Dir = (Dir + BiasVector * 0.55).GetSafeNormal2D();
		}

		const FVector RawCandidate = OwnerLoc + Dir * StepDist;
		FVector Grounded = RawCandidate;
		float SlopeDeg = 0.0f;
		if (!ProjectPointToGround(RawCandidate, Grounded, SlopeDeg) || SlopeDeg > Profile->Locomotion.MaxCalmSlopeDeg)
		{
			continue;
		}

		bool bWalkable = true;
		const float CoverScore = EvaluatePointCoverScore(Grounded, bWalkable);
		if (!bWalkable)
		{
			continue;
		}

		// Roe deer love ecotones (partial forest edge cover ~0.35-0.65) when calm, and denser cover when wary.
		const float IdealCover = FMath::Lerp(0.45f, 0.85f, Needs.Wariness);
		const float EcotoneScore = 1.0f - FMath::Abs(CoverScore - IdealCover);
		const float DangerPenalty = EvaluateDangerZonePenalty(Grounded);
		const float ForwardFlow = FMath::Clamp(static_cast<float>(FVector::DotProduct(Dir, Forward)), -1.0f, 1.0f) * 0.18f;
		const float Score = EcotoneScore * 1.15f + ForwardFlow - DangerPenalty * 2.5f + BrainRng.FRandRange(0.0f, 0.25f);

		if (Score > BestScore)
		{
			BestScore = Score;
			OutTarget = Grounded;
			bFoundAny = true;
		}
	}

	return bFoundAny;
}

bool UHuntRoeDeerAIComponent::PickBeddingCoverTarget(FVector& OutTarget)
{
	const UHuntRoeDeerProfile* Profile = GetSpeciesProfile();
	const AActor* OwnerActor = GetOwner();
	if (!Profile || !OwnerActor)
	{
		return false;
	}

	const FVector OwnerLoc = OwnerActor->GetActorLocation();
	float BestScore = -TNumericLimits<float>::Max();
	bool bFoundAny = false;

	constexpr int32 CandidateCount = 10;
	for (int32 Index = 0; Index < CandidateCount; ++Index)
	{
		const float AngleDeg = (360.0f * static_cast<float>(Index) / static_cast<float>(CandidateCount)) + BrainRng.FRandRange(-15.0f, 15.0f);
		const float DistCm = BrainRng.FRandRange(1200.0f, 4800.0f);
		const FVector Dir = FVector::ForwardVector.RotateAngleAxis(AngleDeg, FVector::UpVector);
		const FVector RawCandidate = OwnerLoc + Dir * DistCm;

		FVector Grounded = RawCandidate;
		float SlopeDeg = 0.0f;
		if (!ProjectPointToGround(RawCandidate, Grounded, SlopeDeg) || SlopeDeg > 22.0f)
		{
			continue; // Bedding sites prefer relatively level ground (< 22 deg).
		}

		bool bWalkable = true;
		const float CoverScore = EvaluatePointCoverScore(Grounded, bWalkable);
		if (!bWalkable)
		{
			continue;
		}

		const float DangerPenalty = EvaluateDangerZonePenalty(Grounded);
		const float Score = CoverScore * 2.2f - DangerPenalty * 3.0f - (SlopeDeg / 30.0f) * 0.4f + BrainRng.FRandRange(0.0f, 0.2f);
		if (Score > BestScore)
		{
			BestScore = Score;
			OutTarget = Grounded;
			bFoundAny = true;
		}
	}

	return bFoundAny;
}

bool UHuntRoeDeerAIComponent::PickWaterAccessTarget(FVector& OutTarget)
{
	const AActor* OwnerActor = GetOwner();
	const UWorld* World = GetWorld();
	const UHuntWaterSubsystem* WaterSub = World ? World->GetSubsystem<UHuntWaterSubsystem>() : nullptr;
	if (!OwnerActor || !WaterSub)
	{
		return false;
	}

	if (bHasKnownWaterSpot)
	{
		OutTarget = KnownWaterLocation;
		return true;
	}

	const FVector OwnerLoc = OwnerActor->GetActorLocation();
	constexpr int32 RayCount = 12;
	constexpr float RadiiCm[] = { 1800.0f, 4000.0f, 7500.0f, 12000.0f };

	for (float RadiusCm : RadiiCm)
	{
		for (int32 Index = 0; Index < RayCount; ++Index)
		{
			const float AngleDeg = 360.0f * static_cast<float>(Index) / static_cast<float>(RayCount);
			const FVector Dir = FVector::ForwardVector.RotateAngleAxis(AngleDeg, FVector::UpVector);
			const FVector SamplePt = OwnerLoc + Dir * RadiusCm;

			FVector Grounded = SamplePt;
			float SlopeDeg = 0.0f;
			if (!ProjectPointToGround(SamplePt, Grounded, SlopeDeg))
			{
				continue;
			}

			FHuntWaterQueryResult WaterResult;
			if (WaterSub->QueryFlowFieldAtLocation(Grounded, WaterResult)
				&& WaterResult.bInWater
				&& WaterResult.WaterColumnDepth < 65.0f)
			{
				// Step slightly back toward shore so the deer drinks from the shallow margin.
				const FVector ShoreEdge = Grounded - Dir * 180.0;
				FVector ShoreGrounded = ShoreEdge;
				float ShoreSlope = 0.0f;
				if (ProjectPointToGround(ShoreEdge, ShoreGrounded, ShoreSlope) && ShoreSlope <= 28.0f)
				{
					KnownWaterLocation = ShoreGrounded;
					bHasKnownWaterSpot = true;
					OutTarget = ShoreGrounded;
					return true;
				}
			}
		}
	}

	return false;
}

bool UHuntRoeDeerAIComponent::PickEscapeTarget(
	const FVector& InThreatLocation,
	float InMinDistCm,
	float InMaxDistCm,
	FVector& OutTarget)
{
	const UHuntRoeDeerProfile* Profile = GetSpeciesProfile();
	const AActor* OwnerActor = GetOwner();
	if (!Profile || !OwnerActor)
	{
		return false;
	}

	const FVector OwnerLoc = OwnerActor->GetActorLocation();
	FVector AwayDir(OwnerLoc.X - InThreatLocation.X, OwnerLoc.Y - InThreatLocation.Y, 0.0);
	if (AwayDir.IsNearlyZero())
	{
		AwayDir = -OwnerActor->GetActorForwardVector().GetSafeNormal2D();
	}
	else
	{
		AwayDir.Normalize();
	}

	// Subtle lateral jink bias (+/- 15..30 deg) breaks straight-line pursuit into timber cover.
	const float PreferredJinkSign = (BrainRng.FRand() < 0.5f) ? -1.0f : 1.0f;

	float BestScore = -TNumericLimits<float>::Max();
	bool bFoundAny = false;

	constexpr float CandidateAnglesDeg[] = { -85.0f, -65.0f, -45.0f, -28.0f, -15.0f, 0.0f, 15.0f, 28.0f, 45.0f, 65.0f, 85.0f, -110.0f, 110.0f };
	for (float OffsetDeg : CandidateAnglesDeg)
	{
		const FVector CandDir = AwayDir.RotateAngleAxis(OffsetDeg, FVector::UpVector);
		const float CandDist = BrainRng.FRandRange(InMinDistCm, FMath::Max(InMinDistCm, InMaxDistCm));
		const FVector RawCandidate = OwnerLoc + CandDir * CandDist;

		FVector Grounded = RawCandidate;
		float SlopeDeg = 0.0f;
		if (!ProjectPointToGround(RawCandidate, Grounded, SlopeDeg) || SlopeDeg > Profile->Locomotion.MaxFleeSlopeDeg)
		{
			continue;
		}

		bool bWalkable = true;
		const float CoverScore = EvaluatePointCoverScore(Grounded, bWalkable);
		if (!bWalkable)
		{
			continue;
		}

		const float AwayAlignment = static_cast<float>(FVector::DotProduct(CandDir, AwayDir));
		const float JinkBonus = (FMath::Abs(OffsetDeg - PreferredJinkSign * 24.0f) < 20.0f) ? 0.22f : 0.0f;
		const float DangerPenalty = EvaluateDangerZonePenalty(Grounded);

		// Bonus if candidate breaks line of sight from the threat location.
		float OcclusionBonus = 0.0f;
		if (!HasClearLineOfSight(Grounded + FVector(0.0, 0.0, 75.0), InThreatLocation + FVector(0.0, 0.0, 150.0), nullptr))
		{
			OcclusionBonus = 0.65f;
		}

		const float Score = AwayAlignment * 1.45f
			+ CoverScore * 1.35f
			+ OcclusionBonus
			+ JinkBonus
			- DangerPenalty * 2.5f
			- (SlopeDeg / 50.0f) * 0.4f;

		if (Score > BestScore)
		{
			BestScore = Score;
			OutTarget = Grounded;
			bFoundAny = true;
		}
	}

	return bFoundAny;
}

float UHuntRoeDeerAIComponent::EvaluatePointCoverScore(const FVector& InWorldPoint, bool& OutWalkable) const
{
	OutWalkable = true;
	const UHuntRoeDeerProfile* Profile = GetSpeciesProfile();
	const UWorld* World = GetWorld();
	if (!Profile || !World)
	{
		return 0.5f;
	}

	// Reject deep water during destination scoring.
	if (const UHuntWaterSubsystem* WaterSub = World->GetSubsystem<UHuntWaterSubsystem>())
	{
		FHuntWaterQueryResult WaterResult;
		if (WaterSub->QueryFlowFieldAtLocation(InWorldPoint, WaterResult)
			&& WaterResult.bInWater
			&& WaterResult.WaterColumnDepth > Profile->Locomotion.AvoidWaterDepthCm)
		{
			OutWalkable = false;
			return 0.0f;
		}
	}

	if (!bEnableWorldTraces || !World->GetPhysicsScene())
	{
		return 0.5f;
	}

	float CoverScore = 0.0f;

	// 1. Overhead canopy / timber shelter via weather subsystem or upward trace.
	if (const UHuntWeatherSubsystem* WeatherSub = World->GetSubsystem<UHuntWeatherSubsystem>())
	{
		FHuntLocalWeatherQueryResult LocalWeather;
		WeatherSub->QueryWeatherAtLocation(InWorldPoint + FVector(0.0, 0.0, 60.0), LocalWeather, true);
		CoverScore += LocalWeather.ShelterFactor * 0.65f;
	}

	// 2. Nearby tree trunks / terrain cover check (2 short perpendicular horizontal probes).
	FCollisionQueryParams Params(SCENE_QUERY_STAT(HuntWildlifeCoverProbe), false, GetOwner());
	const FVector ProbeCenter = InWorldPoint + FVector(0.0, 0.0, 85.0);
	const FVector ProbeOffsets[2] = { FVector(520.0, 0.0, 0.0), FVector(0.0, 520.0, 0.0) };
	int32 NearbyObstructions = 0;
	for (const FVector& Offset : ProbeOffsets)
	{
		FHitResult Hit;
		if (World->LineTraceSingleByChannel(Hit, ProbeCenter, ProbeCenter + Offset, ECC_WorldStatic, Params))
		{
			if (Hit.ImpactNormal.Z < 0.6f)
			{
				++NearbyObstructions;
			}
		}
	}

	CoverScore += static_cast<float>(NearbyObstructions) * 0.20f;
	return FMath::Clamp(CoverScore, 0.0f, 1.0f);
}

float UHuntRoeDeerAIComponent::EvaluateDangerZonePenalty(const FVector& InWorldPoint) const
{
	float TotalPenalty = 0.0f;
	for (const FHuntDangerZoneMemory& Zone : DangerZones)
	{
		const float DistCm = static_cast<float>(FVector::Dist2D(InWorldPoint, Zone.WorldLocation));
		if (DistCm < Zone.RadiusCm && Zone.RadiusCm > 1.0f)
		{
			const float Proximity = 1.0f - (DistCm / Zone.RadiusCm);
			TotalPenalty += Proximity * Zone.Severity;
		}
	}
	return FMath::Clamp(TotalPenalty, 0.0f, 2.0f);
}

bool UHuntRoeDeerAIComponent::ProjectPointToGround(const FVector& InPoint, FVector& OutGroundedPoint, float& OutSlopeDeg) const
{
	OutGroundedPoint = InPoint;
	OutSlopeDeg = 0.0f;

	const UWorld* World = GetWorld();
	if (!bEnableWorldTraces || !World || !World->GetPhysicsScene())
	{
		return true;
	}

	FCollisionQueryParams Params(SCENE_QUERY_STAT(HuntWildlifeGroundProbe), false, GetOwner());
	FHitResult Hit;
	const FVector Start = InPoint + FVector(0.0, 0.0, 2200.0);
	const FVector End = InPoint - FVector(0.0, 0.0, 3200.0);

	if (World->LineTraceSingleByChannel(Hit, Start, End, ECC_WorldStatic, Params))
	{
		OutGroundedPoint = Hit.ImpactPoint + FVector(0.0, 0.0, 52.0);
		const float ClampedNormalZ = FMath::Clamp(static_cast<float>(Hit.ImpactNormal.Z), -1.0f, 1.0f);
		OutSlopeDeg = FMath::RadiansToDegrees(FMath::Acos(ClampedNormalZ));
		return Hit.ImpactNormal.Z > 0.35f;
	}

	return true;
}

bool UHuntRoeDeerAIComponent::HasClearLineOfSight(
	const FVector& InEyeLocation,
	const FVector& InTargetLocation,
	const AActor* InTargetActor) const
{
	const UWorld* World = GetWorld();
	if (!bEnableWorldTraces || !World || !World->GetPhysicsScene())
	{
		return true;
	}

	FCollisionQueryParams Params(SCENE_QUERY_STAT(HuntWildlifeLOS), false, GetOwner());
	if (InTargetActor)
	{
		Params.AddIgnoredActor(InTargetActor);
	}

	FHitResult Hit;
	return !World->LineTraceSingleByChannel(Hit, InEyeLocation, InTargetLocation, ECC_Visibility, Params);
}

float UHuntRoeDeerAIComponent::SampleLocalWeatherCoverAndConditions(
	float& OutTimeOfDayHours,
	float& OutRainIntensity,
	float& OutWindSpeedMps,
	float& OutShelterFactor) const
{
	OutTimeOfDayHours = 9.5f;
	OutRainIntensity = 0.0f;
	OutWindSpeedMps = 2.5f;
	OutShelterFactor = 0.0f;

	const UWorld* World = GetWorld();
	const AActor* OwnerActor = GetOwner();
	if (!World || !OwnerActor)
	{
		return 0.0f;
	}

	if (const UHuntWeatherSubsystem* WeatherSub = World->GetSubsystem<UHuntWeatherSubsystem>())
	{
		const FHuntWeatherSnapshot& Snap = WeatherSub->GetWeatherSnapshot();
		OutTimeOfDayHours = Snap.TimeOfDayHours;
		OutRainIntensity = Snap.RainIntensity;
		OutWindSpeedMps = Snap.WindSpeedMps;

		if (bEnableWorldTraces && World->GetPhysicsScene())
		{
			FHuntLocalWeatherQueryResult Local;
			WeatherSub->QueryWeatherAtLocation(OwnerActor->GetActorLocation() + FVector(0.0, 0.0, 60.0), Local, true);
			OutShelterFactor = Local.ShelterFactor;
			OutRainIntensity = Local.EffectiveRainIntensity;
			OutWindSpeedMps = Local.LocalWindSpeedMps;
		}
	}

	return OutShelterFactor;
}

void UHuntRoeDeerAIComponent::CheckMoveStallRecovery(float InDeltaSeconds)
{
	const AActor* OwnerActor = GetOwner();
	if (!OwnerActor)
	{
		return;
	}

	ProgressCheckTimer += InDeltaSeconds;
	if (ProgressCheckTimer < 0.85f)
	{
		return;
	}

	const FVector CurrentLoc = OwnerActor->GetActorLocation();
	const float MovedCm = static_cast<float>(FVector::Dist2D(CurrentLoc, LastProgressCheckLocation));
	LastProgressCheckLocation = CurrentLoc;
	ProgressCheckTimer = 0.0f;

	if (MovedCm < 24.0f)
	{
		StalledSeconds += 0.85f;
		if (StalledSeconds >= 2.2f)
		{
			StalledSeconds = 0.0f;
			// Re-pick a fresh unobstructed target instead of pushing endlessly against rock/timber.
			FVector NewTarget = FVector::ZeroVector;
			if (AlertLevel == EHuntAnimalAlertLevel::Fleeing)
			{
				if (PickEscapeTarget(PerceivedThreat.LastKnownLocation, 6000.0f, 12000.0f, NewTarget))
				{
					CurrentMoveTarget = NewTarget;
				}
			}
			else
			{
				bHasMoveTarget = false;
			}
		}
	}
	else
	{
		StalledSeconds = 0.0f;
	}
}

FHuntAnimalAISaveState UHuntRoeDeerAIComponent::ExportSaveState() const
{
	FHuntAnimalAISaveState State;
	State.SchemaVersion = FHuntAnimalAISaveState::CurrentSchemaVersion;
	State.RandomSeed = BrainRng.GetCurrentSeed();
	State.GroupId = GroupId;
	State.HomeAnchorLocation = HomeAnchorLocation;
	State.AlertLevel = AlertLevel;
	State.Activity = Activity;
	State.Needs = Needs;
	State.Temperament = Temperament;
	State.LastThreatLocation = PerceivedThreat.LastKnownLocation;
	State.Awareness = PerceivedThreat.Awareness;
	State.bHasThreatMemory = !PerceivedThreat.LastKnownLocation.IsNearlyZero() && PerceivedThreat.Awareness > 0.05f;
	return State;
}

bool UHuntRoeDeerAIComponent::ImportSaveState(const FHuntAnimalAISaveState& InState)
{
	if (InState.SchemaVersion != FHuntAnimalAISaveState::CurrentSchemaVersion)
	{
		UE_LOG(LogHuntAI, Warning, TEXT("Rejected FHuntAnimalAISaveState with unsupported SchemaVersion=%d (expected %d)."),
			InState.SchemaVersion, FHuntAnimalAISaveState::CurrentSchemaVersion);
		return false;
	}

	EnsureProfileLoaded();
	RandomSeed = InState.RandomSeed;
	BrainRng.Initialize(InState.RandomSeed != 0 ? InState.RandomSeed : 204811);
	GroupId = InState.GroupId;
	HomeAnchorLocation = InState.HomeAnchorLocation;
	Needs = InState.Needs;
	Temperament = InState.Temperament;

	PerceivedThreat.Reset();
	PerceivedThreat.Awareness = FMath::Clamp(InState.Awareness, 0.0f, 1.0f);
	if (InState.bHasThreatMemory)
	{
		PerceivedThreat.LastKnownLocation = InState.LastThreatLocation;
		PerceivedThreat.LastPerceivedTimeSeconds = BrainTimeSeconds;
		if (const AActor* OwnerActor = GetOwner())
		{
			const FVector ToThreat2D(
				InState.LastThreatLocation.X - OwnerActor->GetActorLocation().X,
				InState.LastThreatLocation.Y - OwnerActor->GetActorLocation().Y,
				0.0);
			if (!ToThreat2D.IsNearlyZero())
			{
				PerceivedThreat.ThreatDirection = ToThreat2D.GetSafeNormal();
			}
		}
	}

	AlertLevel = InState.AlertLevel;
	Activity = InState.Activity;
	bHasMoveTarget = false;
	DesiredGait = EHuntAnimalGait::Stopped;
	bInitialized = true;
	return true;
}

FString UHuntRoeDeerAIComponent::BuildDebugSummaryString() const
{
	return FString::Printf(
		TEXT("Alert=%s | Act=%s | Gait=%s | Aware=%.2f (V=%.2f H=%.2f S=%.2f Soc=%.2f) | Wariness=%.2f | H/T/F=%.2f/%.2f/%.2f | Grp=%d"),
		HuntWildlife::LexToString(AlertLevel),
		HuntWildlife::LexToString(Activity),
		HuntWildlife::LexToString(DesiredGait),
		PerceivedThreat.Awareness,
		PerceivedThreat.VisionSignal,
		PerceivedThreat.HearingSignal,
		PerceivedThreat.ScentSignal,
		PerceivedThreat.SocialSignal,
		Needs.Wariness,
		Needs.Hunger,
		Needs.Thirst,
		Needs.Fatigue,
		GroupId);
}

#if HUNT_WITH_DEBUG
void UHuntRoeDeerAIComponent::DrawDebugInfo(UWorld* InWorld, float InDuration) const
{
	const AActor* OwnerActor = GetOwner();
	const UHuntRoeDeerProfile* Profile = GetSpeciesProfile();
	if (!InWorld || !OwnerActor || !Profile)
	{
		return;
	}

	FColor AlertColor = FColor(90, 225, 110);
	switch (AlertLevel)
	{
	case EHuntAnimalAlertLevel::Suspicious: AlertColor = FColor(245, 220, 75); break;
	case EHuntAnimalAlertLevel::Alert: AlertColor = FColor(255, 135, 40); break;
	case EHuntAnimalAlertLevel::Fleeing: AlertColor = FColor(255, 55, 55); break;
	default: break;
	}

	const FVector Loc = OwnerActor->GetActorLocation();
	const FVector EyeLoc = Loc + FVector(0.0, 0.0, Profile->Vision.EyeHeightAboveCenterCm);
	const FVector Forward = OwnerActor->GetActorForwardVector().GetSafeNormal2D();

	DrawDebugSphere(InWorld, Loc + FVector(0.0, 0.0, 125.0), 18.0f, 8, AlertColor, false, InDuration, 0, 2.0f);

	// Vision cones (binocular = bright, peripheral = subtle).
	if (!Forward.IsNearlyZero())
	{
		const float BinoLen = 2200.0f;
		DrawDebugLine(InWorld, EyeLoc, EyeLoc + Forward.RotateAngleAxis(-Profile->Vision.BinocularHalfAngleDeg, FVector::UpVector) * BinoLen, AlertColor, false, InDuration, 0, 1.5f);
		DrawDebugLine(InWorld, EyeLoc, EyeLoc + Forward.RotateAngleAxis(Profile->Vision.BinocularHalfAngleDeg, FVector::UpVector) * BinoLen, AlertColor, false, InDuration, 0, 1.5f);

		const float PeriphLen = 1200.0f;
		const FColor PeriphColor(AlertColor.R / 2, AlertColor.G / 2, AlertColor.B / 2);
		DrawDebugLine(InWorld, EyeLoc, EyeLoc + Forward.RotateAngleAxis(-Profile->Vision.PeripheralHalfAngleDeg, FVector::UpVector) * PeriphLen, PeriphColor, false, InDuration, 0, 1.0f);
		DrawDebugLine(InWorld, EyeLoc, EyeLoc + Forward.RotateAngleAxis(Profile->Vision.PeripheralHalfAngleDeg, FVector::UpVector) * PeriphLen, PeriphColor, false, InDuration, 0, 1.0f);
	}

	if (bHasMoveTarget)
	{
		DrawDebugLine(InWorld, Loc + FVector(0.0, 0.0, 35.0), CurrentMoveTarget + FVector(0.0, 0.0, 35.0), AlertColor, false, InDuration, 0, 2.0f);
		DrawDebugSphere(InWorld, CurrentMoveTarget + FVector(0.0, 0.0, 35.0), 28.0f, 8, AlertColor, false, InDuration, 0, 1.5f);
	}

	if (!PerceivedThreat.LastKnownLocation.IsNearlyZero() && AlertLevel != EHuntAnimalAlertLevel::Calm)
	{
		DrawDebugLine(InWorld, EyeLoc, PerceivedThreat.LastKnownLocation + FVector(0.0, 0.0, 80.0), FColor::Magenta, false, InDuration, 0, 1.5f);
	}

	const FString Label = FString::Printf(TEXT("%s | %s (%.0f%%)"),
		HuntWildlife::LexToString(AlertLevel),
		HuntWildlife::LexToString(Activity),
		PerceivedThreat.Awareness * 100.0f);
	DrawDebugString(InWorld, Loc + FVector(0.0, 0.0, 155.0), Label, nullptr, AlertColor, InDuration, true, 1.0f);
}
#endif
