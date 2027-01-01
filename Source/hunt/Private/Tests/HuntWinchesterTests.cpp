#if WITH_DEV_AUTOMATION_TESTS && !UE_BUILD_SHIPPING

#include "Character/HuntCharacter.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Engine/StaticMesh.h"
#include "UnrealClient.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "InputKeyEventArgs.h"
#include "Materials/MaterialInterface.h"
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
	const FName ExpectedParts[] = { TEXT("SM_FieldRifle"), TEXT("SM_FieldBolt"), TEXT("SM_FieldSlide") };
	TestEqual(TEXT("Three attached Field 01 parts"), Rifle->GetNumChildrenComponents(), int32(UE_ARRAY_COUNT(ExpectedParts)));
	int32 PartIndex = 0;
	for (USceneComponent* Part : Rifle->GetAttachChildren())
	{
		const UStaticMeshComponent* Mesh = Cast<UStaticMeshComponent>(Part);
		if (!TestTrue(TEXT("Part has a mesh and no gameplay collision"), Mesh && Mesh->GetStaticMesh() && !Mesh->IsCollisionEnabled()))
		{
			return false;
		}
		if (PartIndex < int32(UE_ARRAY_COUNT(ExpectedParts)))
		{
			TestEqual(TEXT("Field 01 animation order"), Mesh->GetStaticMesh()->GetFName(), ExpectedParts[PartIndex++]);
		}
		TestTrue(TEXT("Shared Field 01 material"), Mesh->GetMaterial(0) && Mesh->GetMaterial(0)->GetFName() == TEXT("M_FieldRifle"));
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
	const bool bScreens = FParse::Param(FCommandLine::Get(), TEXT("HuntRifleScreens"));
	const auto Capture = [bScreens](const FString& Name)
	{
		if (bScreens)
		{
			FScreenshotRequest::RequestScreenshot(FPaths::ConvertRelativePathToFull(
				FPaths::ProjectSavedDir() / TEXT("Screenshots/FieldRifle") / (Name + TEXT(".png"))), false, false);
		}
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
	const auto CheckSupport = [this](USkeletalMeshComponent& Mesh, UHuntWinchesterComponent& Gun)
	{
		const FVector Wrist = Mesh.GetSocketLocation(TEXT("hand_l"));
		const FVector Arm = Wrist - Mesh.GetSocketLocation(TEXT("lowerarm_l"));
		const FVector Palm = .5 * (Mesh.GetSocketLocation(TEXT("index_01_l")) + Mesh.GetSocketLocation(TEXT("pinky_01_l"))) - Wrist;
		TestTrue(TEXT("Support hand follows forearm within 35 degrees"),
			FVector::DotProduct(Arm.GetSafeNormal(), Palm.GetSafeNormal()) > FMath::Cos(FMath::DegreesToRadians(35.)));
		const FTransform& RiflePose = Gun.GetComponentTransform();
		const FVector Knuckles = RiflePose.InverseTransformPosition(Wrist + Palm);
		TestTrue(TEXT("Support palm stays under the wood"), Knuckles.Z < 0 && FMath::Abs(Knuckles.Y) < 6.);
		for (const FName Tip : {FName(TEXT("index_03_l")), FName(TEXT("middle_03_l")), FName(TEXT("ring_03_l")), FName(TEXT("pinky_03_l"))})
		{
			const FVector Finger = RiflePose.InverseTransformPosition(Mesh.GetSocketLocation(Tip));
			TestTrue(*FString::Printf(TEXT("%s stays below barrel"), *Tip.ToString()), Finger.Z < 5. && Finger.Y > 2.);
		}
	};
	const auto CheckBoltGrip = [this](USkeletalMeshComponent& Mesh, UHuntWinchesterComponent& Gun)
	{
		const USceneComponent* Bolt = Gun.GetChildComponent(1);
		if (!TestNotNull(TEXT("Moving bolt mesh"), Bolt)) return;
		// Measure against the rendered mesh in its imported space, independently of the wrist target.
		const FVector Knob = Bolt->GetComponentTransform().TransformPosition(FVector(-28.91, 4.37, 1.96));
		TestTrue(TEXT("Fingers closed on moving handle"), Gun.GetBoltReach() > .99f);
		TestTrue(TEXT("Index hooks under knob"), FVector::Dist(Mesh.GetSocketLocation(TEXT("index_03_r")), Knob) < 3.);
		TestTrue(TEXT("Thumb opposes index"), FVector::Dist(Mesh.GetSocketLocation(TEXT("thumb_03_r")), Knob) < 5.);
	};
	// A controller turn must not move the rifle pivot in view space. Compare
	// consecutive frames, with the camera alternating direction across centre.
	const auto Pivot = MakeShared<FVector>();
	const FRotator OriginalRotation = PC->GetControlRotation();
	for (int32 I = 0; I <= 10; ++I)
	{
		Step(I == 0 ? .65f : .001f, [this, Pivot, OriginalRotation, I](AHuntCharacter& Hunter, UHuntWinchesterComponent& Gun)
		{
			if (APlayerController* Player = Cast<APlayerController>(Hunter.GetController()))
			{
				FVector Eye;
				FRotator View;
				Player->GetPlayerViewPoint(Eye, View);
				const FVector Local = View.UnrotateVector(Gun.GetComponentLocation() - Eye);
				if (!I) *Pivot = Local;
				TestTrue(TEXT("Stable camera-relative pivot"), FVector::Dist(Local, *Pivot) < .05);
				Player->SetControlRotation(I == 10 ? OriginalRotation :
					OriginalRotation + FRotator(2. * FMath::Sin(double(I)), I % 2 ? 4 : -4, 0));
			}
		});
	}
	Step(0.6f, [this, CheckHands, CheckSupport, Pivot, Capture](AHuntCharacter& Hunter, UHuntWinchesterComponent& Gun)
	{
		TestTrue(TEXT("Ready on ground"), Hunter.GetCharacterMovement()->IsMovingOnGround() && Gun.GetGripWeight() >= 1.f);
		TestTrue(TEXT("Visible at rest"), Gun.GetChildComponent(0) && Gun.GetChildComponent(0)->IsVisible());
		TestNotNull(TEXT("First-person grip"), Cast<UHuntGripAnimInstance>(Hunter.GetFirstPersonMesh()->GetAnimInstance()));
		CheckHands(*Hunter.GetFirstPersonMesh(), Gun);
		CheckSupport(*Hunter.GetFirstPersonMesh(), Gun);
		const FVector Eye = Hunter.GetViewCameraComponent()->GetComponentLocation();
		TestTrue(TEXT("No idle drift"), Hunter.GetViewRotation().UnrotateVector(Gun.GetComponentLocation() - Eye).Equals(*Pivot, .05));
		for (const FName Joint : {FName(TEXT("index_02_l")), FName(TEXT("middle_02_l")), FName(TEXT("ring_02_l")),
			FName(TEXT("pinky_02_l")), FName(TEXT("index_02_r")), FName(TEXT("thumb_02_l"))})
		{
			const FVector Local = Gun.GetComponentTransform().InverseTransformPosition(Hunter.GetFirstPersonMesh()->GetSocketLocation(Joint));
			const bool bThumb = Joint == TEXT("thumb_02_l");
			TestTrue(*FString::Printf(TEXT("%s outside the stock"), *Joint.ToString()), (bThumb ? -Local.Y : Local.Y) > 2.3);
		}
		Capture(TEXT("Ready"));
	});
	// Screenshot readback can consume a full latent delay. Start each input on a new tick.
	Step(.05f, [Key](AHuntCharacter& Hunter, UHuntWinchesterComponent&)
	{
		Key(Hunter, EKeys::RightMouseButton, IE_Pressed);
	});
	Step(0.6f, [this, Capture](AHuntCharacter& Hunter, UHuntWinchesterComponent& Gun)
	{
		TestTrue(TEXT("Hold to aim"), Gun.IsThroughScope() && Gun.GetLookScale() < 1.f);
		TestFalse(TEXT("No first-person arms in the lens"), Hunter.GetFirstPersonMesh()->IsVisible());
		FMinimalViewInfo View;
		Hunter.CalcCamera(0.f, View);
		TestTrue(TEXT("Scoped FOV"), View.FOV < 40.f);
		TestTrue(TEXT("Scope axis centred"), View.Rotation.Vector().Equals(Gun.GetForwardVector(), 0.001));
		Capture(TEXT("Scope"));
	});
	Step(.05f, [Key](AHuntCharacter& Hunter, UHuntWinchesterComponent&)
	{
		Key(Hunter, EKeys::R, IE_Pressed);
	});
	Step(0.45f, [this, Key, CheckBoltGrip, Capture](AHuntCharacter& Hunter, UHuntWinchesterComponent& Gun)
	{
		if (const USceneComponent* Bolt = Gun.GetChildComponent(1))
		{
			TestTrue(TEXT("Bolt lifted away from rest"), !Bolt->GetRelativeLocation().IsNearlyZero());
		}
		TestTrue(TEXT("Arms visible for the bolt stroke"), Hunter.GetFirstPersonMesh()->IsVisible());
		TestTrue(TEXT("Bolt interrupts aim"), Gun.IsCycling() && !Gun.IsThroughScope());
		CheckBoltGrip(*Hunter.GetFirstPersonMesh(), Gun);
		Capture(TEXT("Cycle"));
		Key(Hunter, EKeys::R, IE_Released);
	});
	Step(1.35f, [this, Key](AHuntCharacter& Hunter, UHuntWinchesterComponent& Gun)
	{
		if (const USceneComponent* Bolt = Gun.GetChildComponent(1))
		{
			TestTrue(TEXT("Bolt returned to rest"), Bolt->GetRelativeLocation().IsNearlyZero());
		}
		TestTrue(TEXT("Held aim resumes after bolt closes"), !Gun.IsCycling() && Gun.IsThroughScope());
		Key(Hunter, EKeys::RightMouseButton, IE_Released);
		Hunter.SetThirdPersonEnabled(true);
	});
	Step(0.55f, [this, WeakBody, CheckHands, CheckSupport, Capture](AHuntCharacter& Hunter, UHuntWinchesterComponent& Gun)
	{
		TestTrue(TEXT("Release restores normal view"), !Gun.IsThroughScope() && Gun.GetAimAlpha() == 0.f);
		TestTrue(TEXT("Third-person rifle visible"), Gun.GetChildComponent(0) && Gun.GetChildComponent(0)->IsVisible());
		if (USkeletalMeshComponent* Visual = WeakBody.Get())
		{
			CheckHands(*Visual, Gun);
			CheckSupport(*Visual, Gun);
		}
		Capture(TEXT("ThirdPerson"));
	});
	Step(.05f, [](AHuntCharacter&, UHuntWinchesterComponent& Gun)
	{
		Gun.SetAimHeld(true);
	});
	Step(.55f, [this, WeakBody, CheckHands, CheckSupport, Capture](AHuntCharacter&, UHuntWinchesterComponent& Gun)
	{
		Capture(TEXT("Shoulder"));
		TestTrue(TEXT("Rifle shouldered in third person"), Gun.GetAimAlpha() > .99f);
		if (USkeletalMeshComponent* Visual = WeakBody.Get())
		{
			CheckHands(*Visual, Gun);
			CheckSupport(*Visual, Gun);
		}
	});
	// Optional inspection view. The game camera and aiming state are restored before the pitch checks.
	if (bScreens)
	{
		Step(.3f, [](AHuntCharacter& Hunter, UHuntWinchesterComponent& Gun)
		{
			APlayerController* Player = CastChecked<APlayerController>(Hunter.GetController());
			const FTransform& Pose = Gun.GetComponentTransform();
			const FVector Eye = Pose.TransformPosition(FVector(-12., 150., 11.));
			const FVector Focus = Pose.TransformPosition(FVector(-4., 0., 2.));
			if (ACameraActor* Camera = Hunter.GetWorld()->SpawnActor<ACameraActor>(Eye, (Focus - Eye).Rotation()))
			{
				Camera->SetOwner(&Hunter);
				Camera->GetCameraComponent()->SetFieldOfView(51.f);
				Camera->SetLifeSpan(15.f);
				Player->SetViewTarget(Camera);
			}
		});
		Step(.8f, [Capture](AHuntCharacter&, UHuntWinchesterComponent&){ Capture(TEXT("AimSide")); });
		Step(.1f, [](AHuntCharacter&, UHuntWinchesterComponent& Gun){ Gun.SetAimHeld(false); });
		Step(.75f, [](AHuntCharacter& Hunter, UHuntWinchesterComponent& Gun)
		{
			APlayerController* Player = CastChecked<APlayerController>(Hunter.GetController());
			if (ACameraActor* Camera = Cast<ACameraActor>(Player->GetViewTarget()); Camera && Camera->GetOwner() == &Hunter)
			{
				const FTransform& Pose = Gun.GetComponentTransform();
				const FVector Eye = Pose.TransformPosition(FVector(68., 160., 37.));
				Camera->SetActorLocationAndRotation(Eye, (Pose.TransformPosition(FVector(-6., 0., 13.)) - Eye).Rotation());
				Camera->GetCameraComponent()->SetFieldOfView(55.f);
			}
		});
		Step(.8f, [Capture](AHuntCharacter&, UHuntWinchesterComponent&){ Capture(TEXT("HoldSide")); });
		Step(.25f, [](AHuntCharacter& Hunter, UHuntWinchesterComponent& Gun)
		{
			APlayerController* Player = CastChecked<APlayerController>(Hunter.GetController());
			if (ACameraActor* Camera = Cast<ACameraActor>(Player->GetViewTarget()); Camera && Camera->GetOwner() == &Hunter)
			{
				Player->SetViewTarget(&Hunter);
				Camera->Destroy();
			}
			Gun.SetAimHeld(true);
		});
	}
	for (const double Pitch : {38., -38.})
	{
		Step(bScreens ? .6f : .05f, [OriginalRotation, Pitch](AHuntCharacter& Hunter, UHuntWinchesterComponent&)
		{
			if (AController* Player = Hunter.GetController())
			{
				Player->SetControlRotation(FRotator(Pitch, OriginalRotation.Yaw, 0));
			}
		});
		Step(.55f, [WeakBody, CheckHands](AHuntCharacter&, UHuntWinchesterComponent& Gun)
		{
			if (USkeletalMeshComponent* Visual = WeakBody.Get()) CheckHands(*Visual, Gun);
		});
	}
	Step(.05f, [OriginalRotation](AHuntCharacter& Hunter, UHuntWinchesterComponent&)
	{
		if (AController* Player = Hunter.GetController()) Player->SetControlRotation(OriginalRotation);
	});
	Step(.5f, [](AHuntCharacter&, UHuntWinchesterComponent& Gun)
	{
		Gun.SetAimHeld(false);
		Gun.CycleBolt();
	});
	Step(.59f, [WeakBody, CheckBoltGrip, CheckSupport](AHuntCharacter&, UHuntWinchesterComponent& Gun)
	{
		if (USkeletalMeshComponent* Visual = WeakBody.Get())
		{
			CheckBoltGrip(*Visual, Gun);
			CheckSupport(*Visual, Gun);
		}
	});
	Step(.85f, [this, bOriginalThird, OriginalTick, WeakBody, OriginalBodyTick, CheckHands](AHuntCharacter& Hunter, UHuntWinchesterComponent& Gun)
	{
		TestTrue(TEXT("Hand releases bolt"), !Gun.IsCycling() && Gun.GetBoltReach() == 0.f);
		if (USkeletalMeshComponent* Visual = WeakBody.Get())
		{
			CheckHands(*Visual, Gun);
			const FVector Index = Gun.GetComponentTransform().InverseTransformPosition(Visual->GetSocketLocation(TEXT("index_03_r")));
			TestTrue(TEXT("Index straightens along the stock again"), Index.X > -23 && Index.Y > 2.3);
			Visual->VisibilityBasedAnimTickOption = OriginalBodyTick;
		}
		Hunter.GetFirstPersonMesh()->VisibilityBasedAnimTickOption = OriginalTick;
		Hunter.SetThirdPersonEnabled(bOriginalThird);
	});
	return true;
}

#endif
