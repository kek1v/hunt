// Copyright Epic Games, Inc. All Rights Reserved.

#include "UI/SHuntGraphicsMenu.h"

#include "Core/HuntGameUserSettings.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "GameFramework/GameUserSettings.h"
#include "Misc/CommandLine.h"
#include "Styling/CoreStyle.h"
#include "Weather/HuntWeatherSubsystem.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SSlider.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScaleBox.h"
#include "Widgets/Layout/SWidgetSwitcher.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "HuntGraphics"

namespace HuntGraphicsUI
{
	const FLinearColor Ink(0.012f, 0.024f, 0.020f);
	const FLinearColor Paper(0.94f, 0.93f, 0.83f);
	const FLinearColor MutedPaper(0.72f, 0.72f, 0.65f);
	const FLinearColor Amber(0.96f, 0.61f, 0.19f);
	const FLinearColor Tile(0.051f, 0.081f, 0.066f);
	const FLinearColor Divider(0.14f, 0.20f, 0.17f);
	const FLinearColor TrackFill(0.11f, 0.17f, 0.14f);

	constexpr float MinFogDensity = 0.0005f;
	constexpr float MaxFogDensity = 0.0400f;
	constexpr float MaxWindSliderMps = 25.0f;
	constexpr float MaxTimeScaleSlider = 240.0f;
	const FLinearColor StatusOk(0.55f, 0.86f, 0.60f);
	const FLinearColor StatusWarn(0.96f, 0.73f, 0.34f);

	TSharedRef<STextBlock> Label(const FText& Text, int32 Size, FLinearColor Color, FName Weight = TEXT("Regular"))
	{
		return SNew(STextBlock).Text(Text).Font(FCoreStyle::GetDefaultFontStyle(Weight, Size)).ColorAndOpacity(Color);
	}

	float SnapStep(float InValue, float InStep, float InMin, float InMax)
	{
		const float Snapped = FMath::RoundToFloat(InValue / InStep) * InStep;
		const float Clamped = FMath::Clamp(Snapped, InMin, InMax);
		return FMath::RoundToFloat(Clamped * 100.0f) / 100.0f;
	}

	float SnapSensitivity(float InValue)
	{
		return SnapStep(
			InValue,
			UHuntGameUserSettings::MouseSensitivityStep,
			UHuntGameUserSettings::MinMouseSensitivity,
			UHuntGameUserSettings::MaxMouseSensitivity);
	}

	float SnapSharpness(float InValue)
	{
		return SnapStep(
			InValue,
			UHuntGameUserSettings::SharpnessStep,
			UHuntGameUserSettings::MinSharpness,
			UHuntGameUserSettings::MaxSharpness);
	}

	float SnapTSRScale(float InValue)
	{
		const float Snapped = FMath::RoundToFloat(InValue / UHuntGameUserSettings::TSRScreenPercentageStep)
			* UHuntGameUserSettings::TSRScreenPercentageStep;
		return UHuntGameUserSettings::ClampTSRScreenPercentage(Snapped);
	}

	FString FormatAspectRatio(FIntPoint InResolution)
	{
		if (InResolution.X <= 0 || InResolution.Y <= 0)
		{
			return FString();
		}
		const float Aspect = static_cast<float>(InResolution.X) / static_cast<float>(InResolution.Y);
		if (FMath::IsNearlyEqual(Aspect, 16.0f / 9.0f, 0.03f))
		{
			return TEXT("16:9");
		}
		if (FMath::IsNearlyEqual(Aspect, 16.0f / 10.0f, 0.03f))
		{
			return TEXT("16:10");
		}
		if (FMath::IsNearlyEqual(Aspect, 21.0f / 9.0f, 0.08f))
		{
			return TEXT("21:9");
		}
		if (FMath::IsNearlyEqual(Aspect, 32.0f / 9.0f, 0.08f))
		{
			return TEXT("32:9");
		}
		if (FMath::IsNearlyEqual(Aspect, 4.0f / 3.0f, 0.03f))
		{
			return TEXT("4:3");
		}
		return FString::Printf(TEXT("%.2f:1"), Aspect);
	}

	float FogDensityFromSlider(float InNormalized)
	{
		const float T = FMath::Clamp(InNormalized, 0.0f, 1.0f);
		return MinFogDensity + (MaxFogDensity - MinFogDensity) * T * T;
	}

	float SliderFromFogDensity(float InDensity)
	{
		const float Norm = FMath::Clamp((InDensity - MinFogDensity) / (MaxFogDensity - MinFogDensity), 0.0f, 1.0f);
		return FMath::Sqrt(Norm);
	}

	FText WeatherDisplayName(int32 InWeatherIndex)
	{
		switch (static_cast<EHuntWeatherType>(FMath::Clamp(InWeatherIndex, 0, static_cast<int32>(EHuntWeatherType::Snow))))
		{
		case EHuntWeatherType::Clear: return LOCTEXT("WeatherClear", "Ясно");
		case EHuntWeatherType::PartlyCloudy: return LOCTEXT("WeatherPartlyCloudy", "Облачно");
		case EHuntWeatherType::Overcast: return LOCTEXT("WeatherOvercast", "Пасмурно");
		case EHuntWeatherType::Fog: return LOCTEXT("WeatherFog", "Туман");
		case EHuntWeatherType::LightRain: return LOCTEXT("WeatherLightRain", "Морось");
		case EHuntWeatherType::HeavyRain: return LOCTEXT("WeatherHeavyRain", "Ливень");
		case EHuntWeatherType::Thunderstorm: return LOCTEXT("WeatherThunderstorm", "Гроза");
		case EHuntWeatherType::Snow: return LOCTEXT("WeatherSnow", "Снегопад");
		default: return LOCTEXT("WeatherUnknown", "Неизвестно");
		}
	}

	FText CompassRuFromAzimuth(float InAzimuthDeg)
	{
		static const FText Labels[8] = {
			LOCTEXT("CompassN", "С"),
			LOCTEXT("CompassNE", "СВ"),
			LOCTEXT("CompassE", "В"),
			LOCTEXT("CompassSE", "ЮВ"),
			LOCTEXT("CompassS", "Ю"),
			LOCTEXT("CompassSW", "ЮЗ"),
			LOCTEXT("CompassW", "З"),
			LOCTEXT("CompassNW", "СЗ")
		};
		const float Wrapped = FMath::Fmod(FMath::Fmod(InAzimuthDeg, 360.0f) + 360.0f, 360.0f);
		const int32 Sector = FMath::RoundToInt(Wrapped / 45.0f) & 7;
		return Labels[Sector];
	}

	FText FormatClockHours(float InHours)
	{
		const float Wrapped = FMath::Fmod(FMath::Fmod(InHours, 24.0f) + 24.0f, 24.0f);
		const int32 TotalMinutes = FMath::Clamp(FMath::RoundToInt(Wrapped * 60.0f), 0, 23 * 60 + 59);
		const int32 Hours = TotalMinutes / 60;
		const int32 Minutes = TotalMinutes % 60;
		return FText::FromString(FString::Printf(TEXT("%02d:%02d"), Hours, Minutes));
	}
}

void SHuntGraphicsMenu::Construct(const FArguments& Args, const UGameUserSettings& Settings)
{
	using namespace HuntGraphicsUI;
	OnClose = Args._OnClose;
	WeatherSubsystem = Args._WeatherSubsystem;
	ActiveTab = FMath::Clamp(Args._InitialTabIndex, 0, WeatherTabIndex);

	bMaxFPS = FParse::Param(FCommandLine::Get(), TEXT("HuntMaxFPS"));
	PendingQuality = Scalability::GetQualityLevels();
	PendingLimit = bMaxFPS ? 0 : FMath::RoundToInt(Settings.GetFrameRateLimit());
	PendingVSync = !bMaxFPS && Settings.IsVSyncEnabled();

	DesktopResolution = Settings.GetDesktopResolution();
	if (DesktopResolution.X < 640 || DesktopResolution.Y < 480)
	{
		DesktopResolution = FIntPoint(1920, 1080);
	}
	PendingWindowMode = static_cast<int32>(Settings.GetFullscreenMode());
	PendingResolution = UHuntGameUserSettings::ResolveSafeDisplayResolution(
		Settings.GetScreenResolution(),
		EWindowMode::ConvertIntToWindowMode(PendingWindowMode));
	RefreshSupportedResolutions();

	bDLSSPluginInstalled = UHuntGameUserSettings::IsDLSSPluginInstalled();
	bDLSSSupported = UHuntGameUserSettings::IsDLSSSupported();
	bDLSSRRSupported = UHuntGameUserSettings::IsDLSSRRSupported();
	DLSSPluginVersion = UHuntGameUserSettings::GetDLSSPluginVersionString();
	bFSRPluginAvailable = UHuntGameUserSettings::IsFSRPluginAvailable();
	bFSRFrameGenAvailable = UHuntGameUserSettings::IsFSRFrameGenerationAvailable();
	FSRPluginVersion = UHuntGameUserSettings::GetFSRPluginVersionString();

	if (const UHuntGameUserSettings* HuntSettings = Cast<UHuntGameUserSettings>(&Settings))
	{
		PendingGrassDistance = HuntSettings->GetGrassDistanceQuality();
		PendingMouseSensitivity = HuntSettings->GetMouseSensitivity();
		PendingAimMouseSensitivity = HuntSettings->GetAimMouseSensitivity();

		PendingUpscaler = static_cast<int32>(HuntSettings->GetUpscalerMethod());
		PendingDLSSQuality = static_cast<int32>(HuntSettings->GetDLSSQualityMode());
		PendingDLSSVersion = static_cast<int32>(HuntSettings->GetDLSSVersion());
		PendingDLSSSharpness = HuntSettings->GetDLSSSharpness();
		PendingDLSSAutoExposure = HuntSettings->IsDLSSAutoExposureEnabled() ? 1 : 0;
		PendingDLSSRayReconstruction = HuntSettings->IsDLSSRayReconstructionEnabled() ? 1 : 0;
		PendingDLSSRRVersion = static_cast<int32>(HuntSettings->GetDLSSRRVersion());

		PendingFSRVersion = static_cast<int32>(HuntSettings->GetFSRVersion());
		PendingFSRQuality = static_cast<int32>(HuntSettings->GetFSRQualityMode());
		PendingFSRSharpness = HuntSettings->GetFSRSharpness();
		PendingFSRFrameGeneration = HuntSettings->IsFSRFrameGenerationEnabled() ? 1 : 0;
		PendingFSRAutoExposure = HuntSettings->IsFSRAutoExposureEnabled() ? 1 : 0;

		PendingTSRQuality = static_cast<int32>(HuntSettings->GetTSRQualityMode());
		PendingTSRScreenPercentage = HuntSettings->GetTSRScreenPercentage();
	}

	if (UHuntWeatherSubsystem* Weather = WeatherSubsystem.Get())
	{
		bHasInitialWeather = true;
		InitialWeatherState = Weather->ExportSaveState();
		InitialTimeScale = Weather->GetTimeScale();
		bInitialWindOverride = Weather->HasWindOverride();
		InitialWindSpeedMps = Weather->GetWindOverrideSpeedMps();
		InitialWindAzimuthDeg = Weather->GetWindOverrideAzimuthDeg();
		InitialVisualOverrides = Weather->GetVisualOverrides();

		PendingTimeScale = InitialTimeScale;
		bPendingTimeProgression = Weather->IsTimeProgressionEnabled() && (InitialTimeScale > 0.5f);
		bPendingDynamicWeather = Weather->IsDynamicWeatherEnabled();
		bPendingWindOverride = bInitialWindOverride;
		PendingVisualOverrides = InitialVisualOverrides;
		SyncWeatherSlidersFromSubsystem();
	}

	ButtonStyle.SetNormal(FSlateRoundedBoxBrush(FLinearColor::White, 4.f))
		.SetHovered(FSlateRoundedBoxBrush(FLinearColor::White, 4.f, Paper, 1.f))
		.SetPressed(FSlateRoundedBoxBrush(FLinearColor(0.7f, 0.7f, 0.7f), 4.f))
		.SetNormalPadding(FMargin(0)).SetPressedPadding(FMargin(0));

	SliderStyle.SetNormalBarImage(FSlateRoundedBoxBrush(TrackFill, 3.f, FVector2f(8.f, 6.f)))
		.SetHoveredBarImage(FSlateRoundedBoxBrush(TrackFill, 3.f, Paper, 1.f, FVector2f(8.f, 6.f)))
		.SetDisabledBarImage(FSlateRoundedBoxBrush(Tile, 3.f, FVector2f(8.f, 6.f)))
		.SetNormalThumbImage(FSlateRoundedBoxBrush(Amber, 6.f, FVector2f(14.f, 18.f)))
		.SetHoveredThumbImage(FSlateRoundedBoxBrush(Paper, 6.f, FVector2f(16.f, 20.f)))
		.SetDisabledThumbImage(FSlateRoundedBoxBrush(Tile, 6.f, FVector2f(14.f, 18.f)))
		.SetBarThickness(6.f);

	auto MakeTabButton = [this](FName InTabTag, const FText& InTitle, int32 InTabIndex) -> TSharedRef<SWidget>
	{
		return SNew(SButton)
			.Tag(InTabTag)
			.ButtonStyle(&ButtonStyle)
			.ContentPadding(FMargin(12, 9))
			.ButtonColorAndOpacity_Lambda([this, InTabIndex] { return ActiveTab == InTabIndex ? Amber : Tile; })
			.OnClicked_Lambda([this, InTabIndex]
			{
				ActiveTab = InTabIndex;
				if (TabSwitcher.IsValid())
				{
					TabSwitcher->SetActiveWidgetIndex(ActiveTab);
				}
				return FReply::Handled();
			})
			[
				SNew(STextBlock)
				.Text(InTitle)
				.Font(FCoreStyle::GetDefaultFontStyle("Bold", 12))
				.ColorAndOpacity_Lambda([this, InTabIndex] { return FSlateColor(ActiveTab == InTabIndex ? Ink : Paper); })
			];
	};

	const FSlateBrush* White = FCoreStyle::Get().GetBrush("WhiteBrush");
	ChildSlot
	[
		SNew(SBorder)
		.BorderImage(White)
		.BorderBackgroundColor_Lambda([this]
		{
			// Lighter backdrop on the Weather tab so real-time sky and lighting changes stay clearly visible behind the menu.
			return ActiveTab == WeatherTabIndex ? FLinearColor(0.f, 0.f, 0.f, 0.24f) : FLinearColor(0.f, 0.f, 0.f, 0.53f);
		})
		.Padding(18)
		[
			SNew(SScaleBox).Stretch(EStretch::ScaleToFit).StretchDirection(EStretchDirection::DownOnly)
			[
				SNew(SBox).WidthOverride(900)
				[
					SNew(SBorder)
					.BorderImage(White)
					.BorderBackgroundColor_Lambda([this]
					{
						return ActiveTab == WeatherTabIndex
							? FLinearColor(Ink.R, Ink.G, Ink.B, 0.90f)
							: FLinearColor(Ink.R, Ink.G, Ink.B, 1.0f);
					})
					.Padding(32, 24)
					[
						SNew(SVerticalBox)
						+ SVerticalBox::Slot().AutoHeight()
						[ Label(LOCTEXT("Heading", "HUNT   /   НАСТРОЙКИ"), 10, Amber, "Bold") ]
						+ SVerticalBox::Slot().AutoHeight().Padding(0, 6, 0, 14)
						[
							SNew(SHorizontalBox)
							+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
							[
								SNew(STextBlock)
								.Font(FCoreStyle::GetDefaultFontStyle("Bold", 22))
								.ColorAndOpacity(Paper)
								.Text_Lambda([this]
								{
									if (ActiveTab == WeatherTabIndex)
									{
										return LOCTEXT("TitleWeather", "Погода и время");
									}
									return ActiveTab == 0
										? LOCTEXT("TitleDisplay", "Экран и апскейлинг")
										: LOCTEXT("TitleGraphics", "Графика и управление");
								})
							]
							+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 8, 0)
							[ MakeTabButton(TEXT("TabDisplay"), LOCTEXT("TabDisplayLabel", "Экран и апскейл"), 0) ]
							+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 8, 0)
							[ MakeTabButton(TEXT("TabGraphics"), LOCTEXT("TabGraphicsLabel", "Графика и управление"), 1) ]
							+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
							[ MakeTabButton(TEXT("TabWeather"), LOCTEXT("TabWeatherLabel", "Погода и время"), WeatherTabIndex) ]
						]
						+ SVerticalBox::Slot().AutoHeight()
						[
							SAssignNew(TabSwitcher, SWidgetSwitcher)
							.WidgetIndex(ActiveTab)
							+ SWidgetSwitcher::Slot()
							[ BuildDisplayAndUpscalingTab() ]
							+ SWidgetSwitcher::Slot()
							[ BuildGraphicsAndControlsTab() ]
							+ SWidgetSwitcher::Slot()
							[ BuildWeatherTab() ]
						]
						+ SVerticalBox::Slot().AutoHeight().Padding(0, 16, 0, 0)
						[
							SNew(SHorizontalBox)
							+ SHorizontalBox::Slot().VAlign(VAlign_Center).FillWidth(1.f)
							[
								SNew(STextBlock)
								.Font(FCoreStyle::GetDefaultFontStyle("Regular", 11))
								.ColorAndOpacity(Paper)
								.Text_Lambda([this]
								{
									if (ActiveTab == WeatherTabIndex)
									{
										return LOCTEXT("HintWeather", "Предпросмотр в реальном времени  •  F10 / Esc — отменить");
									}
									return bMaxFPS
										? LOCTEXT("Locked", "Часть настроек задана режимом Max FPS")
										: LOCTEXT("Hint", "F10  /  Esc     Закрыть без сохранения");
								})
							]
							+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 10, 0)
							[
								SNew(SButton).Tag("CancelGraphics").ButtonStyle(&ButtonStyle).ButtonColorAndOpacity(Tile)
								.ContentPadding(FMargin(22, 11)).OnClicked(this, &SHuntGraphicsMenu::Cancel)
								[ Label(LOCTEXT("Cancel", "Отмена"), 13, Paper, "Bold") ]
							]
							+ SHorizontalBox::Slot().AutoWidth()
							[
								SNew(SButton).Tag("ApplyGraphics").ButtonStyle(&ButtonStyle).ButtonColorAndOpacity(Amber)
								.ContentPadding(FMargin(26, 11)).OnClicked(this, &SHuntGraphicsMenu::Apply)
								[ Label(LOCTEXT("Apply", "Применить"), 13, Ink, "Bold") ]
							]
						]
					]
				]
			]
		]
	];
}

TSharedRef<SWidget> SHuntGraphicsMenu::BuildDisplayAndUpscalingTab()
{
	using namespace HuntGraphicsUI;
	const FSlateBrush* White = FCoreStyle::Get().GetBrush("WhiteBrush");
	const TSharedRef<SVerticalBox> Rows = SNew(SVerticalBox);

	auto AddOptionRow = [this, &Rows](FText Title, int32& Value, const TArray<FText>& Choices,
		bool bEnabled, const TArray<int32>& Values, FName TagPrefix, TFunction<void(int32)> OnChanged = nullptr)
	{
		const TSharedRef<SHorizontalBox> Options = SNew(SHorizontalBox).IsEnabled(bEnabled);
		if (!bEnabled)
		{
			Options->AddSlot().HAlign(HAlign_Center).VAlign(VAlign_Center)
			[ Label(LOCTEXT("PresetOnly", "Задано в Max FPS"), 11, Paper) ];
		}
		for (int32 Index = 0; bEnabled && Index < Choices.Num(); ++Index)
		{
			const int32 Choice = Values.IsEmpty() ? Index : Values[Index];
			const FName ButtonTag = TagPrefix.IsNone()
				? NAME_None
				: FName(*FString::Printf(TEXT("%s.%d"), *TagPrefix.ToString(), Choice));
			Options->AddSlot().FillWidth(1.f).Padding(2, 0)
			[
				SNew(SButton).ButtonStyle(&ButtonStyle).HAlign(HAlign_Center).VAlign(VAlign_Center)
				.Tag(ButtonTag)
				.ButtonColorAndOpacity_Lambda([&Value, Choice] { return Value == Choice ? Amber : Tile; })
				.OnClicked_Lambda([&Value, Choice, OnChanged]
				{
					Value = Choice;
					if (OnChanged)
					{
						OnChanged(Choice);
					}
					return FReply::Handled();
				})
				[
					SNew(STextBlock).Text(Choices[Index]).Font(FCoreStyle::GetDefaultFontStyle("Bold", 11))
					.ColorAndOpacity_Lambda([&Value, Choice] { return FSlateColor(Value == Choice ? Ink : Paper); })
				]
			];
		}
		Rows->AddSlot().AutoHeight().Padding(0, 3)
		[
			SNew(SBox).HeightOverride(34)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
				[ SNew(SBox).WidthOverride(250)[ Label(Title, 13, Paper) ] ]
				+ SHorizontalBox::Slot().FillWidth(1.f)[ Options ]
			]
		];
	};

	// --- Display Section ---
	Rows->AddSlot().AutoHeight().Padding(0, 0, 0, 4)
	[ Label(LOCTEXT("DisplaySection", "ЭКРАН"), 10, Amber, "Bold") ];

	AddOptionRow(
		LOCTEXT("WindowMode", "Режим экрана"),
		PendingWindowMode,
		{
			LOCTEXT("WindowModeFullscreen", "Полный экран"),
			LOCTEXT("WindowModeBorderless", "Без рамок"),
			LOCTEXT("WindowModeWindowed", "В окне")
		},
		true,
		{
			static_cast<int32>(EWindowMode::Fullscreen),
			static_cast<int32>(EWindowMode::WindowedFullscreen),
			static_cast<int32>(EWindowMode::Windowed)
		},
		TEXT("WindowMode"),
		[this](int32 NewMode) { SelectWindowMode(NewMode); });

	// Resolution stepper row (<  1920 x 1080 (16:9)  >)
	Rows->AddSlot().AutoHeight().Padding(0, 3)
	[
		SNew(SBox).HeightOverride(34)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[ SNew(SBox).WidthOverride(250)[ Label(LOCTEXT("ScreenResolution", "Разрешение экрана"), 13, Paper) ] ]
			+ SHorizontalBox::Slot().AutoWidth().Padding(2, 0)
			[
				SNew(SBox).WidthOverride(42)
				[
					SNew(SButton).Tag(TEXT("Resolution.Prev")).ButtonStyle(&ButtonStyle)
					.ButtonColorAndOpacity(Tile).HAlign(HAlign_Center).VAlign(VAlign_Center)
					.OnClicked_Lambda([this] { StepResolution(-1); return FReply::Handled(); })
					[ Label(FText::FromString(TEXT("<")), 13, Paper, "Bold") ]
				]
			]
			+ SHorizontalBox::Slot().FillWidth(1.f).Padding(4, 0)
			[
				SNew(SBorder).BorderImage(White).BorderBackgroundColor(Tile)
				.HAlign(HAlign_Center).VAlign(VAlign_Center)
				[
					SNew(STextBlock)
					.Font(FCoreStyle::GetDefaultFontStyle("Bold", 12))
					.ColorAndOpacity(Paper)
					.Text_Lambda([this] { return GetCurrentResolutionText(); })
				]
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(2, 0)
			[
				SNew(SBox).WidthOverride(42)
				[
					SNew(SButton).Tag(TEXT("Resolution.Next")).ButtonStyle(&ButtonStyle)
					.ButtonColorAndOpacity(Tile).HAlign(HAlign_Center).VAlign(VAlign_Center)
					.OnClicked_Lambda([this] { StepResolution(1); return FReply::Handled(); })
					[ Label(FText::FromString(TEXT(">")), 13, Paper, "Bold") ]
				]
			]
		]
	];

	// Quick resolution presets row
	{
		TArray<FIntPoint> QuickResolutions = {
			FIntPoint(1280, 720),
			FIntPoint(1600, 900),
			FIntPoint(1920, 1080),
			FIntPoint(2560, 1440),
			FIntPoint(3840, 2160)
		};
		QuickResolutions.RemoveAll([this](const FIntPoint& Res)
		{
			return !AvailableResolutions.Contains(Res);
		});
		if (QuickResolutions.Num() < 2)
		{
			QuickResolutions.Reset();
			const int32 Step = FMath::Max(1, AvailableResolutions.Num() / 5);
			for (int32 Index = 0; Index < AvailableResolutions.Num() && QuickResolutions.Num() < 5; Index += Step)
			{
				QuickResolutions.AddUnique(AvailableResolutions[Index]);
			}
			if (!AvailableResolutions.IsEmpty())
			{
				QuickResolutions.AddUnique(AvailableResolutions.Last());
			}
		}

		const TSharedRef<SHorizontalBox> QuickBox = SNew(SHorizontalBox);
		for (const FIntPoint& Res : QuickResolutions)
		{
			const FName ResTag(*FString::Printf(TEXT("Resolution.%dx%d"), Res.X, Res.Y));
			const FText ResLabel = FText::FromString(FString::Printf(TEXT("%d×%d"), Res.X, Res.Y));
			QuickBox->AddSlot().FillWidth(1.f).Padding(2, 0)
			[
				SNew(SButton).Tag(ResTag).ButtonStyle(&ButtonStyle)
				.HAlign(HAlign_Center).VAlign(VAlign_Center)
				.ButtonColorAndOpacity_Lambda([this, Res] { return PendingResolution == Res ? Amber : Tile; })
				.OnClicked_Lambda([this, Res]
				{
					PendingResolution = Res;
					AvailableResolutions.AddUnique(Res);
					return FReply::Handled();
				})
				[
					SNew(STextBlock).Text(ResLabel).Font(FCoreStyle::GetDefaultFontStyle("Bold", 10))
					.ColorAndOpacity_Lambda([this, Res] { return FSlateColor(PendingResolution == Res ? Ink : Paper); })
				]
			];
		}

		Rows->AddSlot().AutoHeight().Padding(0, 1, 0, 2)
		[
			SNew(SBox).HeightOverride(28)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
				[ SNew(SBox).WidthOverride(250)[ Label(LOCTEXT("QuickResLabel", "Быстрый выбор"), 11, MutedPaper) ] ]
				+ SHorizontalBox::Slot().FillWidth(1.f)[ QuickBox ]
			]
		];
	}

	// Contextual display note (Borderless / PIE)
	Rows->AddSlot().AutoHeight().Padding(252, 0, 0, 3)
	[
		SNew(STextBlock)
		.Font(FCoreStyle::GetDefaultFontStyle("Regular", 10))
		.ColorAndOpacity(MutedPaper)
		.Text_Lambda([this] { return GetDisplayHintText(); })
		.Visibility_Lambda([this] { return GetDisplayHintText().IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible; })
	];

	// FPS Limit & VSync
	TArray<int32> Limits = { 30, 60, 90, 120, 144, 0 };
	Limits.AddUnique(PendingLimit);
	TArray<FText> LimitLabels;
	for (int32 FPS : Limits)
	{
		LimitLabels.Add(FPS == 0 ? LOCTEXT("Unlimited", "Без лим.") : FText::AsNumber(FPS));
	}
	AddOptionRow(LOCTEXT("FrameRate", "Лимит FPS"), PendingLimit, LimitLabels, !bMaxFPS, Limits, TEXT("FrameLimit"));
	AddOptionRow(
		LOCTEXT("VSync", "Вертикальная синхронизация"),
		PendingVSync,
		{ LOCTEXT("Off", "Выкл."), LOCTEXT("On", "Вкл.") },
		!bMaxFPS,
		{ 0, 1 },
		TEXT("VSync"));

	// --- Upscaling Section ---
	Rows->AddSlot().AutoHeight().Padding(0, 8, 0, 6)
	[ SNew(SBox).HeightOverride(1)[ SNew(SBorder).BorderImage(White).BorderBackgroundColor(Divider) ] ];
	Rows->AddSlot().AutoHeight().Padding(0, 0, 0, 4)
	[ Label(LOCTEXT("UpscalingSection", "АПСКЕЙЛИНГ И СГЛАЖИВАНИЕ"), 10, Amber, "Bold") ];

	AddOptionRow(
		LOCTEXT("UpscalerMethod", "Апскейлинг"),
		PendingUpscaler,
		{
			LOCTEXT("UpscalerOff", "Выкл. (TAA)"),
			LOCTEXT("UpscalerTSR", "Unreal TSR"),
			LOCTEXT("UpscalerDLSS", "NVIDIA DLSS"),
			LOCTEXT("UpscalerFSR", "AMD FSR")
		},
		!bMaxFPS,
		{
			static_cast<int32>(EHuntUpscalerMethod::Off),
			static_cast<int32>(EHuntUpscalerMethod::TSR),
			static_cast<int32>(EHuntUpscalerMethod::DLSS),
			static_cast<int32>(EHuntUpscalerMethod::FSR)
		},
		TEXT("Upscaler"),
		[this](int32 NewUpscaler)
		{
			if (UpscalerPanelSwitcher.IsValid())
			{
				UpscalerPanelSwitcher->SetActiveWidgetIndex(FMath::Clamp(NewUpscaler, 0, 3));
			}
		});

	// Live hardware/plugin status + effective internal render resolution readout
	Rows->AddSlot().AutoHeight().Padding(0, 2, 0, 4)
	[
		SNew(SBorder).BorderImage(White).BorderBackgroundColor(Tile).Padding(FMargin(12, 6))
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
			[
				SNew(STextBlock)
				.Font(FCoreStyle::GetDefaultFontStyle("Regular", 10))
				.ColorAndOpacity_Lambda([this] { return FSlateColor(GetUpscalerStatusColor()); })
				.Text_Lambda([this] { return GetUpscalerStatusText(); })
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(12, 0, 0, 0)
			[
				SNew(STextBlock)
				.Font(FCoreStyle::GetDefaultFontStyle("Bold", 10))
				.ColorAndOpacity(Amber)
				.Text_Lambda([this] { return GetInternalResolutionText(); })
			]
		]
	];

	// Contextual settings panel for the active upscaler
	Rows->AddSlot().AutoHeight().Padding(0, 2, 0, 0)
	[
		SAssignNew(UpscalerPanelSwitcher, SWidgetSwitcher)
		.WidgetIndex(FMath::Clamp(PendingUpscaler, 0, 3))
		+ SWidgetSwitcher::Slot()
		[ BuildUpscalerOffPanel() ]
		+ SWidgetSwitcher::Slot()
		[ BuildTSRPanel() ]
		+ SWidgetSwitcher::Slot()
		[ BuildDLSSPanel() ]
		+ SWidgetSwitcher::Slot()
		[ BuildFSRPanel() ]
	];

	return Rows;
}

TSharedRef<SWidget> SHuntGraphicsMenu::BuildUpscalerOffPanel()
{
	using namespace HuntGraphicsUI;
	return SNew(SBox).Padding(0, 6, 0, 6)
	[
		Label(LOCTEXT("UpscalerOffDesc", "Рендеринг выполняется в полном разрешении экрана (100%) со стандартным сглаживанием TAA."), 11, MutedPaper)
	];
}

TSharedRef<SWidget> SHuntGraphicsMenu::BuildTSRPanel()
{
	using namespace HuntGraphicsUI;
	const TSharedRef<SVerticalBox> Box = SNew(SVerticalBox);

	const TArray<FText> TSRChoices = {
		LOCTEXT("TSRNative", "Натив."),
		LOCTEXT("TSRQuality", "Качество"),
		LOCTEXT("TSRBalanced", "Баланс"),
		LOCTEXT("TSRPerf", "Произв."),
		LOCTEXT("TSRUltraPerf", "Ультра"),
		LOCTEXT("TSRCustom", "Свой")
	};
	const TSharedRef<SHorizontalBox> QualityButtons = SNew(SHorizontalBox).IsEnabled(!bMaxFPS);
	for (int32 Index = 0; Index < TSRChoices.Num(); ++Index)
	{
		const FName BtnTag(*FString::Printf(TEXT("TSRQuality.%d"), Index));
		QualityButtons->AddSlot().FillWidth(1.f).Padding(2, 0)
		[
			SNew(SButton).Tag(BtnTag).ButtonStyle(&ButtonStyle).HAlign(HAlign_Center).VAlign(VAlign_Center)
			.ButtonColorAndOpacity_Lambda([this, Index] { return PendingTSRQuality == Index ? Amber : Tile; })
			.OnClicked_Lambda([this, Index]
			{
				PendingTSRQuality = Index;
				if (Index != static_cast<int32>(EHuntTSRQualityMode::Custom))
				{
					PendingTSRScreenPercentage = UHuntGameUserSettings::ClampTSRScreenPercentage(
						UHuntGameUserSettings::GetTSRScreenPercentageForQuality(
							static_cast<EHuntTSRQualityMode>(Index), PendingTSRScreenPercentage));
				}
				return FReply::Handled();
			})
			[
				SNew(STextBlock).Text(TSRChoices[Index]).Font(FCoreStyle::GetDefaultFontStyle("Bold", 11))
				.ColorAndOpacity_Lambda([this, Index] { return FSlateColor(PendingTSRQuality == Index ? Ink : Paper); })
			]
		];
	}
	Box->AddSlot().AutoHeight().Padding(0, 3)
	[
		SNew(SBox).HeightOverride(34)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[ SNew(SBox).WidthOverride(250)[ Label(LOCTEXT("TSRQualityLabel", "Качество TSR"), 13, Paper) ] ]
			+ SHorizontalBox::Slot().FillWidth(1.f)[ QualityButtons ]
		]
	];

	// Custom TSR screen percentage slider (35% - 100%)
	Box->AddSlot().AutoHeight().Padding(0, 3)
	[
		SNew(SBox).HeightOverride(34)
		[
			SNew(SHorizontalBox).IsEnabled(!bMaxFPS)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[ SNew(SBox).WidthOverride(250)[ Label(LOCTEXT("TSRScaleLabel", "Масштаб рендера TSR"), 13, Paper) ] ]
			+ SHorizontalBox::Slot().AutoWidth().Padding(2, 0)
			[
				SNew(SBox).WidthOverride(34)
				[
					SNew(SButton).Tag(TEXT("TSRScale.Dec")).ButtonStyle(&ButtonStyle)
					.ButtonColorAndOpacity(Tile).HAlign(HAlign_Center).VAlign(VAlign_Center)
					.OnClicked_Lambda([this]
					{
						PendingTSRQuality = static_cast<int32>(EHuntTSRQualityMode::Custom);
						PendingTSRScreenPercentage = SnapTSRScale(PendingTSRScreenPercentage - UHuntGameUserSettings::TSRScreenPercentageStep);
						return FReply::Handled();
					})
					[ Label(FText::FromString(TEXT("-")), 14, Paper, "Bold") ]
				]
			]
			+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center).Padding(10, 0)
			[
				SNew(SSlider).Tag(TEXT("TSRScale.Slider")).Style(&SliderStyle)
				.MinValue(UHuntGameUserSettings::MinTSRScreenPercentage)
				.MaxValue(UHuntGameUserSettings::MaxTSRScreenPercentage)
				.StepSize(UHuntGameUserSettings::TSRScreenPercentageStep)
				.MouseUsesStep(true)
				.SliderBarColor(FLinearColor::White)
				.SliderHandleColor(FLinearColor::White)
				.Value_Lambda([this]
				{
					return UHuntGameUserSettings::GetTSRScreenPercentageForQuality(
						static_cast<EHuntTSRQualityMode>(PendingTSRQuality), PendingTSRScreenPercentage);
				})
				.OnValueChanged_Lambda([this](float NewValue)
				{
					PendingTSRQuality = static_cast<int32>(EHuntTSRQualityMode::Custom);
					PendingTSRScreenPercentage = SnapTSRScale(NewValue);
				})
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(2, 0)
			[
				SNew(SBox).WidthOverride(34)
				[
					SNew(SButton).Tag(TEXT("TSRScale.Inc")).ButtonStyle(&ButtonStyle)
					.ButtonColorAndOpacity(Tile).HAlign(HAlign_Center).VAlign(VAlign_Center)
					.OnClicked_Lambda([this]
					{
						PendingTSRQuality = static_cast<int32>(EHuntTSRQualityMode::Custom);
						PendingTSRScreenPercentage = SnapTSRScale(PendingTSRScreenPercentage + UHuntGameUserSettings::TSRScreenPercentageStep);
						return FReply::Handled();
					})
					[ Label(FText::FromString(TEXT("+")), 14, Paper, "Bold") ]
				]
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(10, 0, 0, 0)
			[
				SNew(SBox).WidthOverride(54)
				[
					SNew(STextBlock)
					.Font(FCoreStyle::GetDefaultFontStyle("Bold", 12))
					.ColorAndOpacity(Amber)
					.Justification(ETextJustify::Right)
					.Text_Lambda([this]
					{
						const float Scale = UHuntGameUserSettings::GetTSRScreenPercentageForQuality(
							static_cast<EHuntTSRQualityMode>(PendingTSRQuality), PendingTSRScreenPercentage);
						return FText::FromString(FString::Printf(TEXT("%.0f%%"), Scale));
					})
				]
			]
		]
	];

	return Box;
}

TSharedRef<SWidget> SHuntGraphicsMenu::BuildDLSSPanel()
{
	using namespace HuntGraphicsUI;
	const TSharedRef<SVerticalBox> Box = SNew(SVerticalBox);

	// 1. DLSS Version / Model Generation selector (2 compact rows: Auto + DLSS 3.x + DLSS 4.0 + DLSS 4.5)
	{
		struct FDLSSVersionOption
		{
			EHuntDLSSVersion Version;
			FText LabelText;
		};
		const TArray<FDLSSVersionOption> Row1 = {
			{ EHuntDLSSVersion::Auto, LOCTEXT("DLSSVerAuto", "Авто (SDK)") },
			{ EHuntDLSSVersion::DLSS3_PresetE, LOCTEXT("DLSSVer3E", "DLSS 3.x (E)") },
			{ EHuntDLSSVersion::DLSS3_PresetF, LOCTEXT("DLSSVer3F", "DLSS 3.x (F)") },
			{ EHuntDLSSVersion::DLSS4_PresetJ, LOCTEXT("DLSSVer4J", "DLSS 4.0 (J)") }
		};
		const TArray<FDLSSVersionOption> Row2 = {
			{ EHuntDLSSVersion::DLSS4_PresetK, LOCTEXT("DLSSVer4K", "DLSS 4.0 (K)") },
			{ EHuntDLSSVersion::DLSS45_PresetL, LOCTEXT("DLSSVer45L", "DLSS 4.5 (L)") },
			{ EHuntDLSSVersion::DLSS45_PresetM, LOCTEXT("DLSSVer45M", "DLSS 4.5 (M)") }
		};

		auto MakeVersionRow = [this](const TArray<FDLSSVersionOption>& Options) -> TSharedRef<SWidget>
		{
			const TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox).IsEnabled(!bMaxFPS);
			for (const FDLSSVersionOption& Opt : Options)
			{
				const int32 Choice = static_cast<int32>(Opt.Version);
				const FName BtnTag(*FString::Printf(TEXT("DLSSVersion.%d"), Choice));
				Row->AddSlot().FillWidth(1.f).Padding(2, 0)
				[
					SNew(SButton).Tag(BtnTag).ButtonStyle(&ButtonStyle).HAlign(HAlign_Center).VAlign(VAlign_Center)
					.ButtonColorAndOpacity_Lambda([this, Choice] { return PendingDLSSVersion == Choice ? Amber : Tile; })
					.OnClicked_Lambda([this, Choice] { PendingDLSSVersion = Choice; return FReply::Handled(); })
					[
						SNew(STextBlock).Text(Opt.LabelText).Font(FCoreStyle::GetDefaultFontStyle("Bold", 11))
						.ColorAndOpacity_Lambda([this, Choice] { return FSlateColor(PendingDLSSVersion == Choice ? Ink : Paper); })
					]
				];
			}
			return SNew(SBox).HeightOverride(30)[ Row ];
		};

		Box->AddSlot().AutoHeight().Padding(0, 3)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[ SNew(SBox).WidthOverride(250)[ Label(LOCTEXT("DLSSVersionLabel", "Версия / модель DLSS"), 13, Paper) ] ]
			+ SHorizontalBox::Slot().FillWidth(1.f)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()[ MakeVersionRow(Row1) ]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 4, 0, 0)[ MakeVersionRow(Row2) ]
			]
		];

		Box->AddSlot().AutoHeight().Padding(252, 1, 0, 3)
		[
			SNew(STextBlock)
			.Font(FCoreStyle::GetDefaultFontStyle("Regular", 10))
			.ColorAndOpacity(MutedPaper)
			.Text_Lambda([this] { return GetDLSSVersionDescriptionText(); })
		];
	}

	// 2. DLSS Quality Mode
	{
		const TArray<FText> QualityChoices = {
			LOCTEXT("DLSSAuto", "Авто"),
			LOCTEXT("DLSSDLAA", "DLAA"),
			LOCTEXT("DLSSQuality", "Качество"),
			LOCTEXT("DLSSBalanced", "Баланс"),
			LOCTEXT("DLSSPerf", "Произв."),
			LOCTEXT("DLSSUltraPerf", "Ультра")
		};
		const TSharedRef<SHorizontalBox> Options = SNew(SHorizontalBox).IsEnabled(!bMaxFPS);
		for (int32 Index = 0; Index < QualityChoices.Num(); ++Index)
		{
			const FName BtnTag(*FString::Printf(TEXT("DLSSQuality.%d"), Index));
			Options->AddSlot().FillWidth(1.f).Padding(2, 0)
			[
				SNew(SButton).Tag(BtnTag).ButtonStyle(&ButtonStyle).HAlign(HAlign_Center).VAlign(VAlign_Center)
				.ButtonColorAndOpacity_Lambda([this, Index] { return PendingDLSSQuality == Index ? Amber : Tile; })
				.OnClicked_Lambda([this, Index] { PendingDLSSQuality = Index; return FReply::Handled(); })
				[
					SNew(STextBlock).Text(QualityChoices[Index]).Font(FCoreStyle::GetDefaultFontStyle("Bold", 11))
					.ColorAndOpacity_Lambda([this, Index] { return FSlateColor(PendingDLSSQuality == Index ? Ink : Paper); })
				]
			];
		}
		Box->AddSlot().AutoHeight().Padding(0, 3)
		[
			SNew(SBox).HeightOverride(34)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
				[ SNew(SBox).WidthOverride(250)[ Label(LOCTEXT("DLSSQualityLabel", "Качество DLSS"), 13, Paper) ] ]
				+ SHorizontalBox::Slot().FillWidth(1.f)[ Options ]
			]
		];
	}

	// 3. DLSS Sharpness slider
	Box->AddSlot().AutoHeight().Padding(0, 3)
	[
		SNew(SBox).HeightOverride(34)
		[
			SNew(SHorizontalBox).IsEnabled(!bMaxFPS)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[ SNew(SBox).WidthOverride(250)[ Label(LOCTEXT("DLSSSharpnessLabel", "Резкость (DLSS)"), 13, Paper) ] ]
			+ SHorizontalBox::Slot().AutoWidth().Padding(2, 0)
			[
				SNew(SBox).WidthOverride(34)
				[
					SNew(SButton).Tag(TEXT("DLSSSharpness.Dec")).ButtonStyle(&ButtonStyle)
					.ButtonColorAndOpacity(Tile).HAlign(HAlign_Center).VAlign(VAlign_Center)
					.OnClicked_Lambda([this]
					{
						PendingDLSSSharpness = SnapSharpness(PendingDLSSSharpness - UHuntGameUserSettings::SharpnessStep);
						return FReply::Handled();
					})
					[ Label(FText::FromString(TEXT("-")), 14, Paper, "Bold") ]
				]
			]
			+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center).Padding(10, 0)
			[
				SNew(SSlider).Tag(TEXT("DLSSSharpness.Slider")).Style(&SliderStyle)
				.MinValue(UHuntGameUserSettings::MinSharpness)
				.MaxValue(UHuntGameUserSettings::MaxSharpness)
				.StepSize(UHuntGameUserSettings::SharpnessStep)
				.MouseUsesStep(true)
				.SliderBarColor(FLinearColor::White)
				.SliderHandleColor(FLinearColor::White)
				.Value_Lambda([this] { return PendingDLSSSharpness; })
				.OnValueChanged_Lambda([this](float NewVal) { PendingDLSSSharpness = SnapSharpness(NewVal); })
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(2, 0)
			[
				SNew(SBox).WidthOverride(34)
				[
					SNew(SButton).Tag(TEXT("DLSSSharpness.Inc")).ButtonStyle(&ButtonStyle)
					.ButtonColorAndOpacity(Tile).HAlign(HAlign_Center).VAlign(VAlign_Center)
					.OnClicked_Lambda([this]
					{
						PendingDLSSSharpness = SnapSharpness(PendingDLSSSharpness + UHuntGameUserSettings::SharpnessStep);
						return FReply::Handled();
					})
					[ Label(FText::FromString(TEXT("+")), 14, Paper, "Bold") ]
				]
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(10, 0, 0, 0)
			[
				SNew(SBox).WidthOverride(54)
				[
					SNew(STextBlock)
					.Font(FCoreStyle::GetDefaultFontStyle("Bold", 12))
					.ColorAndOpacity(Amber)
					.Justification(ETextJustify::Right)
					.Text_Lambda([this] { return FText::FromString(FString::Printf(TEXT("%.2f"), PendingDLSSSharpness)); })
				]
			]
		]
	];

	// 4. DLSS Auto Exposure toggle
	{
		const TSharedRef<SHorizontalBox> Toggle = SNew(SHorizontalBox).IsEnabled(!bMaxFPS);
		for (int32 Val = 0; Val <= 1; ++Val)
		{
			const FName BtnTag(*FString::Printf(TEXT("DLSSAutoExposure.%d"), Val));
			Toggle->AddSlot().FillWidth(1.f).Padding(2, 0)
			[
				SNew(SButton).Tag(BtnTag).ButtonStyle(&ButtonStyle).HAlign(HAlign_Center).VAlign(VAlign_Center)
				.ButtonColorAndOpacity_Lambda([this, Val] { return PendingDLSSAutoExposure == Val ? Amber : Tile; })
				.OnClicked_Lambda([this, Val] { PendingDLSSAutoExposure = Val; return FReply::Handled(); })
				[
					SNew(STextBlock)
					.Text(Val == 0 ? LOCTEXT("Off", "Выкл.") : LOCTEXT("On", "Вкл."))
					.Font(FCoreStyle::GetDefaultFontStyle("Bold", 11))
					.ColorAndOpacity_Lambda([this, Val] { return FSlateColor(PendingDLSSAutoExposure == Val ? Ink : Paper); })
				]
			];
		}
		Box->AddSlot().AutoHeight().Padding(0, 3)
		[
			SNew(SBox).HeightOverride(32)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
				[ SNew(SBox).WidthOverride(250)[ Label(LOCTEXT("DLSSAutoExpLabel", "Автоэкспозиция DLSS"), 13, Paper) ] ]
				+ SHorizontalBox::Slot().FillWidth(1.f)[ Toggle ]
			]
		];
	}

	// 5. DLSS Ray Reconstruction toggle + RR Version preset
	{
		const TSharedRef<SHorizontalBox> RRToggle = SNew(SHorizontalBox).IsEnabled(!bMaxFPS);
		for (int32 Val = 0; Val <= 1; ++Val)
		{
			const FName BtnTag(*FString::Printf(TEXT("DLSSRR.%d"), Val));
			RRToggle->AddSlot().FillWidth(1.f).Padding(2, 0)
			[
				SNew(SButton).Tag(BtnTag).ButtonStyle(&ButtonStyle).HAlign(HAlign_Center).VAlign(VAlign_Center)
				.ButtonColorAndOpacity_Lambda([this, Val] { return PendingDLSSRayReconstruction == Val ? Amber : Tile; })
				.OnClicked_Lambda([this, Val] { PendingDLSSRayReconstruction = Val; return FReply::Handled(); })
				[
					SNew(STextBlock)
					.Text(Val == 0 ? LOCTEXT("Off", "Выкл.") : LOCTEXT("On", "Вкл."))
					.Font(FCoreStyle::GetDefaultFontStyle("Bold", 11))
					.ColorAndOpacity_Lambda([this, Val] { return FSlateColor(PendingDLSSRayReconstruction == Val ? Ink : Paper); })
				]
			];
		}
		Box->AddSlot().AutoHeight().Padding(0, 3)
		[
			SNew(SBox).HeightOverride(32)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
				[ SNew(SBox).WidthOverride(250)[ Label(LOCTEXT("DLSSRRLabel", "DLSS Ray Reconstruction"), 13, Paper) ] ]
				+ SHorizontalBox::Slot().FillWidth(1.f)[ RRToggle ]
			]
		];

		const TArray<FText> RRVersionLabels = {
			LOCTEXT("DLSSRRAuto", "Авто"),
			LOCTEXT("DLSSRRD", "Пресет D"),
			LOCTEXT("DLSSRRE", "Пресет E"),
			LOCTEXT("DLSSRRF", "Пресет F (RR2)")
		};
		const TSharedRef<SHorizontalBox> RRPresets = SNew(SHorizontalBox)
			.IsEnabled_Lambda([this] { return !bMaxFPS && PendingDLSSRayReconstruction != 0; });
		for (int32 Index = 0; Index < RRVersionLabels.Num(); ++Index)
		{
			const FName BtnTag(*FString::Printf(TEXT("DLSSRRVersion.%d"), Index));
			RRPresets->AddSlot().FillWidth(1.f).Padding(2, 0)
			[
				SNew(SButton).Tag(BtnTag).ButtonStyle(&ButtonStyle).HAlign(HAlign_Center).VAlign(VAlign_Center)
				.ButtonColorAndOpacity_Lambda([this, Index] { return PendingDLSSRRVersion == Index ? Amber : Tile; })
				.OnClicked_Lambda([this, Index] { PendingDLSSRRVersion = Index; return FReply::Handled(); })
				[
					SNew(STextBlock).Text(RRVersionLabels[Index]).Font(FCoreStyle::GetDefaultFontStyle("Bold", 11))
					.ColorAndOpacity_Lambda([this, Index] { return FSlateColor(PendingDLSSRRVersion == Index ? Ink : Paper); })
				]
			];
		}
		Box->AddSlot().AutoHeight().Padding(0, 3)
		[
			SNew(SBox).HeightOverride(30)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
				[ SNew(SBox).WidthOverride(250)[ Label(LOCTEXT("DLSSRRVerLabel", "Модель DLSS-RR"), 12, MutedPaper) ] ]
				+ SHorizontalBox::Slot().FillWidth(1.f)[ RRPresets ]
			]
		];

		if (!bDLSSRRSupported)
		{
			Box->AddSlot().AutoHeight().Padding(252, 1, 0, 0)
			[
				Label(LOCTEXT("DLSSRRHint", "Ray Reconstruction активируется только при D3D12, RTX GPU и включённой трассировке лучей."), 10, MutedPaper)
			];
		}
	}

	return Box;
}

TSharedRef<SWidget> SHuntGraphicsMenu::BuildFSRPanel()
{
	using namespace HuntGraphicsUI;
	const TSharedRef<SVerticalBox> Box = SNew(SVerticalBox);

	// 1. FSR Version / Provider selector
	{
		const TArray<FText> VersionLabels = {
			LOCTEXT("FSRVerAuto", "Авто"),
			LOCTEXT("FSRVer2", "FSR 2.x"),
			LOCTEXT("FSRVer3", "FSR 3.1"),
			LOCTEXT("FSRVer4", "FSR 4 (ML)")
		};
		const TSharedRef<SHorizontalBox> Options = SNew(SHorizontalBox).IsEnabled(!bMaxFPS);
		for (int32 Index = 0; Index < VersionLabels.Num(); ++Index)
		{
			const FName BtnTag(*FString::Printf(TEXT("FSRVersion.%d"), Index));
			Options->AddSlot().FillWidth(1.f).Padding(2, 0)
			[
				SNew(SButton).Tag(BtnTag).ButtonStyle(&ButtonStyle).HAlign(HAlign_Center).VAlign(VAlign_Center)
				.ButtonColorAndOpacity_Lambda([this, Index] { return PendingFSRVersion == Index ? Amber : Tile; })
				.OnClicked_Lambda([this, Index] { PendingFSRVersion = Index; return FReply::Handled(); })
				[
					SNew(STextBlock).Text(VersionLabels[Index]).Font(FCoreStyle::GetDefaultFontStyle("Bold", 11))
					.ColorAndOpacity_Lambda([this, Index] { return FSlateColor(PendingFSRVersion == Index ? Ink : Paper); })
				]
			];
		}
		Box->AddSlot().AutoHeight().Padding(0, 3)
		[
			SNew(SBox).HeightOverride(34)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
				[ SNew(SBox).WidthOverride(250)[ Label(LOCTEXT("FSRVersionLabel", "Версия AMD FSR"), 13, Paper) ] ]
				+ SHorizontalBox::Slot().FillWidth(1.f)[ Options ]
			]
		];

		Box->AddSlot().AutoHeight().Padding(252, 1, 0, 3)
		[
			SNew(STextBlock)
			.Font(FCoreStyle::GetDefaultFontStyle("Regular", 10))
			.ColorAndOpacity(MutedPaper)
			.Text_Lambda([this] { return GetFSRVersionDescriptionText(); })
		];
	}

	// 2. FSR Quality Mode
	{
		const TArray<FText> QualityLabels = {
			LOCTEXT("FSRNativeAA", "Native AA"),
			LOCTEXT("FSRQuality", "Качество"),
			LOCTEXT("FSRBalanced", "Баланс"),
			LOCTEXT("FSRPerf", "Произв."),
			LOCTEXT("FSRUltraPerf", "Ультра")
		};
		const TSharedRef<SHorizontalBox> Options = SNew(SHorizontalBox).IsEnabled(!bMaxFPS);
		for (int32 Index = 0; Index < QualityLabels.Num(); ++Index)
		{
			const FName BtnTag(*FString::Printf(TEXT("FSRQuality.%d"), Index));
			Options->AddSlot().FillWidth(1.f).Padding(2, 0)
			[
				SNew(SButton).Tag(BtnTag).ButtonStyle(&ButtonStyle).HAlign(HAlign_Center).VAlign(VAlign_Center)
				.ButtonColorAndOpacity_Lambda([this, Index] { return PendingFSRQuality == Index ? Amber : Tile; })
				.OnClicked_Lambda([this, Index] { PendingFSRQuality = Index; return FReply::Handled(); })
				[
					SNew(STextBlock).Text(QualityLabels[Index]).Font(FCoreStyle::GetDefaultFontStyle("Bold", 11))
					.ColorAndOpacity_Lambda([this, Index] { return FSlateColor(PendingFSRQuality == Index ? Ink : Paper); })
				]
			];
		}
		Box->AddSlot().AutoHeight().Padding(0, 3)
		[
			SNew(SBox).HeightOverride(34)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
				[ SNew(SBox).WidthOverride(250)[ Label(LOCTEXT("FSRQualityLabel", "Качество FSR"), 13, Paper) ] ]
				+ SHorizontalBox::Slot().FillWidth(1.f)[ Options ]
			]
		];
	}

	// 3. FSR RCAS Sharpness slider
	Box->AddSlot().AutoHeight().Padding(0, 3)
	[
		SNew(SBox).HeightOverride(34)
		[
			SNew(SHorizontalBox).IsEnabled(!bMaxFPS)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[ SNew(SBox).WidthOverride(250)[ Label(LOCTEXT("FSRSharpnessLabel", "Резкость RCAS (FSR)"), 13, Paper) ] ]
			+ SHorizontalBox::Slot().AutoWidth().Padding(2, 0)
			[
				SNew(SBox).WidthOverride(34)
				[
					SNew(SButton).Tag(TEXT("FSRSharpness.Dec")).ButtonStyle(&ButtonStyle)
					.ButtonColorAndOpacity(Tile).HAlign(HAlign_Center).VAlign(VAlign_Center)
					.OnClicked_Lambda([this]
					{
						PendingFSRSharpness = SnapSharpness(PendingFSRSharpness - UHuntGameUserSettings::SharpnessStep);
						return FReply::Handled();
					})
					[ Label(FText::FromString(TEXT("-")), 14, Paper, "Bold") ]
				]
			]
			+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center).Padding(10, 0)
			[
				SNew(SSlider).Tag(TEXT("FSRSharpness.Slider")).Style(&SliderStyle)
				.MinValue(UHuntGameUserSettings::MinSharpness)
				.MaxValue(UHuntGameUserSettings::MaxSharpness)
				.StepSize(UHuntGameUserSettings::SharpnessStep)
				.MouseUsesStep(true)
				.SliderBarColor(FLinearColor::White)
				.SliderHandleColor(FLinearColor::White)
				.Value_Lambda([this] { return PendingFSRSharpness; })
				.OnValueChanged_Lambda([this](float NewVal) { PendingFSRSharpness = SnapSharpness(NewVal); })
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(2, 0)
			[
				SNew(SBox).WidthOverride(34)
				[
					SNew(SButton).Tag(TEXT("FSRSharpness.Inc")).ButtonStyle(&ButtonStyle)
					.ButtonColorAndOpacity(Tile).HAlign(HAlign_Center).VAlign(VAlign_Center)
					.OnClicked_Lambda([this]
					{
						PendingFSRSharpness = SnapSharpness(PendingFSRSharpness + UHuntGameUserSettings::SharpnessStep);
						return FReply::Handled();
					})
					[ Label(FText::FromString(TEXT("+")), 14, Paper, "Bold") ]
				]
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(10, 0, 0, 0)
			[
				SNew(SBox).WidthOverride(54)
				[
					SNew(STextBlock)
					.Font(FCoreStyle::GetDefaultFontStyle("Bold", 12))
					.ColorAndOpacity(Amber)
					.Justification(ETextJustify::Right)
					.Text_Lambda([this] { return FText::FromString(FString::Printf(TEXT("%.2f"), PendingFSRSharpness)); })
				]
			]
		]
	];

	// 4. FSR Frame Generation (Frame Interpolation)
	{
		const TSharedRef<SHorizontalBox> FGToggle = SNew(SHorizontalBox)
			.IsEnabled_Lambda([this] { return !bMaxFPS && PendingFSRVersion != static_cast<int32>(EHuntFSRVersion::FSR2); });
		for (int32 Val = 0; Val <= 1; ++Val)
		{
			const FName BtnTag(*FString::Printf(TEXT("FSRFrameGen.%d"), Val));
			FGToggle->AddSlot().FillWidth(1.f).Padding(2, 0)
			[
				SNew(SButton).Tag(BtnTag).ButtonStyle(&ButtonStyle).HAlign(HAlign_Center).VAlign(VAlign_Center)
				.ButtonColorAndOpacity_Lambda([this, Val] { return PendingFSRFrameGeneration == Val ? Amber : Tile; })
				.OnClicked_Lambda([this, Val] { PendingFSRFrameGeneration = Val; return FReply::Handled(); })
				[
					SNew(STextBlock)
					.Text(Val == 0 ? LOCTEXT("Off", "Выкл.") : LOCTEXT("On", "Вкл."))
					.Font(FCoreStyle::GetDefaultFontStyle("Bold", 11))
					.ColorAndOpacity_Lambda([this, Val] { return FSlateColor(PendingFSRFrameGeneration == Val ? Ink : Paper); })
				]
			];
		}
		Box->AddSlot().AutoHeight().Padding(0, 3)
		[
			SNew(SBox).HeightOverride(32)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
				[ SNew(SBox).WidthOverride(250)[ Label(LOCTEXT("FSRFrameGenLabel", "Генерация кадров FSR"), 13, Paper) ] ]
				+ SHorizontalBox::Slot().FillWidth(1.f)[ FGToggle ]
			]
		];
	}

	// 5. FSR Auto Exposure
	{
		const TSharedRef<SHorizontalBox> AEToggle = SNew(SHorizontalBox).IsEnabled(!bMaxFPS);
		for (int32 Val = 0; Val <= 1; ++Val)
		{
			const FName BtnTag(*FString::Printf(TEXT("FSRAutoExposure.%d"), Val));
			AEToggle->AddSlot().FillWidth(1.f).Padding(2, 0)
			[
				SNew(SButton).Tag(BtnTag).ButtonStyle(&ButtonStyle).HAlign(HAlign_Center).VAlign(VAlign_Center)
				.ButtonColorAndOpacity_Lambda([this, Val] { return PendingFSRAutoExposure == Val ? Amber : Tile; })
				.OnClicked_Lambda([this, Val] { PendingFSRAutoExposure = Val; return FReply::Handled(); })
				[
					SNew(STextBlock)
					.Text(Val == 0 ? LOCTEXT("Off", "Выкл.") : LOCTEXT("On", "Вкл."))
					.Font(FCoreStyle::GetDefaultFontStyle("Bold", 11))
					.ColorAndOpacity_Lambda([this, Val] { return FSlateColor(PendingFSRAutoExposure == Val ? Ink : Paper); })
				]
			];
		}
		Box->AddSlot().AutoHeight().Padding(0, 3)
		[
			SNew(SBox).HeightOverride(32)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
				[ SNew(SBox).WidthOverride(250)[ Label(LOCTEXT("FSRAutoExpLabel", "Автоэкспозиция FSR"), 13, Paper) ] ]
				+ SHorizontalBox::Slot().FillWidth(1.f)[ AEToggle ]
			]
		];
	}

	return Box;
}

TSharedRef<SWidget> SHuntGraphicsMenu::BuildGraphicsAndControlsTab()
{
	using namespace HuntGraphicsUI;
	const FSlateBrush* White = FCoreStyle::Get().GetBrush("WhiteBrush");
	const TSharedRef<SVerticalBox> Rows = SNew(SVerticalBox);
	const TArray<FText> Levels = {
		LOCTEXT("Low", "Низко"), LOCTEXT("Medium", "Средне"), LOCTEXT("High", "Высоко"),
		LOCTEXT("Epic", "Ультра"), LOCTEXT("Cinematic", "Кино")
	};

	auto AddRow = [this, &Rows](FText Title, int32& Value, const TArray<FText>& Choices, bool bEnabled = true,
		const TArray<int32>& Values = {}, FName TagPrefix = NAME_None)
	{
		const TSharedRef<SHorizontalBox> Options = SNew(SHorizontalBox).IsEnabled(bEnabled);
		if (!bEnabled)
		{
			Options->AddSlot().HAlign(HAlign_Center).VAlign(VAlign_Center)
			[ Label(LOCTEXT("PresetOnly", "Задано в Max FPS"), 11, Paper) ];
		}
		for (int32 Index = 0; bEnabled && Index < Choices.Num(); ++Index)
		{
			const int32 Choice = Values.IsEmpty() ? Index : Values[Index];
			const FName ButtonTag = TagPrefix.IsNone()
				? NAME_None
				: FName(*FString::Printf(TEXT("%s.%d"), *TagPrefix.ToString(), Choice));
			Options->AddSlot().FillWidth(1.f).Padding(2, 0)
			[
				SNew(SButton).ButtonStyle(&ButtonStyle).HAlign(HAlign_Center).VAlign(VAlign_Center)
				.Tag(ButtonTag)
				.ButtonColorAndOpacity_Lambda([&Value, Choice] { return Value == Choice ? Amber : Tile; })
				.OnClicked_Lambda([&Value, Choice] { Value = Choice; return FReply::Handled(); })
				[
					SNew(STextBlock).Text(Choices[Index]).Font(FCoreStyle::GetDefaultFontStyle("Bold", 11))
					.ColorAndOpacity_Lambda([&Value, Choice] { return FSlateColor(Value == Choice ? Ink : Paper); })
				]
			];
		}
		Rows->AddSlot().AutoHeight().Padding(0, 4)
		[
			SNew(SBox).HeightOverride(36)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
				[ SNew(SBox).WidthOverride(250)[ Label(Title, 13, Paper) ] ]
				+ SHorizontalBox::Slot().FillWidth(1.f)[ Options ]
			]
		];
	};

	auto AddSensitivityRow = [this, &Rows](FText Title, float& Value, FName TagPrefix)
	{
		const FName DecTag(*FString::Printf(TEXT("%s.Dec"), *TagPrefix.ToString()));
		const FName IncTag(*FString::Printf(TEXT("%s.Inc"), *TagPrefix.ToString()));
		const FName SliderTag(*FString::Printf(TEXT("%s.Slider"), *TagPrefix.ToString()));
		Rows->AddSlot().AutoHeight().Padding(0, 4)
		[
			SNew(SBox).HeightOverride(36)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
				[ SNew(SBox).WidthOverride(250)[ Label(Title, 13, Paper) ] ]
				+ SHorizontalBox::Slot().AutoWidth().Padding(2, 0)
				[
					SNew(SBox).WidthOverride(36)
					[
						SNew(SButton).Tag(DecTag).ButtonStyle(&ButtonStyle)
						.ButtonColorAndOpacity(Tile).HAlign(HAlign_Center).VAlign(VAlign_Center)
						.OnClicked_Lambda([&Value]
						{
							Value = SnapSensitivity(Value - UHuntGameUserSettings::MouseSensitivityStep);
							return FReply::Handled();
						})
						[ Label(FText::FromString(TEXT("-")), 14, Paper, "Bold") ]
					]
				]
				+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center).Padding(10, 0)
				[
					SNew(SSlider).Tag(SliderTag).Style(&SliderStyle)
					.MinValue(UHuntGameUserSettings::MinMouseSensitivity)
					.MaxValue(UHuntGameUserSettings::MaxMouseSensitivity)
					.StepSize(UHuntGameUserSettings::MouseSensitivityStep)
					.MouseUsesStep(true)
					.SliderBarColor(FLinearColor::White)
					.SliderHandleColor(FLinearColor::White)
					.Value_Lambda([&Value] { return Value; })
					.OnValueChanged_Lambda([&Value](float NewValue) { Value = SnapSensitivity(NewValue); })
				]
				+ SHorizontalBox::Slot().AutoWidth().Padding(2, 0)
				[
					SNew(SBox).WidthOverride(36)
					[
						SNew(SButton).Tag(IncTag).ButtonStyle(&ButtonStyle)
						.ButtonColorAndOpacity(Tile).HAlign(HAlign_Center).VAlign(VAlign_Center)
						.OnClicked_Lambda([&Value]
						{
							Value = SnapSensitivity(Value + UHuntGameUserSettings::MouseSensitivityStep);
							return FReply::Handled();
						})
						[ Label(FText::FromString(TEXT("+")), 14, Paper, "Bold") ]
					]
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(10, 0, 0, 0)
				[
					SNew(SBox).WidthOverride(54)
					[
						SNew(STextBlock)
						.Font(FCoreStyle::GetDefaultFontStyle("Bold", 12))
						.ColorAndOpacity(Amber)
						.Justification(ETextJustify::Right)
						.Text_Lambda([&Value] { return FText::FromString(FString::Printf(TEXT("%.2f"), Value)); })
					]
				]
			]
		];
	};

	Rows->AddSlot().AutoHeight().Padding(0, 0, 0, 6)
	[ Label(LOCTEXT("GraphicsSection", "ГРАФИКА"), 10, Amber, "Bold") ];
	AddRow(LOCTEXT("Distance", "Дальность прорисовки"), PendingQuality.ViewDistanceQuality, Levels, !bMaxFPS);
	AddRow(LOCTEXT("Shadows", "Тени"), PendingQuality.ShadowQuality, Levels);
	AddRow(LOCTEXT("GI", "Глобальное освещение"), PendingQuality.GlobalIlluminationQuality, Levels, !bMaxFPS);
	AddRow(LOCTEXT("Reflections", "Отражения"), PendingQuality.ReflectionQuality, Levels, !bMaxFPS);
	AddRow(LOCTEXT("Textures", "Текстуры"), PendingQuality.TextureQuality, Levels);
	AddRow(LOCTEXT("Foliage", "Растительность"), PendingQuality.FoliageQuality, Levels);
	AddRow(LOCTEXT("GrassDistance", "Дальность травы"), PendingGrassDistance, Levels, true, {}, TEXT("GrassDistance"));
	AddRow(LOCTEXT("Effects", "Эффекты"), PendingQuality.EffectsQuality, Levels);
	AddRow(LOCTEXT("Post", "Постобработка"), PendingQuality.PostProcessQuality, Levels);

	Rows->AddSlot().AutoHeight().Padding(0, 12, 0, 10)
	[ SNew(SBox).HeightOverride(1)[ SNew(SBorder).BorderImage(White).BorderBackgroundColor(Divider) ] ];
	Rows->AddSlot().AutoHeight().Padding(0, 0, 0, 6)
	[ Label(LOCTEXT("ControlsSection", "УПРАВЛЕНИЕ"), 10, Amber, "Bold") ];
	AddSensitivityRow(LOCTEXT("MouseSensitivity", "Чувствительность мыши"), PendingMouseSensitivity, TEXT("MouseSens"));
	AddSensitivityRow(LOCTEXT("AimMouseSensitivity", "Чувствительность в прицеле"), PendingAimMouseSensitivity, TEXT("AimMouseSens"));

	return Rows;
}

void SHuntGraphicsMenu::RefreshSupportedResolutions()
{
	AvailableResolutions = UHuntGameUserSettings::GetSupportedDisplayResolutions(
		EWindowMode::ConvertIntToWindowMode(PendingWindowMode),
		PendingResolution);
}

void SHuntGraphicsMenu::StepResolution(int32 Delta)
{
	if (AvailableResolutions.IsEmpty())
	{
		RefreshSupportedResolutions();
	}
	if (AvailableResolutions.IsEmpty())
	{
		return;
	}

	int32 CurrentIndex = AvailableResolutions.IndexOfByKey(PendingResolution);
	if (CurrentIndex == INDEX_NONE)
	{
		CurrentIndex = AvailableResolutions.Num() - 1;
	}
	const int32 NextIndex = (CurrentIndex + Delta + AvailableResolutions.Num()) % AvailableResolutions.Num();
	PendingResolution = AvailableResolutions[NextIndex];
}

void SHuntGraphicsMenu::SelectWindowMode(int32 WindowModeValue)
{
	PendingWindowMode = WindowModeValue;
	RefreshSupportedResolutions();
}

FText SHuntGraphicsMenu::GetCurrentResolutionText() const
{
	const FString Aspect = HuntGraphicsUI::FormatAspectRatio(PendingResolution);
	return Aspect.IsEmpty()
		? FText::FromString(FString::Printf(TEXT("%d × %d"), PendingResolution.X, PendingResolution.Y))
		: FText::FromString(FString::Printf(TEXT("%d × %d  (%s)"), PendingResolution.X, PendingResolution.Y, *Aspect));
}

FText SHuntGraphicsMenu::GetDisplayHintText() const
{
	const EWindowMode::Type Mode = EWindowMode::ConvertIntToWindowMode(PendingWindowMode);
	if (Mode == EWindowMode::WindowedFullscreen)
	{
		return FText::FromString(FString::Printf(
			TEXT("В режиме «Без рамок» окно занимает весь экран (%d × %d); выбранное разрешение сохраняется для оконного и полноэкранного режимов."),
			DesktopResolution.X,
			DesktopResolution.Y));
	}
	if (GIsEditor)
	{
		return LOCTEXT("PIEDisplayHint", "В редакторе PIE размер окна редактора не меняется; разрешение и режим экрана сохранятся для запуска игры.");
	}
	return FText::GetEmpty();
}

FText SHuntGraphicsMenu::GetUpscalerStatusText() const
{
	switch (static_cast<EHuntUpscalerMethod>(PendingUpscaler))
	{
	case EHuntUpscalerMethod::Off:
		return LOCTEXT("StatusOff", "Нативное разрешение 100%, стандартное сглаживание TAA");
	case EHuntUpscalerMethod::TSR:
		return LOCTEXT("StatusTSR", "Встроенный апскейлер Unreal Engine 5.9 (Temporal Super Resolution)");
	case EHuntUpscalerMethod::DLSS:
		if (bDLSSSupported)
		{
			return DLSSPluginVersion.IsEmpty()
				? LOCTEXT("StatusDLSSOk", "NVIDIA DLSS активен и поддерживается текущим GPU")
				: FText::FromString(FString::Printf(TEXT("NVIDIA DLSS поддерживается (плагин %s)"), *DLSSPluginVersion));
		}
		if (bDLSSPluginInstalled)
		{
			return DLSSPluginVersion.IsEmpty()
				? LOCTEXT("StatusDLSSFallback", "Плагин DLSS установлен, но GPU/режим не поддерживает DLSS — сработает резервный TSR")
				: FText::FromString(FString::Printf(TEXT("Плагин DLSS %s установлен, но недоступен на текущем GPU/режиме — резервный TSR"), *DLSSPluginVersion));
		}
		return LOCTEXT("StatusDLSSMissing", "Плагин NVIDIA DLSS не установлен — сработает резервный TSR");
	case EHuntUpscalerMethod::FSR:
		if (bFSRPluginAvailable)
		{
			return FSRPluginVersion.IsEmpty()
				? LOCTEXT("StatusFSROk", "AMD FidelityFX FSR активен и готов к работе")
				: FText::FromString(FString::Printf(TEXT("AMD FidelityFX FSR обнаружен (%s)"), *FSRPluginVersion));
		}
		return LOCTEXT("StatusFSRMissing", "Плагин AMD FSR не установлен — активен резервный TSR с масштабом FSR (настройки сохраняются)");
	default:
		return FText::GetEmpty();
	}
}

FLinearColor SHuntGraphicsMenu::GetUpscalerStatusColor() const
{
	using namespace HuntGraphicsUI;
	switch (static_cast<EHuntUpscalerMethod>(PendingUpscaler))
	{
	case EHuntUpscalerMethod::DLSS:
		return bDLSSSupported ? StatusOk : StatusWarn;
	case EHuntUpscalerMethod::FSR:
		return bFSRPluginAvailable ? StatusOk : StatusWarn;
	default:
		return MutedPaper;
	}
}

FText SHuntGraphicsMenu::GetInternalResolutionText() const
{
	const EWindowMode::Type Mode = EWindowMode::ConvertIntToWindowMode(PendingWindowMode);
	const FIntPoint OutputRes = (Mode == EWindowMode::WindowedFullscreen && DesktopResolution.X > 0 && DesktopResolution.Y > 0)
		? DesktopResolution
		: PendingResolution;

	float ScalePercent = 100.0f;
	switch (static_cast<EHuntUpscalerMethod>(PendingUpscaler))
	{
	case EHuntUpscalerMethod::Off:
		ScalePercent = 100.0f;
		break;
	case EHuntUpscalerMethod::TSR:
		ScalePercent = UHuntGameUserSettings::GetTSRScreenPercentageForQuality(
			static_cast<EHuntTSRQualityMode>(PendingTSRQuality), PendingTSRScreenPercentage);
		break;
	case EHuntUpscalerMethod::DLSS:
		ScalePercent = UHuntGameUserSettings::GetDLSSScreenPercentageForQuality(
			static_cast<EHuntDLSSQualityMode>(PendingDLSSQuality), OutputRes);
		break;
	case EHuntUpscalerMethod::FSR:
		ScalePercent = UHuntGameUserSettings::GetFSRScreenPercentageForQuality(
			static_cast<EHuntFSRQualityMode>(PendingFSRQuality));
		break;
	default:
		break;
	}

	const int32 InternalX = FMath::Max(1, FMath::RoundToInt(static_cast<float>(OutputRes.X) * ScalePercent * 0.01f));
	const int32 InternalY = FMath::Max(1, FMath::RoundToInt(static_cast<float>(OutputRes.Y) * ScalePercent * 0.01f));
	return FText::FromString(FString::Printf(TEXT("Рендер: %d×%d (%.0f%%)"), InternalX, InternalY, ScalePercent));
}

FText SHuntGraphicsMenu::GetDLSSVersionDescriptionText() const
{
	switch (static_cast<EHuntDLSSVersion>(PendingDLSSVersion))
	{
	case EHuntDLSSVersion::Auto:
		return LOCTEXT("DLSSDescAuto", "Авто: выбор пресета по умолчанию из SDK / настроек проекта.");
	case EHuntDLSSVersion::DLSS3_PresetE:
		return LOCTEXT("DLSSDesc3E", "DLSS 3.x CNN (Preset E): облегчённая CNN-модель с минимальной нагрузкой на GPU.");
	case EHuntDLSSVersion::DLSS3_PresetF:
		return LOCTEXT("DLSSDesc3F", "DLSS 3.x CNN (Preset F): классический пресет для DLAA и Ultra Performance.");
	case EHuntDLSSVersion::DLSS4_PresetJ:
		return LOCTEXT("DLSSDesc4J", "DLSS 4.0 Transformer (Preset J): минимум шлейфов в движении, возможно лёгкое мерцание листвы.");
	case EHuntDLSSVersion::DLSS4_PresetK:
		return LOCTEXT("DLSSDesc4K", "DLSS 4.0 Transformer (Preset K): рекомендуемый баланс чёткости хвои и производительности (по умолчанию).");
	case EHuntDLSSVersion::DLSS45_PresetL:
		return LOCTEXT("DLSSDesc45L", "DLSS 4.5 Transformer v2 (Preset L): максимальная резкость и стабильность (оптимально для RTX 40/50).");
	case EHuntDLSSVersion::DLSS45_PresetM:
		return LOCTEXT("DLSSDesc45M", "DLSS 4.5 Transformer v2 (Preset M): качество уровня DLSS 4.5 со скоростью, близкой к Preset K.");
	default:
		return FText::GetEmpty();
	}
}

FText SHuntGraphicsMenu::GetFSRVersionDescriptionText() const
{
	switch (static_cast<EHuntFSRVersion>(PendingFSRVersion))
	{
	case EHuntFSRVersion::Auto:
		return LOCTEXT("FSRDescAuto", "Авто: выбор максимальной доступной версии плагина AMD FidelityFX (FSR 4 -> FSR 3.1 -> FSR 2.x).");
	case EHuntFSRVersion::FSR2:
		return LOCTEXT("FSRDesc2", "FSR 2.x: классический аналитический апскейлинг без генерации кадров.");
	case EHuntFSRVersion::FSR3:
		return LOCTEXT("FSRDesc3", "FSR 3.1: аналитический временной апскейлинг с поддержкой генерации кадров (Frame Interpolation).");
	case EHuntFSRVersion::FSR4:
		return LOCTEXT("FSRDesc4", "FSR 4 (ML): нейросетевой апскейлинг AMD с автоматическим откатом на FSR 3.1 на старых GPU.");
	default:
		return FText::GetEmpty();
	}
}

TSharedRef<SWidget> SHuntGraphicsMenu::BuildWeatherTab()
{
	using namespace HuntGraphicsUI;

	if (!WeatherSubsystem.IsValid())
	{
		return SNew(SBox)
			.HeightOverride(200)
			.HAlign(HAlign_Center)
			.VAlign(VAlign_Center)
			[
				Label(LOCTEXT("WeatherUnavailable", "Управление погодой и временем доступно во время игры"), 13, MutedPaper)
			];
	}

	const TSharedRef<SVerticalBox> Rows = SNew(SVerticalBox);

	auto AddSliderRow = [this, &Rows](
		const FText& Title,
		FName SliderTag,
		float MinVal,
		float MaxVal,
		float StepVal,
		bool bMouseUsesStep,
		TFunction<float()> GetVal,
		TFunction<void(float)> SetVal,
		TFunction<FText()> GetReadout,
		TSharedPtr<SWidget> TrailingWidget = nullptr)
	{
		const TSharedRef<SHorizontalBox> RowBox = SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[ SNew(SBox).WidthOverride(220)[ Label(Title, 13, Paper) ] ]
			+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center).Padding(4, 0, 12, 0)
			[
				SNew(SSlider)
				.Tag(SliderTag)
				.Style(&SliderStyle)
				.MinValue(MinVal)
				.MaxValue(MaxVal)
				.StepSize(StepVal)
				.MouseUsesStep(bMouseUsesStep)
				.RequiresControllerLock(false)
				.PreventThrottling(true)
				.Value_Lambda(MoveTemp(GetVal))
				.OnValueChanged_Lambda(MoveTemp(SetVal))
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[
				SNew(SBox).WidthOverride(104).HAlign(HAlign_Right)
				[
					SNew(STextBlock)
					.Font(FCoreStyle::GetDefaultFontStyle("Bold", 12))
					.ColorAndOpacity(Amber)
					.Text_Lambda(MoveTemp(GetReadout))
				]
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(10, 0, 0, 0)
			[
				SNew(SBox).WidthOverride(74).HeightOverride(28)
				[
					TrailingWidget.IsValid() ? TrailingWidget.ToSharedRef() : SNullWidget::NullWidget
				]
			];

		Rows->AddSlot().AutoHeight().Padding(0, 3)
		[ SNew(SBox).HeightOverride(34)[ RowBox ] ];
	};

	// 1. Time of Day slider (00:00 .. 23:57)
	AddSliderRow(
		LOCTEXT("TimeOfDay", "Время суток"),
		TEXT("SliderTimeOfDay"),
		0.0f,
		23.95f,
		0.05f,
		false,
		[this] { return PendingTimeHours; },
		[this](float InVal)
		{
			PendingTimeHours = FMath::Clamp(InVal, 0.0f, 23.95f);
			if (UHuntWeatherSubsystem* Weather = WeatherSubsystem.Get())
			{
				Weather->SetTimeOfDay(PendingTimeHours, PendingTimeScale);
			}
		},
		[this]
		{
			if (const UHuntWeatherSubsystem* Weather = WeatherSubsystem.Get())
			{
				const float Elev = Weather->GetWeatherSnapshot().SunElevationDeg;
				return FText::FromString(FString::Printf(
					TEXT("%s (%+.0f°)"),
					*FormatClockHours(PendingTimeHours).ToString(),
					Elev));
			}
			return FormatClockHours(PendingTimeHours);
		});

	// 2. Quick Time of Day presets
	{
		struct FTimePreset
		{
			FName Tag;
			FText LabelText;
			float Hours;
		};
		const TArray<FTimePreset> TimePresets = {
			{ TEXT("TimePreset.Sunrise"), LOCTEXT("TimeSunrise", "Рассвет"), 6.5f },
			{ TEXT("TimePreset.Morning"), LOCTEXT("TimeMorning", "Утро"), 10.0f },
			{ TEXT("TimePreset.Noon"), LOCTEXT("TimeNoon", "Полдень"), 13.0f },
			{ TEXT("TimePreset.Golden"), LOCTEXT("TimeGolden", "Закат"), 17.25f },
			{ TEXT("TimePreset.Twilight"), LOCTEXT("TimeTwilight", "Сумерки"), 18.25f },
			{ TEXT("TimePreset.Night"), LOCTEXT("TimeNight", "Ночь"), 23.0f }
		};

		const TSharedRef<SHorizontalBox> QuickTimes = SNew(SHorizontalBox);
		for (const FTimePreset& Preset : TimePresets)
		{
			const float PresetHours = Preset.Hours;
			QuickTimes->AddSlot().FillWidth(1.f).Padding(2, 0)
			[
				SNew(SButton)
				.Tag(Preset.Tag)
				.ButtonStyle(&ButtonStyle)
				.HAlign(HAlign_Center)
				.VAlign(VAlign_Center)
				.ButtonColorAndOpacity_Lambda([this, PresetHours]
				{
					return FMath::Abs(PendingTimeHours - PresetHours) < 0.12f ? Amber : Tile;
				})
				.OnClicked_Lambda([this, PresetHours]
				{
					PendingTimeHours = PresetHours;
					if (UHuntWeatherSubsystem* Weather = WeatherSubsystem.Get())
					{
						Weather->SetTimeOfDay(PendingTimeHours, PendingTimeScale);
					}
					return FReply::Handled();
				})
				[
					SNew(STextBlock)
					.Text(Preset.LabelText)
					.Font(FCoreStyle::GetDefaultFontStyle("Bold", 11))
					.ColorAndOpacity_Lambda([this, PresetHours]
					{
						return FSlateColor(FMath::Abs(PendingTimeHours - PresetHours) < 0.12f ? Ink : Paper);
					})
				]
			];
		}

		Rows->AddSlot().AutoHeight().Padding(0, 2, 0, 4)
		[
			SNew(SBox).HeightOverride(30)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
				[ SNew(SBox).WidthOverride(220)[ Label(LOCTEXT("QuickTime", "Быстрый выбор времени"), 11, MutedPaper) ] ]
				+ SHorizontalBox::Slot().FillWidth(1.f)[ QuickTimes ]
			]
		];
	}

	// 3. Time Speed slider + Pause/Run toggle
	AddSliderRow(
		LOCTEXT("TimeScale", "Скорость времени"),
		TEXT("SliderTimeScale"),
		0.0f,
		MaxTimeScaleSlider,
		1.0f,
		false,
		[this] { return bPendingTimeProgression ? PendingTimeScale : 0.0f; },
		[this](float InVal)
		{
			PendingTimeScale = FMath::Clamp(FMath::RoundToFloat(InVal), 0.0f, MaxTimeScaleSlider);
			bPendingTimeProgression = (PendingTimeScale > 0.5f);
			if (UHuntWeatherSubsystem* Weather = WeatherSubsystem.Get())
			{
				Weather->SetTimeProgressionEnabled(bPendingTimeProgression);
				Weather->SetTimeOfDay(PendingTimeHours, PendingTimeScale);
			}
		},
		[this]
		{
			const float EffectiveScale = bPendingTimeProgression ? PendingTimeScale : 0.0f;
			return FText::FromString(FString::Printf(TEXT("%.0f×"), EffectiveScale));
		},
		SNew(SButton)
		.Tag(TEXT("ToggleTimeProgression"))
		.ButtonStyle(&ButtonStyle)
		.HAlign(HAlign_Center)
		.VAlign(VAlign_Center)
		.ButtonColorAndOpacity_Lambda([this] { return bPendingTimeProgression ? Amber : Tile; })
		.OnClicked_Lambda([this]
		{
			bPendingTimeProgression = !bPendingTimeProgression;
			if (bPendingTimeProgression && PendingTimeScale < 1.0f)
			{
				PendingTimeScale = 12.0f;
			}
			if (UHuntWeatherSubsystem* Weather = WeatherSubsystem.Get())
			{
				Weather->SetTimeProgressionEnabled(bPendingTimeProgression);
				Weather->SetTimeOfDay(PendingTimeHours, PendingTimeScale);
			}
			return FReply::Handled();
		})
		[
			SNew(STextBlock)
			.Font(FCoreStyle::GetDefaultFontStyle("Bold", 11))
			.ColorAndOpacity_Lambda([this] { return FSlateColor(bPendingTimeProgression ? Ink : Paper); })
			.Text_Lambda([this] { return bPendingTimeProgression ? LOCTEXT("TimeRunningBtn", "Идёт") : LOCTEXT("TimePausedBtn", "Пауза"); })
		]);

	// 4. Weather Preset slider (0..7)
	auto SelectWeatherPreset = [this](int32 InIndex)
	{
		PendingWeatherIndex = FMath::Clamp(InIndex, 0, static_cast<int32>(EHuntWeatherType::Snow));
		PendingVisualOverrides = FHuntWeatherVisualOverrides();
		if (UHuntWeatherSubsystem* Weather = WeatherSubsystem.Get())
		{
			Weather->SetWeather(static_cast<EHuntWeatherType>(PendingWeatherIndex), 0.0f);
			SyncWeatherSlidersFromSubsystem();
		}
	};

	AddSliderRow(
		LOCTEXT("WeatherPreset", "Погода"),
		TEXT("SliderWeatherPreset"),
		0.0f,
		static_cast<float>(EHuntWeatherType::Snow),
		1.0f,
		true,
		[this] { return static_cast<float>(PendingWeatherIndex); },
		[SelectWeatherPreset](float InVal)
		{
			SelectWeatherPreset(FMath::RoundToInt(InVal));
		},
		[this] { return WeatherDisplayName(PendingWeatherIndex); });

	// 5. Weather Preset quick buttons (2 rows of 4 for single-click clarity)
	{
		const TSharedRef<SVerticalBox> PresetGrid = SNew(SVerticalBox);
		for (int32 RowIdx = 0; RowIdx < 2; ++RowIdx)
		{
			const TSharedRef<SHorizontalBox> PresetRow = SNew(SHorizontalBox);
			for (int32 ColIdx = 0; ColIdx < 4; ++ColIdx)
			{
				const int32 WeatherIdx = RowIdx * 4 + ColIdx;
				PresetRow->AddSlot().FillWidth(1.f).Padding(2, 0)
				[
					SNew(SButton)
					.Tag(FName(*FString::Printf(TEXT("WeatherPreset.%d"), WeatherIdx)))
					.ButtonStyle(&ButtonStyle)
					.HAlign(HAlign_Center)
					.VAlign(VAlign_Center)
					.ButtonColorAndOpacity_Lambda([this, WeatherIdx] { return PendingWeatherIndex == WeatherIdx ? Amber : Tile; })
					.OnClicked_Lambda([SelectWeatherPreset, WeatherIdx]
					{
						SelectWeatherPreset(WeatherIdx);
						return FReply::Handled();
					})
					[
						SNew(STextBlock)
						.Text(WeatherDisplayName(WeatherIdx))
						.Font(FCoreStyle::GetDefaultFontStyle("Bold", 11))
						.ColorAndOpacity_Lambda([this, WeatherIdx] { return FSlateColor(PendingWeatherIndex == WeatherIdx ? Ink : Paper); })
					]
				];
			}
			PresetGrid->AddSlot().AutoHeight().Padding(0, RowIdx == 0 ? 0 : 4, 0, 0)
			[ SNew(SBox).HeightOverride(30)[ PresetRow ] ];
		}

		Rows->AddSlot().AutoHeight().Padding(0, 2, 0, 6)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[ SNew(SBox).WidthOverride(220)[ Label(LOCTEXT("WeatherPresetsHint", "Пресеты погоды"), 11, MutedPaper) ] ]
			+ SHorizontalBox::Slot().FillWidth(1.f)[ PresetGrid ]
		];
	}

	// 6. Cloud Coverage slider (0..100%)
	AddSliderRow(
		LOCTEXT("CloudCoverage", "Облачность"),
		TEXT("SliderCloudCoverage"),
		0.0f,
		1.0f,
		0.01f,
		false,
		[this] { return PendingCloudCoverage; },
		[this](float InVal)
		{
			PendingCloudCoverage = FMath::Clamp(InVal, 0.0f, 1.0f);
			PendingVisualOverrides.bOverrideCloudCoverage = true;
			PendingVisualOverrides.CloudCoverage = PendingCloudCoverage;
			if (UHuntWeatherSubsystem* Weather = WeatherSubsystem.Get())
			{
				Weather->SetVisualOverrides(PendingVisualOverrides);
			}
		},
		[this] { return FText::FromString(FString::Printf(TEXT("%.0f%%"), PendingCloudCoverage * 100.0f)); });

	// 7. Fog Density slider (0..100% mapped quadratically to 0.0005..0.040)
	AddSliderRow(
		LOCTEXT("FogDensity", "Плотность тумана"),
		TEXT("SliderFogDensity"),
		0.0f,
		1.0f,
		0.01f,
		false,
		[this] { return PendingFogSlider; },
		[this](float InVal)
		{
			PendingFogSlider = FMath::Clamp(InVal, 0.0f, 1.0f);
			PendingVisualOverrides.bOverrideFogDensity = true;
			PendingVisualOverrides.FogDensity = FogDensityFromSlider(PendingFogSlider);
			if (UHuntWeatherSubsystem* Weather = WeatherSubsystem.Get())
			{
				Weather->SetVisualOverrides(PendingVisualOverrides);
			}
		},
		[this] { return FText::FromString(FString::Printf(TEXT("%.0f%%"), PendingFogSlider * 100.0f)); });

	// 8. Rain Intensity slider (0..100%)
	AddSliderRow(
		LOCTEXT("RainIntensity", "Сила дождя"),
		TEXT("SliderRainIntensity"),
		0.0f,
		1.0f,
		0.01f,
		false,
		[this] { return PendingRainIntensity; },
		[this](float InVal)
		{
			PendingRainIntensity = FMath::Clamp(InVal, 0.0f, 1.0f);
			PendingVisualOverrides.bOverrideRainIntensity = true;
			PendingVisualOverrides.RainIntensity = PendingRainIntensity;
			if (UHuntWeatherSubsystem* Weather = WeatherSubsystem.Get())
			{
				Weather->SetVisualOverrides(PendingVisualOverrides);
			}
		},
		[this] { return FText::FromString(FString::Printf(TEXT("%.0f%%"), PendingRainIntensity * 100.0f)); });

	// 9. Snow Intensity slider (0..100%)
	AddSliderRow(
		LOCTEXT("SnowIntensity", "Сила снега"),
		TEXT("SliderSnowIntensity"),
		0.0f,
		1.0f,
		0.01f,
		false,
		[this] { return PendingSnowIntensity; },
		[this](float InVal)
		{
			PendingSnowIntensity = FMath::Clamp(InVal, 0.0f, 1.0f);
			PendingVisualOverrides.bOverrideSnowIntensity = true;
			PendingVisualOverrides.SnowIntensity = PendingSnowIntensity;
			if (UHuntWeatherSubsystem* Weather = WeatherSubsystem.Get())
			{
				Weather->SetVisualOverrides(PendingVisualOverrides);
			}
		},
		[this] { return FText::FromString(FString::Printf(TEXT("%.0f%%"), PendingSnowIntensity * 100.0f)); });

	// 10. Wind Speed slider (0..25 m/s) + Auto button
	AddSliderRow(
		LOCTEXT("WindSpeed", "Скорость ветра"),
		TEXT("SliderWindSpeed"),
		0.0f,
		MaxWindSliderMps,
		0.5f,
		false,
		[this] { return PendingWindSpeedMps; },
		[this](float InVal)
		{
			PendingWindSpeedMps = FMath::Clamp(InVal, 0.0f, MaxWindSliderMps);
			bPendingWindOverride = true;
			if (UHuntWeatherSubsystem* Weather = WeatherSubsystem.Get())
			{
				Weather->SetWindOverride(PendingWindSpeedMps, PendingWindAzimuthDeg);
			}
		},
		[this] { return FText::FromString(FString::Printf(TEXT("%.1f м/с"), PendingWindSpeedMps)); },
		SNew(SButton)
		.Tag(TEXT("ClearWindOverride"))
		.ButtonStyle(&ButtonStyle)
		.HAlign(HAlign_Center)
		.VAlign(VAlign_Center)
		.ButtonColorAndOpacity_Lambda([this] { return !bPendingWindOverride ? Amber : Tile; })
		.OnClicked_Lambda([this]
		{
			bPendingWindOverride = false;
			if (UHuntWeatherSubsystem* Weather = WeatherSubsystem.Get())
			{
				Weather->ClearWindOverride();
				SyncWeatherSlidersFromSubsystem();
			}
			return FReply::Handled();
		})
		[
			SNew(STextBlock)
			.Text(LOCTEXT("WindAuto", "Авто"))
			.Font(FCoreStyle::GetDefaultFontStyle("Bold", 11))
			.ColorAndOpacity_Lambda([this] { return FSlateColor(!bPendingWindOverride ? Ink : Paper); })
		]);

	// 11. Wind Direction slider (0..360 deg)
	AddSliderRow(
		LOCTEXT("WindDirection", "Направление ветра"),
		TEXT("SliderWindDirection"),
		0.0f,
		360.0f,
		5.0f,
		false,
		[this] { return PendingWindAzimuthDeg; },
		[this](float InVal)
		{
			PendingWindAzimuthDeg = FMath::Fmod(FMath::Fmod(InVal, 360.0f) + 360.0f, 360.0f);
			bPendingWindOverride = true;
			if (UHuntWeatherSubsystem* Weather = WeatherSubsystem.Get())
			{
				Weather->SetWindOverride(PendingWindSpeedMps, PendingWindAzimuthDeg);
			}
		},
		[this]
		{
			return FText::FromString(FString::Printf(
				TEXT("%s %.0f°"),
				*CompassRuFromAzimuth(PendingWindAzimuthDeg).ToString(),
				PendingWindAzimuthDeg));
		});

	// 12. Dynamic weather toggle + Lightning + Reset overrides
	Rows->AddSlot().AutoHeight().Padding(0, 6, 0, 0)
	[
		SNew(SBox).HeightOverride(34)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[ SNew(SBox).WidthOverride(220)[ Label(LOCTEXT("DynamicWeather", "Автосмена погоды"), 13, Paper) ] ]
			+ SHorizontalBox::Slot().FillWidth(1.f).Padding(2, 0)
			[
				SNew(SButton)
				.Tag(TEXT("DynamicWeatherOff"))
				.ButtonStyle(&ButtonStyle)
				.HAlign(HAlign_Center)
				.VAlign(VAlign_Center)
				.ButtonColorAndOpacity_Lambda([this] { return !bPendingDynamicWeather ? Amber : Tile; })
				.OnClicked_Lambda([this]
				{
					bPendingDynamicWeather = false;
					if (UHuntWeatherSubsystem* Weather = WeatherSubsystem.Get())
					{
						Weather->SetDynamicWeatherEnabled(false);
					}
					return FReply::Handled();
				})
				[
					SNew(STextBlock)
					.Text(LOCTEXT("DynOff", "Выкл."))
					.Font(FCoreStyle::GetDefaultFontStyle("Bold", 11))
					.ColorAndOpacity_Lambda([this] { return FSlateColor(!bPendingDynamicWeather ? Ink : Paper); })
				]
			]
			+ SHorizontalBox::Slot().FillWidth(1.f).Padding(2, 0)
			[
				SNew(SButton)
				.Tag(TEXT("DynamicWeatherOn"))
				.ButtonStyle(&ButtonStyle)
				.HAlign(HAlign_Center)
				.VAlign(VAlign_Center)
				.ButtonColorAndOpacity_Lambda([this] { return bPendingDynamicWeather ? Amber : Tile; })
				.OnClicked_Lambda([this]
				{
					bPendingDynamicWeather = true;
					if (UHuntWeatherSubsystem* Weather = WeatherSubsystem.Get())
					{
						Weather->SetDynamicWeatherEnabled(true);
					}
					return FReply::Handled();
				})
				[
					SNew(STextBlock)
					.Text(LOCTEXT("DynOn", "Вкл."))
					.Font(FCoreStyle::GetDefaultFontStyle("Bold", 11))
					.ColorAndOpacity_Lambda([this] { return FSlateColor(bPendingDynamicWeather ? Ink : Paper); })
				]
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(10, 0, 4, 0)
			[
				SNew(SButton)
				.Tag(TEXT("TriggerLightning"))
				.ButtonStyle(&ButtonStyle)
				.ContentPadding(FMargin(16, 6))
				.ButtonColorAndOpacity(Tile)
				.OnClicked_Lambda([this]
				{
					if (UHuntWeatherSubsystem* Weather = WeatherSubsystem.Get())
					{
						Weather->TriggerLightningStrike();
					}
					return FReply::Handled();
				})
				[ Label(LOCTEXT("LightningBtn", "Молния"), 11, Paper, "Bold") ]
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(4, 0, 0, 0)
			[
				SNew(SButton)
				.Tag(TEXT("ResetWeatherOverrides"))
				.ButtonStyle(&ButtonStyle)
				.ContentPadding(FMargin(16, 6))
				.ButtonColorAndOpacity(Tile)
				.OnClicked_Lambda([this]
				{
					PendingVisualOverrides = FHuntWeatherVisualOverrides();
					bPendingWindOverride = false;
					if (UHuntWeatherSubsystem* Weather = WeatherSubsystem.Get())
					{
						Weather->ClearVisualOverrides();
						Weather->ClearWindOverride();
						SyncWeatherSlidersFromSubsystem();
					}
					return FReply::Handled();
				})
				[ Label(LOCTEXT("ResetOverridesBtn", "Сброс правок"), 11, Paper, "Bold") ]
			]
		]
	];

	return Rows;
}

void SHuntGraphicsMenu::SyncWeatherSlidersFromSubsystem()
{
	using namespace HuntGraphicsUI;
	const UHuntWeatherSubsystem* Weather = WeatherSubsystem.Get();
	if (!Weather)
	{
		return;
	}

	const FHuntWeatherSnapshot& Snap = Weather->GetWeatherSnapshot();
	PendingTimeHours = FMath::Clamp(Snap.TimeOfDayHours, 0.0f, 23.95f);
	PendingWeatherIndex = FMath::Clamp(static_cast<int32>(Snap.TargetWeather), 0, static_cast<int32>(EHuntWeatherType::Snow));
	PendingCloudCoverage = FMath::Clamp(Snap.CloudCoverage, 0.0f, 1.0f);
	PendingFogSlider = SliderFromFogDensity(Snap.FogDensity);
	PendingRainIntensity = FMath::Clamp(Snap.RainIntensity, 0.0f, 1.0f);
	PendingSnowIntensity = FMath::Clamp(Snap.SnowIntensity, 0.0f, 1.0f);
	PendingWindSpeedMps = FMath::Clamp(Snap.WindSpeedMps, 0.0f, MaxWindSliderMps);
	PendingWindAzimuthDeg = FMath::Fmod(FMath::Fmod(Snap.WindAzimuthDeg, 360.0f) + 360.0f, 360.0f);
}

void SHuntGraphicsMenu::ApplyWeatherPreview()
{
	UHuntWeatherSubsystem* Weather = WeatherSubsystem.Get();
	if (!Weather)
	{
		return;
	}

	Weather->SetDynamicWeatherEnabled(bPendingDynamicWeather);
	Weather->SetTimeProgressionEnabled(bPendingTimeProgression);
	Weather->SetTimeOfDay(PendingTimeHours, PendingTimeScale);

	if (bPendingWindOverride)
	{
		Weather->SetWindOverride(PendingWindSpeedMps, PendingWindAzimuthDeg);
	}
	else
	{
		Weather->ClearWindOverride();
	}

	if (PendingVisualOverrides.HasAnyOverride())
	{
		Weather->SetVisualOverrides(PendingVisualOverrides);
	}
	else
	{
		Weather->ClearVisualOverrides();
	}
}

void SHuntGraphicsMenu::RestoreInitialWeatherState()
{
	UHuntWeatherSubsystem* Weather = WeatherSubsystem.Get();
	if (!bHasInitialWeather || !Weather)
	{
		return;
	}

	Weather->ImportSaveState(InitialWeatherState);
	Weather->SetTimeOfDay(InitialWeatherState.TimeOfDayHours, InitialTimeScale);
	Weather->SetTimeProgressionEnabled(InitialWeatherState.bTimeProgressionEnabled);
	Weather->SetDynamicWeatherEnabled(InitialWeatherState.bDynamicWeatherEnabled);

	if (bInitialWindOverride)
	{
		Weather->SetWindOverride(InitialWindSpeedMps, InitialWindAzimuthDeg);
	}
	else
	{
		Weather->ClearWindOverride();
	}

	if (InitialVisualOverrides.HasAnyOverride())
	{
		Weather->SetVisualOverrides(InitialVisualOverrides);
	}
	else
	{
		Weather->ClearVisualOverrides();
	}
}

FReply SHuntGraphicsMenu::OnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& Event)
{
	if (Event.GetKey() == EKeys::Escape || Event.GetKey() == EKeys::F10)
	{
		return Event.IsRepeat() ? FReply::Handled() : Cancel();
	}
	return SCompoundWidget::OnPreviewKeyDown(Geometry, Event);
}

FReply SHuntGraphicsMenu::Apply()
{
	ApplyWeatherPreview();

	if (UGameUserSettings* Settings = UGameUserSettings::GetGameUserSettings())
	{
		const EWindowMode::Type TargetWindowMode = EWindowMode::ConvertIntToWindowMode(PendingWindowMode);
		const FIntPoint SafeResolution = UHuntGameUserSettings::ResolveSafeDisplayResolution(PendingResolution, TargetWindowMode);
		Settings->SetFullscreenMode(TargetWindowMode);
		Settings->SetScreenResolution(SafeResolution);

		UHuntGameUserSettings* HuntSettings = Cast<UHuntGameUserSettings>(Settings);
		if (HuntSettings)
		{
			HuntSettings->SetGrassDistanceQuality(PendingGrassDistance);
			HuntSettings->SetMouseSensitivity(PendingMouseSensitivity);
			HuntSettings->SetAimMouseSensitivity(PendingAimMouseSensitivity);

			HuntSettings->SetUpscalerMethod(static_cast<EHuntUpscalerMethod>(PendingUpscaler));
			HuntSettings->SetDLSSQualityMode(static_cast<EHuntDLSSQualityMode>(PendingDLSSQuality));
			HuntSettings->SetDLSSVersion(static_cast<EHuntDLSSVersion>(PendingDLSSVersion));
			HuntSettings->SetDLSSSharpness(PendingDLSSSharpness);
			HuntSettings->SetDLSSAutoExposureEnabled(PendingDLSSAutoExposure != 0);
			HuntSettings->SetDLSSRayReconstructionEnabled(PendingDLSSRayReconstruction != 0);
			HuntSettings->SetDLSSRRVersion(static_cast<EHuntDLSSRRVersion>(PendingDLSSRRVersion));

			HuntSettings->SetFSRVersion(static_cast<EHuntFSRVersion>(PendingFSRVersion));
			HuntSettings->SetFSRQualityMode(static_cast<EHuntFSRQualityMode>(PendingFSRQuality));
			HuntSettings->SetFSRSharpness(PendingFSRSharpness);
			HuntSettings->SetFSRFrameGenerationEnabled(PendingFSRFrameGeneration != 0);
			HuntSettings->SetFSRAutoExposureEnabled(PendingFSRAutoExposure != 0);

			HuntSettings->SetTSRQualityMode(static_cast<EHuntTSRQualityMode>(PendingTSRQuality));
			HuntSettings->SetTSRScreenPercentage(PendingTSRScreenPercentage);

			HuntSettings->ApplyDisplaySettings(false);
		}
		else if (!GIsEditor && !IsRunningCommandlet())
		{
			Settings->ApplyResolutionSettings(false);
			Settings->ConfirmVideoMode();
		}

		Settings->ScalabilityQuality = PendingQuality;
		if (bMaxFPS)
		{
			// ApplyNonResolutionSettings would reinstate the user's saved FPS cap.
			Scalability::SetQualityLevels(PendingQuality);
			if (HuntSettings)
			{
				HuntSettings->ApplyGrassDistanceScale();
			}
			UHuntGameUserSettings::FlushConsoleVariableSinksSafely();
		}
		else
		{
			Settings->SetFrameRateLimit(PendingLimit);
			Settings->SetVSyncEnabled(PendingVSync != 0);
			Settings->ApplyNonResolutionSettings();
		}
		Settings->SaveSettings();
		OnClose.ExecuteIfBound();
	}
	return FReply::Handled();
}

FReply SHuntGraphicsMenu::Cancel()
{
	RestoreInitialWeatherState();
	OnClose.ExecuteIfBound();
	return FReply::Handled();
}

#undef LOCTEXT_NAMESPACE
