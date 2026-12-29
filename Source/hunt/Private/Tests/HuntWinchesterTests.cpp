#if WITH_DEV_AUTOMATION_TESTS && !UE_BUILD_SHIPPING

#include "Character/HuntCharacter.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "InputKeyEventArgs.h"
#include "Misc/AutomationTest.h"
#include "Player/HuntPlayerController.h"
#include "Weapons/HuntGripAnimInstance.h"
#include "Weapons/HuntScopeHUD.h"
#include "Weapons/HuntWinchesterComponent.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHuntWinchesterTest, "Hunt.Weapons.Winchester70.Handling",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FHuntWinchesterTest::RunTest(const FString& Parameters)
{
	AHuntPlayerController* PC = nullptr;
	for (const FWorldContext& Context : GEngine->GetWorldContexts())
	{
		if (Context.World() && Context.World()->IsGameWorld())
		{
			PC = Cast<AHuntPlayerController>(Context.World()->GetFirstPlayerController());
			if (PC) break;
		}
	}
	AHuntCharacter* Character = PC ? Cast<AHuntCharacter>(PC->GetPawn()) : nullptr;
	if (!TestNotNull(TEXT("Run on a playable map with BP_HuntGameMode"), Character))
	{
		return false;
	}
	TestNotNull(TEXT("Scope HUD installed"), Cast<AHuntScopeHUD>(PC->GetHUD()));
	UHuntWinchesterComponent* Rifle = Character->GetWinchester();
	TestEqual(TEXT("Six attached rifle parts"), Rifle->GetNumChildrenComponents(), 6);
	for (USceneComponent* Part : Rifle->GetAttachChildren())
	{
		const UStaticMeshComponent* Mesh = Cast<UStaticMeshComponent>(Part);
		TestTrue(TEXT("Part has a mesh and no gameplay collision"), Mesh && Mesh->GetStaticMesh() && !Mesh->IsCollisionEnabled());
	}
	USkeletalMeshComponent* FP = Character->GetFirstPersonMesh();
	USkeletalMeshComponent* Body = nullptr;
	for (USkeletalMeshComponent* Candidate : TInlineComponentArray<USkeletalMeshComponent*>(Character))
	{
		if (Candidate != FP && Cast<UHuntGripAnimInstance>(Candidate->GetAnimInstance()))
		{
			Body = Candidate;
			break;
		}
	}
	if (!TestNotNull(TEXT("Third-person grip"), Body))
	{
		return false;
	}
	const auto OriginalBodyTick = Body->VisibilityBasedAnimTickOption;
	Body->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
	const TWeakObjectPtr<USkeletalMeshComponent> WeakBody(Body);
	const auto OriginalTick = FP->VisibilityBasedAnimTickOption;
	FP->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
	const bool bOriginalThird = Character->IsThirdPersonEnabled();
	Character->SetThirdPersonEnabled(false);
	const TWeakObjectPtr<AHuntCharacter> WeakHunter(Character);
	const auto Step = [this, WeakHunter](float Delay, TFunction<void(AHuntCharacter&, UHuntWinchesterComponent&)> Run)
	{
		ADD_LATENT_AUTOMATION_COMMAND(FDelayedFunctionLatentCommand([this, WeakHunter, Run]()
		{
			if (AHuntCharacter* Hunter = WeakHunter.Get())
			{
				Run(*Hunter, *Hunter->GetWinchester());
			}
			else
			{
				AddError(TEXT("Player lost during weapon test"));
			}
		}, Delay));
	};
	const auto Key = [](AHuntCharacter& Hunter, FKey Button, EInputEvent Event)
	{
		if (APlayerController* Player = Cast<APlayerController>(Hunter.GetController()))
		{
			Player->InputKey(FInputKeyEventArgs(nullptr, FInputDeviceId::CreateFromInternalId(0), Button, Event,
				Event == IE_Pressed ? 1.f : 0.f, false, FPlatformTime::Cycles64()));
		}
	};
	const auto CheckHands = [this](USkeletalMeshComponent& Mesh, UHuntWinchesterComponent& Gun)
	{
		for (const bool bRight : {false, true})
		{
			const FVector Goal = Gun.GetComponentTransform().TransformPosition(Gun.GetWristTarget(bRight).GetLocation());
			const FName Bone = bRight ? TEXT("hand_r") : TEXT("hand_l");
			const FVector Hand = Mesh.GetSocketLocation(Bone);
			AddInfo(FString::Printf(TEXT("%s %s wrist error %.2f cm"), *Mesh.GetName(), *Bone.ToString(), FVector::Dist(Hand, Goal)));
			TestTrue(TEXT("Wrist reaches the grip"), FVector::Dist(Hand, Goal) < 2.0);
		}
	};
	Step(0.6f, [this, Key, CheckHands](AHuntCharacter& Hunter, UHuntWinchesterComponent& Gun)
	{
		TestTrue(TEXT("Ready on ground"), Hunter.GetCharacterMovement()->IsMovingOnGround() && Gun.GetGripWeight() >= 1.f);
		TestTrue(TEXT("Visible at rest"), Gun.GetChildComponent(0) && Gun.GetChildComponent(0)->IsVisible());
		TestNotNull(TEXT("First-person grip"), Cast<UHuntGripAnimInstance>(Hunter.GetFirstPersonMesh()->GetAnimInstance()));
		CheckHands(*Hunter.GetFirstPersonMesh(), Gun);
		Key(Hunter, EKeys::RightMouseButton, IE_Pressed);
	});
	Step(0.6f, [this, Key](AHuntCharacter& Hunter, UHuntWinchesterComponent& Gun)
	{
		TestTrue(TEXT("Hold to aim"), Gun.IsThroughScope() && Gun.GetLookScale() < 1.f);
		TestFalse(TEXT("No first-person arms in the lens"), Hunter.GetFirstPersonMesh()->IsVisible());
		FMinimalViewInfo View;
		Hunter.CalcCamera(0.f, View);
		TestTrue(TEXT("Scoped FOV"), View.FOV < 40.f);
		TestTrue(TEXT("Scope axis centred"), View.Rotation.Vector().Equals(Gun.GetForwardVector(), 0.001));
		Key(Hunter, EKeys::R, IE_Pressed);
	});
	Step(0.45f, [this, Key](AHuntCharacter& Hunter, UHuntWinchesterComponent& Gun)
	{
		if (const USceneComponent* Bolt = Gun.GetChildComponent(3))
		{
			TestTrue(TEXT("Bolt lifted away from rest"), !Bolt->GetRelativeLocation().IsNearlyZero());
		}
		TestTrue(TEXT("Arms visible for the bolt stroke"), Hunter.GetFirstPersonMesh()->IsVisible());
		TestTrue(TEXT("Bolt interrupts aim"), Gun.IsCycling() && !Gun.IsThroughScope());
		Key(Hunter, EKeys::R, IE_Released);
	});
	Step(1.35f, [this, Key](AHuntCharacter& Hunter, UHuntWinchesterComponent& Gun)
	{
		if (const USceneComponent* Bolt = Gun.GetChildComponent(3))
		{
			TestTrue(TEXT("Bolt returned to rest"), Bolt->GetRelativeLocation().IsNearlyZero());
		}
		TestTrue(TEXT("Held aim resumes after bolt closes"), !Gun.IsCycling() && Gun.IsThroughScope());
		Key(Hunter, EKeys::RightMouseButton, IE_Released);
		Hunter.SetThirdPersonEnabled(true);
	});
	Step(0.55f, [this, bOriginalThird, OriginalTick, WeakBody, OriginalBodyTick, CheckHands](AHuntCharacter& Hunter, UHuntWinchesterComponent& Gun)
	{
		TestTrue(TEXT("Release restores normal view"), !Gun.IsThroughScope() && Gun.GetAimAlpha() == 0.f);
		TestTrue(TEXT("Third-person rifle visible"), Gun.GetChildComponent(0) && Gun.GetChildComponent(0)->IsVisible());
		if (USkeletalMeshComponent* Visual = WeakBody.Get())
		{
			CheckHands(*Visual, Gun);
			Visual->VisibilityBasedAnimTickOption = OriginalBodyTick;
		}
		Hunter.GetFirstPersonMesh()->VisibilityBasedAnimTickOption = OriginalTick;
		Hunter.SetThirdPersonEnabled(bOriginalThird);
	});
	return true;
}

#endif
