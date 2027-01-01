// Copyright Epic Games, Inc. All Rights Reserved.

#include "Water/HuntWaterRippleSimulator.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetRenderingLibrary.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"
#include "Water/HuntWaterSubsystem.h"

AHuntWaterRippleSimulator::AHuntWaterRippleSimulator()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = true;
	PrimaryActorTick.TickGroup = TG_PostPhysics;
}

void AHuntWaterRippleSimulator::BeginPlay()
{
	Super::BeginPlay();

	if (!RippleSimulationMaterial)
	{
		RippleSimulationMaterial = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Environment/Materials/M_HuntWaterRippleSim.M_HuntWaterRippleSim"));
	}

	if (!WaterMPC)
	{
		WaterMPC = LoadObject<UMaterialParameterCollection>(nullptr, TEXT("/Game/Environment/Materials/MPC_HuntWater.MPC_HuntWater"));
	}

	InitializeRenderTargets();
	WrapWaterSurfaceMaterials();

	if (RippleSimulationMaterial)
	{
		SimulationMID = UMaterialInstanceDynamic::Create(RippleSimulationMaterial, this);
	}

	bHasInitializedCenter = false;
	bSimulationSleeping = true;
	IdleRippleTimeRemaining = 0.0f;
	CurrentRTIndex = 0;

	if (HeightRTs[0])
	{
		static const FName RippleHeightRTName(TEXT("RippleHeightRT"));
		for (UMaterialInstanceDynamic* SurfaceMID : WaterSurfaceMIDs)
		{
			if (SurfaceMID)
			{
				SurfaceMID->SetTextureParameterValue(RippleHeightRTName, HeightRTs[0]);
			}
		}
	}

	if (UWorld* World = GetWorld())
	{
		if (WaterMPC)
		{
			CachedWaterMPCInst = World->GetParameterCollectionInstance(WaterMPC);
			if (UMaterialParameterCollectionInstance* MPCInst = CachedWaterMPCInst.Get())
			{
				MPCInst->SetVectorParameterValue(
					FName(TEXT("RippleSimParams")),
					FLinearColor(0.0f, 0.0f, FMath::Max(500.0f, SimulationWorldSize), 0.0f));
			}
		}
	}
}

void AHuntWaterRippleSimulator::InitializeRenderTargets()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	const int32 Res = FMath::Clamp(SimulationResolution, 64, 512);
	for (int32 Index = 0; Index < 3; ++Index)
	{
		UTextureRenderTarget2D* RT = NewObject<UTextureRenderTarget2D>(this);
		RT->RenderTargetFormat = RTF_RGBA16f;
		RT->ClearColor = FLinearColor(0.0f, 0.0f, 0.0f, 1.0f);
		RT->bAutoGenerateMips = false;
		RT->AddressX = TA_Clamp;
		RT->AddressY = TA_Clamp;
		RT->Filter = TF_Bilinear;
		RT->InitAutoFormat(Res, Res);
		RT->UpdateResourceImmediate(true);
		UKismetRenderingLibrary::ClearRenderTarget2D(World, RT, FLinearColor::Black);
		HeightRTs[Index] = RT;
	}
}

void AHuntWaterRippleSimulator::WrapWaterSurfaceMaterials()
{
	WaterSurfaceMIDs.Reset();
	for (AStaticMeshActor* SurfaceActor : WaterSurfaceActors)
	{
		if (!SurfaceActor)
		{
			continue;
		}

		UStaticMeshComponent* MeshComp = SurfaceActor->GetStaticMeshComponent();
		if (!MeshComp || !MeshComp->GetMaterial(0))
		{
			continue;
		}

		UMaterialInstanceDynamic* SurfaceMID = MeshComp->CreateAndSetMaterialInstanceDynamic(0);
		if (SurfaceMID)
		{
			WaterSurfaceMIDs.Add(SurfaceMID);
		}
	}
}

void AHuntWaterRippleSimulator::Tick(float InDeltaSeconds)
{
	Super::Tick(InDeltaSeconds);

	UWorld* World = GetWorld();
	if (!World || !SimulationMID || !HeightRTs[0] || !HeightRTs[1] || !HeightRTs[2])
	{
		return;
	}

	const int32 Res = FMath::Clamp(SimulationResolution, 64, 512);
	const float WorldSize = FMath::Max(500.0f, SimulationWorldSize);
	const float TexelWorldSize = WorldSize / static_cast<float>(Res);

	// Snap window center to exact texel grid so moving the camera never smears ripples.
	FVector AnchorLoc = GetActorLocation();
	if (const APawn* PlayerPawn = UGameplayStatics::GetPlayerPawn(World, 0))
	{
		AnchorLoc = PlayerPawn->GetActorLocation();
	}

	const FVector2D NewCenterXY(
		FMath::GridSnap(AnchorLoc.X, static_cast<double>(TexelWorldSize)),
		FMath::GridSnap(AnchorLoc.Y, static_cast<double>(TexelWorldSize)));

	FVector2D UVShift = FVector2D::ZeroVector;
	if (bHasInitializedCenter)
	{
		UVShift = (NewCenterXY - SnappedCenterXY) / static_cast<double>(WorldSize);
	}
	else
	{
		bHasInitializedCenter = true;
	}
	SnappedCenterXY = NewCenterXY;

	UHuntWaterSubsystem* WaterSubsystem = World->GetSubsystem<UHuntWaterSubsystem>();
	TArray<FHuntWaterDisturber> FrameDisturbers;
	if (WaterSubsystem)
	{
		WaterSubsystem->ConsumeFrameDisturbers(FrameDisturbers);
	}

	if (!FrameDisturbers.IsEmpty())
	{
		bSimulationSleeping = false;
		IdleRippleTimeRemaining = 4.5f;
	}
	else if (bSimulationSleeping)
	{
		return;
	}
	else
	{
		IdleRippleTimeRemaining -= InDeltaSeconds;
		if (IdleRippleTimeRemaining <= 0.0f)
		{
			bSimulationSleeping = true;
			bHasInitializedCenter = false;
			for (int32 Index = 0; Index < 3; ++Index)
			{
				if (HeightRTs[Index])
				{
					UKismetRenderingLibrary::ClearRenderTarget2D(World, HeightRTs[Index], FLinearColor::Black);
				}
			}
			if (UMaterialParameterCollectionInstance* MPCInst = CachedWaterMPCInst.Get())
			{
				MPCInst->SetVectorParameterValue(
					FName(TEXT("RippleSimParams")),
					FLinearColor(static_cast<float>(SnappedCenterXY.X), static_cast<float>(SnappedCenterXY.Y), WorldSize, 0.0f));
			}
			return;
		}
	}

	FVector2D FlowUVOffset = FVector2D::ZeroVector;
	if (WaterSubsystem)
	{
		FHuntWaterQueryResult CenterQuery;
		if (WaterSubsystem->QueryWaterAtLocation(FVector(SnappedCenterXY.X, SnappedCenterXY.Y, AnchorLoc.Z - 90.0), CenterQuery))
		{
			const float ClampedDt = FMath::Min(InDeltaSeconds, 0.033f);
			FlowUVOffset.X = (CenterQuery.FlowVelocity.X * ClampedDt * FlowAdvectionScale) / WorldSize;
			FlowUVOffset.Y = (CenterQuery.FlowVelocity.Y * ClampedDt * FlowAdvectionScale) / WorldSize;
		}
	}

	// Keep up to 4 closest disturbers to the snapped center.
	if (FrameDisturbers.Num() > 1)
	{
		FrameDisturbers.Sort([this](const FHuntWaterDisturber& A, const FHuntWaterDisturber& B)
		{
			const double DistASq = FVector2D::DistSquared(FVector2D(A.WorldLocation.X, A.WorldLocation.Y), SnappedCenterXY);
			const double DistBSq = FVector2D::DistSquared(FVector2D(B.WorldLocation.X, B.WorldLocation.Y), SnappedCenterXY);
			return DistASq < DistBSq;
		});
	}

	UTextureRenderTarget2D* PrevRT = HeightRTs[CurrentRTIndex];
	UTextureRenderTarget2D* CurrRT = HeightRTs[(CurrentRTIndex + 1) % 3];
	UTextureRenderTarget2D* NextRT = HeightRTs[(CurrentRTIndex + 2) % 3];

	SimulationMID->SetTextureParameterValue(FName(TEXT("PrevRT")), PrevRT);
	SimulationMID->SetTextureParameterValue(FName(TEXT("CurrRT")), CurrRT);
	SimulationMID->SetVectorParameterValue(
		FName(TEXT("UVShiftFlow")),
		FLinearColor(static_cast<float>(UVShift.X), static_cast<float>(UVShift.Y), static_cast<float>(FlowUVOffset.X), static_cast<float>(FlowUVOffset.Y)));
	SimulationMID->SetVectorParameterValue(
		FName(TEXT("SimParams")),
		FLinearColor(WavePropagationSpeed, WaveDamping, 1.0f / static_cast<float>(Res), 0.0f));

	static const FName DisturberNames[4] = {
		FName(TEXT("Disturber0")),
		FName(TEXT("Disturber1")),
		FName(TEXT("Disturber2")),
		FName(TEXT("Disturber3"))
	};

	const float HalfSize = WorldSize * 0.5f;
	for (int32 Slot = 0; Slot < 4; ++Slot)
	{
		FLinearColor Packed(0.5f, 0.5f, 0.0f, 0.0f);
		if (Slot < FrameDisturbers.Num())
		{
			const FHuntWaterDisturber& Disturber = FrameDisturbers[Slot];
			const float U = static_cast<float>((Disturber.WorldLocation.X - (SnappedCenterXY.X - HalfSize)) / WorldSize);
			const float V = static_cast<float>((Disturber.WorldLocation.Y - (SnappedCenterXY.Y - HalfSize)) / WorldSize);
			const float RadiusUV = FMath::Max(0.008f, Disturber.Radius / WorldSize);
			if (U > 0.02f && U < 0.98f && V > 0.02f && V < 0.98f)
			{
				Packed = FLinearColor(U, V, RadiusUV, Disturber.Strength);
			}
		}
		SimulationMID->SetVectorParameterValue(DisturberNames[Slot], Packed);
	}

	UKismetRenderingLibrary::DrawMaterialToRenderTarget(World, NextRT, SimulationMID);
	CurrentRTIndex = (CurrentRTIndex + 1) % 3;

	for (UMaterialInstanceDynamic* SurfaceMID : WaterSurfaceMIDs)
	{
		if (SurfaceMID)
		{
			SurfaceMID->SetTextureParameterValue(FName(TEXT("RippleHeightRT")), NextRT);
		}
	}

	if (WaterMPC)
	{
		UMaterialParameterCollectionInstance* MPCInst = CachedWaterMPCInst.Get();
		if (!MPCInst)
		{
			MPCInst = World->GetParameterCollectionInstance(WaterMPC);
			CachedWaterMPCInst = MPCInst;
		}
		if (MPCInst)
		{
			MPCInst->SetVectorParameterValue(
				FName(TEXT("RippleSimParams")),
				FLinearColor(static_cast<float>(SnappedCenterXY.X), static_cast<float>(SnappedCenterXY.Y), WorldSize, 1.0f));
		}
	}
}
