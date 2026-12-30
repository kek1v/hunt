// Copyright Epic Games, Inc. All Rights Reserved.

#include "Character/HuntFootPlacementComponent.h"
#include "CollisionQueryParams.h"
#include "CollisionShape.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"

UHuntFootPlacementComponent::UHuntFootPlacementComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	// GASP SandboxCharacter_CMC_ABP owns foot placement via AnimGraphNode_FootPlacement_0.
	PrimaryComponentTick.bStartWithTickEnabled = false;
	PrimaryComponentTick.TickGroup = TG_PrePhysics;
}

void UHuntFootPlacementComponent::BeginPlay()
{
	Super::BeginPlay();
	CachedCharacter = Cast<ACharacter>(GetOwner());
}

void UHuntFootPlacementComponent::TickComponent(float InDeltaTime, ELevelTick InTickType, FActorComponentTickFunction* InThisTickFunction)
{
	Super::TickComponent(InDeltaTime, InTickType, InThisTickFunction);

	if (InDeltaTime <= KINDA_SMALL_NUMBER)
	{
		return;
	}

	ACharacter* OwnerChar = CachedCharacter.Get();
	if (!OwnerChar)
	{
		OwnerChar = Cast<ACharacter>(GetOwner());
		CachedCharacter = OwnerChar;
	}

	const UWorld* World = GetWorld();
	const USkeletalMeshComponent* MeshComp = OwnerChar ? OwnerChar->GetMesh() : nullptr;
	const UCapsuleComponent* CapsuleComp = OwnerChar ? OwnerChar->GetCapsuleComponent() : nullptr;
	const UCharacterMovementComponent* MoveComp = OwnerChar ? OwnerChar->GetCharacterMovement() : nullptr;

	if (!World || !OwnerChar || !MeshComp || !CapsuleComp || !MoveComp)
	{
		ResetOffsetsToZero(InDeltaTime);
		return;
	}

	const bool bShouldSolveIK = MoveComp->IsMovingOnGround() && !MoveComp->IsSwimming();
	if (!bShouldSolveIK)
	{
		ResetOffsetsToZero(InDeltaTime);
		return;
	}

	CurrentFootIKAlpha = FMath::FInterpTo(CurrentFootIKAlpha, 1.0f, InDeltaTime, AlphaBlendInSpeed);

	const bool bIsCrouched = MoveComp->IsCrouching();
	CurrentCrouchAlpha = FMath::FInterpTo(CurrentCrouchAlpha, bIsCrouched ? 1.0f : 0.0f, InDeltaTime, CrouchBlendSpeed);

	if (bIsCrouched && OwnerChar->GetVelocity().Size2D() < static_cast<double>(KneelMaxMoveSpeed))
	{
		StationaryCrouchTimer += InDeltaTime;
	}
	else
	{
		StationaryCrouchTimer = 0.0f;
	}

	const bool bWantsKneel = bIsCrouched && (StationaryCrouchTimer >= KneelDelaySeconds);
	CurrentKneelAlpha = FMath::FInterpTo(
		CurrentKneelAlpha,
		bWantsKneel ? 1.0f : 0.0f,
		InDeltaTime,
		bWantsKneel ? KneelBlendInSpeed : KneelBlendOutSpeed);
	CurrentMovingCrouchAlpha = CurrentCrouchAlpha * (1.0f - CurrentKneelAlpha);

	const FVector ActorLoc = OwnerChar->GetActorLocation();
	const float CapsuleBottomZ = static_cast<float>(ActorLoc.Z) - CapsuleComp->GetScaledCapsuleHalfHeight();
	const FVector ActorForward2D = FVector(OwnerChar->GetActorForwardVector().X, OwnerChar->GetActorForwardVector().Y, 0.0).GetSafeNormal2D();
	const FVector ActorRight2D = FVector(OwnerChar->GetActorRightVector().X, OwnerChar->GetActorRightVector().Y, 0.0).GetSafeNormal2D();

	const FVector KneelLeftFootXY = ActorLoc + ActorForward2D * KneelLeftFootLocalXY.X + ActorRight2D * KneelLeftFootLocalXY.Y;
	const FVector KneelRightFootXY = ActorLoc + ActorForward2D * KneelRightFootLocalXY.X + ActorRight2D * KneelRightFootLocalXY.Y;
	const FVector KneelRightKneeXY = ActorLoc + ActorForward2D * KneelRightKneeLocalXY.X + ActorRight2D * KneelRightKneeLocalXY.Y;
	const FVector KneelRightShinMidXY = 0.5 * (KneelRightKneeXY + KneelRightFootXY);

	const bool bUseKneelOverride = (CurrentKneelAlpha > 0.01f);
	const FFootSampleResult LeftSample = SampleFootSurface(
		World,
		OwnerChar,
		MeshComp,
		LeftFootBoneName,
		LeftBallBoneName,
		true,
		CapsuleBottomZ,
		bUseKneelOverride ? &KneelLeftFootXY : nullptr,
		CurrentKneelAlpha);
	const FFootSampleResult RightSample = SampleFootSurface(
		World,
		OwnerChar,
		MeshComp,
		RightFootBoneName,
		RightBallBoneName,
		false,
		CapsuleBottomZ,
		bUseKneelOverride ? &KneelRightFootXY : nullptr,
		CurrentKneelAlpha);

	const float StandingPelvisOffsetZ = FMath::Clamp(
		FMath::Min(LeftSample.TargetOffsetZ, RightSample.TargetOffsetZ),
		-MaxPelvisDrop,
		0.0f);
	const float StandingPelvisRollDeg = FMath::Clamp(
		(RightSample.TargetOffsetZ - LeftSample.TargetOffsetZ) * 0.14f,
		-MaxPelvisRollDegrees,
		MaxPelvisRollDegrees);

	float TargetPelvisOffsetZ = StandingPelvisOffsetZ;
	float TargetPelvisRollDeg = StandingPelvisRollDeg;
	float TargetRightOffsetZ = RightSample.TargetOffsetZ;
	FRotator TargetRightRotCS = RightSample.TargetRotationCS;

	// Probe directly under the kneeling right knee and mid-shin so neither leg nor knee clips into terrain/rocks.
	if (bUseKneelOverride)
	{
		FCollisionQueryParams KneeQueryParams(SCENE_QUERY_STAT(HuntKneelGroundTrace), false, OwnerChar);
		KneeQueryParams.bReturnPhysicalMaterial = false;
		const FCollisionShape KneeShape = FCollisionShape::MakeSphere(KneelKneeProbeRadius);
		const float TraceStartZ = CapsuleBottomZ + TraceUpDistance;
		const float TraceEndZ = CapsuleBottomZ - TraceDownDistance;

		FHitResult KneeHit;
		const bool bKneeHit = World->SweepSingleByChannel(
			KneeHit,
			FVector(KneelRightKneeXY.X, KneelRightKneeXY.Y, TraceStartZ),
			FVector(KneelRightKneeXY.X, KneelRightKneeXY.Y, TraceEndZ),
			FQuat::Identity,
			TraceChannel,
			KneeShape,
			KneeQueryParams);

		FHitResult ShinHit;
		const bool bShinHit = World->SweepSingleByChannel(
			ShinHit,
			FVector(KneelRightShinMidXY.X, KneelRightShinMidXY.Y, TraceStartZ),
			FVector(KneelRightShinMidXY.X, KneelRightShinMidXY.Y, TraceEndZ),
			FQuat::Identity,
			TraceChannel,
			KneeShape,
			KneeQueryParams);

		const float KneeGroundDeltaZ = bKneeHit ? (static_cast<float>(KneeHit.ImpactPoint.Z) - CapsuleBottomZ) : 0.0f;
		const float ShinMidGroundDeltaZ = bShinHit ? (static_cast<float>(ShinHit.ImpactPoint.Z) - CapsuleBottomZ) : KneeGroundDeltaZ;
		const float KneelSafePelvisZ = FMath::Clamp(
			FMath::Max(KneeGroundDeltaZ, ShinMidGroundDeltaZ),
			-KneelMaxPelvisDrop,
			KneelMaxPelvisRaise);

		TargetPelvisOffsetZ = FMath::Lerp(StandingPelvisOffsetZ, KneelSafePelvisZ, CurrentKneelAlpha);
		TargetPelvisRollDeg = FMath::Lerp(StandingPelvisRollDeg, 0.0f, CurrentKneelAlpha);

		// Keep kneeling right toes planted on the surface behind the knee without fighting ABP_Unarmed's toe bend.
		TargetRightOffsetZ = FMath::Lerp(
			RightSample.TargetOffsetZ,
			FMath::Max(RightSample.TargetOffsetZ, KneeGroundDeltaZ - 4.0f),
			CurrentKneelAlpha);
		TargetRightRotCS = FMath::Lerp(RightSample.TargetRotationCS, FRotator::ZeroRotator, CurrentKneelAlpha);
	}

	CurrentLeftFootOffsetZ = FMath::FInterpTo(CurrentLeftFootOffsetZ, LeftSample.TargetOffsetZ, InDeltaTime, FootHeightInterpSpeed);
	CurrentRightFootOffsetZ = FMath::FInterpTo(CurrentRightFootOffsetZ, TargetRightOffsetZ, InDeltaTime, FootHeightInterpSpeed);

	CurrentLeftFootRotationCS = FMath::RInterpTo(CurrentLeftFootRotationCS, LeftSample.TargetRotationCS, InDeltaTime, FootRotationInterpSpeed);
	CurrentRightFootRotationCS = FMath::RInterpTo(CurrentRightFootRotationCS, TargetRightRotCS, InDeltaTime, FootRotationInterpSpeed);

	CurrentPelvisOffsetZ = FMath::FInterpTo(CurrentPelvisOffsetZ, TargetPelvisOffsetZ, InDeltaTime, PelvisHeightInterpSpeed);
	CurrentPelvisRollDeg = FMath::FInterpTo(CurrentPelvisRollDeg, TargetPelvisRollDeg, InDeltaTime, PelvisRollInterpSpeed);

	LeftAnkleRollSeverity = FMath::FInterpTo(LeftAnkleRollSeverity, LeftSample.RollSeverity, InDeltaTime, FootRotationInterpSpeed);
	RightAnkleRollSeverity = FMath::FInterpTo(RightAnkleRollSeverity, RightSample.RollSeverity * (1.0f - CurrentKneelAlpha), InDeltaTime, FootRotationInterpSpeed);
}

void UHuntFootPlacementComponent::ResetOffsetsToZero(float InDeltaTime)
{
	StationaryCrouchTimer = 0.0f;
	CurrentCrouchAlpha = FMath::FInterpTo(CurrentCrouchAlpha, 0.0f, InDeltaTime, CrouchBlendSpeed);
	CurrentKneelAlpha = FMath::FInterpTo(CurrentKneelAlpha, 0.0f, InDeltaTime, KneelBlendOutSpeed);
	CurrentMovingCrouchAlpha = CurrentCrouchAlpha * (1.0f - CurrentKneelAlpha);
	CurrentFootIKAlpha = FMath::FInterpTo(CurrentFootIKAlpha, 0.0f, InDeltaTime, AlphaBlendOutSpeed);
	CurrentPelvisOffsetZ = FMath::FInterpTo(CurrentPelvisOffsetZ, 0.0f, InDeltaTime, PelvisHeightInterpSpeed);
	CurrentPelvisRollDeg = FMath::FInterpTo(CurrentPelvisRollDeg, 0.0f, InDeltaTime, PelvisRollInterpSpeed);
	CurrentLeftFootOffsetZ = FMath::FInterpTo(CurrentLeftFootOffsetZ, 0.0f, InDeltaTime, FootHeightInterpSpeed);
	CurrentRightFootOffsetZ = FMath::FInterpTo(CurrentRightFootOffsetZ, 0.0f, InDeltaTime, FootHeightInterpSpeed);
	CurrentLeftFootRotationCS = FMath::RInterpTo(CurrentLeftFootRotationCS, FRotator::ZeroRotator, InDeltaTime, FootRotationInterpSpeed);
	CurrentRightFootRotationCS = FMath::RInterpTo(CurrentRightFootRotationCS, FRotator::ZeroRotator, InDeltaTime, FootRotationInterpSpeed);
	LeftAnkleRollSeverity = FMath::FInterpTo(LeftAnkleRollSeverity, 0.0f, InDeltaTime, FootRotationInterpSpeed);
	RightAnkleRollSeverity = FMath::FInterpTo(RightAnkleRollSeverity, 0.0f, InDeltaTime, FootRotationInterpSpeed);
}

UHuntFootPlacementComponent::FFootSampleResult UHuntFootPlacementComponent::SampleFootSurface(
	const UWorld* InWorld,
	const ACharacter* InOwnerChar,
	const USkeletalMeshComponent* InMesh,
	const FName& InFootBoneName,
	const FName& InBallBoneName,
	bool bInIsLeftFoot,
	float InCapsuleBottomZ,
	const FVector* InOverrideProbeXY,
	float InOverrideBlend) const
{
	FFootSampleResult Result;

	const FVector FootLocWS = InMesh->GetSocketLocation(InFootBoneName);
	const FVector BallLocWS = InMesh->GetSocketLocation(InBallBoneName);

	// Derive stable horizontal foot forward/right axes from the foot-to-ball vector (fallback to actor axes).
	FVector FootForwardWS(BallLocWS.X - FootLocWS.X, BallLocWS.Y - FootLocWS.Y, 0.0);
	const FVector ActorFwd = InOwnerChar->GetActorForwardVector();
	const FVector ActorForward2D = FVector(ActorFwd.X, ActorFwd.Y, 0.0).GetSafeNormal2D();
	if (FootForwardWS.SizeSquared2D() < 4.0)
	{
		FootForwardWS = ActorForward2D;
	}
	else if (InOverrideProbeXY && InOverrideBlend > 0.01f)
	{
		FootForwardWS = FMath::Lerp(FootForwardWS.GetSafeNormal2D(), ActorForward2D, FMath::Clamp(InOverrideBlend, 0.0f, 1.0f));
	}
	FootForwardWS = FootForwardWS.GetSafeNormal2D();
	const FVector FootRightWS = FVector::CrossProduct(FVector::UpVector, FootForwardWS).GetSafeNormal2D();

	FVector SoleCenterXY(FootLocWS.X, FootLocWS.Y, 0.0);
	if (InOverrideProbeXY && InOverrideBlend > 0.01f)
	{
		const FVector OverrideXY(InOverrideProbeXY->X, InOverrideProbeXY->Y, 0.0);
		SoleCenterXY = FMath::Lerp(SoleCenterXY, OverrideXY, FMath::Clamp(InOverrideBlend, 0.0f, 1.0f));
	}
	const float TraceStartZ = InCapsuleBottomZ + TraceUpDistance;
	const float TraceEndZ = InCapsuleBottomZ - TraceDownDistance;

	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(HuntFootPlacementTrace), false, InOwnerChar);
	QueryParams.bReturnPhysicalMaterial = false;

	auto RunLineProbe = [&](const FVector& XYPos, FHitResult& OutHit) -> bool
	{
		const FVector Start(XYPos.X, XYPos.Y, TraceStartZ);
		const FVector End(XYPos.X, XYPos.Y, TraceEndZ);
		return InWorld->LineTraceSingleByChannel(OutHit, Start, End, TraceChannel, QueryParams);
	};

	// 1. Center sphere sweep prevents falling into micro-gaps between rock polygons.
	FHitResult CenterHit;
	const FVector CenterStart(SoleCenterXY.X, SoleCenterXY.Y, TraceStartZ);
	const FVector CenterEnd(SoleCenterXY.X, SoleCenterXY.Y, TraceEndZ);
	const bool bCenterValid = InWorld->SweepSingleByChannel(
		CenterHit,
		CenterStart,
		CenterEnd,
		FQuat::Identity,
		TraceChannel,
		FCollisionShape::MakeSphere(CenterSweepRadius),
		QueryParams);

	// 2-5. Heel, toe, outer edge, and inner edge vertical probes.
	FHitResult HeelHit;
	FHitResult ToeHit;
	FHitResult OuterHit;
	FHitResult InnerHit;

	const FVector OuterDirWS = bInIsLeftFoot ? -FootRightWS : FootRightWS;
	const bool bHeelValid = RunLineProbe(SoleCenterXY - FootForwardWS * HeelOffsetCm, HeelHit);
	const bool bToeValid = RunLineProbe(SoleCenterXY + FootForwardWS * ToeOffsetCm, ToeHit);
	const bool bOuterValid = RunLineProbe(SoleCenterXY + OuterDirWS * SoleHalfWidthCm, OuterHit);
	const bool bInnerValid = RunLineProbe(SoleCenterXY - OuterDirWS * SoleHalfWidthCm, InnerHit);

	if (!bCenterValid && !bHeelValid && !bToeValid && !bOuterValid && !bInnerValid)
	{
		return Result;
	}

	Result.bHasSupport = true;

	// Track highest supporting surface point across all valid sole probes.
	float HighestProbeZ = -BIG_NUMBER;
	FVector FallbackNormalWS = FVector::UpVector;
	auto AccumulateProbe = [&](bool bValid, const FHitResult& Hit)
	{
		if (bValid && Hit.ImpactPoint.Z > HighestProbeZ)
		{
			HighestProbeZ = static_cast<float>(Hit.ImpactPoint.Z);
			FallbackNormalWS = Hit.ImpactNormal.GetSafeNormal();
		}
	};

	AccumulateProbe(bCenterValid, CenterHit);
	AccumulateProbe(bHeelValid, HeelHit);
	AccumulateProbe(bToeValid, ToeHit);
	AccumulateProbe(bOuterValid, OuterHit);
	AccumulateProbe(bInnerValid, InnerHit);

	const float CenterZ = bCenterValid ? static_cast<float>(CenterHit.ImpactPoint.Z) : HighestProbeZ;
	const float SupportZ = 0.45f * CenterZ + 0.55f * HighestProbeZ;
	Result.TargetOffsetZ = FMath::Clamp(SupportZ - InCapsuleBottomZ, -MaxFootStepDown, MaxFootStepUp);

	// Fit geometric plane normal across heel/toe and outer/inner probes, blended with surface hit normal.
	FVector FittedNormalWS = bCenterValid ? CenterHit.ImpactNormal.GetSafeNormal() : FallbackNormalWS;
	if (bHeelValid && bToeValid && bOuterValid && bInnerValid)
	{
		const FVector LongitudinalVec = ToeHit.ImpactPoint - HeelHit.ImpactPoint;
		const FVector LateralVec = OuterHit.ImpactPoint - InnerHit.ImpactPoint;
		FVector PlaneNormal = bInIsLeftFoot
			? FVector::CrossProduct(LateralVec, LongitudinalVec)
			: FVector::CrossProduct(LongitudinalVec, LateralVec);
		if (PlaneNormal.Z < 0.0)
		{
			PlaneNormal = -PlaneNormal;
		}
		if (PlaneNormal.Normalize())
		{
			FittedNormalWS = (PlaneNormal * 0.65f + FittedNormalWS * 0.35f).GetSafeNormal();
		}
	}

	// Stride-height alignment weighting: strong when planted/landing, softer while swinging in air.
	const float FootLiftCm = FMath::Max(0.0f, static_cast<float>(FootLocWS.Z) - InCapsuleBottomZ - FootBoneBaseHeightZ);
	const float AlignmentWeight = FMath::GetMappedRangeValueClamped(
		FVector2D(4.0f, 18.0f),
		FVector2D(1.0f, 0.25f),
		FootLiftCm);

	// Convert world-space fitted normal into skeletal mesh Component Space (Manny faces +Y, left is +X, up is +Z).
	const FVector NormalCS = InMesh->GetComponentTransform().InverseTransformVectorNoScale(FittedNormalWS).GetSafeNormal();
	const FQuat DeltaQuatCS = FQuat::FindBetweenNormals(FVector::UpVector, NormalCS);
	FRotator DeltaRotCS = DeltaQuatCS.Rotator();
	DeltaRotCS.Yaw = 0.0f;

	// Reactive lateral ankle roll ("подворачивание ноги") when stepping half-onto a small rock or edge.
	if (bOuterValid && bInnerValid && FootLiftCm < RockRollMaxFootLift)
	{
		const float OuterMinusInnerZ = static_cast<float>(OuterHit.ImpactPoint.Z - InnerHit.ImpactPoint.Z);
		const float AbsEdgeDiff = FMath::Abs(OuterMinusInnerZ);
		if (AbsEdgeDiff >= RockEdgeHeightThreshold)
		{
			const float SoleWidthCm = FMath::Max(1.0f, SoleHalfWidthCm * 2.0f);
			const float EdgeLiftAlpha = FMath::GetMappedRangeValueClamped(
				FVector2D(2.0f, RockRollMaxFootLift),
				FVector2D(1.0f, 0.0f),
				FootLiftCm);
			const float BaseEdgeAngleDeg = FMath::RadiansToDegrees(FMath::Atan2(OuterMinusInnerZ, SoleWidthCm));
			// In Manny CS (+Y forward, +X left), rotating around +Y (Pitch) rolls the ankle laterally.
			const float SignCS = bInIsLeftFoot ? 1.0f : -1.0f;
			const float ExtraRollBoostDeg = SignCS * BaseEdgeAngleDeg * (RockRollAmplification - 1.0f) * EdgeLiftAlpha;
			DeltaRotCS.Pitch += ExtraRollBoostDeg;

			Result.RollSeverity = FMath::Clamp(
				(AbsEdgeDiff - RockEdgeHeightThreshold) / 7.0f,
				0.0f,
				1.0f) * EdgeLiftAlpha;
		}
	}

	// Roll rotates around +X (toe up/down pitch in Manny CS); Pitch rotates around +Y (lateral ankle roll).
	DeltaRotCS.Roll = FMath::Clamp(DeltaRotCS.Roll, -MaxAnklePitchDegrees, MaxAnklePitchDegrees) * AlignmentWeight;
	DeltaRotCS.Pitch = FMath::Clamp(DeltaRotCS.Pitch, -MaxAnkleRollDegrees, MaxAnkleRollDegrees) * AlignmentWeight;

	Result.TargetRotationCS = DeltaRotCS;
	return Result;
}
