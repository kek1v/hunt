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

	struct FHuntSettingsSnapshot
	{
		FIntPoint Resolution = FIntPoint(1920, 1080);
		EWindowMode::Type WindowMode = EWindowMode::WindowedFullscreen;
		float FrameRateLimit = 0.0f;
		bool bVSync = false;
		int32 GrassDistanceQuality = UHuntGameUserSettings::DefaultGrassDistanceQuality;
		float HipSens = UHuntGameUserSettings::DefaultMouseSensitivity;
		float AimSens = UHuntGameUserSettings::DefaultMouseSensitivity;

		EHuntUpscalerMethod UpscalerMethod = EHuntUpscalerMethod::DLSS;
		EHuntDLSSQualityMode DLSSQuality = EHuntDLSSQualityMode::Quality;
		EHuntDLSSVersion DLSSVersion = EHuntDLSSVersion::DLSS4_PresetK;
		float DLSSSharpness = UHuntGameUserSettings::DefaultDLSSSharpness;
		bool bDLSSAutoExposure = true;
		bool bDLSSRR = false;
		EHuntDLSSRRVersion DLSSRRVersion = EHuntDLSSRRVersion::Auto;

		EHuntFSRVersion FSRVersion = EHuntFSRVersion::Auto;
		EHuntFSRQualityMode FSRQuality = EHuntFSRQualityMode::Quality;
		float FSRSharpness = UHuntGameUserSettings::DefaultFSRSharpness;
		bool bFSRFrameGen = false;
		bool bFSRAutoExposure = true;

		EHuntTSRQualityMode TSRQuality = EHuntTSRQualityMode::Quality;
		float TSRScreenPercentage = UHuntGameUserSettings::DefaultTSRScreenPercentage;

		static FHuntSettingsSnapshot Capture(const UHuntGameUserSettings& Settings)
		{
			FHuntSettingsSnapshot Snap;
			Snap.Resolution = Settings.GetScreenResolution();
			Snap.WindowMode = Settings.GetFullscreenMode();
			Snap.FrameRateLimit = Settings.GetFrameRateLimit();
			Snap.bVSync = Settings.IsVSyncEnabled();
			Snap.GrassDistanceQuality = Settings.GetGrassDistanceQuality();
			Snap.HipSens = Settings.GetMouseSensitivity();
			Snap.AimSens = Settings.GetAimMouseSensitivity();

			Snap.UpscalerMethod = Settings.GetUpscalerMethod();
			Snap.DLSSQuality = Settings.GetDLSSQualityMode();
			Snap.DLSSVersion = Settings.GetDLSSVersion();
			Snap.DLSSSharpness = Settings.GetDLSSSharpness();
			Snap.bDLSSAutoExposure = Settings.IsDLSSAutoExposureEnabled();
			Snap.bDLSSRR = Settings.IsDLSSRayReconstructionEnabled();
			Snap.DLSSRRVersion = Settings.GetDLSSRRVersion();

			Snap.FSRVersion = Settings.GetFSRVersion();
			Snap.FSRQuality = Settings.GetFSRQualityMode();
			Snap.FSRSharpness = Settings.GetFSRSharpness();
			Snap.bFSRFrameGen = Settings.IsFSRFrameGenerationEnabled();
			Snap.bFSRAutoExposure = Settings.IsFSRAutoExposureEnabled();

			Snap.TSRQuality = Settings.GetTSRQualityMode();
			Snap.TSRScreenPercentage = Settings.GetTSRScreenPercentage();
			return Snap;
		}

		void Restore(UHuntGameUserSettings& Settings, bool bSave) const
		{
			Settings.SetFullscreenMode(WindowMode);
			Settings.SetScreenResolution(Resolution);
			Settings.SetFrameRateLimit(FrameRateLimit);
			Settings.SetVSyncEnabled(bVSync);
			Settings.SetGrassDistanceQuality(GrassDistanceQuality);
			Settings.SetMouseSensitivity(HipSens);
			Settings.SetAimMouseSensitivity(AimSens);

			Settings.SetUpscalerMethod(UpscalerMethod);
			Settings.SetDLSSQualityMode(DLSSQuality);
			Settings.SetDLSSVersion(DLSSVersion);
			Settings.SetDLSSSharpness(DLSSSharpness);
			Settings.SetDLSSAutoExposureEnabled(bDLSSAutoExposure);
			Settings.SetDLSSRayReconstructionEnabled(bDLSSRR);
			Settings.SetDLSSRRVersion(DLSSRRVersion);

			Settings.SetFSRVersion(FSRVersion);
			Settings.SetFSRQualityMode(FSRQuality);
			Settings.SetFSRSharpness(FSRSharpness);
			Settings.SetFSRFrameGenerationEnabled(bFSRFrameGen);
			Settings.SetFSRAutoExposureEnabled(bFSRAutoExposure);

			Settings.SetTSRQualityMode(TSRQuality);
			Settings.SetTSRScreenPercentage(TSRScreenPercentage);

			Settings.ApplyNonResolutionSettings();
			if (bSave)
			{
				Settings.SaveSettings();
			}
		}
	};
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

	const FHuntSettingsSnapshot Original = FHuntSettingsSnapshot::Capture(*Settings);
	const bool bMaxFPS = FParse::Param(FCommandLine::Get(), TEXT("HuntMaxFPS"));

	const EWindowMode::Type TargetWindowMode = (Original.WindowMode == EWindowMode::Windowed)
		? EWindowMode::Fullscreen
		: EWindowMode::Windowed;
	const FName WindowModeTag(*FString::Printf(TEXT("WindowMode.%d"), static_cast<int32>(TargetWindowMode)));
	const FIntPoint TargetResolution = (Original.Resolution == FIntPoint(1280, 720))
		? FIntPoint(1600, 900)
		: FIntPoint(1280, 720);
	const FName ResolutionTag(*FString::Printf(TEXT("Resolution.%dx%d"), TargetResolution.X, TargetResolution.Y));

	const bool bUse60 = Original.FrameRateLimit != 60.f;
	const FName Choice = bUse60 ? TEXT("FrameLimit.60") : TEXT("FrameLimit.90");
	const int32 TargetGrassQuality = (Original.GrassDistanceQuality != 4) ? 4 : 2;
	const FName GrassTag(*FString::Printf(TEXT("GrassDistance.%d"), TargetGrassQuality));
	const float ExpectedGrassScale = UHuntGameUserSettings::GetGrassCullDistanceScaleForQuality(TargetGrassQuality);
	const bool bIncHip = Original.HipSens < UHuntGameUserSettings::MaxMouseSensitivity - 0.01f;
	const bool bDecAim = Original.AimSens > UHuntGameUserSettings::MinMouseSensitivity + 0.01f;
	const FName HipTag = bIncHip ? TEXT("MouseSens.Inc") : TEXT("MouseSens.Dec");
	const FName AimTag = bDecAim ? TEXT("AimMouseSens.Dec") : TEXT("AimMouseSens.Inc");
	const float ExpectedHipSens = UHuntGameUserSettings::ClampMouseSensitivity(
		Original.HipSens + (bIncHip ? UHuntGameUserSettings::MouseSensitivityStep : -UHuntGameUserSettings::MouseSensitivityStep));
	const float ExpectedAimSens = UHuntGameUserSettings::ClampMouseSensitivity(
		Original.AimSens + (bDecAim ? -UHuntGameUserSettings::MouseSensitivityStep : UHuntGameUserSettings::MouseSensitivityStep));

	int32 Closes = 0;
	auto CreateMenu = [&]()
	{
		return SNew(SHuntGraphicsMenu, *Settings).OnClose(FSimpleDelegate::CreateLambda([&Closes] { ++Closes; }));
	};

	// 1. Modify Display, DLSS, Graphics, and Controls across both tabs, then Cancel and confirm nothing persisted.
	TSharedRef<SHuntGraphicsMenu> Menu = CreateMenu();
	Menu->SlatePrepass(1.0f);
	TestTrue(TEXT("Select window mode before cancel"), ClickGraphicsButton(*Menu, WindowModeTag));
	TestTrue(TEXT("Step resolution before cancel"), ClickGraphicsButton(*Menu, TEXT("Resolution.Prev")));
	TestEqual(TEXT("Frame limit respects launch mode"), ClickGraphicsButton(*Menu, Choice), !bMaxFPS);
	if (!bMaxFPS)
	{
		TestTrue(TEXT("Select DLSS upscaler before cancel"), ClickGraphicsButton(*Menu, TEXT("Upscaler.2")));
		Menu->SlatePrepass(1.0f);
		TestTrue(TEXT("Select DLSS 4.5 Preset L before cancel"), ClickGraphicsButton(*Menu, TEXT("DLSSVersion.5")));
		TestTrue(TEXT("Select DLSS Balanced before cancel"), ClickGraphicsButton(*Menu, TEXT("DLSSQuality.3")));
	}

	TestTrue(TEXT("Switch to Graphics tab before cancel"), ClickGraphicsButton(*Menu, TEXT("TabGraphics")));
	Menu->SlatePrepass(1.0f);
	TestTrue(TEXT("Select grass distance before cancel"), ClickGraphicsButton(*Menu, GrassTag));
	TestTrue(TEXT("Adjust hip sensitivity before cancel"), ClickGraphicsButton(*Menu, HipTag));
	TestTrue(TEXT("Adjust aim sensitivity before cancel"), ClickGraphicsButton(*Menu, AimTag));
	TestTrue(TEXT("Cancel"), ClickGraphicsButton(*Menu, TEXT("CancelGraphics")));

	TestEqual(TEXT("Cancel preserves window mode"), Settings->GetFullscreenMode(), Original.WindowMode);
	TestEqual(TEXT("Cancel preserves resolution"), Settings->GetScreenResolution(), Original.Resolution);
	TestEqual(TEXT("Cancel preserves frame limit"), Settings->GetFrameRateLimit(), Original.FrameRateLimit);
	TestEqual(TEXT("Cancel preserves upscaler method"), Settings->GetUpscalerMethod(), Original.UpscalerMethod);
	TestEqual(TEXT("Cancel preserves DLSS version"), Settings->GetDLSSVersion(), Original.DLSSVersion);
	TestEqual(TEXT("Cancel preserves grass distance"), Settings->GetGrassDistanceQuality(), Original.GrassDistanceQuality);
	TestEqual(TEXT("Cancel preserves hip sensitivity"), Settings->GetMouseSensitivity(), Original.HipSens, 0.001f);
	TestEqual(TEXT("Cancel preserves aim sensitivity"), Settings->GetAimMouseSensitivity(), Original.AimSens, 0.001f);
	TestEqual(TEXT("Cancel closes once"), Closes, 1);

	// 2. Verify blended look sensitivity lookup on controller CDO across hip -> midpoint -> ADS.
	const AHuntPlayerController* ControllerCDO = GetDefault<AHuntPlayerController>();
	if (TestNotNull(TEXT("HuntPlayerController CDO"), ControllerCDO))
	{
		ON_SCOPE_EXIT
		{
			Settings->SetMouseSensitivity(Original.HipSens);
			Settings->SetAimMouseSensitivity(Original.AimSens);
		};
		Settings->SetMouseSensitivity(1.60f);
		Settings->SetAimMouseSensitivity(0.60f);
		TestEqual(TEXT("Hip sensitivity at aim=0"), ControllerCDO->GetEffectiveLookSensitivity(0.0f), 1.60f, 0.001f);
		TestEqual(TEXT("Blended sensitivity at aim=0.5"), ControllerCDO->GetEffectiveLookSensitivity(0.5f), 1.10f, 0.001f);
		TestEqual(TEXT("ADS sensitivity at aim=1"), ControllerCDO->GetEffectiveLookSensitivity(1.0f), 0.60f, 0.001f);
	}

	// 3. Exercise persistence and live CVar overrides only in an isolated game session.
	FString UserDir;
	if (!FParse::Value(FCommandLine::Get(), TEXT("UserDir="), UserDir) || UserDir.IsEmpty() || bMaxFPS)
	{
		AddInfo(TEXT("Run with -game -UserDir=<temporary directory> without Max FPS to exercise Apply."));
		return true;
	}
	ON_SCOPE_EXIT
	{
		Original.Restore(*Settings, true);
	};

	Menu = CreateMenu();
	Menu->SlatePrepass(1.0f);
	TestTrue(TEXT("Select target window mode"), ClickGraphicsButton(*Menu, WindowModeTag));
	const bool bClickedQuickRes = ClickGraphicsButton(*Menu, ResolutionTag);
	if (!bClickedQuickRes)
	{
		TestTrue(TEXT("Fallback resolution step"), ClickGraphicsButton(*Menu, TEXT("Resolution.Next")));
	}
	TestTrue(TEXT("Select frame limit again"), ClickGraphicsButton(*Menu, Choice));
	TestTrue(TEXT("Select DLSS upscaler"), ClickGraphicsButton(*Menu, TEXT("Upscaler.2")));
	Menu->SlatePrepass(1.0f);
	TestTrue(TEXT("Select DLSS 4.5 Preset L"), ClickGraphicsButton(*Menu, TEXT("DLSSVersion.5")));
	TestTrue(TEXT("Select DLSS Balanced"), ClickGraphicsButton(*Menu, TEXT("DLSSQuality.3")));
	TestTrue(TEXT("Increase DLSS sharpness"), ClickGraphicsButton(*Menu, TEXT("DLSSSharpness.Inc")));
	TestTrue(TEXT("Disable DLSS auto exposure"), ClickGraphicsButton(*Menu, TEXT("DLSSAutoExposure.0")));
	TestTrue(TEXT("Enable DLSS RR"), ClickGraphicsButton(*Menu, TEXT("DLSSRR.1")));
	TestTrue(TEXT("Select DLSS-RR Preset F"), ClickGraphicsButton(*Menu, TEXT("DLSSRRVersion.3")));

	TestTrue(TEXT("Switch to Graphics tab"), ClickGraphicsButton(*Menu, TEXT("TabGraphics")));
	Menu->SlatePrepass(1.0f);
	TestTrue(TEXT("Select grass distance"), ClickGraphicsButton(*Menu, GrassTag));
	TestTrue(TEXT("Adjust hip sensitivity"), ClickGraphicsButton(*Menu, HipTag));
	TestTrue(TEXT("Adjust aim sensitivity"), ClickGraphicsButton(*Menu, AimTag));
	TestTrue(TEXT("Apply"), ClickGraphicsButton(*Menu, TEXT("ApplyGraphics")));
	TestEqual(TEXT("Apply closes once"), Closes, 2);

	const FIntPoint AppliedResolution = Settings->GetScreenResolution();
	TestEqual(TEXT("Window mode applied"), Settings->GetFullscreenMode(), TargetWindowMode);
	if (bClickedQuickRes)
	{
		TestEqual(TEXT("Resolution applied"), AppliedResolution, TargetResolution);
	}
	else
	{
		TestTrue(TEXT("Resolution valid after step"), AppliedResolution.X >= 1280 && AppliedResolution.Y >= 720);
	}
	TestEqual(TEXT("Frame limit applied"), Settings->GetFrameRateLimit(), bUse60 ? 60.f : 90.f);
	TestEqual(TEXT("Upscaler set to DLSS"), Settings->GetUpscalerMethod(), EHuntUpscalerMethod::DLSS);
	TestEqual(TEXT("DLSS version set to 4.5 Preset L"), Settings->GetDLSSVersion(), EHuntDLSSVersion::DLSS45_PresetL);
	TestEqual(TEXT("DLSS quality set to Balanced"), Settings->GetDLSSQualityMode(), EHuntDLSSQualityMode::Balanced);
	TestFalse(TEXT("DLSS auto exposure disabled"), Settings->IsDLSSAutoExposureEnabled());
	TestTrue(TEXT("DLSS RR enabled"), Settings->IsDLSSRayReconstructionEnabled());
	TestEqual(TEXT("DLSS RR version set to Preset F"), Settings->GetDLSSRRVersion(), EHuntDLSSRRVersion::PresetF);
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
	if (IConsoleVariable* DLSSPresetCVar = IConsoleManager::Get().FindConsoleVariable(TEXT("r.NGX.DLSS.Preset")))
	{
		TestEqual(TEXT("DLSS Preset CVar set to Preset L (12)"), DLSSPresetCVar->GetInt(), 12);
	}
	if (IConsoleVariable* DLSSAutoExpCVar = IConsoleManager::Get().FindConsoleVariable(TEXT("r.NGX.DLSS.AutoExposure")))
	{
		TestEqual(TEXT("DLSS AutoExposure CVar updated"), DLSSAutoExpCVar->GetInt(), 0);
	}
	if (IConsoleVariable* DLSSRRPresetCVar = IConsoleManager::Get().FindConsoleVariable(TEXT("r.NGX.DLSSRR.Preset")))
	{
		TestEqual(TEXT("DLSS-RR Preset CVar set to Preset F (6)"), DLSSRRPresetCVar->GetInt(), 6);
	}
	TestEqual(TEXT("Hip sensitivity applied"), Settings->GetMouseSensitivity(), ExpectedHipSens, 0.001f);
	TestEqual(TEXT("Aim sensitivity applied"), Settings->GetAimMouseSensitivity(), ExpectedAimSens, 0.001f);

	// Reload from disk and verify every setting survived persistence.
	Original.Restore(*Settings, false);
	Settings->LoadSettings(true);
	TestEqual(TEXT("Window mode survives reload"), Settings->GetFullscreenMode(), TargetWindowMode);
	TestEqual(TEXT("Resolution survives reload"), Settings->GetScreenResolution(), AppliedResolution);
	TestEqual(TEXT("Frame limit survives reload"), Settings->GetFrameRateLimit(), bUse60 ? 60.f : 90.f);
	TestEqual(TEXT("Upscaler survives reload"), Settings->GetUpscalerMethod(), EHuntUpscalerMethod::DLSS);
	TestEqual(TEXT("DLSS version survives reload"), Settings->GetDLSSVersion(), EHuntDLSSVersion::DLSS45_PresetL);
	TestEqual(TEXT("DLSS quality survives reload"), Settings->GetDLSSQualityMode(), EHuntDLSSQualityMode::Balanced);
	TestFalse(TEXT("DLSS auto exposure survives reload"), Settings->IsDLSSAutoExposureEnabled());
	TestTrue(TEXT("DLSS RR survives reload"), Settings->IsDLSSRayReconstructionEnabled());
	TestEqual(TEXT("DLSS RR version survives reload"), Settings->GetDLSSRRVersion(), EHuntDLSSRRVersion::PresetF);
	TestEqual(TEXT("Grass distance survives reload"), Settings->GetGrassDistanceQuality(), TargetGrassQuality);
	TestEqual(TEXT("Hip sensitivity survives reload"), Settings->GetMouseSensitivity(), ExpectedHipSens, 0.001f);
	TestEqual(TEXT("Aim sensitivity survives reload"), Settings->GetAimMouseSensitivity(), ExpectedAimSens, 0.001f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHuntUpscalerVersionsTest, "Hunt.UI.Graphics.UpscalersAndVersions",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FHuntUpscalerVersionsTest::RunTest(const FString& Parameters)
{
	UHuntGameUserSettings* Settings = UHuntGameUserSettings::GetHuntGameUserSettings();
	if (!TestNotNull(TEXT("Hunt game user settings"), Settings))
	{
		return false;
	}

	const bool bMaxFPS = FParse::Param(FCommandLine::Get(), TEXT("HuntMaxFPS"));
	if (bMaxFPS)
	{
		AddInfo(TEXT("Skipped upscaler CVar test in HuntMaxFPS mode."));
		return true;
	}

	// Verify static preset mappings for every DLSS / DLSS-RR generation.
	TestEqual(TEXT("DLSS Auto -> 0"), UHuntGameUserSettings::GetNGXDLSSPresetCVarValue(EHuntDLSSVersion::Auto), 0);
	TestEqual(TEXT("DLSS 3.x E -> 5"), UHuntGameUserSettings::GetNGXDLSSPresetCVarValue(EHuntDLSSVersion::DLSS3_PresetE), 5);
	TestEqual(TEXT("DLSS 3.x F -> 6"), UHuntGameUserSettings::GetNGXDLSSPresetCVarValue(EHuntDLSSVersion::DLSS3_PresetF), 6);
	TestEqual(TEXT("DLSS 4.0 J -> 10"), UHuntGameUserSettings::GetNGXDLSSPresetCVarValue(EHuntDLSSVersion::DLSS4_PresetJ), 10);
	TestEqual(TEXT("DLSS 4.0 K -> 11"), UHuntGameUserSettings::GetNGXDLSSPresetCVarValue(EHuntDLSSVersion::DLSS4_PresetK), 11);
	TestEqual(TEXT("DLSS 4.5 L -> 12"), UHuntGameUserSettings::GetNGXDLSSPresetCVarValue(EHuntDLSSVersion::DLSS45_PresetL), 12);
	TestEqual(TEXT("DLSS 4.5 M -> 13"), UHuntGameUserSettings::GetNGXDLSSPresetCVarValue(EHuntDLSSVersion::DLSS45_PresetM), 13);
	TestEqual(TEXT("DLSS-RR Auto -> 0"), UHuntGameUserSettings::GetNGXDLSSRRPresetCVarValue(EHuntDLSSRRVersion::Auto), 0);
	TestEqual(TEXT("DLSS-RR D -> 4"), UHuntGameUserSettings::GetNGXDLSSRRPresetCVarValue(EHuntDLSSRRVersion::PresetD), 4);
	TestEqual(TEXT("DLSS-RR E -> 5"), UHuntGameUserSettings::GetNGXDLSSRRPresetCVarValue(EHuntDLSSRRVersion::PresetE), 5);
	TestEqual(TEXT("DLSS-RR F -> 6"), UHuntGameUserSettings::GetNGXDLSSRRPresetCVarValue(EHuntDLSSRRVersion::PresetF), 6);

	const FHuntSettingsSnapshot Original = FHuntSettingsSnapshot::Capture(*Settings);
	FString UserDir;
	const bool bIsolatedSession = FParse::Value(FCommandLine::Get(), TEXT("UserDir="), UserDir) && !UserDir.IsEmpty();
	ON_SCOPE_EXIT
	{
		Original.Restore(*Settings, bIsolatedSession);
	};

	IConsoleVariable* AACVar = IConsoleManager::Get().FindConsoleVariable(TEXT("r.AntiAliasingMethod"));
	IConsoleVariable* TAAUpscalerCVar = IConsoleManager::Get().FindConsoleVariable(TEXT("r.TemporalAA.Upscaler"));
	IConsoleVariable* ScreenPctCVar = IConsoleManager::Get().FindConsoleVariable(TEXT("r.ScreenPercentage"));
	IConsoleVariable* SharpenCVar = IConsoleManager::Get().FindConsoleVariable(TEXT("r.Tonemapper.Sharpen"));
	IConsoleVariable* DLSSEnableCVar = IConsoleManager::Get().FindConsoleVariable(TEXT("r.NGX.DLSS.Enable"));

	// 1. Off (Native TAA)
	Settings->SetUpscalerMethod(EHuntUpscalerMethod::Off);
	Settings->ApplyUpscalingSettings();
	if (AACVar) TestEqual(TEXT("Off sets TAA"), AACVar->GetInt(), 2);
	if (TAAUpscalerCVar) TestEqual(TEXT("Off disables temporal upscaler"), TAAUpscalerCVar->GetInt(), 0);
	if (ScreenPctCVar) TestEqual(TEXT("Off sets native 100%"), ScreenPctCVar->GetFloat(), 100.0f, 0.05f);
	if (DLSSEnableCVar) TestEqual(TEXT("Off disables DLSS"), DLSSEnableCVar->GetInt(), 0);

	// 2. Unreal TSR (Custom 75%)
	Settings->SetUpscalerMethod(EHuntUpscalerMethod::TSR);
	Settings->SetTSRQualityMode(EHuntTSRQualityMode::Custom);
	Settings->SetTSRScreenPercentage(75.0f);
	Settings->ApplyUpscalingSettings();
	if (AACVar) TestEqual(TEXT("TSR sets AA method 4"), AACVar->GetInt(), 4);
	if (TAAUpscalerCVar) TestEqual(TEXT("TSR enables temporal upscaler"), TAAUpscalerCVar->GetInt(), 1);
	if (ScreenPctCVar) TestEqual(TEXT("TSR custom scale 75%"), ScreenPctCVar->GetFloat(), 75.0f, 0.05f);
	if (DLSSEnableCVar) TestEqual(TEXT("TSR disables DLSS"), DLSSEnableCVar->GetInt(), 0);

	// 3. AMD FSR via UI (and fallback behavior when no FSR plugin is installed)
	if (bIsolatedSession)
	{
		TSharedRef<SHuntGraphicsMenu> Menu = SNew(SHuntGraphicsMenu, *Settings);
		Menu->SlatePrepass(1.0f);
		TestTrue(TEXT("Select FSR upscaler in UI"), ClickGraphicsButton(*Menu, TEXT("Upscaler.3")));
		Menu->SlatePrepass(1.0f);
		TestTrue(TEXT("Select FSR 4 version in UI"), ClickGraphicsButton(*Menu, TEXT("FSRVersion.3")));
		TestTrue(TEXT("Select FSR Balanced in UI"), ClickGraphicsButton(*Menu, TEXT("FSRQuality.2")));
		TestTrue(TEXT("Increase FSR sharpness in UI"), ClickGraphicsButton(*Menu, TEXT("FSRSharpness.Inc")));
		TestTrue(TEXT("Enable FSR Frame Generation in UI"), ClickGraphicsButton(*Menu, TEXT("FSRFrameGen.1")));
		TestTrue(TEXT("Disable FSR Auto Exposure in UI"), ClickGraphicsButton(*Menu, TEXT("FSRAutoExposure.0")));
		TestTrue(TEXT("Apply FSR settings from UI"), ClickGraphicsButton(*Menu, TEXT("ApplyGraphics")));

		TestEqual(TEXT("FSR upscaler persisted"), Settings->GetUpscalerMethod(), EHuntUpscalerMethod::FSR);
		TestEqual(TEXT("FSR version persisted as FSR4"), Settings->GetFSRVersion(), EHuntFSRVersion::FSR4);
		TestEqual(TEXT("FSR quality persisted as Balanced"), Settings->GetFSRQualityMode(), EHuntFSRQualityMode::Balanced);
		TestTrue(TEXT("FSR FrameGen persisted"), Settings->IsFSRFrameGenerationEnabled());
		TestFalse(TEXT("FSR AutoExposure persisted false"), Settings->IsFSRAutoExposureEnabled());
		if (DLSSEnableCVar) TestEqual(TEXT("FSR disables DLSS"), DLSSEnableCVar->GetInt(), 0);
		if (!UHuntGameUserSettings::IsFSRPluginAvailable())
		{
			if (AACVar) TestEqual(TEXT("FSR fallback uses TSR AA"), AACVar->GetInt(), 4);
			if (ScreenPctCVar)
			{
				TestEqual(
					TEXT("FSR fallback uses FSR Balanced scale"),
					ScreenPctCVar->GetFloat(),
					UHuntGameUserSettings::GetFSRScreenPercentageForQuality(EHuntFSRQualityMode::Balanced),
					0.05f);
			}
			if (SharpenCVar)
			{
				TestEqual(TEXT("FSR fallback routes sharpness to tonemapper"), SharpenCVar->GetFloat(), Settings->GetFSRSharpness(), 0.01f);
			}
		}

		// Reload from disk to prove FSR config survives restart.
		Original.Restore(*Settings, false);
		Settings->LoadSettings(true);
		TestEqual(TEXT("FSR upscaler survives reload"), Settings->GetUpscalerMethod(), EHuntUpscalerMethod::FSR);
		TestEqual(TEXT("FSR 4 version survives reload"), Settings->GetFSRVersion(), EHuntFSRVersion::FSR4);
		TestEqual(TEXT("FSR Balanced survives reload"), Settings->GetFSRQualityMode(), EHuntFSRQualityMode::Balanced);
		TestTrue(TEXT("FSR FrameGen survives reload"), Settings->IsFSRFrameGenerationEnabled());
		TestFalse(TEXT("FSR AutoExposure survives reload"), Settings->IsFSRAutoExposureEnabled());
	}

	// 4. Verify live AMD FidelityFX unified FSR 3/4 CVar integration using temporary mock CVars when no FSR plugin is installed.
	if (!UHuntGameUserSettings::IsFSRPluginAvailable())
	{
		IConsoleManager& Console = IConsoleManager::Get();
		IConsoleVariable* MockFSREnabled = Console.RegisterConsoleVariable(TEXT("r.FidelityFX.FSR.Enabled"), 0, TEXT("Test mock"));
		IConsoleVariable* MockFSRProvider = Console.RegisterConsoleVariable(TEXT("r.FidelityFX.FSR.RequestProvider"), 0, TEXT("Test mock"));
		IConsoleVariable* MockFSRQuality = Console.RegisterConsoleVariable(TEXT("r.FidelityFX.FSR.QualityMode"), 1, TEXT("Test mock"));
		IConsoleVariable* MockFSRSharpen = Console.RegisterConsoleVariable(TEXT("r.FidelityFX.FSR.Sharpen"), 0, TEXT("Test mock"));
		IConsoleVariable* MockFSRSharpness = Console.RegisterConsoleVariable(TEXT("r.FidelityFX.FSR.Sharpness"), 0.0f, TEXT("Test mock"));
		IConsoleVariable* MockFSRAutoExp = Console.RegisterConsoleVariable(TEXT("r.FidelityFX.FSR.AutoExposure"), 1, TEXT("Test mock"));
		IConsoleVariable* MockFIEnabled = Console.RegisterConsoleVariable(TEXT("r.FidelityFX.FI.Enabled"), 0, TEXT("Test mock"));
		ON_SCOPE_EXIT
		{
			Console.UnregisterConsoleObject(MockFIEnabled, false);
			Console.UnregisterConsoleObject(MockFSRAutoExp, false);
			Console.UnregisterConsoleObject(MockFSRSharpness, false);
			Console.UnregisterConsoleObject(MockFSRSharpen, false);
			Console.UnregisterConsoleObject(MockFSRQuality, false);
			Console.UnregisterConsoleObject(MockFSRProvider, false);
			Console.UnregisterConsoleObject(MockFSREnabled, false);
		};

		TestTrue(TEXT("Auto-detected FSR plugin CVars"), UHuntGameUserSettings::IsFSRPluginAvailable());
		TestTrue(TEXT("Auto-detected FSR 4 provider"), UHuntGameUserSettings::IsFSRVersionAvailable(EHuntFSRVersion::FSR4));
		TestTrue(TEXT("Auto-detected FSR 3 provider"), UHuntGameUserSettings::IsFSRVersionAvailable(EHuntFSRVersion::FSR3));
		TestTrue(TEXT("Auto-detected FSR FrameGen"), UHuntGameUserSettings::IsFSRFrameGenerationAvailable());

		Settings->SetUpscalerMethod(EHuntUpscalerMethod::FSR);
		Settings->SetFSRVersion(EHuntFSRVersion::FSR4);
		Settings->SetFSRQualityMode(EHuntFSRQualityMode::Performance);
		Settings->SetFSRSharpness(0.35f);
		Settings->SetFSRFrameGenerationEnabled(true);
		Settings->SetFSRAutoExposureEnabled(false);
		Settings->ApplyUpscalingSettings();

		TestEqual(TEXT("FSR Enabled CVar == 1"), MockFSREnabled->GetInt(), 1);
		TestEqual(TEXT("FSR RequestProvider == 4 (FSR 4)"), MockFSRProvider->GetInt(), 4);
		TestEqual(TEXT("FSR QualityMode == 3 (Performance)"), MockFSRQuality->GetInt(), 3);
		TestEqual(TEXT("FSR Sharpen == 1"), MockFSRSharpen->GetInt(), 1);
		TestEqual(TEXT("FSR Sharpness == 0.35"), MockFSRSharpness->GetFloat(), 0.35f, 0.005f);
		TestEqual(TEXT("FSR AutoExposure == 0"), MockFSRAutoExp->GetInt(), 0);
		TestEqual(TEXT("FSR FI Enabled == 1"), MockFIEnabled->GetInt(), 1);

		Settings->SetFSRVersion(EHuntFSRVersion::FSR3);
		Settings->ApplyUpscalingSettings();
		TestEqual(TEXT("FSR RequestProvider == 3 (FSR 3.1)"), MockFSRProvider->GetInt(), 3);

		Settings->SetUpscalerMethod(EHuntUpscalerMethod::Off);
		Settings->ApplyUpscalingSettings();
		TestEqual(TEXT("Switching to Off disables FSR"), MockFSREnabled->GetInt(), 0);
		TestEqual(TEXT("Switching to Off disables FSR FI"), MockFIEnabled->GetInt(), 0);
	}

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

	TestTrue(TEXT("Open Display while previewing weather"), ClickGraphicsButton(*Menu, TEXT("TabDisplay")));
	TestTrue(TEXT("Open Graphics while previewing weather"), ClickGraphicsButton(*Menu, TEXT("TabGraphics")));
	TestTrue(TEXT("Preview survives tab switches"), FMath::IsNearlyEqual(Weather->GetWeatherSnapshot().TimeOfDayHours, 23.0f, 0.1f));
	TestTrue(TEXT("Cancel weather edits"), ClickGraphicsButton(*Menu, TEXT("CancelGraphics")));
	TestEqual(TEXT("Cancel closed menu"), Closes, 1);
	TestTrue(TEXT("Cancel restored original 10:00 time"), FMath::IsNearlyEqual(Weather->GetWeatherSnapshot().TimeOfDayHours, 10.0f, 0.1f));
	TestEqual(TEXT("Cancel restored Clear weather"), Weather->GetWeatherSnapshot().CurrentWeather, EHuntWeatherType::Clear);
	TestFalse(TEXT("Cancel cleared manual wind override"), Weather->HasWindOverride());
	TestFalse(TEXT("Cancel cleared manual visual overrides"), Weather->GetVisualOverrides().HasAnyOverride());

	// 2. Open Weather tab directly, change time/weather/fog, verify live state persists after editing.
	Menu = SNew(SHuntGraphicsMenu, *Settings)
		.WeatherSubsystem(Weather)
		.InitialTabIndex(SHuntGraphicsMenu::WeatherTabIndex)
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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHuntGrassDistanceSinkSyncTest, "Hunt.UI.Graphics.GrassDistanceSinkSync",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FHuntGrassDistanceSinkSyncTest::RunTest(const FString& Parameters)
{
	UHuntGameUserSettings* Settings = UHuntGameUserSettings::GetHuntGameUserSettings();
	if (!TestNotNull(TEXT("Hunt game user settings"), Settings))
	{
		return false;
	}
	IConsoleVariable* GrassCullCVar = IConsoleManager::Get().FindConsoleVariable(TEXT("grass.CullDistanceScale"));
	IConsoleVariable* GrassEnableCVar = IConsoleManager::Get().FindConsoleVariable(TEXT("grass.Enable"));
	if (!TestNotNull(TEXT("grass.CullDistanceScale CVar"), GrassCullCVar)
		|| !TestNotNull(TEXT("grass.Enable CVar"), GrassEnableCVar))
	{
		return false;
	}

	const FHuntSettingsSnapshot Original = FHuntSettingsSnapshot::Capture(*Settings);
	const int32 OriginalGrassEnable = GrassEnableCVar->GetInt();
	const EConsoleVariableFlags OriginalGrassEnableSetBy =
		static_cast<EConsoleVariableFlags>(GrassEnableCVar->GetFlags() & ECVF_SetByMask);

	ON_SCOPE_EXIT
	{
		Original.Restore(*Settings, false);
	};

	// Exercise every GrassDistanceQuality tier (0..4, including 4 = 3.25x which previously triggered
	// a Frame-0 zero-camera bForceSync OOM) and confirm grass.Enable value & priority remain intact.
	for (int32 Quality = UHuntGameUserSettings::MinGrassDistanceQuality;
		Quality <= UHuntGameUserSettings::MaxGrassDistanceQuality;
		++Quality)
	{
		Settings->SetGrassDistanceQuality(Quality);
		Settings->ApplyNonResolutionSettings();

		const float ExpectedScale = UHuntGameUserSettings::GetGrassCullDistanceScaleForQuality(Quality);
		TestEqual(
			FString::Printf(TEXT("grass.CullDistanceScale matches tier %d"), Quality),
			GrassCullCVar->GetFloat(),
			ExpectedScale,
			0.001f);
		TestEqual(
			FString::Printf(TEXT("grass.Enable value preserved after tier %d"), Quality),
			GrassEnableCVar->GetInt(),
			OriginalGrassEnable);
		TestEqual(
			FString::Printf(TEXT("grass.Enable SetBy priority preserved after tier %d"), Quality),
			static_cast<uint32>(GrassEnableCVar->GetFlags() & ECVF_SetByMask),
			static_cast<uint32>(OriginalGrassEnableSetBy));

		// Subsequent engine-level sink flush must be a clean no-op with no stale grass scale delta.
		IConsoleManager::Get().CallAllConsoleVariableSinks();
		TestEqual(
			FString::Printf(TEXT("grass.CullDistanceScale remains %.2f after sink flush"), ExpectedScale),
			GrassCullCVar->GetFloat(),
			ExpectedScale,
			0.001f);
	}

	return true;
}

#endif
