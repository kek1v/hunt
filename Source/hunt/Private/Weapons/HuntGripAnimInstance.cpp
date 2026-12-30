#include "Weapons/HuntGripAnimInstance.h"

#include "Character/HuntCharacter.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "TwoBoneIK.h"
#include "Weapons/HuntWinchesterComponent.h"

void UHuntGripAnimInstance::NativeInitializeAnimation()
{
	Super::NativeInitializeAnimation();
	USkeletalMeshComponent* Mesh = GetSkelMeshComponent();
	if (!Mesh || !Mesh->GetSkeletalMeshAsset())
	{
		return;
	}
	const FReferenceSkeleton& Skeleton = Mesh->GetSkeletalMeshAsset()->GetRefSkeleton();
	const TArray<FTransform>& Ref = Skeleton.GetRefBonePose();
	SpineUpper = Skeleton.FindBoneIndex(TEXT("spine_05"));
	NeckRoot = Skeleton.FindBoneIndex(TEXT("neck_01"));
	if (NeckRoot == INDEX_NONE)
	{
		NeckRoot = Skeleton.FindBoneIndex(TEXT("head"));
	}
	HeadChain.Reset();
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
		Arm.Shoulder = Find(TEXT("upperarm"));
		Arm.Elbow = Find(TEXT("lowerarm"));
		if (Wrist < 0 || Index < 0 || Pinky < 0 || Arm.Shoulder < 0 || Arm.Elbow < 0
			|| Skeleton.GetParentIndex(Wrist) != Arm.Elbow || Skeleton.GetParentIndex(Arm.Elbow) != Arm.Shoulder)
		{
			continue;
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
		for (int32 Bone = Arm.Shoulder + 1; Bone < Ref.Num(); ++Bone)
		{
			if (Skeleton.GetDepthBetweenBones(Bone, Arm.Shoulder) > 0 && Bone != Wrist && Bone != Arm.Elbow)
			{
				Arm.Descendants.Add(Bone);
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

	const UHuntWinchesterComponent* Weapon = Hunter->GetWinchester();
	if (!Weapon || Weapon->GetGripWeight() <= 0.f)
	{
		return;
	}
	const FReferenceSkeleton& Skeleton = Mesh->GetSkeletalMeshAsset()->GetRefSkeleton();
	const FTransform WeaponToMesh = Weapon->GetComponentTransform().GetRelativeTransform(Mesh->GetComponentTransform());
	const float Weight = Weapon->GetGripWeight();

	// Move the cheek toward the comb in third person. Rotate the neck chain
	// as a unit, preserving the animation and the internal facial pose.
	const float Aim = Weapon->GetAimAlpha() * Weight;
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
		const FArm& Arm = Arms[Side];
		if (!Pose.IsValidIndex(Arm.Wrist))
		{
			continue;
		}
		FTransform Upper = Pose[Arm.Shoulder];
		// Subtle, stance-relative scapular protraction in 1P replaces static CtrlRig_FPWarp shoulder pins,
		// keeping live standing/crouched shoulder height while allowing natural forward rifle carry.
		if (bIsFirstPersonMesh)
		{
			const double ProtractForward = (Side == 0) ? 12.0 : 7.0;
			Upper.AddToTranslation(RootRot.RotateVector(FVector(0.0, ProtractForward, 0.0)));
		}
		FTransform Lower = Pose[Arm.Elbow];
		FTransform Hand = Pose[Arm.Wrist];
		const FTransform Goal = Weapon->GetWristTarget(Side != 0) * WeaponToMesh;
		// Tuck the support elbow under the fore-end and keep the right sleeve clear of the stock.
		const FVector BodyPole = Side
			? FMath::Lerp(FVector(-60, -2, -53), FVector(-48, -55, -35), Aim)
			: FMath::Lerp(FVector(14, -12, -85), FVector(52, -12, -63), Aim);
		const FVector Pole = Upper.GetLocation() + (Hunter->IsThirdPersonEnabled()
			? RootRot.RotateVector(BodyPole)
			: WeaponToMesh.TransformVectorNoScale(Side ? FVector(-55, 22, -38) : FVector(-20, -34, -70)));
		if (!Side && Hunter->IsThirdPersonEnabled() && Aim > 0.f)
		{
			// Follow elevated sights with the shoulder before the support elbow locks.
			// Pass the original bone lengths explicitly when moving the IK root.
			const double Humerus = FVector::Dist(Upper.GetLocation(), Lower.GetLocation());
			const double Forearm = FVector::Dist(Lower.GetLocation(), Hand.GetLocation());
			const FVector ToGrip = Goal.GetLocation() - Upper.GetLocation();
			const double Protract = FMath::Clamp(ToGrip.Size() - Humerus - Forearm + 3., 0., 14. * Aim);
			Upper.AddToTranslation(ToGrip.GetSafeNormal() * Protract);
			AnimationCore::SolveTwoBoneIK(Upper, Lower, Hand, Pole, Goal.GetLocation(), Humerus, Forearm, false, 1., 1.);
		}
		else
		{
			AnimationCore::SolveTwoBoneIK(Upper, Lower, Hand, Pole, Goal.GetLocation(), false, 1., 1.);
		}
		Hand.SetRotation(Goal.GetRotation() * Arm.PalmBasis.Inverse());

		// TwoBoneIK only aims the forearm. Match its roll to the palm using
		// the mesh's bind orientation, otherwise the glove twists at the cuff.
		const FTransform& BindHand = Skeleton.GetRefBonePose()[Arm.Wrist];
		const FQuat Aligned = Hand.GetRotation() * BindHand.GetRotation().Inverse();
		const FVector From = Aligned.RotateVector(BindHand.GetLocation().GetSafeNormal());
		const FVector To = (Hand.GetLocation() - Lower.GetLocation()).GetSafeNormal();
		Lower.SetRotation(FQuat::FindBetweenNormals(From, To) * Aligned);

		Pose[Arm.Shoulder].BlendWith(Upper, Weight);
		Pose[Arm.Elbow].BlendWith(Lower, Weight);
		Pose[Arm.Wrist].BlendWith(Hand, Weight);
		const float Reach = Side ? Weapon->GetBoltReach() : 0.f;
		const float Release = FMath::SmoothStep(0.f, .48f, Reach);
		const float Pinch = FMath::SmoothStep(.48f, .92f, Reach);
		for (const int32 Bone : Arm.Descendants)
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
