// Copyright Epic Games, Inc. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS && !UE_BUILD_SHIPPING

#include "Core/HuntGameUserSettings.h"
#include "HAL/IConsoleManager.h"
#include "Player/HuntPlayerController.h"
#include "UI/SHuntGraphicsMenu.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/GameUserSettings.h"
#include "Input/Events.h"
#include "Layout/Children.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/ScopeExit.h"
#include "Weather/HuntWeatherSubsystem.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SSlider.h"

namespace
{
	SWidget* FindTaggedWidget(SWidget& Widget, FName Tag, const FName& ExpectedType)
	{
		if (Widget.GetTag() == Tag && Widget.GetType() == ExpectedType)
		{
			return &Widget;
		}
		FChildren* Children = Widget.GetChildren();
		for (int32 Index = 0; Children && Index < Children->Num(); ++Index)
		{
			if (SWidget* Found = FindTaggedWidget(*Children->GetChildAt(Index), Tag, ExpectedType))
			{
				return Found;
			}
		}
		return nullptr;
	}

	bool ClickGraphicsButton(SWidget& Widget, FName Tag)
	{
		if (SWidget* Found = FindTaggedWidget(Widget, Tag, TEXT("SButton")))
		{
			static_cast<SButton*>(Found)->SimulateClick();
			return true;
		}
		return false;
	}

	SSlider* FindSlider(SWidget& Widget, FName Tag)
	{
		return static_cast<SSlider*>(FindTaggedWidget(Widget, Tag, TEXT("SSlider")));
	}

	bool StepSliderRight(SWidget& RootWidget, FName Tag, int32 Steps = 1)
	{
		RootWidget.SlatePrepass(1.0f);
		SSlider* Slider = FindSlider(RootWidget, Tag);
		if (!Slider)
		{
			return false;
		}
		const FNavigationEvent RightNav(FModifierKeysState(), 0, EUINavigation::Right, ENavigationGenesis::Keyboard);
		for (int32 Step = 0; Step < Steps; ++Step)
		{
			Slider->OnNavigation(FGeometry(), RightNav);
			RootWidget.SlatePrepass(1.0f);
		}
		return true;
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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHuntWeatherTabMenuTest, "Hunt.UI.WeatherTab.LivePreviewApplyAndCancel",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FHuntWeatherTabMenuTest::RunTest(const FString& Parameters)
{
	UGameUserSettings* Settings = UGameUserSettings::GetGameUserSettings();
	if (!TestNotNull(TEXT("Game settings"), Settings))
	{
		return false;
	}

	UWorld* GameWorld = nullptr;
	if (GEngine)
	{
		for (const FWorldContext& Context : GEngine->GetWorldContexts())
		{
			if (Context.World() && Context.World()->IsGameWorld())
			{
				GameWorld = Context.World();
				break;
			}
		}
	}
	if (!TestNotNull(TEXT("Active game world"), GameWorld))
	{
		return false;
	}

	UHuntWeatherSubsystem* Weather = GameWorld->GetSubsystem<UHuntWeatherSubsystem>();
	if (!TestNotNull(TEXT("UHuntWeatherSubsystem"), Weather))
	{
		return false;
	}

	const FHuntWeatherSaveState OriginalSave = Weather->ExportSaveState();
	const float OriginalTimeScale = Weather->GetTimeScale();
	const bool bOriginalWindOverride = Weather->HasWindOverride();
	const float OriginalWindSpeed = Weather->GetWindOverrideSpeedMps();
	const float OriginalWindAzimuth = Weather->GetWindOverrideAzimuthDeg();
	const FHuntWeatherVisualOverrides OriginalVisualOverrides = Weather->GetVisualOverrides();
	ON_SCOPE_EXIT
	{
		Weather->ImportSaveState(OriginalSave);
		Weather->SetTimeOfDay(OriginalSave.TimeOfDayHours, OriginalTimeScale);
		if (bOriginalWindOverride)
		{
			Weather->SetWindOverride(OriginalWindSpeed, OriginalWindAzimuth);
		}
		else
		{
			Weather->ClearWindOverride();
		}
		if (OriginalVisualOverrides.HasAnyOverride())
		{
			Weather->SetVisualOverrides(OriginalVisualOverrides);
		}
		else
		{
			Weather->ClearVisualOverrides();
		}
	};

	Weather->SetDynamicWeatherEnabled(true);
	Weather->SetWeather(EHuntWeatherType::Clear, 0.0f);
	Weather->SetTimeOfDay(10.0f, 12.0f);
	Weather->ClearWindOverride();
	Weather->ClearVisualOverrides();

	int32 Closes = 0;
	auto CreateMenu = [&]()
	{
		return SNew(SHuntGraphicsMenu, *Settings)
			.WeatherSubsystem(Weather)
			.OnClose(FSimpleDelegate::CreateLambda([&Closes] { ++Closes; }));
	};

	// 1. Switch to Weather tab, drive sliders and presets, verify live preview, then Cancel restores everything.
	TSharedRef<SHuntGraphicsMenu> Menu = CreateMenu();
	Menu->SlatePrepass(1.0f);
	TestTrue(TEXT("Switch to Weather tab"), ClickGraphicsButton(*Menu, TEXT("TabWeather")));
	Menu->SlatePrepass(1.0f);
	TestNotNull(TEXT("SliderTimeOfDay present"), FindSlider(*Menu, TEXT("SliderTimeOfDay")));
	TestNotNull(TEXT("SliderTimeScale present"), FindSlider(*Menu, TEXT("SliderTimeScale")));
	TestNotNull(TEXT("SliderWeatherPreset present"), FindSlider(*Menu, TEXT("SliderWeatherPreset")));
	TestNotNull(TEXT("SliderCloudCoverage present"), FindSlider(*Menu, TEXT("SliderCloudCoverage")));
	TestNotNull(TEXT("SliderFogDensity present"), FindSlider(*Menu, TEXT("SliderFogDensity")));
	TestNotNull(TEXT("SliderRainIntensity present"), FindSlider(*Menu, TEXT("SliderRainIntensity")));
	TestNotNull(TEXT("SliderSnowIntensity present"), FindSlider(*Menu, TEXT("SliderSnowIntensity")));
	TestNotNull(TEXT("SliderWindSpeed present"), FindSlider(*Menu, TEXT("SliderWindSpeed")));
	TestNotNull(TEXT("SliderWindDirection present"), FindSlider(*Menu, TEXT("SliderWindDirection")));

	TestTrue(TEXT("Click Night preset"), ClickGraphicsButton(*Menu, TEXT("TimePreset.Night")));
	TestTrue(TEXT("Live preview updated time to 23:00"), FMath::IsNearlyEqual(Weather->GetWeatherSnapshot().TimeOfDayHours, 23.0f, 0.1f));

	TestTrue(TEXT("Step Weather preset slider"), StepSliderRight(*Menu, TEXT("SliderWeatherPreset"), 3));
	TestEqual(TEXT("Live preview switched weather to Fog"), Weather->GetWeatherSnapshot().CurrentWeather, EHuntWeatherType::Fog);

	TestTrue(TEXT("Step Rain slider"), StepSliderRight(*Menu, TEXT("SliderRainIntensity"), 5));
	TestTrue(TEXT("Live preview activated rain override"), Weather->GetVisualOverrides().bOverrideRainIntensity && Weather->GetWeatherSnapshot().RainIntensity > 0.04f);

	TestTrue(TEXT("Step Wind speed slider"), StepSliderRight(*Menu, TEXT("SliderWindSpeed"), 4));
	TestTrue(TEXT("Live preview activated wind override"), Weather->HasWindOverride());

	TestTrue(TEXT("Cancel weather edits"), ClickGraphicsButton(*Menu, TEXT("CancelGraphics")));
	TestEqual(TEXT("Cancel closed menu"), Closes, 1);
	TestTrue(TEXT("Cancel restored original 10:00 time"), FMath::IsNearlyEqual(Weather->GetWeatherSnapshot().TimeOfDayHours, 10.0f, 0.1f));
	TestEqual(TEXT("Cancel restored Clear weather"), Weather->GetWeatherSnapshot().CurrentWeather, EHuntWeatherType::Clear);
	TestFalse(TEXT("Cancel cleared manual wind override"), Weather->HasWindOverride());
	TestFalse(TEXT("Cancel cleared manual visual overrides"), Weather->GetVisualOverrides().HasAnyOverride());

	// 2. Open Weather tab directly, change time/weather/fog, verify live state persists after editing.
	Menu = SNew(SHuntGraphicsMenu, *Settings)
		.WeatherSubsystem(Weather)
		.InitialTabIndex(1)
		.OnClose(FSimpleDelegate::CreateLambda([&Closes] { ++Closes; }));
	Menu->SlatePrepass(1.0f);
	TestTrue(TEXT("Click Golden hour preset"), ClickGraphicsButton(*Menu, TEXT("TimePreset.Golden")));
	TestTrue(TEXT("Select Overcast preset"), ClickGraphicsButton(*Menu, TEXT("WeatherPreset.2")));
	TestTrue(TEXT("Disable dynamic weather"), ClickGraphicsButton(*Menu, TEXT("DynamicWeatherOff")));
	TestTrue(TEXT("Step Cloud slider"), StepSliderRight(*Menu, TEXT("SliderCloudCoverage"), 5));
	TestTrue(TEXT("Golden hour applied live"), FMath::IsNearlyEqual(Weather->GetWeatherSnapshot().TimeOfDayHours, 17.25f, 0.1f));
	TestEqual(TEXT("Overcast applied live"), Weather->GetWeatherSnapshot().CurrentWeather, EHuntWeatherType::Overcast);
	TestFalse(TEXT("Dynamic weather disabled live"), Weather->IsDynamicWeatherEnabled());
	TestTrue(TEXT("Cloud override active"), Weather->GetVisualOverrides().bOverrideCloudCoverage);
	return true;
}

#endif
