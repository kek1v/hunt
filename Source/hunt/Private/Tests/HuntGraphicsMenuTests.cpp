// Copyright Epic Games, Inc. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS && !UE_BUILD_SHIPPING

#include "Core/HuntGameUserSettings.h"
#include "HAL/IConsoleManager.h"
#include "Player/HuntPlayerController.h"
#include "UI/SHuntGraphicsMenu.h"
#include "GameFramework/GameUserSettings.h"
#include "Layout/Children.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/ScopeExit.h"
#include "Widgets/Input/SButton.h"

namespace
{
	bool ClickGraphicsButton(SWidget& Widget, FName Tag)
	{
		if (Widget.GetTag() == Tag && Widget.GetType() == TEXT("SButton"))
		{
			static_cast<SButton&>(Widget).SimulateClick();
			return true;
		}
		FChildren* Children = Widget.GetChildren();
		for (int32 Index = 0; Children && Index < Children->Num(); ++Index)
		{
			if (ClickGraphicsButton(*Children->GetChildAt(Index), Tag))
			{
				return true;
			}
		}
		return false;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHuntGraphicsMenuTest, "Hunt.UI.Graphics.ApplyAndCancel",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FHuntGraphicsMenuTest::RunTest(const FString& Parameters)
{
	UHuntGameUserSettings* Settings = UHuntGameUserSettings::GetHuntGameUserSettings();
	if (!TestNotNull(TEXT("Hunt game user settings"), Settings))
	{
		return false;
	}
	IConsoleVariable* GrassCullCVar = IConsoleManager::Get().FindConsoleVariable(TEXT("grass.CullDistanceScale"));
	if (!TestNotNull(TEXT("grass.CullDistanceScale CVar"), GrassCullCVar))
	{
		return false;
	}
	IConsoleVariable* NaniteEdgeCVar = IConsoleManager::Get().FindConsoleVariable(TEXT("r.Nanite.MaxPixelsPerEdge"));
	IConsoleVariable* ReflectionRoughnessCVar = IConsoleManager::Get().FindConsoleVariable(TEXT("r.Lumen.Reflections.MaxRoughnessToTrace"));
	const float OriginalLimit = Settings->GetFrameRateLimit();
	const int32 OriginalGrassQuality = Settings->GetGrassDistanceQuality();
	const float OriginalHipSens = Settings->GetMouseSensitivity();
	const float OriginalAimSens = Settings->GetAimMouseSensitivity();
	const bool bMaxFPS = FParse::Param(FCommandLine::Get(), TEXT("HuntMaxFPS"));
	const bool bUse60 = OriginalLimit != 60.f;
	const FName Choice = bUse60 ? TEXT("FrameLimit.60") : TEXT("FrameLimit.90");
	const int32 TargetGrassQuality = (OriginalGrassQuality != 4) ? 4 : 2;
	const FName GrassTag(*FString::Printf(TEXT("GrassDistance.%d"), TargetGrassQuality));
	const float ExpectedGrassScale = UHuntGameUserSettings::GetGrassCullDistanceScaleForQuality(TargetGrassQuality);
	const bool bIncHip = OriginalHipSens < UHuntGameUserSettings::MaxMouseSensitivity - 0.01f;
	const bool bDecAim = OriginalAimSens > UHuntGameUserSettings::MinMouseSensitivity + 0.01f;
	const FName HipTag = bIncHip ? TEXT("MouseSens.Inc") : TEXT("MouseSens.Dec");
	const FName AimTag = bDecAim ? TEXT("AimMouseSens.Dec") : TEXT("AimMouseSens.Inc");
	const float ExpectedHipSens = UHuntGameUserSettings::ClampMouseSensitivity(
		OriginalHipSens + (bIncHip ? UHuntGameUserSettings::MouseSensitivityStep : -UHuntGameUserSettings::MouseSensitivityStep));
	const float ExpectedAimSens = UHuntGameUserSettings::ClampMouseSensitivity(
		OriginalAimSens + (bDecAim ? -UHuntGameUserSettings::MouseSensitivityStep : UHuntGameUserSettings::MouseSensitivityStep));

	int32 Closes = 0;
	auto CreateMenu = [&]()
	{
		return SNew(SHuntGraphicsMenu, *Settings).OnClose(FSimpleDelegate::CreateLambda([&Closes] { ++Closes; }));
	};
	TSharedRef<SHuntGraphicsMenu> Menu = CreateMenu();
	TestEqual(TEXT("Frame limit respects launch mode"), ClickGraphicsButton(*Menu, Choice), !bMaxFPS);
	TestTrue(TEXT("Select grass distance before cancel"), ClickGraphicsButton(*Menu, GrassTag));
	TestTrue(TEXT("Adjust hip sensitivity before cancel"), ClickGraphicsButton(*Menu, HipTag));
	TestTrue(TEXT("Adjust aim sensitivity before cancel"), ClickGraphicsButton(*Menu, AimTag));
	TestTrue(TEXT("Cancel"), ClickGraphicsButton(*Menu, TEXT("CancelGraphics")));
	TestEqual(TEXT("Cancel preserves frame limit"), Settings->GetFrameRateLimit(), OriginalLimit);
	TestEqual(TEXT("Cancel preserves grass distance"), Settings->GetGrassDistanceQuality(), OriginalGrassQuality);
	TestEqual(TEXT("Cancel preserves hip sensitivity"), Settings->GetMouseSensitivity(), OriginalHipSens, 0.001f);
	TestEqual(TEXT("Cancel preserves aim sensitivity"), Settings->GetAimMouseSensitivity(), OriginalAimSens, 0.001f);
	TestEqual(TEXT("Cancel closes once"), Closes, 1);

	// Verify blended look sensitivity lookup on controller CDO across hip -> midpoint -> ADS.
	const AHuntPlayerController* ControllerCDO = GetDefault<AHuntPlayerController>();
	if (TestNotNull(TEXT("HuntPlayerController CDO"), ControllerCDO))
	{
		ON_SCOPE_EXIT
		{
			Settings->SetMouseSensitivity(OriginalHipSens);
			Settings->SetAimMouseSensitivity(OriginalAimSens);
		};
		Settings->SetMouseSensitivity(1.60f);
		Settings->SetAimMouseSensitivity(0.60f);
		TestEqual(TEXT("Hip sensitivity at aim=0"), ControllerCDO->GetEffectiveLookSensitivity(0.0f), 1.60f, 0.001f);
		TestEqual(TEXT("Blended sensitivity at aim=0.5"), ControllerCDO->GetEffectiveLookSensitivity(0.5f), 1.10f, 0.001f);
		TestEqual(TEXT("ADS sensitivity at aim=1"), ControllerCDO->GetEffectiveLookSensitivity(1.0f), 0.60f, 0.001f);
	}

	// Exercise persistence and live CVar override only in an isolated game session.
	FString UserDir;
	if (!FParse::Value(FCommandLine::Get(), TEXT("UserDir="), UserDir) || UserDir.IsEmpty() || bMaxFPS)
	{
		AddInfo(TEXT("Run with -game -UserDir=<temporary directory> without Max FPS to exercise Apply."));
		return true;
	}
	ON_SCOPE_EXIT
	{
		Settings->SetFrameRateLimit(OriginalLimit);
		Settings->SetGrassDistanceQuality(OriginalGrassQuality);
		Settings->SetMouseSensitivity(OriginalHipSens);
		Settings->SetAimMouseSensitivity(OriginalAimSens);
		Settings->ApplyNonResolutionSettings();
		Settings->SaveSettings();
	};
	Menu = CreateMenu();
	TestTrue(TEXT("Select frame limit again"), ClickGraphicsButton(*Menu, Choice));
	TestTrue(TEXT("Select grass distance"), ClickGraphicsButton(*Menu, GrassTag));
	TestTrue(TEXT("Adjust hip sensitivity"), ClickGraphicsButton(*Menu, HipTag));
	TestTrue(TEXT("Adjust aim sensitivity"), ClickGraphicsButton(*Menu, AimTag));
	TestTrue(TEXT("Apply"), ClickGraphicsButton(*Menu, TEXT("ApplyGraphics")));
	TestEqual(TEXT("Apply closes once"), Closes, 2);
	TestEqual(TEXT("Frame limit applied"), Settings->GetFrameRateLimit(), bUse60 ? 60.f : 90.f);
	TestEqual(TEXT("Grass distance applied"), Settings->GetGrassDistanceQuality(), TargetGrassQuality);
	TestEqual(TEXT("Grass cull scale CVar updated"), GrassCullCVar->GetFloat(), ExpectedGrassScale, 0.001f);
	if (NaniteEdgeCVar)
	{
		TestEqual(
			TEXT("Nanite MaxPixelsPerEdge synced with ViewDistanceQuality"),
			NaniteEdgeCVar->GetFloat(),
			UHuntGameUserSettings::GetNaniteMaxPixelsPerEdgeForQuality(Settings->ScalabilityQuality.ViewDistanceQuality),
			0.001f);
	}
	if (ReflectionRoughnessCVar)
	{
		TestEqual(
			TEXT("Lumen reflection MaxRoughnessToTrace synced with ReflectionQuality"),
			ReflectionRoughnessCVar->GetFloat(),
			UHuntGameUserSettings::GetLumenReflectionMaxRoughnessForQuality(Settings->ScalabilityQuality.ReflectionQuality),
			0.001f);
	}
	TestEqual(TEXT("Hip sensitivity applied"), Settings->GetMouseSensitivity(), ExpectedHipSens, 0.001f);
	TestEqual(TEXT("Aim sensitivity applied"), Settings->GetAimMouseSensitivity(), ExpectedAimSens, 0.001f);

	Settings->SetFrameRateLimit(OriginalLimit);
	Settings->SetGrassDistanceQuality(OriginalGrassQuality);
	Settings->SetMouseSensitivity(OriginalHipSens);
	Settings->SetAimMouseSensitivity(OriginalAimSens);
	Settings->LoadSettings(true);
	TestEqual(TEXT("Frame limit survives reload"), Settings->GetFrameRateLimit(), bUse60 ? 60.f : 90.f);
	TestEqual(TEXT("Grass distance survives reload"), Settings->GetGrassDistanceQuality(), TargetGrassQuality);
	TestEqual(TEXT("Hip sensitivity survives reload"), Settings->GetMouseSensitivity(), ExpectedHipSens, 0.001f);
	TestEqual(TEXT("Aim sensitivity survives reload"), Settings->GetAimMouseSensitivity(), ExpectedAimSens, 0.001f);
	return true;
}

#endif
