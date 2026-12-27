// Copyright Epic Games, Inc. All Rights Reserved.

#include "UI/SHuntGraphicsMenu.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "GameFramework/GameUserSettings.h"
#include "Misc/CommandLine.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Input/SButton.h"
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

	TSharedRef<STextBlock> Label(const FText& Text, int32 Size, FLinearColor Color, FName Weight = TEXT("Regular"))
	{
		return SNew(STextBlock).Text(Text).Font(FCoreStyle::GetDefaultFontStyle(Weight, Size)).ColorAndOpacity(Color);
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

	ButtonStyle.SetNormal(FSlateRoundedBoxBrush(FLinearColor::White, 4.f))
		.SetHovered(FSlateRoundedBoxBrush(FLinearColor::White, 4.f, Paper, 1.f))
		.SetPressed(FSlateRoundedBoxBrush(FLinearColor(0.7f, 0.7f, 0.7f), 4.f))
		.SetNormalPadding(FMargin(0)).SetPressedPadding(FMargin(0));

	const TSharedRef<SVerticalBox> Rows = SNew(SVerticalBox);
	const TArray<FText> Levels = {
		LOCTEXT("Low", "Низко"), LOCTEXT("Medium", "Средне"), LOCTEXT("High", "Высоко"),
		LOCTEXT("Epic", "Ультра"), LOCTEXT("Cinematic", "Кино")
	};
	// Only references to members of this widget are captured by the buttons.
	auto AddRow = [this, &Rows](FText Title, int32& Value, const TArray<FText>& Choices, bool bEnabled = true,
		const TArray<int32>& Values = {})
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
			Options->AddSlot().FillWidth(1.f).Padding(2, 0)
			[
				SNew(SButton).ButtonStyle(&ButtonStyle).HAlign(HAlign_Center).VAlign(VAlign_Center)
				.Tag(Values.IsEmpty() ? NAME_None : FName(*FString::Printf(TEXT("FrameLimit.%d"), Choice)))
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

	AddRow(LOCTEXT("Distance", "Дальность прорисовки"), PendingQuality.ViewDistanceQuality, Levels, !bMaxFPS);
	AddRow(LOCTEXT("Shadows", "Тени"), PendingQuality.ShadowQuality, Levels);
	AddRow(LOCTEXT("GI", "Глобальное освещение"), PendingQuality.GlobalIlluminationQuality, Levels, !bMaxFPS);
	AddRow(LOCTEXT("Reflections", "Отражения"), PendingQuality.ReflectionQuality, Levels, !bMaxFPS);
	AddRow(LOCTEXT("Textures", "Текстуры"), PendingQuality.TextureQuality, Levels);
	AddRow(LOCTEXT("Foliage", "Растительность"), PendingQuality.FoliageQuality, Levels);
	AddRow(LOCTEXT("Effects", "Эффекты"), PendingQuality.EffectsQuality, Levels);
	AddRow(LOCTEXT("Post", "Постобработка"), PendingQuality.PostProcessQuality, Levels);

	TArray<int32> Limits = { 30, 60, 90, 120, 144, 0 };
	Limits.AddUnique(PendingLimit);
	TArray<FText> LimitLabels;
	for (int32 FPS : Limits)
	{
		LimitLabels.Add(FPS == 0 ? LOCTEXT("Unlimited", "Без лим.") : FText::AsNumber(FPS));
	}
	AddRow(LOCTEXT("FrameRate", "Лимит FPS"), PendingLimit, LimitLabels, !bMaxFPS, Limits);
	AddRow(LOCTEXT("VSync", "Вертикальная синхронизация"), PendingVSync,
		{ LOCTEXT("Off", "Выкл."), LOCTEXT("On", "Вкл.") }, !bMaxFPS);

	const FSlateBrush* White = FCoreStyle::Get().GetBrush("WhiteBrush");
	ChildSlot
	[
		SNew(SBorder).BorderImage(White).BorderBackgroundColor(FLinearColor(0, 0, 0, 0.53f)).Padding(18)
		[
			SNew(SScaleBox).Stretch(EStretch::ScaleToFit).StretchDirection(EStretchDirection::DownOnly)
			[
				SNew(SBox).WidthOverride(840)
				[
					SNew(SBorder).BorderImage(White).BorderBackgroundColor(Ink).Padding(32, 26)
					[
						SNew(SVerticalBox)
						+ SVerticalBox::Slot().AutoHeight()
						[ Label(LOCTEXT("Heading", "HUNT   /   НАСТРОЙКИ"), 10, Amber, "Bold") ]
						+ SVerticalBox::Slot().AutoHeight().Padding(0, 5, 0, 15)
						[ Label(LOCTEXT("Title", "Графика"), 26, Paper, "Bold") ]
						+ SVerticalBox::Slot().AutoHeight()[ Rows ]
						+ SVerticalBox::Slot().AutoHeight().Padding(0, 17, 0, 0)
						[
							SNew(SHorizontalBox)
							+ SHorizontalBox::Slot().VAlign(VAlign_Center).FillWidth(1)
							[ Label(bMaxFPS ? LOCTEXT("Locked", "Часть настроек задана режимом Max FPS")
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
		Settings->ScalabilityQuality = PendingQuality;
		if (bMaxFPS)
		{
			// ApplyNonResolutionSettings would reinstate the user's saved FPS cap.
			Scalability::SetQualityLevels(PendingQuality);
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
