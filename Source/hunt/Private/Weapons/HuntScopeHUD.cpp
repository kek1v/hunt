#include "Weapons/HuntScopeHUD.h"

#include "Character/HuntCharacter.h"
#include "Engine/Canvas.h"
#include "CanvasItem.h"
#include "GlobalRenderResources.h"
#include "GameFramework/PlayerController.h"
#include "Weapons/HuntWinchesterComponent.h"

void AHuntScopeHUD::BuildMask(const FVector2D& Center, double Radius)
{
	constexpr int32 Segments = 128;
	Mask.Reset(4 * Segments);
	LastCenter = Center;
	const double Outer = Center.Size() + 4.0;
	FVector2D Prev(1, 0);
	for (int32 I = 1; I <= Segments; ++I)
	{
		const double Angle = UE_TWO_PI * I / Segments;
		const FVector2D Next(FMath::Cos(Angle), FMath::Sin(Angle));
		auto Ring = [&](double InnerRadius, double OuterRadius, FLinearColor Inside, FLinearColor Outside)
		{
			FCanvasUVTri A;
			A.V0_Pos = Center + Prev * InnerRadius;
			A.V1_Pos = Center + Prev * OuterRadius;
			A.V2_Pos = Center + Next * OuterRadius;
			A.V0_Color = Inside;
			A.V1_Color = A.V2_Color = Outside;
			Mask.Add(A);
			A.V1_Pos = A.V2_Pos;
			A.V2_Pos = Center + Next * InnerRadius;
			A.V2_Color = Inside;
			Mask.Add(A);
		};
		Ring(Radius * 0.87, Radius, FLinearColor::Transparent, FLinearColor::Black);
		Ring(Radius, Outer, FLinearColor::Black, FLinearColor::Black);
		Prev = Next;
	}
}

void AHuntScopeHUD::DrawHUD()
{
	Super::DrawHUD();
	const AHuntCharacter* Hunter = PlayerOwner ? Cast<AHuntCharacter>(PlayerOwner->GetViewTarget()) : nullptr;
	if (!Canvas || !Hunter)
	{
		return;
	}

	const FVector2D Center(Canvas->SizeX * 0.5, Canvas->SizeY * 0.5);
	const UHuntWinchesterComponent* Weapon = Hunter->GetWinchester();
	const float Aim = Weapon->GetAimAlpha();
	if (Hunter->IsThirdPersonEnabled())
	{
		const float Alpha = FMath::SmoothStep(0.65f, 1.f, Aim);
		if (Alpha > 0)
		{
			DrawRect(FLinearColor(0, 0, 0, Alpha), Center.X - 2, Center.Y - 2, 5, 5);
			DrawRect(FLinearColor(1, 1, 1, Alpha), Center.X - 1, Center.Y - 1, 3, 3);
		}
		return;
	}
	const float Shade = 1.f - FMath::SmoothStep(0.f, 0.17f, FMath::Abs(Aim - UHuntWinchesterComponent::ScopeThreshold));
	if (Shade > 0.f)
	{
		DrawRect(FLinearColor(0, 0, 0, Shade), 0, 0, Canvas->SizeX, Canvas->SizeY);
	}
	if (!Weapon->IsThroughScope())
	{
		return;
	}
	const double Radius = FMath::Min(Center.X, Center.Y) * 0.96;
	if (Radius <= 0)
	{
		return;
	}
	if (LastCenter != Center)
	{
		BuildMask(Center, Radius);
	}
	FCanvasTriangleItem MaskItem(Mask, GWhiteTexture);
	MaskItem.BlendMode = SE_BLEND_Translucent;
	Canvas->DrawItem(MaskItem);

	// A fine central cross with three heavier posts. Use screen pixels for a crisp hairline.
	const float X = FMath::FloorToFloat(Center.X);
	const float Y = FMath::FloorToFloat(Center.Y);
	const float R = Radius;
	const float Width = FMath::Max(1.f, FMath::RoundToFloat(R / 640.f));
	const FLinearColor Ink(0.002f, 0.002f, 0.002f, 1.f);
	DrawRect(Ink, X - R, Y, R * 2, Width);
	DrawRect(Ink, X, Y - R, Width, R * 2);
	DrawRect(Ink, X - R, Y - Width * 2, R * 0.78f, Width * 5);
	DrawRect(Ink, X + R * 0.22f, Y - Width * 2, R * 0.78f, Width * 5);
	DrawRect(Ink, X - Width * 2, Y + R * 0.22f, Width * 5, R * 0.78f);
}
