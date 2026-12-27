// Copyright Epic Games, Inc. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS && !UE_BUILD_SHIPPING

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
	UGameUserSettings* Settings = UGameUserSettings::GetGameUserSettings();
	if (!TestNotNull(TEXT("Game settings"), Settings))
	{
		return false;
	}
	const float OriginalLimit = Settings->GetFrameRateLimit();
	const bool bMaxFPS = FParse::Param(FCommandLine::Get(), TEXT("HuntMaxFPS"));
	const bool bUse60 = OriginalLimit != 60.f;
	const FName Choice = bUse60 ? TEXT("FrameLimit.60") : TEXT("FrameLimit.90");
	int32 Closes = 0;
	auto CreateMenu = [&]()
	{
		return SNew(SHuntGraphicsMenu, *Settings).OnClose(FSimpleDelegate::CreateLambda([&Closes] { ++Closes; }));
	};
	TSharedRef<SHuntGraphicsMenu> Menu = CreateMenu();
	TestEqual(TEXT("Frame limit respects launch mode"), ClickGraphicsButton(*Menu, Choice), !bMaxFPS);
	TestTrue(TEXT("Cancel"), ClickGraphicsButton(*Menu, TEXT("CancelGraphics")));
	TestEqual(TEXT("Cancel preserves settings"), Settings->GetFrameRateLimit(), OriginalLimit);
	TestEqual(TEXT("Cancel closes once"), Closes, 1);

	// Exercise persistence only in an isolated game session.
	FString UserDir;
	if (!FParse::Value(FCommandLine::Get(), TEXT("UserDir="), UserDir) || UserDir.IsEmpty() || bMaxFPS)
	{
		AddInfo(TEXT("Run with -game -UserDir=<temporary directory> without Max FPS to exercise Apply."));
		return true;
	}
	ON_SCOPE_EXIT
	{
		Settings->SetFrameRateLimit(OriginalLimit);
		Settings->ApplyNonResolutionSettings();
		Settings->SaveSettings();
	};
	Menu = CreateMenu();
	TestTrue(TEXT("Select frame limit again"), ClickGraphicsButton(*Menu, Choice));
	TestTrue(TEXT("Apply"), ClickGraphicsButton(*Menu, TEXT("ApplyGraphics")));
	TestEqual(TEXT("Apply closes once"), Closes, 2);
	TestEqual(TEXT("Frame limit applied"), Settings->GetFrameRateLimit(), bUse60 ? 60.f : 90.f);
	Settings->SetFrameRateLimit(OriginalLimit);
	Settings->LoadSettings(true);
	TestEqual(TEXT("Frame limit survives reload"), Settings->GetFrameRateLimit(), bUse60 ? 60.f : 90.f);
	return true;
}

#endif
