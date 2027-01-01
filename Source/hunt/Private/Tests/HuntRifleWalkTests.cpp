#if WITH_DEV_AUTOMATION_TESTS && !UE_BUILD_SHIPPING

#include "Character/HuntCharacter.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"
#include "UnrealClient.h"
#include "Weapons/HuntWinchesterComponent.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHuntSupportWalkTest, "Hunt.Weapons.Winchester70.SupportWalk",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FHuntSupportWalkTest::RunTest(const FString& Parameters)
{
	AHuntCharacter* Character = nullptr;
	for (const FWorldContext& Context : GEngine->GetWorldContexts())
	{
		UWorld* World = Context.World();
		if (World && World->IsGameWorld() && World->GetMapName().EndsWith(TEXT("L_WinchesterRange")))
		{
			const APlayerController* PC = World->GetFirstPlayerController();
			Character = PC ? Cast<AHuntCharacter>(PC->GetPawn()) : nullptr;
			break;
		}
	}
	if (!TestNotNull(TEXT("Run on L_WinchesterRange"), Character)) return false;

	auto* FP = Character->GetFirstPersonMesh();
	const auto OriginalTick = FP->VisibilityBasedAnimTickOption;
	const bool bThird = Character->IsThirdPersonEnabled();
	Character->SetThirdPersonEnabled(false);
	FP->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
	const TWeakObjectPtr<AHuntCharacter> WeakHunter(Character);
	const bool bRecord = FParse::Param(FCommandLine::Get(), TEXT("HuntRifleWalkScreens"));
	struct FWalk
	{
		FVector Start;
		FVector RestOffset;
		FQuat RestGrip;
		FQuat RestSleeve;
		FQuat RestWrist;
		double Length = 0., Stretch = 0., Twist = 0., Flex = 0., Roll = 0., Gap = 0.;
		double Time = 0.;
		int32 Frame = 0;
	};
	// Let the first-person mesh settle after camera switches and level startup.
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(.6f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, WeakHunter, OriginalTick, bThird, bRecord, Walk = FWalk{}]() mutable
	{
		AHuntCharacter* Hunter = WeakHunter.Get();
		if (!TestNotNull(TEXT("Player present during walk"), Hunter)) return true;
		auto* Arms = Hunter->GetFirstPersonMesh();
		// Screenshot requests are read back after this tick. Reset only after the last frame.
		constexpr double EndTime = 4.2;
		if (Walk.Time >= EndTime)
		{
			Hunter->GetCharacterMovement()->StopMovementImmediately();
			Hunter->SetActorLocation(Walk.Start, false, nullptr, ETeleportType::TeleportPhysics);
			Arms->VisibilityBasedAnimTickOption = OriginalTick;
			Hunter->SetThirdPersonEnabled(bThird);
			return true;
		}

		const auto* Gun = Hunter->GetWinchester();
		const FTransform Wrist = Arms->GetSocketTransform(TEXT("hand_l"));
		const FTransform Elbow = Arms->GetSocketTransform(TEXT("lowerarm_l"));
		const FQuat Grip = Gun->GetComponentQuat().Inverse() * Wrist.GetRotation();
		const FQuat Flex = Elbow.GetRotation().Inverse() * Wrist.GetRotation();
		const FQuat Sleeve = Arms->GetSocketQuaternion(TEXT("lowerarm_twist_02_l")).Inverse()
			* Arms->GetSocketQuaternion(TEXT("lowerarm_twist_01_l"));
		const double Length = FVector::Distance(Elbow.GetLocation(), Wrist.GetLocation());
		if (!Walk.Frame)
		{
			TestTrue(TEXT("Forearm twist bones present"), Arms->GetBoneIndex(TEXT("lowerarm_twist_02_l")) != INDEX_NONE
				&& Arms->GetBoneIndex(TEXT("lowerarm_twist_01_l")) != INDEX_NONE);
			Walk.Start = Hunter->GetActorLocation();
			Walk.RestOffset = Gun->GetRelativeLocation();
			Walk.Length = Length;
			Walk.RestGrip = Grip;
			Walk.RestWrist = Flex;
			Walk.RestSleeve = Sleeve;
		}
		if (Walk.Time >= .4 && Walk.Time < 3.4)
		{
			Hunter->AddMovementInput(Hunter->GetActorForwardVector());
		}
		const FVector Target = Gun->GetComponentTransform().TransformPosition(Gun->GetWristTarget(false).GetLocation());
		Walk.Stretch = FMath::Max(Walk.Stretch, FMath::Abs(Length - Walk.Length));
		Walk.Gap = FMath::Max(Walk.Gap, FVector::Distance(Target, Wrist.GetLocation()));
		Walk.Twist = FMath::Max(Walk.Twist, FMath::RadiansToDegrees(Sleeve.AngularDistance(Walk.RestSleeve)));
		Walk.Flex = FMath::Max(Walk.Flex, FMath::RadiansToDegrees(Flex.AngularDistance(Walk.RestWrist)));
		Walk.Roll = FMath::Max(Walk.Roll, FMath::RadiansToDegrees(Grip.AngularDistance(Walk.RestGrip)));
		if (bRecord)
		{
			FScreenshotRequest::RequestScreenshot(FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()
				/ TEXT("Screenshots/FieldRifle") / FString::Printf(TEXT("Walk%03d.png"), Walk.Frame)), false, false);
		}
		++Walk.Frame;
		Walk.Time += Hunter->GetWorld()->GetDeltaSeconds();
		if (Walk.Time < EndTime) return false;

		AddInfo(FString::Printf(TEXT("%d frames: forearm %.3f cm, length delta %.3f cm, grip error %.3f cm, sleeve %.2f deg, wrist %.2f deg, palm %.2f deg"),
			Walk.Frame, Walk.Length, Walk.Stretch, Walk.Gap, Walk.Twist, Walk.Flex, Walk.Roll));
		TestTrue(TEXT("Walked through several steps"), FVector::Dist2D(Walk.Start, Hunter->GetActorLocation()) > 200.);
		TestTrue(TEXT("Forearm length and contact preserved"), Walk.Length > 1. && Walk.Stretch < .1 && Walk.Gap < .5);
		TestTrue(TEXT("No winding of the sleeve"), Walk.Twist < 6. && Walk.Flex < 16.);
		TestTrue(TEXT("Support hand rocks gently with the step"), Walk.Roll > .4 && Walk.Roll < 2.5);
		TestTrue(TEXT("Rifle and hand settle after stopping"), Grip.Equals(Walk.RestGrip, .001)
			&& Gun->GetRelativeLocation().Equals(Walk.RestOffset, .1));
		return false;
	}));
	return true;
}

#endif
