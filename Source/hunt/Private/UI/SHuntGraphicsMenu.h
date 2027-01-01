// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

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
	TSharedRef<SWidget> BuildGraphicsTab();
	TSharedRef<SWidget> BuildWeatherTab();

	void SyncWeatherSlidersFromSubsystem();
	void ApplyWeatherPreview();
	void RestoreInitialWeatherState();

	FReply Apply();
	FReply Cancel();

	FSimpleDelegate OnClose;
	TWeakObjectPtr<UHuntWeatherSubsystem> WeatherSubsystem;
	TSharedPtr<SWidgetSwitcher> TabSwitcher;
	int32 ActiveTab = 0;

	Scalability::FQualityLevels PendingQuality;
	int32 PendingGrassDistance = 3;
	int32 PendingLimit = 0;
	int32 PendingVSync = 0;
	float PendingMouseSensitivity = 1.0f;
	float PendingAimMouseSensitivity = 1.0f;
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
