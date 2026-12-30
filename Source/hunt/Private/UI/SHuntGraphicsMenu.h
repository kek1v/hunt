// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "Scalability.h"
#include "Widgets/SCompoundWidget.h"

class UGameUserSettings;

class SHuntGraphicsMenu final : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SHuntGraphicsMenu) {}
		SLATE_EVENT(FSimpleDelegate, OnClose)
	SLATE_END_ARGS()

	void Construct(const FArguments& Args, const UGameUserSettings& Settings);
	virtual bool SupportsKeyboardFocus() const override { return true; }
	virtual FReply OnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override;

private:
	FReply Apply();
	FReply Cancel();

	FSimpleDelegate OnClose;
	Scalability::FQualityLevels PendingQuality;
	int32 PendingGrassDistance = 3;
	int32 PendingLimit = 0;
	int32 PendingVSync = 0;
	float PendingMouseSensitivity = 1.0f;
	float PendingAimMouseSensitivity = 1.0f;
	bool bMaxFPS = false;
	FButtonStyle ButtonStyle;
	FSliderStyle SliderStyle;
};
