// Copyright Epic Games, Inc. All Rights Reserved.

#include "Wildlife/HuntRoeDeerProfile.h"

#include "Sound/SoundBase.h"

#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

UHuntRoeDeerProfile::UHuntRoeDeerProfile()
{
	PopulateDefaultRoeDeerSettings();
}

void UHuntRoeDeerProfile::PopulateDefaultRoeDeerSettings()
{
	SpeciesId = FName(TEXT("RoeDeer"));
	DisplayName = NSLOCTEXT("HuntWildlife", "RoeDeerName", "Roe Deer");

	Locomotion = FHuntWildlifeLocomotionConfig();
	Vision = FHuntWildlifeVisionConfig();
	Hearing = FHuntWildlifeHearingConfig();
	Olfaction = FHuntWildlifeOlfactionConfig();
	Schedule = FHuntWildlifeScheduleConfig();
	Ethology = FHuntWildlifeEthologyConfig();
}

float UHuntRoeDeerProfile::EvaluateCrepuscularActivityFactor(float InTimeOfDayHours) const
{
	float WrappedHours = FMath::Fmod(InTimeOfDayHours, 24.0f);
	if (WrappedHours < 0.0f)
	{
		WrappedHours += 24.0f;
	}

	auto CyclicHourDistance = [](float InHourA, float InHourB) -> float
	{
		const float RawDiff = FMath::Abs(InHourA - InHourB);
		return FMath::Min(RawDiff, 24.0f - RawDiff);
	};

	const float Width = FMath::Max(Schedule.CrepuscularWindowWidthHours, 0.5f);
	const float InvTwoSigmaSq = 1.0f / (2.0f * Width * Width);

	const float DawnDist = CyclicHourDistance(WrappedHours, Schedule.DawnPeakHour);
	const float DuskDist = CyclicHourDistance(WrappedHours, Schedule.DuskPeakHour);
	const float DawnPeak = FMath::Exp(-DawnDist * DawnDist * InvTwoSigmaSq);
	const float DuskPeak = FMath::Exp(-DuskDist * DuskDist * InvTwoSigmaSq);

	// Roe deer remain polyphasic (short intermittent bouts midday and late night), so baseline stays > 0.18.
	const float CombinedPeak = FMath::Max(DawnPeak, DuskPeak);
	return FMath::Clamp(0.18f + 0.82f * CombinedPeak, 0.0f, 1.0f);
}

float UHuntRoeDeerProfile::EvaluateBeddingPreference(float InTimeOfDayHours, float InRainIntensity, float InWindSpeedMps) const
{
	const float Activity = EvaluateCrepuscularActivityFactor(InTimeOfDayHours);
	const float TimeRestDrive = 1.0f - Activity;
	const float RainDrive = FMath::Clamp(
		(InRainIntensity - Schedule.StormShelterRainThreshold * 0.5f) / FMath::Max(0.2f, 1.0f - Schedule.StormShelterRainThreshold * 0.5f),
		0.0f,
		1.0f) * 0.45f;
	const float HighWindDrive = FMath::Clamp((InWindSpeedMps - 8.5f) / 10.0f, 0.0f, 1.0f) * 0.25f;
	return FMath::Clamp(TimeRestDrive * 0.85f + RainDrive + HighWindDrive, 0.0f, 1.0f);
}

float UHuntRoeDeerProfile::GetSpeedForGait(EHuntAnimalGait InGait) const
{
	switch (InGait)
	{
	case EHuntAnimalGait::Stopped: return 0.0f;
	case EHuntAnimalGait::BrowseWalk: return Locomotion.BrowseWalkSpeed;
	case EHuntAnimalGait::Walk: return Locomotion.WalkSpeed;
	case EHuntAnimalGait::Trot: return Locomotion.TrotSpeed;
	case EHuntAnimalGait::BoundFlee: return Locomotion.FleeSpeed;
	default: return Locomotion.WalkSpeed;
	}
}

#if WITH_EDITOR
EDataValidationResult UHuntRoeDeerProfile::IsDataValid(FDataValidationContext& Context) const
{
	EDataValidationResult Result = Super::IsDataValid(Context);
	if (Result == EDataValidationResult::NotValidated)
	{
		Result = EDataValidationResult::Valid;
	}

	if (SpeciesId.IsNone())
	{
		Context.AddError(NSLOCTEXT("HuntWildlife", "MissingSpeciesId", "SpeciesId must not be None."));
		Result = EDataValidationResult::Invalid;
	}

	if (!(Locomotion.BrowseWalkSpeed < Locomotion.WalkSpeed
		&& Locomotion.WalkSpeed < Locomotion.TrotSpeed
		&& Locomotion.TrotSpeed < Locomotion.FleeSpeed))
	{
		Context.AddError(NSLOCTEXT("HuntWildlife", "InvalidGaitOrder", "Gait speeds must strictly increase: BrowseWalk < Walk < Trot < Flee."));
		Result = EDataValidationResult::Invalid;
	}

	if (Vision.BinocularHalfAngleDeg > Vision.PeripheralHalfAngleDeg)
	{
		Context.AddError(NSLOCTEXT("HuntWildlife", "InvalidVisionAngles", "BinocularHalfAngleDeg cannot exceed PeripheralHalfAngleDeg."));
		Result = EDataValidationResult::Invalid;
	}

	if (!(Ethology.SuspiciousThreshold < Ethology.AlertThreshold && Ethology.AlertThreshold < Ethology.FleeThreshold))
	{
		Context.AddError(NSLOCTEXT("HuntWildlife", "InvalidAlertThresholds", "Alert thresholds must strictly increase: Suspicious < Alert < Flee."));
		Result = EDataValidationResult::Invalid;
	}

	if (Schedule.ForageBiteMinSeconds > Schedule.ForageBiteMaxSeconds
		|| Schedule.VigilanceScanMinSeconds > Schedule.VigilanceScanMaxSeconds
		|| Schedule.BrowseStepMinCm > Schedule.BrowseStepMaxCm
		|| Schedule.BeddingMinSeconds > Schedule.BeddingMaxSeconds
		|| Schedule.DrinkingMinSeconds > Schedule.DrinkingMaxSeconds)
	{
		Context.AddError(NSLOCTEXT("HuntWildlife", "InvalidScheduleRanges", "Schedule minimum values must not exceed maximum values."));
		Result = EDataValidationResult::Invalid;
	}

	if (Ethology.FreezeStareMinSeconds > Ethology.FreezeStareMaxSeconds
		|| Ethology.AlarmBarkMinCount > Ethology.AlarmBarkMaxCount
		|| Ethology.FleeBurstMinDistanceCm > Ethology.FleeBurstMaxDistanceCm
		|| Ethology.PauseLookBackMinSeconds > Ethology.PauseLookBackMaxSeconds
		|| Ethology.GroupSpacingMinCm > Ethology.GroupSpacingMaxCm)
	{
		Context.AddError(NSLOCTEXT("HuntWildlife", "InvalidEthologyRanges", "Ethology minimum values must not exceed maximum values."));
		Result = EDataValidationResult::Invalid;
	}

	return Result;
}
#endif
