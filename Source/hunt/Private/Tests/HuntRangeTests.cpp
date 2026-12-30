#if WITH_DEV_AUTOMATION_TESTS && !UE_BUILD_SHIPPING

#include "Character/HuntCharacter.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "InputKeyEventArgs.h"
#include "Misc/AutomationTest.h"
#include "Player/HuntPlayerController.h"
#include "UnrealClient.h"
#include "Weapons/HuntWinchesterComponent.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHuntFlightTest, "Hunt.Weapons.Ballistics.Integration",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FHuntFlightTest::RunTest(const FString& Parameters)
{
	FHuntCartridge Ammo;
	TestTrue(TEXT("Valid preset"), Ammo.IsValid());
	Ammo.SpeedMps = 0;
	TestFalse(TEXT("Reject zero speed"), Ammo.IsValid());
	FHuntFlight Vacuum;
	Vacuum.VelocityMps = FVector(100,0,0);
	Vacuum.Advance(.5, -10, 0);
	TestTrue(TEXT("Gravity and centimetre conversion"), Vacuum.PositionCm.Equals(FVector(5000,0,-125), .001));
	FHuntFlight A;
	A.VelocityMps = FVector(760,0,0);
	FHuntFlight B = A;
	for (int32 I = 0; I < 60; ++I) A.Advance(1./120., -9.81, .00085);
	for (int32 I = 0; I < 120; ++I) B.Advance(1./240., -9.81, .00085);
	TestTrue(TEXT("Drag reduces speed"), A.VelocityMps.X < 760 && A.VelocityMps.X > 0);
	TestTrue(TEXT("Different substeps agree to 1 cm"), FVector::Distance(A.PositionCm, B.PositionCm) < 1.);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHuntRangeTest, "Hunt.Weapons.Ballistics.Range",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FHuntRangeTest::RunTest(const FString& Parameters)
{
	AHuntPlayerController* PC = nullptr;
	for (const auto& Context : GEngine->GetWorldContexts())
	{
		UWorld* World = Context.World();
		if (World && World->IsGameWorld() && World->GetMapName().EndsWith(TEXT("L_WinchesterRange")))
		{
			PC = Cast<AHuntPlayerController>(World->GetFirstPlayerController());
			break;
		}
	}
	AHuntCharacter* Character = PC ? Cast<AHuntCharacter>(PC->GetPawn()) : nullptr;
	if (!TestNotNull(TEXT("Start a fresh L_WinchesterRange game"), Character)) return false;
	Character->SetThirdPersonEnabled(false);
	TWeakObjectPtr<AHuntPlayerController> Player(PC);
	TWeakObjectPtr<UHuntWinchesterComponent> Rifle(Character->GetWinchester());
	auto Step = [this, Player, Rifle](float Delay, TFunction<void(AHuntPlayerController&, UHuntWinchesterComponent&)> Fn)
	{
		ADD_LATENT_AUTOMATION_COMMAND(FDelayedFunctionLatentCommand([this, Player, Rifle, Fn]()
		{
			if (Player.IsValid() && Rifle.IsValid()) Fn(*Player, *Rifle);
			else AddError(TEXT("Player lost during range test"));
		}, Delay));
	};
	const auto Key = [](AHuntPlayerController& P, FKey Button, EInputEvent Event)
	{
		P.InputKey(FInputKeyEventArgs(nullptr, FInputDeviceId::CreateFromInternalId(0), Button, Event,
				Event == IE_Pressed ? 1.f : 0.f, false, FPlatformTime::Cycles64()));
	};
	const auto Capture = [](const FString& Name)
	{
		if (FParse::Param(FCommandLine::Get(), TEXT("HuntRangeScreens")))
		{
			FScreenshotRequest::RequestScreenshot(FPaths::ConvertRelativePathToFull(
				FPaths::ProjectSavedDir()/TEXT("Screenshots")/(Name+TEXT(".png"))), false, false);
		}
	};
	Step(1.4f, [Capture](AHuntPlayerController&, UHuntWinchesterComponent&){ Capture(TEXT("Range")); });
	Step(.45f, [Key](AHuntPlayerController& P, UHuntWinchesterComponent&){ Key(P,EKeys::RightMouseButton,IE_Pressed); });
	// Shot five stops on the catch wall. Shot six is the raised 500 m plate.
	const float Angles[] = {0, -11, 7, 13, 1.4f, -5.5f};
	const float Distances[] = {100, 50, 200, 300, 103, 500};
	for (int32 Index = 0; Index < UE_ARRAY_COUNT(Angles); ++Index)
	{
		Step(.7f, [Yaw = Angles[Index], Index](AHuntPlayerController& P, UHuntWinchesterComponent&)
		{
			P.SetControlRotation(FRotator(Index == 5 ? .46 : 0., Yaw, 0));
		});
		Step(.5f, [this, Key](AHuntPlayerController& P, UHuntWinchesterComponent& W)
		{
			TestTrue(TEXT("Scope raised"), W.IsThroughScope());
			Key(P,EKeys::LeftMouseButton,IE_Pressed);
		});
		Step(.12f, [Key](AHuntPlayerController& P, UHuntWinchesterComponent& W)
		{
			Key(P,EKeys::LeftMouseButton,IE_Released);
			W.Fire();
		});
		if (Index == 5)
		{
			Step(.31f, [this, Capture](AHuntPlayerController&, UHuntWinchesterComponent& W)
			{
				TestTrue(TEXT("Trail ends at the moving bullet"), W.GetTrail().Num() > 2 &&
					FVector::Dist(W.GetTrail()[0], W.GetTrail().Last()) < 50000 && W.GetLastResult().Flight.Shot == 5);
				Capture(TEXT("InFlight"));
			});
		}
		Step(.75f, [this, Index, Expected = Distances[Index], Capture](AHuntPlayerController&, UHuntWinchesterComponent& W)
		{
			const FHuntShotResult& Last = W.GetLastResult();
			TestEqual(TEXT("One shot per cycle"), W.GetShots(), Index+1);
			TestTrue(TEXT("Spent chamber"), W.NeedsBolt() && W.GetRounds() == 4-Index%5);
			TestTrue(TEXT("Resolved the current shot"), Last.bImpact && Last.Flight.Shot == Index+1);
			TestEqual(TEXT("One score per plate, none on wall"), W.GetHits(), Index+1 - (Index >= 4 ? 1 : 0));
			TestTrue(TEXT("First obstruction at expected distance"), FMath::Abs(Last.Flight.Metres - Expected) < 2.0);
			TestTrue(TEXT("Nonzero time and energy"), Last.Flight.Seconds > .04 && Last.EnergyJoules > 0);
			TestTrue(TEXT("Trail stops on first impact"), W.GetTrail().Num() >= 2 &&
				W.GetTrail().Last().Equals(Last.Flight.PositionCm, .01));
			if (Index == 0) TestTrue(TEXT("Centre at zero"), Last.Score == 10);
			if (Index == 3) TestTrue(TEXT("Drop at 300 m"), Last.OffsetCm.Y < -30);
			if (Index == 4) TestEqual(TEXT("Wall is not a target"), Last.Score, 0);
			Capture(FString::Printf(TEXT("Shot%d"),Index+1));
		});
		Step(.45f, [Key](AHuntPlayerController& P, UHuntWinchesterComponent&){ Key(P,EKeys::R,IE_Pressed); });
		Step(.2f, [Key](AHuntPlayerController& P, UHuntWinchesterComponent& W)
		{
			Key(P,EKeys::R,IE_Released);
			W.Fire();
		});
		Step(1.2f, [this, Index](AHuntPlayerController&, UHuntWinchesterComponent& W)
		{
			if (Index == 4) TestEqual(TEXT("Practice refill"), W.GetRounds(), 5);
			TestFalse(TEXT("Chamber ready"), W.NeedsBolt());
			TestEqual(TEXT("Cannot shoot during cycle"), W.GetShots(), Index+1);
		});
	}
	Step(.5f, [this, Key](AHuntPlayerController& P, UHuntWinchesterComponent& W)
	{
		TestTrue(TEXT("Trail clears after impact"), W.GetTrail().IsEmpty());
		Key(P,EKeys::RightMouseButton,IE_Released);
		P.SetControlRotation(FRotator::ZeroRotator);
	});
	return true;
}

#endif
