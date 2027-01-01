#include "Weapons/HuntGripAnimInstance.h"

#include "Character/HuntCharacter.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "TwoBoneIK.h"
#include "Weapons/HuntWinchesterComponent.h"

void UHuntGripAnimInstance::NativeInitializeAnimation()
{
	Super::NativeInitializeAnimation();
	bHasSmoothedPelvisZ = false;
	bHasSmoothedHeadNod = false;
	CalmWalkAlpha = 0.f;
	LastDeltaSeconds = 0.f;
	USkeletalMeshComponent* Mesh = GetSkelMeshComponent();
	if (!Mesh || !Mesh->GetSkeletalMeshAsset())
	{
		return;
	}
	const FReferenceSkeleton& Skeleton = Mesh->GetSkeletalMeshAsset()->GetRefSkeleton();
	const TArray<FTransform>& Ref = Skeleton.GetRefBonePose();
	Pelvis = Skeleton.FindBoneIndex(TEXT("pelvis"));
	PelvisDescendants.Reset();
	if (Pelvis != INDEX_NONE)
	{
		for (int32 Bone = Pelvis + 1; Bone < Ref.Num(); ++Bone)
		{
			if (Skeleton.GetDepthBetweenBones(Bone, Pelvis) > 0)
			{
				PelvisDescendants.Add(Bone);
			}
		}
	}
	for (int32 Side = 0; Side < 2; ++Side)
	{
		FLeg& Leg = Legs[Side];
		Leg = FLeg();
		auto FindLeg = [&](const TCHAR* Base)
		{
			return Skeleton.FindBoneIndex(FName(*(FString(Base) + (Side ? TEXT("_r") : TEXT("_l")))));
		};
		Leg.Thigh = FindLeg(TEXT("thigh"));
		Leg.Calf = FindLeg(TEXT("calf"));
		Leg.Foot = FindLeg(TEXT("foot"));
		if (Leg.Thigh < 0 || Leg.Calf < 0 || Leg.Foot < 0
			|| Skeleton.GetParentIndex(Leg.Calf) != Leg.Thigh
			|| Skeleton.GetParentIndex(Leg.Foot) != Leg.Calf)
		{
			Leg = FLeg();
			continue;
		}
		Leg.ThighLength = Ref[Leg.Calf].GetLocation().Size();
		Leg.CalfLength = Ref[Leg.Foot].GetLocation().Size();
		for (int32 Bone = Leg.Thigh + 1; Bone < Ref.Num(); ++Bone)
		{
			if (Skeleton.GetDepthBetweenBones(Bone, Leg.Thigh) > 0 && Bone != Leg.Calf && Bone != Leg.Foot)
			{
				if (Skeleton.GetDepthBetweenBones(Bone, Leg.Foot) > 0)
				{
					Leg.FootDescendants.Add(Bone);
				}
				else
				{
					Leg.LimbExtras.Add(Bone);
				}
			}
		}
	}
	SpineChain.Reset();
	for (const TCHAR* SpineName : {TEXT("spine_01"), TEXT("spine_02"), TEXT("spine_03"), TEXT("spine_04"), TEXT("spine_05")})
	{
		const int32 BoneIdx = Skeleton.FindBoneIndex(SpineName);
		if (BoneIdx != INDEX_NONE)
		{
			SpineChain.Add(BoneIdx);
		}
	}
	SpineUpper = Skeleton.FindBoneIndex(TEXT("spine_05"));
	RefSpineUpperCS = FQuat::Identity;
	if (SpineUpper != INDEX_NONE)
	{
		FQuat Chain = FQuat::Identity;
		for (int32 Bone = SpineUpper; Bone > 0; Bone = Skeleton.GetParentIndex(Bone))
		{
			Chain = Ref[Bone].GetRotation() * Chain;
		}
		RefSpineUpperCS = Chain;
	}
	NeckRoot = Skeleton.FindBoneIndex(TEXT("neck_01"));
	if (NeckRoot == INDEX_NONE)
	{
		NeckRoot = Skeleton.FindBoneIndex(TEXT("head"));
	}
	HeadChain.Reset();
	RefHeadLeafCS = FQuat::Identity;
	if (NeckRoot != INDEX_NONE)
	{
		HeadChain.Add(NeckRoot);
		for (int32 Bone = NeckRoot + 1; Bone < Ref.Num(); ++Bone)
		{
			if (Skeleton.GetDepthBetweenBones(Bone, NeckRoot) > 0)
			{
				HeadChain.Add(Bone);
			}
		}
		FQuat Chain = FQuat::Identity;
		for (int32 Bone = HeadChain.Last(); Bone > 0; Bone = Skeleton.GetParentIndex(Bone))
		{
			Chain = Ref[Bone].GetRotation() * Chain;
		}
		RefHeadLeafCS = Chain;
	}
	for (int32 Side = 0; Side < 2; ++Side)
	{
		FArm& Arm = Arms[Side];
		Arm = FArm();
		auto Find = [&](const TCHAR* Base)
		{
			return Skeleton.FindBoneIndex(FName(*(FString(Base) + (Side ? TEXT("_r") : TEXT("_l")))));
		};
		const int32 Wrist = Find(TEXT("hand"));
		const int32 Index = Find(TEXT("index_01"));
		const int32 Pinky = Find(TEXT("pinky_01"));
		Arm.Clavicle = Find(TEXT("clavicle"));
		Arm.Shoulder = Find(TEXT("upperarm"));
		Arm.Elbow = Find(TEXT("lowerarm"));
		Arm.ForearmTwistNearElbow = Find(TEXT("lowerarm_twist_02"));
		Arm.ForearmTwistNearWrist = Find(TEXT("lowerarm_twist_01"));
		if (Wrist < 0 || Index < 0 || Pinky < 0 || Arm.Shoulder < 0 || Arm.Elbow < 0
			|| Skeleton.GetParentIndex(Wrist) != Arm.Elbow || Skeleton.GetParentIndex(Arm.Elbow) != Arm.Shoulder)
		{
			continue;
		}
		if (Arm.Clavicle != INDEX_NONE)
		{
			for (int32 Bone = Arm.Clavicle + 1; Bone < Ref.Num(); ++Bone)
			{
				if (Skeleton.GetParentIndex(Bone) == Arm.Clavicle && Bone != Arm.Shoulder)
				{
					Arm.ClavicleExtras.Add(Bone);
				}
			}
		}
		// Derive hand axes from knuckles, independent of mirrored bone orientations.
		auto RelativeToPalm = [&](int32 Bone)
		{
			FTransform Result;
			while (Bone > Wrist)
			{
				Result *= Ref[Bone];
				Bone = Skeleton.GetParentIndex(Bone);
			}
			return Result;
		};
		const FVector I = RelativeToPalm(Index).GetLocation();
		const FVector P = RelativeToPalm(Pinky).GetLocation();
		Arm.PalmBasis = FRotationMatrix::MakeFromXZ(I + P, I - P).ToQuat();
		Arm.Wrist = Wrist;
		Arm.HumerusLength = Ref[Arm.Elbow].GetLocation().Size();
		Arm.ForearmLength = Ref[Arm.Wrist].GetLocation().Size();
		// Record the hinge in the upper arm's own space, including the mirrored right arm.
		const FVector UpperAxis = Ref[Arm.Elbow].GetLocation();
		const FVector LowerAxis = Ref[Arm.Elbow].TransformVectorNoScale(Ref[Wrist].GetLocation());
		const FVector Bend = FVector::CrossProduct(UpperAxis, LowerAxis).GetSafeNormal();
		Arm.bHasBendPlane = !Bend.IsNearlyZero();
		if (Arm.bHasBendPlane)
		{
			Arm.UpperFromBend = FRotationMatrix::MakeFromXZ(UpperAxis, Bend).ToQuat().Inverse();
		}
		for (int32 Bone = Arm.Shoulder + 1; Bone < Ref.Num(); ++Bone)
		{
			if (Skeleton.GetDepthBetweenBones(Bone, Arm.Shoulder) > 0 && Bone != Wrist && Bone != Arm.Elbow)
			{
				if (Skeleton.GetDepthBetweenBones(Bone, Wrist) > 0)
				{
					Arm.FingerBones.Add(Bone);
				}
				else
				{
					Arm.LimbExtras.Add(Bone);
				}
			}
		}
		// Author directions in rifle space, then cache local joint rotations.
		// Only the right fingers need the intermediate open hand and bolt pinch.
		using FDigit = FArm::FDigit;
		const FQuat Palm = UHuntWinchesterComponent::GripRotation(Side != 0).Quaternion() * Arm.PalmBasis.Inverse();
		const FQuat BoltPalm = UHuntWinchesterComponent::BoltGripRotation().Quaternion() * Arm.PalmBasis.Inverse();
		auto PoseDigit = [&](const TCHAR* Name, FVector First, FVector Second, FVector Third,
			FQuat FDigit::* Pose = &FDigit::Grip)
		{
			FQuat Chain = FQuat::Identity;
			int32 Previous = INDEX_NONE;
			const FVector Directions[] = {First, Second, Third};
			for (int32 J = 1; J <= 3; ++J)
			{
				const int32 Bone = Find(*FString::Printf(TEXT("%s_0%d"), Name, J));
				if (Bone == INDEX_NONE) break;
				const int32 Parent = Skeleton.GetParentIndex(Bone);
				if (J == 1)
				{
					if (Parent == INDEX_NONE) break;
					Chain = (Pose == &FDigit::Bolt ? BoltPalm : Palm) * RelativeToPalm(Parent).GetRotation();
					if (Parent != Wrist) Arm.Fingers.FindOrAdd(Parent).*Pose = Ref[Parent].GetRotation();
				}
				else if (Parent != Previous) break;
				const int32 Next = J < 3 ? Find(*FString::Printf(TEXT("%s_0%d"), Name, J + 1)) : Bone;
				if (Next == INDEX_NONE) break;
				const FVector Axis = Ref[Next].GetLocation().GetSafeNormal();
				const FQuat Rest = Chain * Ref[Bone].GetRotation();
				const FQuat Desired = FQuat::FindBetweenNormals(Rest.RotateVector(Axis), Directions[J-1].GetSafeNormal()) * Rest;
				Arm.Fingers.FindOrAdd(Bone).*Pose = Chain.Inverse() * Desired;
				Chain = Desired;
				Previous = Bone;
			}
		};
		if (Side == 0)
		{
			// Cradle the fore-end on the palm. Keep the fingertips below the barrel.
			PoseDigit(TEXT("thumb"), {1,.45,.9}, {1,.08,.56}, {1,.23,.08});
			PoseDigit(TEXT("index"), {1,.94,.38}, {.86,.24,1}, {.57,-.4,1});
			PoseDigit(TEXT("middle"), {.83,.48,.67}, {.40,-.17,1}, {.12,-.50,1});
			PoseDigit(TEXT("ring"), {.67,.29,.64}, {.28,-.22,1}, {.06,-.51,1});
			PoseDigit(TEXT("pinky"), {.49,.13,.41}, {.15,-.3,1}, {0,-.55,1});
		}
		else
		{
			PoseDigit(TEXT("thumb"), {.65,-.31,1}, {.3,-1,.54}, {.53,-1,-.05});
			PoseDigit(TEXT("index"), {1,-.12,.12}, {1,-.05,.04}, {1,-.02,-.04});
			PoseDigit(TEXT("middle"), {.42,-1,-.68}, {-.13,-1,-.1}, {-.55,-1,.20});
			PoseDigit(TEXT("ring"), {.21,-1,-.24}, {-.12,-1,-.15}, {-.48,-1,.34});
			PoseDigit(TEXT("pinky"), {.04,-1,-.1}, {-.32,-1,-.05}, {-.65,-1,.48});

			PoseDigit(TEXT("thumb"), {.57,-.46,1}, {.96,-.33,.7}, {1,-.21,.24}, &FDigit::Open);
			PoseDigit(TEXT("index"), {1,-.16,.09}, {1,-.42,-.14}, {.88,-.64,-.22}, &FDigit::Open);
			PoseDigit(TEXT("middle"), {1,-.32,-.14}, {.88,-.73,-.28}, {.57,-1,-.35}, &FDigit::Open);
			PoseDigit(TEXT("ring"), {1,-.37,-.25}, {.72,-.92,-.33}, {.41,-1,-.35}, &FDigit::Open);
			PoseDigit(TEXT("pinky"), {.81,-.42,-.36}, {.55,-1,-.42}, {.23,-1,-.35}, &FDigit::Open);

			PoseDigit(TEXT("thumb"), {-.18,-.92,1}, {1,-.16,.16}, {.50,-.14,-1}, &FDigit::Bolt);
			PoseDigit(TEXT("index"), {-.27,-1,-.35}, {-.14,-.38,-1}, {-1,.2,-.32}, &FDigit::Bolt);
			PoseDigit(TEXT("middle"), {-.62,-1,-.76}, {-1,-.55,-.33}, {-1,.55,-.18}, &FDigit::Bolt);
			PoseDigit(TEXT("ring"), {-.56,-1,-.74}, {-1,-.45,-.28}, {-1,.65,-.22}, &FDigit::Bolt);
			PoseDigit(TEXT("pinky"), {-.51,-1,-.90}, {-1,-.4,-.42}, {-1,.83,-.23}, &FDigit::Bolt);
		}
	}
}

void UHuntGripAnimInstance::NativeUpdateAnimation(float DeltaSeconds)
{
	Super::NativeUpdateAnimation(DeltaSeconds);
	LastDeltaSeconds = FMath::Clamp(DeltaSeconds, 0.0f, 0.1f);
}

void UHuntGripAnimInstance::NativePostEvaluateAnimation()
{
	Super::NativePostEvaluateAnimation();
	const AHuntCharacter* Hunter = Cast<AHuntCharacter>(TryGetPawnOwner());
	USkeletalMeshComponent* Mesh = GetSkelMeshComponent();
	if (!Hunter || !Mesh || !Mesh->GetSkeletalMeshAsset())
	{
		return;
	}

	// Game thread, after parallel evaluation and before the component swaps its pose buffers.
	TArray<FTransform>& Pose = Mesh->GetEditableComponentSpaceTransforms();
	const TArrayView<const FTransform> Local = Mesh->GetBoneSpaceTransformsView();
	if (Local.Num() != Pose.Num() || Pose.IsEmpty())
	{
		return;
	}

	const bool bIsFirstPersonMesh = (Mesh == Hunter->GetFirstPersonMesh());
	const FQuat RootRot = Pose[0].GetRotation();
	const FReferenceSkeleton& Skeleton = Mesh->GetSkeletalMeshAsset()->GetRefSkeleton();
	const TArray<FTransform>& Ref = Skeleton.GetRefBonePose();
	const UHuntWinchesterComponent* Weapon = Hunter->GetWinchester();
	const float Weight = Weapon ? Weapon->GetGripWeight() : 0.f;
	const float DeltaSeconds = LastDeltaSeconds > 0.f ? LastDeltaSeconds : (GetWorld() ? FMath::Clamp(GetWorld()->GetDeltaSeconds(), 0.0f, 0.1f) : 0.016f);
	const float Speed2D = static_cast<float>(Hunter->GetVelocity().Size2D());

	// Soften vertical pelvis bounce during calm standing ground walking (~10 cm raw GASP stride bounce -> ~3.5 cm
	// relaxed human stride) while keeping both feet 100% planted via exact-length two-bone leg IK.
	if (Pose.IsValidIndex(Pelvis) && Legs[0].Foot != INDEX_NONE && Legs[1].Foot != INDEX_NONE)
	{
		const UCharacterMovementComponent* MoveComp = Hunter->GetCharacterMovement();
		const bool bCanSoftWalk = MoveComp && MoveComp->IsMovingOnGround()
			&& !Hunter->bIsCrouched && !Hunter->IsSprinting()
			&& !Hunter->IsClimbing() && Hunter->GetWaterState() != EHuntWaterState::Swimming;
		const float TargetWalkAlpha = bCanSoftWalk
			? (FMath::SmoothStep(20.0f, 85.0f, Speed2D) * (1.0f - FMath::SmoothStep(240.0f, 330.0f, Speed2D)))
			: 0.0f;
		CalmWalkAlpha = FMath::FInterpTo(CalmWalkAlpha, TargetWalkAlpha, DeltaSeconds, 6.0f);

		const double RawPelvisRelZ = Pose[Pelvis].GetLocation().Z - Pose[0].GetLocation().Z;
		if (!bHasSmoothedPelvisZ)
		{
			SmoothedPelvisRelZ = RawPelvisRelZ;
			bHasSmoothedPelvisZ = true;
		}
		else
		{
			const float ZInterpRate = (CalmWalkAlpha > 0.05f) ? 2.2f : 12.0f;
			SmoothedPelvisRelZ = FMath::FInterpTo(SmoothedPelvisRelZ, RawPelvisRelZ, DeltaSeconds, ZInterpRate);
		}

		if (CalmWalkAlpha > 0.005f)
		{
			double PelvisShiftZ = FMath::Clamp((SmoothedPelvisRelZ - RawPelvisRelZ) * 0.72 * CalmWalkAlpha, -4.5, 4.5);

			// Save exact pre-shift foot & knee transforms so grounded feet stay 0.00 cm locked without hyperextending knees.
			FTransform OrigThigh[2], OrigCalf[2], OrigFoot[2];
			for (int32 Side = 0; Side < 2; ++Side)
			{
				const FLeg& Leg = Legs[Side];
				OrigThigh[Side] = Pose[Leg.Thigh];
				OrigCalf[Side] = Pose[Leg.Calf];
				OrigFoot[Side] = Pose[Leg.Foot];
				if (PelvisShiftZ > 0.0)
				{
					const double MaxReach = Leg.ThighLength + Leg.CalfLength - 1.8;
					const FVector FootLoc = OrigFoot[Side].GetLocation();
					const FVector ThighLoc = OrigThigh[Side].GetLocation();
					const double HorzSq = FMath::Square(ThighLoc.X - FootLoc.X) + FMath::Square(ThighLoc.Y - FootLoc.Y);
					const double MaxZDeltaSq = FMath::Square(MaxReach) - HorzSq;
					if (MaxZDeltaSq <= 0.0)
					{
						PelvisShiftZ = 0.0;
					}
					else
					{
						const double MaxThighZ = FootLoc.Z + FMath::Sqrt(MaxZDeltaSq);
						PelvisShiftZ = FMath::Min(PelvisShiftZ, FMath::Max(0.0, MaxThighZ - ThighLoc.Z));
					}
				}
			}

			if (!FMath::IsNearlyZero(PelvisShiftZ, 0.01))
			{
				const FVector ShiftVec(0.0, 0.0, PelvisShiftZ);
				Pose[Pelvis].AddToTranslation(ShiftVec);
				for (const int32 DescBone : PelvisDescendants)
				{
					if (Pose.IsValidIndex(DescBone))
					{
						Pose[DescBone].AddToTranslation(ShiftVec);
					}
				}

				// Re-solve both legs back to their exact original foot transforms while preserving the mocap knee plane.
				for (int32 Side = 0; Side < 2; ++Side)
				{
					const FLeg& Leg = Legs[Side];
					FTransform UpperLeg = Pose[Leg.Thigh];
					FTransform LowerLeg = Pose[Leg.Calf];
					FTransform Foot = Pose[Leg.Foot];
					const FVector MidLeg = 0.5 * (OrigThigh[Side].GetLocation() + OrigFoot[Side].GetLocation());
					const FVector LegAxis = (OrigFoot[Side].GetLocation() - OrigThigh[Side].GetLocation()).GetSafeNormal();
					const FVector BodyFwd = RootRot.RotateVector(FVector(0.0, 1.0, 0.0));
					FVector KneeDir = OrigCalf[Side].GetLocation() - MidLeg;
					if (KneeDir.Size() < 3.0 || FVector::DotProduct(KneeDir.GetSafeNormal(), BodyFwd) < 0.25)
					{
						KneeDir += BodyFwd * 6.0;
					}
					KneeDir = (KneeDir - LegAxis * FVector::DotProduct(KneeDir, LegAxis)).GetSafeNormal();
					if (KneeDir.IsNearlyZero())
					{
						KneeDir = BodyFwd;
					}
					const FVector KneePole = 0.5 * (UpperLeg.GetLocation() + OrigFoot[Side].GetLocation()) + KneeDir * 40.0;
					AnimationCore::SolveTwoBoneIK(UpperLeg, LowerLeg, Foot, KneePole, OrigFoot[Side].GetLocation(),
						Leg.ThighLength, Leg.CalfLength, false, 1., 1.);
					Foot.SetRotation(OrigFoot[Side].GetRotation());
					Pose[Leg.Thigh] = UpperLeg;
					Pose[Leg.Calf] = LowerLeg;
					Pose[Leg.Foot] = Foot;
					for (const int32 ExtraBone : Leg.LimbExtras)
					{
						if (Pose.IsValidIndex(ExtraBone))
						{
							Pose[ExtraBone] = Local[ExtraBone] * Pose[Skeleton.GetParentIndex(ExtraBone)];
						}
					}
					for (const int32 FootChild : Leg.FootDescendants)
					{
						if (Pose.IsValidIndex(FootChild))
						{
							Pose[FootChild] = Local[FootChild] * Pose[Skeleton.GetParentIndex(FootChild)];
						}
					}
				}
			}
		}
	}

	// While walking/running with the rifle, keep the shoulder girdle (spine_05) steady relative to the
	// direction of travel (RootRot) by distributing counter-twist and lateral rock cancellation across
	// spine_01..spine_05, while preserving 100% of pelvis/leg stride, forward lean (Roll), and smooth head orientation.
	if (Weight > 0.f && Pose.IsValidIndex(SpineUpper) && !SpineChain.IsEmpty())
	{
		// A stop animation keeps turning the torso after the capsule has stopped. Keep
		// the view arms braced through that turn and idle, leaving world locomotion intact.
		const float MoveAlpha = bIsFirstPersonMesh ? Weight : FMath::SmoothStep(15.0f, 140.0f, Speed2D) * Weight;
		if (MoveAlpha > 0.001f)
		{
			// Save original component-space head poses BEFORE modifying spine_01..05 so we do not re-apply
			// the locomotion neck counter-compensation in reverse (which would whip/shake the head).
			const FVector OrigSpineUpperLoc = Pose[SpineUpper].GetLocation();
			TArray<FTransform, TInlineAllocator<8>> OrigHeadPoses;
			OrigHeadPoses.Reserve(HeadChain.Num());
			for (const int32 HeadBone : HeadChain)
			{
				OrigHeadPoses.Add(Pose.IsValidIndex(HeadBone) ? Pose[HeadBone] : FTransform::Identity);
			}

			const bool bAimingNow = Weapon->IsAimHeld() || Weapon->GetAimAlpha() > 0.05f;
			const FQuat NeutralUpperCS = bIsFirstPersonMesh ? RefSpineUpperCS : RootRot * RefSpineUpperCS;
			const FQuat UpperDeltaInRoot = RootRot.Inverse() * (Pose[SpineUpper].GetRotation() * NeutralUpperCS.Inverse()) * RootRot;
			const FRotator UpperEuler = UpperDeltaInRoot.Rotator();
			// Cancel most of the hip-driven shoulder yaw twist and side-to-side shoulder rocking,
			// leaving ~15% light organic sway and preserving 100% of forward/back torso lean (Roll).
			const double CancelYaw = -UpperEuler.Yaw * (bAimingNow ? 0.65 : 0.85) * MoveAlpha;
			const double CancelRock = -UpperEuler.Pitch * 0.85 * MoveAlpha;
			static constexpr double SpineWeights[5] = {0.15, 0.20, 0.25, 0.20, 0.20};
			const int32 NumSpine = SpineChain.Num();
			for (int32 Idx = 0; Idx < NumSpine; ++Idx)
			{
				const int32 SpineBone = SpineChain[Idx];
				const int32 Parent = Skeleton.GetParentIndex(SpineBone);
				if (!Pose.IsValidIndex(SpineBone) || !Pose.IsValidIndex(Parent))
				{
					continue;
				}
				const double W = (NumSpine == 5) ? SpineWeights[Idx] : (1.0 / static_cast<double>(NumSpine));
				const FQuat StepCorrCS = RootRot * FRotator(CancelRock * W, CancelYaw * W, 0.0).Quaternion() * RootRot.Inverse();
				const FTransform BaseCS = Local[SpineBone] * Pose[Parent];
				FTransform CorrectedCS = BaseCS;
				CorrectedCS.SetRotation(StepCorrCS * BaseCS.GetRotation());
				Pose[SpineBone] = CorrectedCS;
			}

			// Re-seat the head chain cleanly onto the stabilized spine_05 while preserving its calm
			// component-space orientation and gently damping step-frequency roll, yaw, and pitch nod wobble.
			const FVector SpineShift = Pose[SpineUpper].GetLocation() - OrigSpineUpperLoc;
			for (int32 I = 0; I < HeadChain.Num(); ++I)
			{
				const int32 HeadBone = HeadChain[I];
				if (Pose.IsValidIndex(HeadBone))
				{
					FTransform Restored = OrigHeadPoses[I];
					Restored.AddToTranslation(SpineShift);
					Pose[HeadBone] = Restored;
				}
			}
			if (!bIsFirstPersonMesh && !bAimingNow && Pose.IsValidIndex(NeckRoot))
			{
				// Dampen step-induced head tilt, yaw, and forward/back nod while keeping deliberate look pitch responsive.
				const int32 HeadLeaf = HeadChain.Last();
				if (Pose.IsValidIndex(HeadLeaf))
				{
					const FQuat NeutralHeadCS = RootRot * RefHeadLeafCS;
					const FQuat HeadDeltaInRoot = RootRot.Inverse() * (Pose[HeadLeaf].GetRotation() * NeutralHeadCS.Inverse()) * RootRot;
					const FRotator HeadEuler = HeadDeltaInRoot.Rotator();
					const double ControlPitch = Hunter->GetControlRotation().GetNormalized().Pitch;
					if (!bHasSmoothedHeadNod)
					{
						SmoothedHeadNod = HeadEuler.Roll;
						LastControlPitch = ControlPitch;
						bHasSmoothedHeadNod = true;
					}
					const double ControlPitchDelta = FMath::Abs(FMath::FindDeltaAngleDegrees(LastControlPitch, ControlPitch));
					LastControlPitch = ControlPitch;
					const float NodInterpRate = (ControlPitchDelta > 0.15) ? 18.0f : 1.8f;
					SmoothedHeadNod = FMath::FInterpTo(SmoothedHeadNod, static_cast<double>(HeadEuler.Roll), DeltaSeconds, NodInterpRate);
					const double CancelNod = (SmoothedHeadNod - HeadEuler.Roll) * 0.78 * MoveAlpha;
					const FQuat CalmHeadCS = RootRot * FRotator(-HeadEuler.Pitch * 0.65 * MoveAlpha, -HeadEuler.Yaw * 0.55 * MoveAlpha, CancelNod).Quaternion() * RootRot.Inverse();
					const FVector NeckPivot = Pose[NeckRoot].GetLocation();
					for (const int32 HeadBone : HeadChain)
					{
						if (Pose.IsValidIndex(HeadBone))
						{
							Pose[HeadBone].SetLocation(NeckPivot + CalmHeadCS.RotateVector(Pose[HeadBone].GetLocation() - NeckPivot));
							Pose[HeadBone].SetRotation(CalmHeadCS * Pose[HeadBone].GetRotation());
						}
					}
				}
			}
			else
			{
				bHasSmoothedHeadNod = false;
			}
		}
		else
		{
			bHasSmoothedHeadNod = false;
		}
	}

	// Always collapse neck/head bones on the owner-only FirstPersonMesh (standing, crouched, climbing,
	// swimming) so looking straight up never reveals the character's head or chin above the camera.
	if (bIsFirstPersonMesh)
	{
		if (Pose.IsValidIndex(SpineUpper))
		{
			// Slightly tuck upper sternum back in torso-local space so looking straight down (-75 deg)
			// clears the chest jacket cleanly without affecting stance height or 3P visual mesh.
			Pose[SpineUpper].AddToTranslation(RootRot.RotateVector(FVector(0.0, -3.5, 0.0)));
		}
		if (!HeadChain.IsEmpty())
		{
			const FVector Anchor = Pose.IsValidIndex(SpineUpper)
				? Pose[SpineUpper].GetLocation() + RootRot.RotateVector(FVector(0.0, -8.0, -6.0))
				: Pose[HeadChain[0]].GetLocation();
			for (const int32 HiddenBone : HeadChain)
			{
				if (Pose.IsValidIndex(HiddenBone))
				{
					Pose[HiddenBone].SetLocation(Anchor);
					// Non-zero tiny scale avoids singular tangent matrices in GPUSkinCache while staying sub-millimetre invisible.
					Pose[HiddenBone].SetScale3D(FVector(0.001, 0.001, 0.001));
				}
			}
		}
	}

	if (!Weapon || Weight <= 0.f)
	{
		return;
	}
	const FTransform WeaponToMesh = Weapon->GetComponentTransform().GetRelativeTransform(Mesh->GetComponentTransform());

	// Move the cheek toward the comb in third person. Rotate the neck chain
	// as a unit, preserving the animation and the internal facial pose.
	const float Aim = (Hunter->IsThirdPersonEnabled() ? Weapon->GetThirdPersonAimPoseAlpha() : Weapon->GetAimAlpha()) * Weight;
	if (!bIsFirstPersonMesh && Hunter->IsThirdPersonEnabled() && Aim > 0.f && Pose.IsValidIndex(NeckRoot))
	{
		const FVector Pivot = Pose[NeckRoot].GetLocation();
		const FQuat Basis = WeaponToMesh.GetRotation();
		// Locomotion already supplies part of the look pitch.
		const double Pitch = FMath::Clamp(Weapon->GetComponentRotation().Pitch, -48., 52.);
		const FRotator HeadOffset((-10.0 + .5 * Pitch) * Aim, 2.0 * Aim, 14.0 * Aim);
		const FQuat Lean = Basis * HeadOffset.Quaternion() * Basis.Inverse();
		for (const int32 Bone : HeadChain)
		{
			if (Pose.IsValidIndex(Bone))
			{
				Pose[Bone].SetLocation(Pivot + Lean.RotateVector(Pose[Bone].GetLocation() - Pivot));
				Pose[Bone].SetRotation(Lean * Pose[Bone].GetRotation());
			}
		}
	}

	for (int32 Side = 0; Side < 2; ++Side)
	{
		FArm& Arm = Arms[Side];
		if (!Pose.IsValidIndex(Arm.Wrist))
		{
			continue;
		}
		// Stabilize clavicles toward their neutral anatomical pose while holding the rifle so unarmed
		// running arm-swing never pumps the shoulders violently or drives upper arms into the chest.
		if (Pose.IsValidIndex(Arm.Clavicle))
		{
			const int32 ClavParent = Skeleton.GetParentIndex(Arm.Clavicle);
			if (Pose.IsValidIndex(ClavParent))
			{
				FTransform ClavLocal = Local[Arm.Clavicle];
				const float ClavStabilize = 0.88f * Weight;
				ClavLocal.SetRotation(FQuat::Slerp(ClavLocal.GetRotation(), Ref[Arm.Clavicle].GetRotation(), ClavStabilize));
				ClavLocal.SetTranslation(FMath::Lerp(ClavLocal.GetTranslation(), Ref[Arm.Clavicle].GetTranslation(), ClavStabilize));
				Pose[Arm.Clavicle] = ClavLocal * Pose[ClavParent];
				for (const int32 ExtraBone : Arm.ClavicleExtras)
				{
					if (Pose.IsValidIndex(ExtraBone))
					{
						Pose[ExtraBone] = Local[ExtraBone] * Pose[Arm.Clavicle];
					}
				}
				// Recompute Shoulder/Elbow/Wrist from the stabilized clavicle so initial limb positions are consistent.
				Pose[Arm.Shoulder] = Local[Arm.Shoulder] * Pose[Arm.Clavicle];
				Pose[Arm.Elbow] = Local[Arm.Elbow] * Pose[Arm.Shoulder];
				Pose[Arm.Wrist] = Local[Arm.Wrist] * Pose[Arm.Elbow];
			}
		}

		auto ShiftShoulderUnit = [&](const FVector& Delta)
		{
			if (Delta.IsNearlyZero())
			{
				return;
			}
			if (Pose.IsValidIndex(Arm.Clavicle))
			{
				Pose[Arm.Clavicle].AddToTranslation(Delta);
				for (const int32 ExtraBone : Arm.ClavicleExtras)
				{
					if (Pose.IsValidIndex(ExtraBone))
					{
						Pose[ExtraBone].AddToTranslation(Delta);
					}
				}
			}
			Pose[Arm.Shoulder].AddToTranslation(Delta);
			Pose[Arm.Elbow].AddToTranslation(Delta);
			Pose[Arm.Wrist].AddToTranslation(Delta);
		};

		// In 1P, remove OffsetRootBone horizontal lag from the shoulder assembly (which otherwise pulls
		// FirstPersonMesh up to 25 cm behind the camera during starts/stops/sprint) and apply a subtle
		// cohesive scapular protraction to Clavicle + Shoulder together so the shoulder never stretches.
		if (bIsFirstPersonMesh)
		{
			const FVector RootHorizLag(Pose[0].GetLocation().X, Pose[0].GetLocation().Y, 0.0);
			const double ProtractForward = (Side == 0) ? 7.5 : 4.5;
			ShiftShoulderUnit(FVector(0.0, ProtractForward, 0.0) - RootHorizLag);
			// Only filter gait in mesh space. A turn or a change of aim must move the grip immediately.
			const FVector Shoulder = Pose[Arm.Shoulder].GetLocation();
			FVector Lag = FVector::ZeroVector;
			if (FVector::DistSquared(Arm.FilteredShoulder, Shoulder) < 12. * 12.)
			{
				Lag = (Arm.FilteredShoulder - Shoulder) * FMath::Exp(-5.f * DeltaSeconds);
			}
			Arm.FilteredShoulder = Shoulder + Lag;
			ShiftShoulderUnit(Lag.GetClampedToMaxSize(4.) * Weight);
		}

		const FTransform Goal = Weapon->GetWristTarget(Side != 0) * WeaponToMesh;
		// Guarantee both hands always stay comfortably inside anatomical arm reach (with >= 4 cm elbow bend)
		// in 1P and 3P across idle, walk, sprint, crouch, turns, and bolt cycle — preventing hand detachment.
		const double Humerus = Arm.HumerusLength > 1.0 ? Arm.HumerusLength : FVector::Dist(Pose[Arm.Shoulder].GetLocation(), Pose[Arm.Elbow].GetLocation());
		const double Forearm = Arm.ForearmLength > 1.0 ? Arm.ForearmLength : FVector::Dist(Pose[Arm.Elbow].GetLocation(), Pose[Arm.Wrist].GetLocation());
		const FVector ToGrip = Goal.GetLocation() - Pose[Arm.Shoulder].GetLocation();
		const double MaxReach = Humerus + Forearm - 4.0;
		if (ToGrip.Size() > MaxReach)
		{
			const double MaxPull = bIsFirstPersonMesh ? 22.0 : 14.0;
			const double PullAmt = FMath::Min(ToGrip.Size() - MaxReach, MaxPull);
			ShiftShoulderUnit(ToGrip.GetSafeNormal() * PullAmt);
		}

		FTransform Upper = Pose[Arm.Shoulder];
		FTransform Lower = Pose[Arm.Elbow];
		FTransform Hand = Pose[Arm.Wrist];
		// Keep both elbows clear outside and slightly forward of the ribcage during low-ready walk/sprint,
		// and tuck naturally into firing posture when aiming.
		const FVector BodyPole = Side
			? FMath::Lerp(FVector(-58, 4, -64), FVector(-50, -45, -35), Aim)
			: FMath::Lerp(FVector(46, 12, -68), FVector(52, -8, -63), Aim);
		const FVector Pole = Upper.GetLocation() + (Hunter->IsThirdPersonEnabled()
			? RootRot.RotateVector(BodyPole)
			: WeaponToMesh.TransformVectorNoScale(Side ? FVector(-55, 22, -38) : FVector(-20, -56, -65)));

		// Always pass explicit constant anatomical bone lengths so moving the shoulder never warps Humerus/Forearm.
		AnimationCore::SolveTwoBoneIK(Upper, Lower, Hand, Pole, Goal.GetLocation(), Humerus, Forearm, false, 1., 1.);
		Hand.SetRotation(Goal.GetRotation() * Arm.PalmBasis.Inverse());

		// Two-bone IK preserves axial spin from the unarmed locomotion. Recover roll
		// from the solved bend plane, then let the wrist flex independently of the sleeve.
		const FTransform& BindHand = Ref[Arm.Wrist];
		const FVector UpperAxis = Lower.GetLocation() - Upper.GetLocation();
		const FVector To = (Hand.GetLocation() - Lower.GetLocation()).GetSafeNormal();
		const FVector Bend = FVector::CrossProduct(UpperAxis, To).GetSafeNormal();
		if (Arm.bHasBendPlane && !Bend.IsNearlyZero())
		{
			Upper.SetRotation(FRotationMatrix::MakeFromXZ(UpperAxis, Bend).ToQuat() * Arm.UpperFromBend);
			const FQuat Hinge = Upper.GetRotation() * Ref[Arm.Elbow].GetRotation();
			const FVector BindAxis = Hinge.RotateVector(BindHand.GetLocation().GetSafeNormal());
			Lower.SetRotation(FQuat::FindBetweenNormals(BindAxis, To) * Hinge);
		}
		const FQuat IKLowerRot = Lower.GetRotation();
		const FQuat Aligned = Hand.GetRotation() * BindHand.GetRotation().Inverse();
		const FVector From = Aligned.RotateVector(BindHand.GetLocation().GetSafeNormal());
		FQuat HandAlignedLowerRot = FQuat::FindBetweenNormals(From, To) * Aligned;
		if ((IKLowerRot | HandAlignedLowerRot) < 0.0)
		{
			HandAlignedLowerRot = -HandAlignedLowerRot;
		}
		const bool bHasForearmTwists = Pose.IsValidIndex(Arm.ForearmTwistNearElbow) && Pose.IsValidIndex(Arm.ForearmTwistNearWrist);
		Lower.SetRotation(bHasForearmTwists ? FQuat::Slerp(IKLowerRot, HandAlignedLowerRot, 0.30) : HandAlignedLowerRot);

		Pose[Arm.Shoulder].BlendWith(Upper, Weight);
		Pose[Arm.Elbow].BlendWith(Lower, Weight);
		Pose[Arm.Wrist].BlendWith(Hand, Weight);

		// The helpers sit at 1/3 and 2/3 of the distance from the elbow to the wrist.
		// Distribute pronation around the same axis, with no translation or scale changes.
		for (const int32 ExtraBone : Arm.LimbExtras)
		{
			if (!Pose.IsValidIndex(ExtraBone))
			{
				continue;
			}
			FTransform Child = Local[ExtraBone];
			Child.BlendWith(Ref[ExtraBone], Weight);
			FTransform ExtraCS = Child * Pose[Skeleton.GetParentIndex(ExtraBone)];
			if (bHasForearmTwists && (ExtraBone == Arm.ForearmTwistNearElbow || ExtraBone == Arm.ForearmTwistNearWrist))
			{
				const double TwistFrac = (ExtraBone == Arm.ForearmTwistNearWrist) ? 0.84 : 0.56;
				const FQuat TargetTwistCS = FQuat::Slerp(IKLowerRot, HandAlignedLowerRot, TwistFrac) * Ref[ExtraBone].GetRotation();
				ExtraCS.SetRotation(FQuat::Slerp(ExtraCS.GetRotation(), TargetTwistCS, Weight));
			}
			Pose[ExtraBone] = ExtraCS;
		}

		const float Reach = Side ? Weapon->GetBoltReach() : 0.f;
		const float Release = FMath::SmoothStep(0.f, .48f, Reach);
		const float Pinch = FMath::SmoothStep(.48f, .92f, Reach);
		for (const int32 Bone : Arm.FingerBones)
		{
			FTransform Child = Local[Bone];
			if (const FArm::FDigit* Digit = Arm.Fingers.Find(Bone))
			{
				FQuat Curl = Digit->Grip;
				if (Reach > 0.f)
				{
					Curl = Pinch > 0.f ? FQuat::Slerp(Digit->Open, Digit->Bolt, Pinch)
						: FQuat::Slerp(Digit->Grip, Digit->Open, Release);
				}
				Child.SetRotation(FQuat::Slerp(Child.GetRotation(), Curl, Weight));
			}
			Pose[Bone] = Child * Pose[Skeleton.GetParentIndex(Bone)];
		}
	}
}
