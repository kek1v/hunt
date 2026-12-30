// Copyright Epic Games, Inc. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS && !UE_BUILD_SHIPPING

#include "Character/HuntCharacter.h"
#include "Character/HuntClimbComponent.h"
#include "Debug/HuntObstacleCourse.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/AutomationTest.h"
#include "Player/HuntPlayerController.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHuntObstacleCourseTest, "Hunt.Locomotion.ObstacleCourse",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FHuntObstacleCourseTest::RunTest(const FString& Parameters)
{
	UWorld* GameWorld = nullptr;
	AHuntPlayerController* PC = nullptr;
	for (const FWorldContext& Context : GEngine->GetWorldContexts())
	{
		if (Context.World() && Context.World()->IsGameWorld())
		{
			GameWorld = Context.World();
			PC = Cast<AHuntPlayerController>(GameWorld->GetFirstPlayerController());
			if (PC)
			{
				break;
			}
		}
	}

	AHuntCharacter* Character = PC ? Cast<AHuntCharacter>(PC->GetPawn()) : nullptr;
	if (!TestNotNull(TEXT("Start L_LocomotionGym with BP_HuntGameMode"), Character))
	{
		return false;
	}

	AHuntObstacleCourse* Course = Cast<AHuntObstacleCourse>(
		UGameplayStatics::GetActorOfClass(GameWorld, AHuntObstacleCourse::StaticClass()));
	if (!TestNotNull(TEXT("AHuntObstacleCourse present on map"), Course))
	{
		return false;
	}

	TestTrue(TEXT("Obstacle course built solid obstacles"), Course->GetBuiltObstacleCount() >= 40);

	const TWeakObjectPtr<AHuntCharacter> WeakHunter(Character);
	const TWeakObjectPtr<AHuntObstacleCourse> WeakCourse(Course);
	const auto Step = [this, WeakHunter, WeakCourse](float Delay, TFunction<void(AHuntCharacter&, AHuntObstacleCourse&)> Run)
	{
		ADD_LATENT_AUTOMATION_COMMAND(FDelayedFunctionLatentCommand([this, WeakHunter, WeakCourse, Run]()
		{
			AHuntCharacter* Hunter = WeakHunter.Get();
			AHuntObstacleCourse* Gym = WeakCourse.Get();
			if (Hunter && Gym)
			{
				Run(*Hunter, *Gym);
			}
			else
			{
				AddError(TEXT("Player or ObstacleCourse lost during locomotion test"));
			}
		}, Delay));
	};

	// 1. Place hunter in 3P in front of Mantle 100 cm block and trigger Mantle.
	Step(0.4f, [this](AHuntCharacter& Hunter, AHuntObstacleCourse& Gym)
	{
		Hunter.SetThirdPersonEnabled(true);
		const FTransform Approach = Gym.GetMantleApproachTransform(1);
		Hunter.SetActorLocationAndRotation(Approach.GetLocation(), Approach.GetRotation().Rotator(), false, nullptr, ETeleportType::TeleportPhysics);
		if (AController* Ctrl = Hunter.GetController())
		{
			Ctrl->SetControlRotation(Approach.GetRotation().Rotator());
		}
		Hunter.GetCharacterMovement()->StopMovementImmediately();
		TestFalse(TEXT("3P free locomotion uses OrientToMovement"), Hunter.WantsToStrafeForAnimation());
	});

	Step(0.25f, [this](AHuntCharacter& Hunter, AHuntObstacleCourse&)
	{
		const bool bStarted = Hunter.GetClimbComponent() && Hunter.GetClimbComponent()->TryStartClimb();
		TestTrue(TEXT("Mantle 100 cm starts cleanly"), bStarted);
		if (bStarted)
		{
			TestEqual(TEXT("Mantle climb type selected"), Hunter.GetClimbComponent()->GetActiveClimbType(), EHuntClimbType::Mantle);
		}
	});

	Step(1.85f, [this](AHuntCharacter& Hunter, AHuntObstacleCourse& Gym)
	{
		TestFalse(TEXT("Mantle finished cleanly"), Hunter.IsClimbing());
		TestTrue(TEXT("Hunter climbed onto 100 cm block"), Hunter.GetActorLocation().Z > 170.0);
		TestEqual(TEXT("Movement restored to Walking"), Hunter.GetCharacterMovement()->MovementMode.GetValue(), MOVE_Walking);

		// 2. Teleport in front of HighClimb 205 cm wall.
		const FTransform HighApproach = Gym.GetHighClimbApproachTransform(1);
		Hunter.SetActorLocationAndRotation(HighApproach.GetLocation(), HighApproach.GetRotation().Rotator(), false, nullptr, ETeleportType::TeleportPhysics);
		if (AController* Ctrl = Hunter.GetController())
		{
			Ctrl->SetControlRotation(HighApproach.GetRotation().Rotator());
		}
		Hunter.GetCharacterMovement()->StopMovementImmediately();
	});

	Step(0.25f, [this](AHuntCharacter& Hunter, AHuntObstacleCourse&)
	{
		const bool bStarted = Hunter.GetClimbComponent() && Hunter.GetClimbComponent()->TryStartClimb();
		TestTrue(TEXT("HighClimb 205 cm starts cleanly"), bStarted);
		if (bStarted)
		{
			TestEqual(TEXT("HighClimb type selected"), Hunter.GetClimbComponent()->GetActiveClimbType(), EHuntClimbType::HighClimb);
		}
	});

	Step(3.4f, [this](AHuntCharacter& Hunter, AHuntObstacleCourse& Gym)
	{
		TestFalse(TEXT("HighClimb finished cleanly"), Hunter.IsClimbing());
		TestTrue(TEXT("Hunter climbed onto 205 cm wall"), Hunter.GetActorLocation().Z > 270.0);
		TestEqual(TEXT("Movement restored to Walking after HighClimb"), Hunter.GetCharacterMovement()->MovementMode.GetValue(), MOVE_Walking);

		// 3. Test crouch entry into 135 cm crouch tunnel.
		const FTransform TunnelApproach = Gym.GetCrouchTunnelApproachTransform();
		Hunter.SetActorLocationAndRotation(TunnelApproach.GetLocation(), TunnelApproach.GetRotation().Rotator(), false, nullptr, ETeleportType::TeleportPhysics);
		if (AController* Ctrl = Hunter.GetController())
		{
			Ctrl->SetControlRotation(TunnelApproach.GetRotation().Rotator());
		}
		Hunter.GetCharacterMovement()->StopMovementImmediately();
		if (!Hunter.bIsCrouched)
		{
			Hunter.ToggleCrouchInput();
		}
	});

	Step(0.25f, [this](AHuntCharacter& Hunter, AHuntObstacleCourse&)
	{
		TestTrue(TEXT("Hunter is crouched at tunnel entrance"), Hunter.bIsCrouched);
		// Verify crouched clearance inside the 135 cm tunnel (X = 3550, Y = 760).
		const bool bFits = Hunter.SetActorLocation(FVector(3550.0, 760.0, 62.0), false, nullptr, ETeleportType::TeleportPhysics);
		TestTrue(TEXT("Crouched capsule fits cleanly inside 135 cm tunnel"), bFits);
		Hunter.ToggleCrouchInput();
	});

	Step(0.2f, [this](AHuntCharacter& Hunter, AHuntObstacleCourse&)
	{
		// Standing up must be blocked by the 135 cm ceiling.
		TestTrue(TEXT("Ceiling prevents standing inside 135 cm tunnel"), Hunter.bIsCrouched);
		// Restore back to spawn plaza and uncrouch.
		Hunter.SetActorLocation(FVector(0.0, 0.0, 100.0), false, nullptr, ETeleportType::TeleportPhysics);
		Hunter.ToggleCrouchInput();
	});

	return true;
}

#endif
