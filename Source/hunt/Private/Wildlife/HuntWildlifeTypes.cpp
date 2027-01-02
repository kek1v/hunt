// Copyright Epic Games, Inc. All Rights Reserved.

#include "Wildlife/HuntWildlifeTypes.h"

namespace HuntWildlife
{
	const TCHAR* LexToString(EHuntAnimalAlertLevel InLevel)
	{
		switch (InLevel)
		{
		case EHuntAnimalAlertLevel::Calm: return TEXT("Calm");
		case EHuntAnimalAlertLevel::Suspicious: return TEXT("Suspicious");
		case EHuntAnimalAlertLevel::Alert: return TEXT("Alert");
		case EHuntAnimalAlertLevel::Fleeing: return TEXT("Fleeing");
		default: return TEXT("Unknown");
		}
	}

	const TCHAR* LexToString(EHuntAnimalActivity InActivity)
	{
		switch (InActivity)
		{
		case EHuntAnimalActivity::Idle: return TEXT("Idle");
		case EHuntAnimalActivity::Foraging: return TEXT("Foraging");
		case EHuntAnimalActivity::BrowsingMove: return TEXT("BrowsingMove");
		case EHuntAnimalActivity::VigilanceScan: return TEXT("VigilanceScan");
		case EHuntAnimalActivity::Drinking: return TEXT("Drinking");
		case EHuntAnimalActivity::Bedding: return TEXT("Bedding");
		case EHuntAnimalActivity::Traveling: return TEXT("Traveling");
		case EHuntAnimalActivity::Investigating: return TEXT("Investigating");
		case EHuntAnimalActivity::AlarmBarking: return TEXT("AlarmBarking");
		case EHuntAnimalActivity::Fleeing: return TEXT("Fleeing");
		case EHuntAnimalActivity::PauseLookBack: return TEXT("PauseLookBack");
		case EHuntAnimalActivity::Evading: return TEXT("Evading");
		default: return TEXT("Unknown");
		}
	}

	const TCHAR* LexToString(EHuntAnimalGait InGait)
	{
		switch (InGait)
		{
		case EHuntAnimalGait::Stopped: return TEXT("Stopped");
		case EHuntAnimalGait::BrowseWalk: return TEXT("BrowseWalk");
		case EHuntAnimalGait::Walk: return TEXT("Walk");
		case EHuntAnimalGait::Trot: return TEXT("Trot");
		case EHuntAnimalGait::BoundFlee: return TEXT("BoundFlee");
		default: return TEXT("Unknown");
		}
	}

	const TCHAR* LexToString(EHuntSensoryChannel InChannel)
	{
		switch (InChannel)
		{
		case EHuntSensoryChannel::None: return TEXT("None");
		case EHuntSensoryChannel::Vision: return TEXT("Vision");
		case EHuntSensoryChannel::Hearing: return TEXT("Hearing");
		case EHuntSensoryChannel::Smell: return TEXT("Smell");
		case EHuntSensoryChannel::SocialAlarm: return TEXT("SocialAlarm");
		case EHuntSensoryChannel::Impact: return TEXT("Impact");
		case EHuntSensoryChannel::WeatherThunder: return TEXT("WeatherThunder");
		default: return TEXT("Unknown");
		}
	}

	const TCHAR* LexToString(EHuntStimulusKind InKind)
	{
		switch (InKind)
		{
		case EHuntStimulusKind::Footstep: return TEXT("Footstep");
		case EHuntStimulusKind::BrushRustle: return TEXT("BrushRustle");
		case EHuntStimulusKind::WaterSplash: return TEXT("WaterSplash");
		case EHuntStimulusKind::BoltAction: return TEXT("BoltAction");
		case EHuntStimulusKind::Gunshot: return TEXT("Gunshot");
		case EHuntStimulusKind::BulletImpact: return TEXT("BulletImpact");
		case EHuntStimulusKind::BulletNearMiss: return TEXT("BulletNearMiss");
		case EHuntStimulusKind::AlarmBark: return TEXT("AlarmBark");
		case EHuntStimulusKind::VisualFlee: return TEXT("VisualFlee");
		case EHuntStimulusKind::Thunder: return TEXT("Thunder");
		case EHuntStimulusKind::PhysicalImpact: return TEXT("PhysicalImpact");
		default: return TEXT("Unknown");
		}
	}
}
