#if WITH_DEV_AUTOMATION_TESTS && !UE_BUILD_SHIPPING

#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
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

#endif
