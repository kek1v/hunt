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
	FirstPersonHiddenBones.Reset();
	if (NeckRoot != INDEX_NONE)
	{
		FirstPersonHiddenBones.Add(NeckRoot);
		for (int32 Bone = NeckRoot + 1; Bone < Ref.Num(); ++Bone)
		{
			if (Skeleton.GetDepthBetweenBones(Bone, NeckRoot) > 0)
			{
				FirstPersonHiddenBones.Add(Bone);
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
		// Rest directions in the rifle frame, from knuckle to tip. Convert once
		// using the mesh's own phalanx axes; retain bone lengths and local twist.
		const FQuat Palm = UHuntWinchesterComponent::GripRotation(Side != 0).Quaternion() * Arm.PalmBasis.Inverse();
		auto PoseDigit = [&](const TCHAR* Name, FVector First, FVector Second, FVector Third)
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
					Chain = Palm * RelativeToPalm(Parent).GetRotation();
					if (Parent != Wrist) Arm.FingerRotations.Add(Parent, Ref[Parent].GetRotation());
				}
				else if (Parent != Previous) break;
				const int32 Next = J < 3 ? Find(*FString::Printf(TEXT("%s_0%d"), Name, J + 1)) : Bone;
				if (Next == INDEX_NONE) break;
				const FVector Axis = Ref[Next].GetLocation().GetSafeNormal();
				const FQuat Rest = Chain * Ref[Bone].GetRotation();
				const FQuat Desired = FQuat::FindBetweenNormals(Rest.RotateVector(Axis), Directions[J-1].GetSafeNormal()) * Rest;
				Arm.FingerRotations.Add(Bone, Chain.Inverse() * Desired);
				Chain = Desired;
				Previous = Bone;
			}
		};
		if (Side == 0)
		{
			PoseDigit(TEXT("thumb"), {.66,.2,.8}, {1,.022,.33}, {1,.01,.06});
			PoseDigit(TEXT("index"), {.5,.29,1}, {.5,-.2,1}, {.62,-.33,1});
			PoseDigit(TEXT("middle"), {.4,.02,1}, {.46,-.13,1}, {.55,-.32,1});
			PoseDigit(TEXT("ring"), {.30,0,1}, {.37,-.12,1}, {.45,-.29,1});
			PoseDigit(TEXT("pinky"), {.18,.15,1}, {.28,-.08,1}, {.35,-.24,1});
		}
		else
		{
			PoseDigit(TEXT("thumb"), {.65,-.31,1}, {.3,-1,.54}, {.53,-1,-.05});
			PoseDigit(TEXT("index"), {1,-.12,.12}, {1,-.05,.04}, {1,-.02,-.04});
			PoseDigit(TEXT("middle"), {.42,-1,-.68}, {-.13,-1,-.1}, {-.55,-1,.20});
			PoseDigit(TEXT("ring"), {.21,-1,-.24}, {-.12,-1,-.15}, {-.48,-1,.34});
			PoseDigit(TEXT("pinky"), {.04,-1,-.1}, {-.32,-1,-.05}, {-.65,-1,.48});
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
		if (!FirstPersonHiddenBones.IsEmpty())
		{
			const FVector Anchor = Pose.IsValidIndex(SpineUpper)
				? Pose[SpineUpper].GetLocation() + RootRot.RotateVector(FVector(0.0, -8.0, -6.0))
				: Pose[FirstPersonHiddenBones[0]].GetLocation();
			for (const int32 HiddenBone : FirstPersonHiddenBones)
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
		// Keep 3P elbow pole vectors grounded in animated torso space (+X left, -X right, -Y back, -Z down)
		// rotated by root bone orientation so OffsetRootBone pivots and low-ready carry keep natural elbows.
		const FVector Pole = Hunter->IsThirdPersonEnabled()
			? Upper.GetLocation() + RootRot.RotateVector(FVector(Side ? -36.0 : 30.0, -24.0, -68.0))
			: Upper.GetLocation() + WeaponToMesh.TransformVectorNoScale(FVector(-20, Side ? 42 : -34, -70));
		AnimationCore::SolveTwoBoneIK(Upper, Lower, Hand, Pole, Goal.GetLocation(), false, 1.0, 1.0);
		Hand.SetRotation(Goal.GetRotation() * Arm.PalmBasis.Inverse());
		Pose[Arm.Shoulder].BlendWith(Upper, Weight);
		Pose[Arm.Elbow].BlendWith(Lower, Weight);
		Pose[Arm.Wrist].BlendWith(Hand, Weight);
		for (const int32 Bone : Arm.Descendants)
		{
			FTransform Child = Local[Bone];
			if (const FQuat* Curl = Arm.FingerRotations.Find(Bone))
			{
				Child.SetRotation(FQuat::Slerp(Child.GetRotation(), *Curl, Weight));
			}
			Pose[Bone] = Child * Pose[Skeleton.GetParentIndex(Bone)];
		}
	}
}
