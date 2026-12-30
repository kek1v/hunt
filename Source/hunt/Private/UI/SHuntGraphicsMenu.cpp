// Copyright Epic Games, Inc. All Rights Reserved.

#include "UI/SHuntGraphicsMenu.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Core/HuntGameUserSettings.h"
#include "GameFramework/GameUserSettings.h"
#include "Misc/CommandLine.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SSlider.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScaleBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "HuntGraphics"

namespace HuntGraphicsUI
{
	const FLinearColor Ink(0.012f, 0.024f, 0.020f);
	const FLinearColor Paper(0.94f, 0.93f, 0.83f);
	const FLinearColor Amber(0.96f, 0.61f, 0.19f);
	const FLinearColor Tile(0.051f, 0.081f, 0.066f);
	const FLinearColor Divider(0.14f, 0.20f, 0.17f);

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
}

void SHuntGraphicsMenu::Construct(const FArguments& Args, const UGameUserSettings& Settings)
{
	using namespace HuntGraphicsUI;
	OnClose = Args._OnClose;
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

	ButtonStyle.SetNormal(FSlateRoundedBoxBrush(FLinearColor::White, 4.f))
		.SetHovered(FSlateRoundedBoxBrush(FLinearColor::White, 4.f, Paper, 1.f))
		.SetPressed(FSlateRoundedBoxBrush(FLinearColor(0.7f, 0.7f, 0.7f), 4.f))
		.SetNormalPadding(FMargin(0)).SetPressedPadding(FMargin(0));

	FSlateRoundedBoxBrush BarNormal(Tile, 3.f, FVector2f(16.f, 6.f));
	FSlateRoundedBoxBrush BarHover(Divider, 3.f, FVector2f(16.f, 6.f));
	FSlateRoundedBoxBrush ThumbNormal(Amber, 4.f, FVector2f(14.f, 22.f));
	FSlateRoundedBoxBrush ThumbHover(Paper, 4.f, FVector2f(14.f, 22.f));
	SliderStyle.SetNormalBarImage(BarNormal)
		.SetHoveredBarImage(BarHover)
		.SetDisabledBarImage(BarNormal)
		.SetNormalThumbImage(ThumbNormal)
		.SetHoveredThumbImage(ThumbHover)
		.SetDisabledThumbImage(ThumbNormal)
		.SetBarThickness(6.f);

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

	ChildSlot
	[
		SNew(SBorder).BorderImage(White).BorderBackgroundColor(FLinearColor(0, 0, 0, 0.53f)).Padding(18)
		[
			SNew(SScaleBox).Stretch(EStretch::ScaleToFit).StretchDirection(EStretchDirection::DownOnly)
			[
				SNew(SBox).WidthOverride(840)
				[
					SNew(SBorder).BorderImage(White).BorderBackgroundColor(Ink).Padding(32, 24)
					[
						SNew(SVerticalBox)
						+ SVerticalBox::Slot().AutoHeight()
						[ Label(LOCTEXT("Heading", "HUNT   /   НАСТРОЙКИ"), 10, Amber, "Bold") ]
						+ SVerticalBox::Slot().AutoHeight().Padding(0, 4, 0, 12)
						[ Label(LOCTEXT("Title", "Настройки"), 24, Paper, "Bold") ]
						+ SVerticalBox::Slot().AutoHeight()[ Rows ]
						+ SVerticalBox::Slot().AutoHeight().Padding(0, 16, 0, 0)
						[
							SNew(SHorizontalBox)
							+ SHorizontalBox::Slot().VAlign(VAlign_Center).FillWidth(1)
							[ Label(bMaxFPS ? LOCTEXT("Locked", "Часть настроек графики задана режимом Max FPS")
								: LOCTEXT("Hint", "F10  /  Esc     Закрыть без сохранения"), 11, Paper) ]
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
	OnClose.ExecuteIfBound();
	return FReply::Handled();
}

#undef LOCTEXT_NAMESPACE
