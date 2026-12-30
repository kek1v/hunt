// Copyright Epic Games, Inc. All Rights Reserved.

#include "Debug/HuntObstacleCourse.h"

#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Engine/CollisionProfile.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	const FLinearColor ColorFloor(0.11f, 0.13f, 0.14f);
	const FLinearColor ColorWall(0.08f, 0.095f, 0.105f);
	const FLinearColor ColorLane(0.72f, 0.74f, 0.70f);
	const FLinearColor ColorSlalom(0.85f, 0.60f, 0.05f);
	const FLinearColor ColorMantle(0.78f, 0.34f, 0.06f);
	const FLinearColor ColorHighClimb(0.68f, 0.12f, 0.10f);
	const FLinearColor ColorDropTower(0.12f, 0.28f, 0.56f);
	const FLinearColor ColorStairs(0.08f, 0.44f, 0.42f);
	const FLinearColor ColorSlopes(0.20f, 0.46f, 0.16f);
	const FLinearColor ColorSteepReject(0.54f, 0.14f, 0.14f);
	const FLinearColor ColorCrouch(0.30f, 0.22f, 0.56f);
	const FLinearColor ColorJumpGaps(0.72f, 0.44f, 0.08f);
	const FLinearColor ColorWood(0.26f, 0.15f, 0.08f);
	const FLinearColor ColorRock(0.26f, 0.28f, 0.30f);

	constexpr float MantleHeightsCm[4] = { 80.0f, 100.0f, 120.0f, 145.0f };
	constexpr float MantleCentersX[4] = { 550.0f, 830.0f, 1110.0f, 1390.0f };
	constexpr float HighClimbHeightsCm[3] = { 170.0f, 205.0f, 240.0f };
	constexpr float HighClimbCentersX[3] = { 1880.0f, 2200.0f, 2520.0f };
}

AHuntObstacleCourse::AHuntObstacleCourse()
{
	PrimaryActorTick.bCanEverTick = false;

	USceneComponent* Root = CreateDefaultSubobject<USceneComponent>(TEXT("CourseRoot"));
	SetRootComponent(Root);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeFinder(TEXT("/Engine/BasicShapes/Cube.Cube"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> CylinderFinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> PaintFinder(TEXT("/Game/Maps/Range/M_RangePaint.M_RangePaint"));

	CubeMesh = CubeFinder.Object;
	CylinderMesh = CylinderFinder.Object;
	PaintMaterial = PaintFinder.Object;

	// Persistent arena floor (top surface at local Z = 0) guarantees valid PlayerStart spawn collision immediately.
	ArenaFloor = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("ArenaFloor"));
	ArenaFloor->SetupAttachment(RootComponent);
	if (CubeMesh)
	{
		ArenaFloor->SetStaticMesh(CubeMesh);
	}
	if (PaintMaterial)
	{
		ArenaFloor->SetMaterial(0, PaintMaterial);
	}
	ArenaFloor->SetRelativeLocation(FVector(1800.0, 0.0, -50.0));
	ArenaFloor->SetRelativeScale3D(FVector(110.0, 80.0, 1.0));
	ArenaFloor->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
	ArenaFloor->SetGenerateOverlapEvents(false);
}

void AHuntObstacleCourse::OnConstruction(const FTransform& InTransform)
{
	Super::OnConstruction(InTransform);
	RebuildCourse();
}

void AHuntObstacleCourse::PostInitializeComponents()
{
	Super::PostInitializeComponents();
	if (BuiltComponents.IsEmpty())
	{
		RebuildCourse();
	}
}

void AHuntObstacleCourse::ClearBuiltComponents()
{
	for (USceneComponent* Comp : BuiltComponents)
	{
		if (IsValid(Comp))
		{
			Comp->DestroyComponent();
		}
	}
	BuiltComponents.Reset();
	TintMaterials.Reset();
	SolidObstacleCount = 0;
}

UMaterialInstanceDynamic* AHuntObstacleCourse::GetOrCreateTintMaterial(const FName& InKey, const FLinearColor& InColor)
{
	if (TObjectPtr<UMaterialInstanceDynamic>* Found = TintMaterials.Find(InKey))
	{
		return Found->Get();
	}

	if (!PaintMaterial)
	{
		return nullptr;
	}

	UMaterialInstanceDynamic* Mid = UMaterialInstanceDynamic::Create(PaintMaterial, this);
	if (Mid)
	{
		Mid->SetVectorParameterValue(TEXT("Tint"), InColor);
		TintMaterials.Add(InKey, Mid);
	}
	return Mid;
}

UStaticMeshComponent* AHuntObstacleCourse::AddBox(
	const FVector& InCenter,
	const FVector& InSizeCm,
	const FRotator& InRotation,
	const FName& InColorKey,
	const FLinearColor& InColor,
	bool bInSolid)
{
	if (!CubeMesh)
	{
		return nullptr;
	}

	UStaticMeshComponent* MeshComp = NewObject<UStaticMeshComponent>(this);
	MeshComp->SetupAttachment(RootComponent);
	MeshComp->SetStaticMesh(CubeMesh);
	if (UMaterialInstanceDynamic* Mid = GetOrCreateTintMaterial(InColorKey, InColor))
	{
		MeshComp->SetMaterial(0, Mid);
	}
	MeshComp->SetRelativeLocationAndRotation(InCenter, InRotation);
	MeshComp->SetRelativeScale3D(InSizeCm * 0.01);
	MeshComp->SetCollisionProfileName(bInSolid ? UCollisionProfile::BlockAll_ProfileName : UCollisionProfile::NoCollision_ProfileName);
	MeshComp->SetGenerateOverlapEvents(false);
	MeshComp->SetCastShadow(bInSolid);
	MeshComp->RegisterComponent();

	BuiltComponents.Add(MeshComp);
	if (bInSolid)
	{
		++SolidObstacleCount;
	}
	return MeshComp;
}

UStaticMeshComponent* AHuntObstacleCourse::AddCylinder(
	const FVector& InCenter,
	float InRadiusCm,
	float InLengthCm,
	const FRotator& InRotation,
	const FName& InColorKey,
	const FLinearColor& InColor,
	bool bInSolid)
{
	if (!CylinderMesh)
	{
		return nullptr;
	}

	UStaticMeshComponent* MeshComp = NewObject<UStaticMeshComponent>(this);
	MeshComp->SetupAttachment(RootComponent);
	MeshComp->SetStaticMesh(CylinderMesh);
	if (UMaterialInstanceDynamic* Mid = GetOrCreateTintMaterial(InColorKey, InColor))
	{
		MeshComp->SetMaterial(0, Mid);
	}
	MeshComp->SetRelativeLocationAndRotation(InCenter, InRotation);
	const double DiameterScale = static_cast<double>(InRadiusCm) * 0.02;
	MeshComp->SetRelativeScale3D(FVector(DiameterScale, DiameterScale, static_cast<double>(InLengthCm) * 0.01));
	MeshComp->SetCollisionProfileName(bInSolid ? UCollisionProfile::BlockAll_ProfileName : UCollisionProfile::NoCollision_ProfileName);
	MeshComp->SetGenerateOverlapEvents(false);
	MeshComp->SetCastShadow(bInSolid);
	MeshComp->RegisterComponent();

	BuiltComponents.Add(MeshComp);
	if (bInSolid)
	{
		++SolidObstacleCount;
	}
	return MeshComp;
}

void AHuntObstacleCourse::AddLabel(const FVector& InLocation, const FRotator& InRotation, const FString& InText, float InWorldSize)
{
	if (!bShowZoneLabels)
	{
		return;
	}

	UTextRenderComponent* TextComp = NewObject<UTextRenderComponent>(this);
	TextComp->SetupAttachment(RootComponent);
	TextComp->SetRelativeLocationAndRotation(InLocation, InRotation);
	TextComp->SetText(FText::FromString(InText));
	TextComp->SetHorizontalAlignment(EHTA_Center);
	TextComp->SetVerticalAlignment(EVRTA_TextCenter);
	TextComp->SetWorldSize(InWorldSize);
	TextComp->SetTextRenderColor(FColor(20, 24, 30));
	TextComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	TextComp->SetCastShadow(false);
	TextComp->RegisterComponent();

	BuiltComponents.Add(TextComp);
}

void AHuntObstacleCourse::RebuildCourse()
{
	ClearBuiltComponents();

	if (ArenaFloor)
	{
		if (UMaterialInstanceDynamic* FloorMid = GetOrCreateTintMaterial(TEXT("Floor"), ColorFloor))
		{
			ArenaFloor->SetMaterial(0, FloorMid);
		}
	}

	BuildPerimeterAndMarkers();
	BuildMantleZone();
	BuildHighClimbZone();
	BuildDropTowerZone();
	BuildStairsAndStepsZone();
	BuildSlopesZone();
	BuildCrouchTunnelsZone();
	BuildJumpGapsZone();
	BuildRoughTerrainZone();
}

void AHuntObstacleCourse::BuildPerimeterAndMarkers()
{
	// Central 35 m sprint, slalom, and pivot lane down +X (Y in [-300, +300]).
	AddBox(FVector(1750.0, -310.0, 0.25), FVector(3800.0, 14.0, 0.5), FRotator::ZeroRotator, TEXT("Lane"), ColorLane, false);
	AddBox(FVector(1750.0, 310.0, 0.25), FVector(3800.0, 14.0, 0.5), FRotator::ZeroRotator, TEXT("Lane"), ColorLane, false);

	for (int32 M = 0; M <= 35; M += 5)
	{
		const double X = static_cast<double>(M) * 100.0;
		AddBox(FVector(X, 0.0, 0.25), FVector(12.0, 600.0, 0.5), FRotator::ZeroRotator, TEXT("Lane"), ColorLane, false);
		if (M > 0)
		{
			AddLabel(FVector(X, -345.0, 26.0), FRotator(0.0, 90.0, 0.0), FString::Printf(TEXT("%d m"), M), 22.0f);
		}
	}

	// Slalom bollards along X = 1100..2900 for sharp weaving, 90/180 pivots, and stops.
	for (int32 I = 0; I < 7; ++I)
	{
		const double X = 1150.0 + static_cast<double>(I) * 290.0;
		const double Y = (I % 2 == 0) ? -125.0 : 125.0;
		AddCylinder(FVector(X, Y, 65.0), 18.0f, 130.0f, FRotator::ZeroRotator, TEXT("Slalom"), ColorSlalom, true);
	}
	AddLabel(FVector(900.0, 0.0, 220.0), FRotator(0.0, 180.0, 0.0), TEXT("SLALOM & PIVOT TRACK (V = 1P/3P, SHIFT = SPRINT)"), 28.0f);

	if (bIncludePerimeterWalls)
	{
		// Floor spans X [-3700, 7300], Y [-4000, 4000].
		AddBox(FVector(1800.0, -4000.0, 80.0), FVector(11000.0, 40.0, 160.0), FRotator::ZeroRotator, TEXT("Wall"), ColorWall, true);
		AddBox(FVector(1800.0, 4000.0, 80.0), FVector(11000.0, 40.0, 160.0), FRotator::ZeroRotator, TEXT("Wall"), ColorWall, true);
		AddBox(FVector(-3700.0, 0.0, 80.0), FVector(40.0, 8040.0, 160.0), FRotator::ZeroRotator, TEXT("Wall"), ColorWall, true);
		AddBox(FVector(7300.0, 0.0, 80.0), FVector(40.0, 8040.0, 160.0), FRotator::ZeroRotator, TEXT("Wall"), ColorWall, true);
	}
}

void AHuntObstacleCourse::BuildMantleZone()
{
	// Four Mantle blocks (80, 100, 120, 145 cm) on left side (Y < 0), front rim at Y = -590 facing +Y.
	constexpr double DepthY = 220.0;
	constexpr double WidthX = 210.0;
	constexpr double CenterY = -700.0;

	for (int32 I = 0; I < UE_ARRAY_COUNT(MantleHeightsCm); ++I)
	{
		const double H = MantleHeightsCm[I];
		AddBox(
			FVector(MantleCentersX[I], CenterY, H * 0.5),
			FVector(WidthX, DepthY, H),
			FRotator::ZeroRotator,
			TEXT("Mantle"),
			ColorMantle,
			true);
		AddLabel(
			FVector(MantleCentersX[I], CenterY + DepthY * 0.5 + 4.0, H + 32.0),
			FRotator(0.0, 90.0, 0.0),
			FString::Printf(TEXT("MANTLE %d cm"), FMath::RoundToInt32(H)),
			24.0f);
	}

	AddLabel(FVector(970.0, -560.0, 235.0), FRotator(0.0, 90.0, 0.0), TEXT("ZONE 1: MANTLE (68-155 cm)"), 32.0f);
}

void AHuntObstacleCourse::BuildHighClimbZone()
{
	// Three HighClimb walls (170, 205, 240 cm) with shared back exit stairs.
	constexpr double DepthY = 240.0;
	constexpr double WidthX = 240.0;
	constexpr double CenterY = -710.0;

	for (int32 I = 0; I < UE_ARRAY_COUNT(HighClimbHeightsCm); ++I)
	{
		const double H = HighClimbHeightsCm[I];
		AddBox(
			FVector(HighClimbCentersX[I], CenterY, H * 0.5),
			FVector(WidthX, DepthY, H),
			FRotator::ZeroRotator,
			TEXT("HighClimb"),
			ColorHighClimb,
			true);
		AddLabel(
			FVector(HighClimbCentersX[I], CenterY + DepthY * 0.5 + 4.0, H + 34.0),
			FRotator(0.0, 90.0, 0.0),
			FString::Printf(TEXT("CLIMB %d cm"), FMath::RoundToInt32(H)),
			24.0f);
	}

	AddLabel(FVector(2200.0, -560.0, 325.0), FRotator(0.0, 90.0, 0.0), TEXT("ZONE 2: HIGH CLIMB (155-255 cm)"), 32.0f);
}

void AHuntObstacleCourse::BuildDropTowerZone()
{
	// Stepped landing tower (100, 180, 280 cm drops) with stairs along -Y side to test light vs heavy landings.
	constexpr double BaseX = 3220.0;
	constexpr double FrontY = -720.0;

	// Three drop decks facing +Y.
	const double DropHeights[3] = { 100.0, 180.0, 280.0 };
	for (int32 I = 0; I < 3; ++I)
	{
		const double X = BaseX + I * 260.0;
		const double H = DropHeights[I];
		AddBox(FVector(X, FrontY, H * 0.5), FVector(220.0, 220.0, H), FRotator::ZeroRotator, TEXT("DropTower"), ColorDropTower, true);
		AddLabel(
			FVector(X, FrontY + 114.0, H + 34.0),
			FRotator(0.0, 90.0, 0.0),
			FString::Printf(TEXT("DROP %d cm"), FMath::RoundToInt32(H)),
			24.0f);
	}

	// Connecting back steps ascending from X = BaseX - 300 up to 280 cm behind the decks (Y = -980).
	constexpr int32 NumSteps = 14;
	constexpr double StepRise = 20.0;
	constexpr double StepTread = 34.0;
	for (int32 S = 0; S < NumSteps; ++S)
	{
		const double H = (S + 1) * StepRise;
		const double X = BaseX - 180.0 + S * StepTread;
		AddBox(FVector(X, FrontY - 210.0, H * 0.5), FVector(StepTread + 2.0, 180.0, H), FRotator::ZeroRotator, TEXT("DropTower"), ColorDropTower, true);
	}
	// Top bridge linking stairs to the 280 cm deck.
	AddBox(FVector(BaseX + 520.0, FrontY - 210.0, 140.0), FVector(460.0, 180.0, 280.0), FRotator::ZeroRotator, TEXT("DropTower"), ColorDropTower, true);

	AddLabel(FVector(BaseX + 260.0, -560.0, 365.0), FRotator(0.0, 90.0, 0.0), TEXT("ZONE 3: DROP-OFF LANDINGS"), 32.0f);
}

void AHuntObstacleCourse::BuildStairsAndStepsZone()
{
	// Right side (Y > 0): gentle stairs (16 cm), steep stairs (24 cm), step-up curbs, and uneven FootPlacement pads.
	constexpr double StartY = 590.0;

	// 1. Gentle stairs (12 steps x 16 cm rise = 192 cm) at X = 560.
	for (int32 S = 0; S < 12; ++S)
	{
		const double H = (S + 1) * 16.0;
		const double Y = StartY + (S + 0.5) * 36.0;
		AddBox(FVector(560.0, Y, H * 0.5), FVector(220.0, 38.0, H), FRotator::ZeroRotator, TEXT("Stairs"), ColorStairs, true);
	}

	// 2. Steep stairs (8 steps x 24 cm rise = 192 cm) at X = 860.
	for (int32 S = 0; S < 8; ++S)
	{
		const double H = (S + 1) * 24.0;
		const double Y = StartY + (S + 0.5) * 32.0;
		AddBox(FVector(860.0, Y, H * 0.5), FVector(220.0, 34.0, H), FRotator::ZeroRotator, TEXT("Stairs"), ColorStairs, true);
	}

	// Shared top landing deck connecting both staircases.
	AddBox(FVector(710.0, StartY + 560.0, 96.0), FVector(560.0, 280.0, 192.0), FRotator::ZeroRotator, TEXT("Stairs"), ColorStairs, true);
	// Filler step bridge from steep stairs to shared deck.
	AddBox(FVector(860.0, StartY + 340.0, 96.0), FVector(220.0, 180.0, 192.0), FRotator::ZeroRotator, TEXT("Stairs"), ColorStairs, true);

	// 3. Curbs / MaxStepHeight (45 cm) verification row at X = 1220.
	const double CurbHeights[4] = { 20.0, 32.0, 42.0, 52.0 };
	for (int32 I = 0; I < 4; ++I)
	{
		const double H = CurbHeights[I];
		const double Y = StartY + 80.0 + I * 190.0;
		AddBox(FVector(1220.0, Y, H * 0.5), FVector(200.0, 120.0, H), FRotator::ZeroRotator, TEXT("Stairs"), ColorStairs, true);
		AddLabel(
			FVector(1115.0, Y, H + 26.0),
			FRotator(0.0, 180.0, 0.0),
			FString::Printf(TEXT("STEP %d cm"), FMath::RoundToInt32(H)),
			18.0f);
	}

	// 4. Uneven 4x4 FootPlacement IK pad grid at X = 1480..1760.
	const double PadHeights[16] = {
		10, 22, 14, 28,
		24, 12, 26, 16,
		14, 30, 10, 22,
		20, 16, 28, 12
	};
	for (int32 Row = 0; Row < 4; ++Row)
	{
		for (int32 Col = 0; Col < 4; ++Col)
		{
			const double H = PadHeights[Row * 4 + Col];
			AddBox(
				FVector(1470.0 + Col * 92.0, StartY + 90.0 + Row * 92.0, H * 0.5),
				FVector(84.0, 84.0, H),
				FRotator::ZeroRotator,
				TEXT("Stairs"),
				ColorStairs,
				true);
		}
	}

	AddLabel(FVector(960.0, 560.0, 265.0), FRotator(0.0, -90.0, 0.0), TEXT("ZONE 4: STAIRS, CURBS & FOOT IK"), 32.0f);
}

void AHuntObstacleCourse::BuildSlopesZone()
{
	// Four ramps ascending toward +Y: 15 deg, 30 deg, 42 deg (walkable limit is 45 deg), and 55 deg (reject/slide).
	constexpr double StartY = 590.0;
	struct FRampSpec
	{
		double X;
		double AngleDeg;
		double RunY;
		bool bWalkable;
	};
	const FRampSpec Ramps[4] = {
		{ 2050.0, 15.0, 520.0, true },
		{ 2330.0, 30.0, 360.0, true },
		{ 2610.0, 42.0, 260.0, true },
		{ 2890.0, 55.0, 200.0, false }
	};

	for (const FRampSpec& R : Ramps)
	{
		const double Rad = FMath::DegreesToRadians(R.AngleDeg);
		const double RiseZ = R.RunY * FMath::Tan(Rad);
		const double HypLen = R.RunY / FMath::Cos(Rad);
		const double Thick = 32.0;

		// Top face starts flush at (StartY, Z = 0) and rises toward +Y.
		const double CenterY = StartY + R.RunY * 0.5 + (Thick * 0.5) * FMath::Sin(Rad);
		const double CenterZ = RiseZ * 0.5 - (Thick * 0.5) * FMath::Cos(Rad);

		// Pitch around X axis rotates local Y/Z -> use Roll = -AngleDeg in UE (Roll rotates Y toward +Z).
		AddBox(
			FVector(R.X, CenterY, CenterZ),
			FVector(220.0, HypLen, Thick),
			FRotator(0.0, 0.0, -R.AngleDeg),
			R.bWalkable ? TEXT("Slopes") : TEXT("SteepReject"),
			R.bWalkable ? ColorSlopes : ColorSteepReject,
			true);

		// Flat top deck at end of ramp.
		AddBox(
			FVector(R.X, StartY + R.RunY + 110.0, RiseZ * 0.5),
			FVector(220.0, 220.0, RiseZ),
			FRotator::ZeroRotator,
			R.bWalkable ? TEXT("Slopes") : TEXT("SteepReject"),
			R.bWalkable ? ColorSlopes : ColorSteepReject,
			true);

		AddLabel(
			FVector(R.X, StartY + 20.0, RiseZ + 55.0),
			FRotator(0.0, -90.0, 0.0),
			FString::Printf(TEXT("%d deg%s"), FMath::RoundToInt32(R.AngleDeg), R.bWalkable ? TEXT("") : TEXT(" (SLIDE)")),
			22.0f);
	}

	AddLabel(FVector(2470.0, 560.0, 345.0), FRotator(0.0, -90.0, 0.0), TEXT("ZONE 5: SLOPES & RAMPS (LIMIT 45 deg)"), 32.0f);
}

void AHuntObstacleCourse::BuildCrouchTunnelsZone()
{
	// Straight 135 cm crouch-sprint tunnel along +X (Y = 760) + stepped low ceiling archways (148 / 132 / 124 cm) at Y = 1140.
	constexpr double TunnelStartX = 3350.0;
	constexpr double TunnelLenX = 900.0;
	constexpr double TunnelCenterX = TunnelStartX + TunnelLenX * 0.5;
	constexpr double TunnelY = 760.0;
	constexpr double ClearH = 135.0;
	constexpr double RoofThick = 34.0;
	constexpr double TunnelW = 240.0;

	// Left & right support walls + overhead ceiling slab.
	AddBox(FVector(TunnelCenterX, TunnelY - TunnelW * 0.5 - 15.0, (ClearH + RoofThick) * 0.5), FVector(TunnelLenX, 30.0, ClearH + RoofThick), FRotator::ZeroRotator, TEXT("Crouch"), ColorCrouch, true);
	AddBox(FVector(TunnelCenterX, TunnelY + TunnelW * 0.5 + 15.0, (ClearH + RoofThick) * 0.5), FVector(TunnelLenX, 30.0, ClearH + RoofThick), FRotator::ZeroRotator, TEXT("Crouch"), ColorCrouch, true);
	AddBox(FVector(TunnelCenterX, TunnelY, ClearH + RoofThick * 0.5), FVector(TunnelLenX, TunnelW + 60.0, RoofThick), FRotator::ZeroRotator, TEXT("Crouch"), ColorCrouch, true);
	AddLabel(FVector(TunnelStartX - 10.0, TunnelY, ClearH + 62.0), FRotator(0.0, 180.0, 0.0), TEXT("CROUCH TUNNEL 135 cm (C + SHIFT)"), 24.0f);

	// Three standalone clearance gates along Y = 1160.
	const double GateClearances[3] = { 148.0, 132.0, 124.0 };
	for (int32 I = 0; I < 3; ++I)
	{
		const double X = TunnelStartX + 120.0 + I * 320.0;
		const double H = GateClearances[I];
		AddBox(FVector(X, 1160.0 - 115.0, (H + 26.0) * 0.5), FVector(48.0, 26.0, H + 26.0), FRotator::ZeroRotator, TEXT("Crouch"), ColorCrouch, true);
		AddBox(FVector(X, 1160.0 + 115.0, (H + 26.0) * 0.5), FVector(48.0, 26.0, H + 26.0), FRotator::ZeroRotator, TEXT("Crouch"), ColorCrouch, true);
		AddBox(FVector(X, 1160.0, H + 13.0), FVector(48.0, 256.0, 26.0), FRotator::ZeroRotator, TEXT("Crouch"), ColorCrouch, true);
		AddLabel(
			FVector(X - 28.0, 1160.0, H + 46.0),
			FRotator(0.0, 180.0, 0.0),
			FString::Printf(TEXT("CLEAR %d cm"), FMath::RoundToInt32(H)),
			20.0f);
	}

	AddLabel(FVector(3800.0, 560.0, 255.0), FRotator(0.0, -90.0, 0.0), TEXT("ZONE 6: CROUCH & LOW CLEARANCE"), 32.0f);
}

void AHuntObstacleCourse::BuildJumpGapsZone()
{
	// Far end arena (X = 4350..5400): three raised jump lanes (180, 260, 340 cm gaps) with approach ramps.
	const double GapsCm[3] = { 180.0, 260.0, 340.0 };
	const double LaneY[3] = { -420.0, 0.0, 420.0 };
	constexpr double DeckH = 100.0;
	constexpr double LaunchX = 4520.0;
	constexpr double LaunchLen = 360.0;

	for (int32 I = 0; I < 3; ++I)
	{
		const double Y = LaneY[I];
		const double Gap = GapsCm[I];

		// Approach ramp from X = 4080 up to launch deck at X = 4340 (rise 100 cm over 260 cm = ~21 deg).
		constexpr double RunX = 260.0;
		const double Rad = FMath::Atan2(DeckH, RunX);
		const double Hyp = FMath::Sqrt(RunX * RunX + DeckH * DeckH);
		constexpr double Thick = 28.0;
		const double RampCX = (LaunchX - LaunchLen * 0.5) - RunX * 0.5 + (Thick * 0.5) * FMath::Sin(Rad);
		const double RampCZ = DeckH * 0.5 - (Thick * 0.5) * FMath::Cos(Rad);
		AddBox(
			FVector(RampCX, Y, RampCZ),
			FVector(Hyp, 220.0, Thick),
			FRotator(FMath::RadiansToDegrees(Rad), 0.0, 0.0),
			TEXT("JumpGaps"),
			ColorJumpGaps,
			true);

		// Launch platform.
		AddBox(FVector(LaunchX, Y, DeckH * 0.5), FVector(LaunchLen, 220.0, DeckH), FRotator::ZeroRotator, TEXT("JumpGaps"), ColorJumpGaps, true);

		// Landing platform after gap.
		const double LandLen = 340.0;
		const double LandX = LaunchX + LaunchLen * 0.5 + Gap + LandLen * 0.5;
		AddBox(FVector(LandX, Y, DeckH * 0.5), FVector(LandLen, 220.0, DeckH), FRotator::ZeroRotator, TEXT("JumpGaps"), ColorJumpGaps, true);

		AddLabel(
			FVector(LaunchX + LaunchLen * 0.5 + Gap * 0.5, Y, DeckH + 75.0),
			FRotator(0.0, 180.0, 0.0),
			FString::Printf(TEXT("GAP %d cm"), FMath::RoundToInt32(Gap)),
			24.0f);
	}

	AddLabel(FVector(4300.0, 0.0, 260.0), FRotator(0.0, 180.0, 0.0), TEXT("ZONE 7: SPRINT JUMP GAPS"), 34.0f);
}

void AHuntObstacleCourse::BuildRoughTerrainZone()
{
	// Behind spawn (X = -650..-1750): fallen logs (step-over, jump-over, mantle-over) + boulder cluster.
	// Cylinders in BasicShapes align along local Z, so Pitch=90 aligns length along X, Roll=90 aligns length along Y.
	AddCylinder(FVector(-760.0, -300.0, 18.0), 18.0f, 460.0f, FRotator(0.0, 12.0, 90.0), TEXT("Wood"), ColorWood, true);
	AddLabel(FVector(-760.0, -300.0, 70.0), FRotator(0.0, 0.0, 0.0), TEXT("LOG 36 cm (STEP)"), 20.0f);

	AddCylinder(FVector(-1080.0, -280.0, 30.0), 30.0f, 480.0f, FRotator(0.0, -10.0, 90.0), TEXT("Wood"), ColorWood, true);
	AddLabel(FVector(-1080.0, -280.0, 95.0), FRotator(0.0, 0.0, 0.0), TEXT("LOG 60 cm (JUMP)"), 20.0f);

	AddCylinder(FVector(-1440.0, -260.0, 48.0), 48.0f, 500.0f, FRotator(0.0, 6.0, 90.0), TEXT("Wood"), ColorWood, true);
	AddLabel(FVector(-1440.0, -260.0, 130.0), FRotator(0.0, 0.0, 0.0), TEXT("LOG 96 cm (MANTLE)"), 20.0f);

	// Stepped natural rock / boulder field on -X, +Y side.
	AddBox(FVector(-820.0, 360.0, 22.0), FVector(180.0, 160.0, 44.0), FRotator(0.0, 14.0, 0.0), TEXT("Rock"), ColorRock, true);
	AddBox(FVector(-1060.0, 480.0, 48.0), FVector(210.0, 190.0, 96.0), FRotator(0.0, -22.0, 0.0), TEXT("Rock"), ColorRock, true);
	AddBox(FVector(-1360.0, 380.0, 70.0), FVector(240.0, 220.0, 140.0), FRotator(0.0, 8.0, 0.0), TEXT("Rock"), ColorRock, true);
	AddBox(FVector(-1660.0, 440.0, 95.0), FVector(260.0, 240.0, 190.0), FRotator(0.0, -11.0, 0.0), TEXT("Rock"), ColorRock, true);

	// Low fallen trunk bridge for forest crouch-under test.
	AddCylinder(FVector(-940.0, 80.0, 152.0), 20.0f, 440.0f, FRotator(0.0, 0.0, 90.0), TEXT("Wood"), ColorWood, true);
	AddBox(FVector(-940.0, -145.0, 76.0), FVector(50.0, 50.0, 152.0), FRotator::ZeroRotator, TEXT("Rock"), ColorRock, true);
	AddBox(FVector(-940.0, 305.0, 76.0), FVector(50.0, 50.0, 152.0), FRotator::ZeroRotator, TEXT("Rock"), ColorRock, true);
	AddLabel(FVector(-940.0, 80.0, 200.0), FRotator(0.0, 0.0, 0.0), TEXT("FALLEN LOG ARCH 132 cm"), 20.0f);

	AddLabel(FVector(-700.0, 100.0, 265.0), FRotator(0.0, 0.0, 0.0), TEXT("ZONE 8: FOREST LOGS & BOULDERS"), 32.0f);
}

FTransform AHuntObstacleCourse::GetMantleApproachTransform(int32 InBlockIndex) const
{
	const int32 Idx = FMath::Clamp(InBlockIndex, 0, static_cast<int32>(UE_ARRAY_COUNT(MantleCentersX)) - 1);
	// Front rim is at Y = -590 facing +Y; approach point sits 72 cm in front facing -Y (Yaw = -90).
	const FTransform Local(FRotator(0.0, -90.0, 0.0), FVector(MantleCentersX[Idx], -518.0, 96.0));
	return Local * GetActorTransform();
}

FTransform AHuntObstacleCourse::GetHighClimbApproachTransform(int32 InWallIndex) const
{
	const int32 Idx = FMath::Clamp(InWallIndex, 0, static_cast<int32>(UE_ARRAY_COUNT(HighClimbCentersX)) - 1);
	const FTransform Local(FRotator(0.0, -90.0, 0.0), FVector(HighClimbCentersX[Idx], -518.0, 96.0));
	return Local * GetActorTransform();
}

FTransform AHuntObstacleCourse::GetCrouchTunnelApproachTransform() const
{
	const FTransform Local(FRotator(0.0, 0.0, 0.0), FVector(3230.0, 760.0, 96.0));
	return Local * GetActorTransform();
}
