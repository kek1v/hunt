#if WITH_DEV_AUTOMATION_TESTS && !UE_BUILD_SHIPPING

#include "Character/HuntCharacter.h"
#include "Components/CapsuleComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"
#include "Misc/AutomationTest.h"
#include "Water/HuntRiverHydrologyProfile.h"
#include "Water/HuntWaterBody.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHuntRiverGridTest, "Hunt.Water.BigHole.Confluence",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FHuntRiverGridTest::RunTest(const FString& Parameters)
{
	for (const FWorldContext& Context : GEngine->GetWorldContexts())
	{
		UWorld* World = Context.World();
		if (!World || !World->IsGameWorld() || !World->GetMapName().EndsWith(TEXT("L_BigHole_32km")))
		{
			continue;
		}
		UHuntWaterSubsystem* Water = World->GetSubsystem<UHuntWaterSubsystem>();
		if (!TestNotNull(TEXT("Water subsystem"), Water))
		{
			return false;
		}
		// Big Lake Creek meets the Big Hole River at survey vertex (2809,1550).
		const FVector Join(611811.023622, -379527.559055, 82082.055);
		FHuntWaterQueryResult S;
		if (!TestTrue(TEXT("Wet junction"), Water->QueryFlowFieldAtLocation(Join, S)))
		{
			return false;
		}
		TestTrue(TEXT("Grid registered"), S.WaterBody.IsValid() && S.WaterBody->GetWaterBodyType() == EHuntWaterBodyType::RiverGrid);
		TestTrue(TEXT("Surface depth"), FMath::IsNearlyEqual(S.ImmersionDepth, 50.f, .1f));
		TestTrue(TEXT("Column"), FMath::IsNearlyEqual(S.WaterColumnDepth, 208.62f, .1f));
		TestTrue(TEXT("Downstream velocity"), S.SurfaceFlowVelocity.Equals(FVector(69, -82, 0), .1));
		const UHuntRiverHydrologyProfile* Profile = Water->GetHydrologyProfile();
		const float Mean = Profile->EvaluateImmersedVelocityScale(S.ImmersionDepth, S.WaterColumnDepth);
		TestTrue(TEXT("Immersed current lies between foot and surface speeds"),
			S.FlowVelocity.Size() <= Mean * S.SurfaceFlowVelocity.Size() && Mean <= 1.f);
		TestTrue(TEXT("Full-column mean matches the power law"), FMath::IsNearlyEqual(
			Profile->EvaluateImmersedVelocityScale(S.WaterColumnDepth, S.WaterColumnDepth),
			Profile->BedFrictionFloor + (1.f - Profile->BedFrictionFloor) / (Profile->VerticalVelocityExponent + 1.f)));
		for (const FVector& Delta : { FVector(1,0,0), FVector(-1,0,0), FVector(0,1,0), FVector(0,-1,0) })
		{
			FHuntWaterQueryResult Side;
			TestTrue(TEXT("Continuous flow"), Water->QueryFlowFieldAtLocation(Join + Delta, Side)
				&& Side.SurfaceFlowVelocity.Equals(S.SurfaceFlowVelocity, 1.)
				&& FMath::Abs(Side.SurfaceHeightZ - S.SurfaceHeightZ) < 1.f);
		}
		TestFalse(TEXT("Below bed"), Water->QueryFlowFieldAtLocation(Join - FVector(0,0,300), S));
		TestFalse(TEXT("Dry upland"), Water->QueryFlowFieldAtLocation(FVector(0,0,90000), S));
		return !HasAnyErrors();
	}
	AddWarning(TEXT("Run on L_BigHole_32km to exercise the baked river grid."));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHuntRiverSwimTest, "Hunt.Water.BigHole.Swimming",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FHuntRiverSwimTest::RunTest(const FString& Parameters)
{
	for (const FWorldContext& Context : GEngine->GetWorldContexts())
	{
		UWorld* World = Context.World();
		if (!World || !World->IsGameWorld() || !World->GetMapName().EndsWith(TEXT("L_BigHole_32km")))
		{
			continue;
		}

		APlayerController* PC = World->GetFirstPlayerController();
		AHuntCharacter* Hunter = PC ? Cast<AHuntCharacter>(PC->GetPawn()) : nullptr;
		if (!TestNotNull(TEXT("Playable hunter"), Hunter))
		{
			return false;
		}
		if (!TestTrue(TEXT("Walk mode required after BugItGo"), Hunter->GetActorEnableCollision()))
		{
			return false;
		}

		// Start in deep water with no input. The grid has no matching engine physics volume.
		const FVector Start(611811.023622, -379527.559055, 82132.055 + Hunter->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() - 120.0);
		const FVector OriginalLocation = Hunter->GetActorLocation();
		const TWeakObjectPtr<AHuntCharacter> WeakHunter(Hunter);
		const double StartTime = World->GetTimeSeconds();
		Hunter->GetCharacterMovement()->StopMovementImmediately();
		Hunter->SetActorLocation(Start, false, nullptr, ETeleportType::TeleportPhysics);
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, WeakHunter, StartTime, OriginalLocation, Start]()
		{
			AHuntCharacter* Player = WeakHunter.Get();
			if (!Player)
			{
				AddError(TEXT("Lost player during river test"));
				return true;
			}
			if (Player->GetWorld()->GetTimeSeconds() - StartTime < 2.0)
			{
				return false;
			}

			const FVector Travel = Player->GetActorLocation() - Start;
			const double Drift = FVector::DotProduct(Travel, FVector(69, -82, 0).GetSafeNormal());
			const float Depth = Player->GetWaterImmersionDepth();
			AddInfo(FString::Printf(TEXT("Depth %.1f cm, downstream %.1f cm, velocity %s, mode %s"),
				Depth, Drift, *Player->GetVelocity().ToString(), *Player->GetCharacterMovement()->GetMovementName()));
			TestTrue(TEXT("Continuous swimming"), Player->GetWaterState() == EHuntWaterState::Swimming
				&& Player->GetCharacterMovement()->IsSwimming());
			TestTrue(TEXT("Floats near the surface"), Depth > 110.f && Depth < 152.f && !Player->IsCameraUnderwater());
			TestTrue(TEXT("Drifts with the river without outrunning it"), Drift > 65.0 && Drift < 230.0);

			UMaterialParameterCollection* WaterMPC = LoadObject<UMaterialParameterCollection>(nullptr,
				TEXT("/Game/Environment/Materials/MPC_HuntWater.MPC_HuntWater"));
			UMaterialParameterCollectionInstance* Instance = WaterMPC ? Player->GetWorld()->GetParameterCollectionInstance(WaterMPC) : nullptr;
			bool bHasEntryRing = false;
			for (int32 Index = 0; Instance && Index < 4; ++Index)
			{
				FLinearColor Impact;
				const FName Name(*FString::Printf(TEXT("RiverImpact%d"), Index));
				bHasEntryRing |= Instance->GetVectorParameterValue(Name, Impact) && Impact.A > 0.f
					&& Impact.B >= StartTime - 0.01 && FVector2D::Distance(FVector2D(Impact.R, Impact.G), FVector2D(Start)) < 10.0;
			}
			TestTrue(TEXT("River material received the entry impact in world space"), bHasEntryRing);
			Player->GetCharacterMovement()->StopMovementImmediately();
			Player->SetActorLocation(OriginalLocation, false, nullptr, ETeleportType::TeleportPhysics);
			return true;
		}));
		return true;
	}
	AddWarning(TEXT("Run on L_BigHole_32km to exercise river swimming."));
	return true;
}

#endif
