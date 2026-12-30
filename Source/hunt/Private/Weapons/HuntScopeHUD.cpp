#include "Weapons/HuntScopeHUD.h"

#include "Character/HuntCharacter.h"
#include "Engine/Canvas.h"
#include "Engine/World.h"
#include "Engine/Engine.h"
#include "CanvasItem.h"
#include "GlobalRenderResources.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Weapons/HuntWinchesterComponent.h"
#include "Weapons/HuntRangeTarget.h"
#include "Weather/HuntWeatherSubsystem.h"

#if HUNT_WITH_DEBUG
namespace HuntWeatherHUDCVars
{
	static TAutoConsoleVariable<int32> CVarShowWeatherHUD(
		TEXT("hunt.Weather.HUD"),
		0,
		TEXT("Show compact weather and wind HUD telemetry panel (0 = off, 1 = on)."),
		ECVF_Cheat);
}
#endif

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

	const UHuntWinchesterComponent* Rifle = Hunter->GetWinchester();
	DrawOptic(*Hunter, *Rifle);
	DrawTrail(*Rifle, false);
	if (GetWorld()->GetMapName().EndsWith(TEXT("L_WinchesterRange")))
	{
		DrawTrail(*Rifle, true);
		DrawRangePanel(*Rifle);
	}
#if HUNT_WITH_DEBUG
	if (HuntWeatherHUDCVars::CVarShowWeatherHUD.GetValueOnGameThread() > 0)
	{
		if (const UHuntWeatherSubsystem* Weather = GetWorld()->GetSubsystem<UHuntWeatherSubsystem>())
		{
			DrawWeatherPanel(*Weather, *Hunter);
		}
	}
#endif
}

void AHuntScopeHUD::DrawOptic(const AHuntCharacter& Hunter, const UHuntWinchesterComponent& Weapon)
{
	const FVector2D Center(Canvas->SizeX * 0.5, Canvas->SizeY * 0.5);
	const float Aim = Weapon.GetAimAlpha();
	if (Hunter.IsThirdPersonEnabled())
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
	if (!Weapon.IsThroughScope())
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

void AHuntScopeHUD::DrawTrail(const UHuntWinchesterComponent& Weapon, bool bProfile)
{
	const TConstArrayView<FVector> Path = Weapon.GetTrail();
	if (Path.Num() < 2) return;
	const float Alpha = Weapon.GetTrailAlpha();
	const float Scale = FMath::Clamp(FMath::Min(Canvas->SizeX / 1350.f, Canvas->SizeY / 800.f), .7f, 2.f);
	// Batch thin translucent strips. HUD lines drawn with the default canvas line
	// blend mode ignore opacity. Project again every frame, including during kick.
	TrailMesh.Reset();
	auto Segment = [this, Alpha](FVector2D A, FVector2D B, double Width, float Opacity)
	{
		const FVector2D D = B - A;
		if (D.IsNearlyZero()) return;
		const FVector2D N = FVector2D(-D.Y,D.X).GetSafeNormal() * (.5 * Width);
		FCanvasUVTri T;
		T.V0_Color = T.V1_Color = T.V2_Color = FLinearColor(1,1,1,Opacity * Alpha);
		T.V0_Pos = A - N;
		T.V1_Pos = B - N;
		T.V2_Pos = B + N;
		TrailMesh.Add(T);
		T.V1_Pos = T.V2_Pos;
		T.V2_Pos = A + N;
		TrailMesh.Add(T);
	};
	auto Flush = [this]()
	{
		if (TrailMesh.IsEmpty()) return;
		FCanvasTriangleItem Strokes(TrailMesh, GWhiteTexture);
		Strokes.BlendMode = SE_BLEND_Translucent;
		Canvas->DrawItem(Strokes);
		TrailMesh.Reset();
	};
	if (!bProfile)
	{
		// Keep the trace visible against the vertical reticle but inside the lens.
		const FVector2D Centre(.5 * Canvas->SizeX, .5 * Canvas->SizeY);
		const double RadiusSq = FMath::Square(.43 * FMath::Min(Canvas->SizeX, Canvas->SizeY));
		FVector2D Previous = FVector2D::ZeroVector;
		bool bPreviousVisible = false;
		for (int32 I = 0; I < Path.Num(); ++I)
		{
			const FVector Projected = Canvas->Project(Path[I]);
			const FVector2D Point(Projected.X, Projected.Y);
			const bool bVisible = Projected.Z > 0 && (!Weapon.IsThroughScope() || (Point - Centre).SizeSquared() < RadiusSq);
			if (bVisible && bPreviousVisible)
			{
				const float Progress = float(I) / (Path.Num() - 1);
				Segment(Previous, Point, 4.5 * Scale, .10f);
				Segment(Previous, Point, 1.85 * Scale, .55f + .32f * Progress);
			}
			if (bVisible) Previous = Point;
			bPreviousVisible = bVisible;
		}
		Flush();
		if (bPreviousVisible && Weapon.GetLastResult().Flight.Shot < Weapon.GetShots())
		{
			DrawRect(FLinearColor(1, 1, 1, .96f), Previous.X - 2 * Scale, Previous.Y - 2 * Scale, 4 * Scale, 4 * Scale);
		}
		return;
	}
	// The direct view foreshortens a shot. Plot actual world height vs distance
	// in the range panel, magnifying the vertical axis and labelling its span.
	const FVector Origin = Path[0];
	const double Length = (Path.Last()-Origin).Size2D();
	if (Length <= 100.) return;
	const float X = 22 * Scale;
	const float Y = Canvas->SizeY - 242 * Scale;
	double Low = 0, High = 0;
	for (const FVector& P : Path)
	{
		Low = FMath::Min(Low, P.Z - Origin.Z);
		High = FMath::Max(High, P.Z - Origin.Z);
	}
	const double Span = FMath::Max(High - Low, 10.);
	const double Run = Weapon.GetLastResult().Flight.Shot < Weapon.GetShots() ? FMath::Max(50000., Length) : Length;
	auto Plot = [&](const FVector& P)
	{
		const FVector D = P - Origin;
		return FVector2D(X + (16 + 268 * D.Size2D() / Run) * Scale, Y + (77 - 44 * (D.Z - Low) / Span) * Scale);
	};
	DrawRect(FLinearColor(.009f,.016f,.02f,.86f * Alpha), X, Y, 300 * Scale, 92 * Scale);
	DrawText(FString::Printf(TEXT("SIDE   /   %.0f m    /    Z %.0f cm"),Run * .01, Span),
		FLinearColor(1,1,1,Alpha), X+15*Scale, Y+8*Scale, GEngine->GetMediumFont(), Scale);
	Segment(Plot(Origin), Plot(Origin)+FVector2D(268*Scale,0), Scale,.18f);
	for (int32 I = 1; I < Path.Num(); ++I)
	{
		Segment(Plot(Path[I-1]), Plot(Path[I]), 1.65 * Scale,.94f);
	}
	Flush();
	const FVector2D End = Plot(Path.Last());
	DrawRect(FLinearColor(1,1,1,Alpha),End.X-2*Scale,End.Y-2*Scale,4*Scale,4*Scale);
}

void AHuntScopeHUD::DrawRangePanel(const UHuntWinchesterComponent& Rifle)
{
	const float Scale = FMath::Clamp(FMath::Min(Canvas->SizeX / 1350.f, Canvas->SizeY / 800.f), .7f, 2.f);
	const float X = 22 * Scale;
	const float Y = Canvas->SizeY - 144 * Scale;
	const FLinearColor Paper(.90f,.93f,.91f);
	const FLinearColor Brass(1.f,.59f,.2f);
	const FLinearColor Mint(.26f,.93f,.72f);
	const FLinearColor Back(.009f,.016f,.02f,.89f);
	const auto Line = [&](float Row, const FString& Value, FLinearColor Color)
	{
		DrawText(Value, Color, X + 15 * Scale, Y + Row * Scale, GEngine->GetMediumFont(), Scale);
	};
	DrawRect(Back, X, Y, 300 * Scale, 123 * Scale);
	DrawRect(Brass, X, Y, 3 * Scale, 123 * Scale);
	Line(9, FString::Printf(TEXT("W70    /    ZERO  %.0f m    /    %d  RDS"), Rifle.GetZeroMetres(), Rifle.GetRounds()), Brass);
	const TCHAR* State = Rifle.IsCycling() ? TEXT("CYCLING") : !Rifle.NeedsBolt()
		? TEXT("LMB  FIRE     RMB  AIM") : Rifle.GetRounds() ? TEXT("R  CYCLE BOLT") : TEXT("R  REFILL + CYCLE");
	Line(31, State, Paper);
	Line(53, FString::Printf(TEXT("HITS  %d / %d       SCORE  %d"), Rifle.GetHits(), Rifle.GetShots(), Rifle.GetScore()), Paper);
	const FHuntShotResult& Last = Rifle.GetLastResult();
	if (Last.Flight.Shot == 0 || Last.Flight.Shot < Rifle.GetShots())
	{
		Line(81, Rifle.GetShots() ? TEXT("IN FLIGHT") : TEXT("50  /  100  /  200  /  300  /  500 m"), Mint);
		return;
	}
	Line(76, FString::Printf(TEXT("%.1f m   %.0f ms   %.0f m/s   %.0f J"), Last.Flight.Metres,
		Last.Flight.Seconds * 1000., Last.Flight.VelocityMps.Size(), Last.EnergyJoules), Paper);
	if (Last.Score > 0)
	{
		// Show the last offset even when the distant steel plate occupies only a few pixels.
		const float CX = X + 361 * Scale;
		const float CY = Y + 61.5f * Scale;
		const float Radius = 47 * Scale;
		DrawRect(Back, X + 300 * Scale, Y, 122 * Scale, 123 * Scale);
		for (int32 I = 1; I <= 5; I += 2)
		{
			const float R = Radius * I / 5.f;
			FVector2D Prev(CX + R, CY);
			for (int32 J = 1; J <= 40; ++J)
			{
				const float Theta = J * UE_TWO_PI / 40;
				const FVector2D Next(CX + R * FMath::Cos(Theta), CY + R * FMath::Sin(Theta));
				DrawLine(Prev.X, Prev.Y, Next.X, Next.Y, I == 1 ? Brass : FLinearColor(.36f,.42f,.42f), Scale);
				Prev = Next;
			}
		}
		const FVector2D Offset = Last.OffsetCm * (Radius / AHuntRangeTarget::RadiusCm);
		DrawRect(Mint, CX + Offset.X - 3 * Scale, CY - Offset.Y - 3 * Scale, 6 * Scale, 6 * Scale);
		Line(98, FString::Printf(TEXT("+%d     X %+.1f    Z %+.1f cm"), Last.Score, Last.OffsetCm.X, Last.OffsetCm.Y), Mint);
	}
	else
	{
		Line(98, Last.bImpact ? TEXT("OFF TARGET") : TEXT("OUT OF RANGE"), Brass);
	}
}

void AHuntScopeHUD::DrawWeatherPanel(const UHuntWeatherSubsystem& Weather, const AHuntCharacter& Hunter)
{
	const FHuntWeatherSnapshot& Snap = Weather.GetWeatherSnapshot();
	FHuntLocalWeatherQueryResult Local;
	Weather.QueryWeatherAtLocation(Hunter.GetActorLocation(), Local, false);

	const float Scale = FMath::Clamp(FMath::Min(Canvas->SizeX / 1350.f, Canvas->SizeY / 800.f), .7f, 2.f);
	const float W = 330.f * Scale;
	const float H = 104.f * Scale;
	const float X = Canvas->SizeX - W - 22.f * Scale;
	const float Y = 22.f * Scale;

	const FLinearColor Back(.009f, .016f, .02f, .84f);
	const FLinearColor Ice(.46f, .78f, 1.f, 1.f);
	const FLinearColor Paper(.90f, .93f, .91f, 1.f);
	const FLinearColor Mint(.26f, .93f, .72f, 1.f);

	DrawRect(Back, X, Y, W, H);
	DrawRect(Ice, X, Y, 3.f * Scale, H);

	const int32 Hours = FMath::FloorToInt(Snap.TimeOfDayHours);
	const int32 Minutes = FMath::FloorToInt((Snap.TimeOfDayHours - static_cast<float>(Hours)) * 60.f);
	const FString StateText = (Snap.CurrentWeather == Snap.TargetWeather)
		? FString(HuntWeather::LexToString(Snap.CurrentWeather))
		: FString::Printf(TEXT("%s -> %s %.0f%%"),
			HuntWeather::LexToString(Snap.CurrentWeather),
			HuntWeather::LexToString(Snap.TargetWeather),
			Snap.TransitionAlpha * 100.f);

	auto Line = [&](float Row, const FString& Text, FLinearColor Color)
	{
		DrawText(Text, Color, X + 14.f * Scale, Y + Row * Scale, GEngine->GetMediumFont(), Scale);
	};

	Line(9.f, FString::Printf(TEXT("%s   |   DAY %d  %02d:%02d"), *StateText.ToUpper(), Snap.DayNumber, Hours, Minutes), Ice);
	Line(32.f, FString::Printf(TEXT("TEMP %.1f C   |   VIS %.0f m   |   %.0f hPa"), Local.TemperatureC, Local.EffectiveVisibilityMeters, Snap.BarometricPressureHPa), Paper);
	Line(55.f, FString::Printf(TEXT("WIND %.1f m/s %s (%.0f deg)   GUST %.0f%%"), Local.LocalWindSpeedMps, HuntWeather::CompassLabelFromAzimuth(Snap.WindAzimuthDeg), Snap.WindAzimuthDeg, Snap.GustFactor * 100.f), Mint);
	Line(78.f, FString::Printf(TEXT("RAIN %.0f%%   SNOW %.0f%%   WET %.0f%%   NOISE %.2f"), Snap.RainIntensity * 100.f, Snap.SnowIntensity * 100.f, Snap.SurfaceWetness * 100.f, Snap.AmbientNoiseLevel), Paper);
}
