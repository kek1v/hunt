// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "Core/HuntGameUserSettings.h"
#include "Scalability.h"
#include "Styling/SlateTypes.h"
#include "UObject/WeakObjectPtr.h"
#include "UObject/WeakObjectPtrTemplates.h"
#include "Weather/HuntWeatherTypes.h"
#include "Widgets/SCompoundWidget.h"

class SWidgetSwitcher;
class UGameUserSettings;
class UHuntWeatherSubsystem;

class SHuntGraphicsMenu final : public SCompoundWidget
{
public:
	static constexpr int32 WeatherTabIndex = 2;

	SLATE_BEGIN_ARGS(SHuntGraphicsMenu)
		: _WeatherSubsystem(nullptr)
		, _InitialTabIndex(0)
	{}
		SLATE_EVENT(FSimpleDelegate, OnClose)
		SLATE_ARGUMENT(UHuntWeatherSubsystem*, WeatherSubsystem)
		SLATE_ARGUMENT(int32, InitialTabIndex)
	SLATE_END_ARGS()

	void Construct(const FArguments& Args, const UGameUserSettings& Settings);
	virtual bool SupportsKeyboardFocus() const override { return true; }
	virtual FReply OnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override;

private:
	TSharedRef<SWidget> BuildDisplayAndUpscalingTab();
	TSharedRef<SWidget> BuildGraphicsAndControlsTab();
	TSharedRef<SWidget> BuildUpscalerOffPanel();
	TSharedRef<SWidget> BuildTSRPanel();
	TSharedRef<SWidget> BuildDLSSPanel();
	TSharedRef<SWidget> BuildFSRPanel();

	void RefreshSupportedResolutions();
	void StepResolution(int32 Delta);
	void SelectWindowMode(int32 WindowModeValue);
	FText GetCurrentResolutionText() const;
	FText GetDisplayHintText() const;
	FText GetUpscalerStatusText() const;
	FLinearColor GetUpscalerStatusColor() const;
	FText GetInternalResolutionText() const;
	FText GetDLSSVersionDescriptionText() const;
	FText GetFSRVersionDescriptionText() const;

	TSharedRef<SWidget> BuildWeatherTab();

	void SyncWeatherSlidersFromSubsystem();
	void ApplyWeatherPreview();
	void RestoreInitialWeatherState();

	FReply Apply();
	FReply Cancel();

	FSimpleDelegate OnClose;
	TWeakObjectPtr<UHuntWeatherSubsystem> WeatherSubsystem;
	TSharedPtr<SWidgetSwitcher> TabSwitcher;
	TSharedPtr<SWidgetSwitcher> UpscalerPanelSwitcher;
	int32 ActiveTab = 0;

	// Display state
	int32 PendingWindowMode = static_cast<int32>(EWindowMode::WindowedFullscreen);
	FIntPoint PendingResolution = FIntPoint(1920, 1080);
	FIntPoint DesktopResolution = FIntPoint(1920, 1080);
	TArray<FIntPoint> AvailableResolutions;

	// Upscaling state
	int32 PendingUpscaler = static_cast<int32>(EHuntUpscalerMethod::DLSS);
	int32 PendingDLSSQuality = static_cast<int32>(EHuntDLSSQualityMode::Quality);
	int32 PendingDLSSVersion = static_cast<int32>(EHuntDLSSVersion::DLSS4_PresetK);
	float PendingDLSSSharpness = UHuntGameUserSettings::DefaultDLSSSharpness;
	int32 PendingDLSSAutoExposure = 1;
	int32 PendingDLSSRayReconstruction = 0;
	int32 PendingDLSSRRVersion = static_cast<int32>(EHuntDLSSRRVersion::Auto);

	int32 PendingFSRVersion = static_cast<int32>(EHuntFSRVersion::Auto);
	int32 PendingFSRQuality = static_cast<int32>(EHuntFSRQualityMode::Quality);
	float PendingFSRSharpness = UHuntGameUserSettings::DefaultFSRSharpness;
	int32 PendingFSRFrameGeneration = 0;
	int32 PendingFSRAutoExposure = 1;

	int32 PendingTSRQuality = static_cast<int32>(EHuntTSRQualityMode::Quality);
	float PendingTSRScreenPercentage = UHuntGameUserSettings::DefaultTSRScreenPercentage;

	// Cached runtime capability flags
	bool bDLSSPluginInstalled = false;
	bool bDLSSSupported = false;
	bool bDLSSRRSupported = false;
	FString DLSSPluginVersion;
	bool bFSRPluginAvailable = false;
	bool bFSRFrameGenAvailable = false;
	FString FSRPluginVersion;

	// Graphics scalability & controls state
	Scalability::FQualityLevels PendingQuality;
	int32 PendingGrassDistance = UHuntGameUserSettings::DefaultGrassDistanceQuality;
	int32 PendingLimit = 0;
	int32 PendingVSync = 0;
	float PendingMouseSensitivity = UHuntGameUserSettings::DefaultMouseSensitivity;
	float PendingAimMouseSensitivity = UHuntGameUserSettings::DefaultMouseSensitivity;
	bool bMaxFPS = false;

	bool bHasInitialWeather = false;
	FHuntWeatherSaveState InitialWeatherState;
	float InitialTimeScale = 12.0f;
	bool bInitialWindOverride = false;
	float InitialWindSpeedMps = 0.0f;
	float InitialWindAzimuthDeg = 120.0f;
	FHuntWeatherVisualOverrides InitialVisualOverrides;

	float PendingTimeHours = 9.5f;
	float PendingTimeScale = 12.0f;
	bool bPendingTimeProgression = true;
	int32 PendingWeatherIndex = 1;
	bool bPendingDynamicWeather = true;
	FHuntWeatherVisualOverrides PendingVisualOverrides;
	float PendingCloudCoverage = 0.44f;
	float PendingFogSlider = 0.25f;
	float PendingRainIntensity = 0.0f;
	float PendingSnowIntensity = 0.0f;
	bool bPendingWindOverride = false;
	float PendingWindSpeedMps = 3.6f;
	float PendingWindAzimuthDeg = 120.0f;

	FButtonStyle ButtonStyle;
	FSliderStyle SliderStyle;
};
