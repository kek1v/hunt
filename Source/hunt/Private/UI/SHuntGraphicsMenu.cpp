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

	TSharedRef<STextBlock> Label(const FText& Text, int32 Size, FLinearColor Color, FName Weight = TEXT("Regular"))
	{
		return SNew(STextBlock).Text(Text).Font(FCoreStyle::GetDefaultFontStyle(Weight, Size)).ColorAndOpacity(Color);
	}

	float SnapSensitivity(float InValue)
	{
		const float Snapped = FMath::RoundToFloat(InValue / UHuntGameUserSettings::MouseSensitivityStep)
			* UHuntGameUserSettings::MouseSensitivityStep;
		return UHuntGameUserSettings::ClampMouseSensitivity(Snapped);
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
	ActiveTab = FMath::Clamp(Args._InitialTabIndex, 0, 1);

	bMaxFPS = FParse::Param(FCommandLine::Get(), TEXT("HuntMaxFPS"));
	PendingQuality = Scalability::GetQualityLevels();
	PendingLimit = bMaxFPS ? 0 : FMath::RoundToInt(Settings.GetFrameRateLimit());
	PendingVSync = !bMaxFPS && Settings.IsVSyncEnabled();
	if (const UHuntGameUserSettings* HuntSettings = Cast<UHuntGameUserSettings>(&Settings))
	{
		PendingGrassDistance = HuntSettings->GetGrassDistanceQuality();
		PendingMouseSensitivity = HuntSettings->GetMouseSensitivity();
		PendingAimMouseSensitivity = HuntSettings->GetAimMouseSensitivity();
	}
	else
	{
		PendingGrassDistance = UHuntGameUserSettings::DefaultGrassDistanceQuality;
		PendingMouseSensitivity = UHuntGameUserSettings::DefaultMouseSensitivity;
		PendingAimMouseSensitivity = UHuntGameUserSettings::DefaultMouseSensitivity;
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
			.ContentPadding(FMargin(18, 9))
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
			return ActiveTab == 1 ? FLinearColor(0.f, 0.f, 0.f, 0.24f) : FLinearColor(0.f, 0.f, 0.f, 0.53f);
		})
		.Padding(18)
		[
			SNew(SScaleBox).Stretch(EStretch::ScaleToFit).StretchDirection(EStretchDirection::DownOnly)
			[
				SNew(SBox).WidthOverride(860)
				[
					SNew(SBorder)
					.BorderImage(White)
					.BorderBackgroundColor_Lambda([this]
					{
						return ActiveTab == 1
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
								.Font(FCoreStyle::GetDefaultFontStyle("Bold", 26))
								.ColorAndOpacity(Paper)
								.Text_Lambda([this]
								{
									return ActiveTab == 1
										? LOCTEXT("TitleWeather", "Погода и время")
										: LOCTEXT("Title", "Графика");
								})
							]
							+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 8, 0)
							[ MakeTabButton(TEXT("TabGraphics"), LOCTEXT("TabGraphicsLabel", "Графика"), 0) ]
							+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
							[ MakeTabButton(TEXT("TabWeather"), LOCTEXT("TabWeatherLabel", "Погода и время"), 1) ]
						]
						+ SVerticalBox::Slot().AutoHeight()
						[
							SAssignNew(TabSwitcher, SWidgetSwitcher)
							.WidgetIndex(ActiveTab)
							+ SWidgetSwitcher::Slot()
							[ BuildGraphicsTab() ]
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
									if (ActiveTab == 1)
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

TSharedRef<SWidget> SHuntGraphicsMenu::BuildGraphicsTab()
{
	using namespace HuntGraphicsUI;

	const TSharedRef<SVerticalBox> Rows = SNew(SVerticalBox);
	const TArray<FText> Levels = {
		LOCTEXT("Low", "Низко"), LOCTEXT("Medium", "Средне"), LOCTEXT("High", "Высоко"),
		LOCTEXT("Epic", "Ультра"), LOCTEXT("Cinematic", "Кино")
	};

	// Only references to members of this widget are captured by the buttons and sliders.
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
				[ SNew(SBox).WidthOverride(260)[ Label(Title, 13, Paper) ] ]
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
				[ SNew(SBox).WidthOverride(260)[ Label(Title, 13, Paper) ] ]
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

	const FSlateBrush* White = FCoreStyle::Get().GetBrush("WhiteBrush");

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

	TArray<int32> Limits = { 30, 60, 90, 120, 144, 0 };
	Limits.AddUnique(PendingLimit);
	TArray<FText> LimitLabels;
	for (int32 FPS : Limits)
	{
		LimitLabels.Add(FPS == 0 ? LOCTEXT("Unlimited", "Без лим.") : FText::AsNumber(FPS));
	}
	AddRow(LOCTEXT("FrameRate", "Лимит FPS"), PendingLimit, LimitLabels, !bMaxFPS, Limits, TEXT("FrameLimit"));
	AddRow(LOCTEXT("VSync", "Вертикальная синхронизация"), PendingVSync,
		{ LOCTEXT("Off", "Выкл."), LOCTEXT("On", "Вкл.") }, !bMaxFPS);

	Rows->AddSlot().AutoHeight().Padding(0, 12, 0, 10)
	[ SNew(SBox).HeightOverride(1)[ SNew(SBorder).BorderImage(White).BorderBackgroundColor(Divider) ] ];
	Rows->AddSlot().AutoHeight().Padding(0, 0, 0, 6)
	[ Label(LOCTEXT("ControlsSection", "УПРАВЛЕНИЕ"), 10, Amber, "Bold") ];
	AddSensitivityRow(LOCTEXT("MouseSensitivity", "Чувствительность мыши"), PendingMouseSensitivity, TEXT("MouseSens"));
	AddSensitivityRow(LOCTEXT("AimMouseSensitivity", "Чувствительность в прицеле"), PendingAimMouseSensitivity, TEXT("AimMouseSens"));

	return Rows;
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
		UHuntGameUserSettings* HuntSettings = Cast<UHuntGameUserSettings>(Settings);
		if (HuntSettings)
		{
			HuntSettings->SetGrassDistanceQuality(PendingGrassDistance);
			HuntSettings->SetMouseSensitivity(PendingMouseSensitivity);
			HuntSettings->SetAimMouseSensitivity(PendingAimMouseSensitivity);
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
