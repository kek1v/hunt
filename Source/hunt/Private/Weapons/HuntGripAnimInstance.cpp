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
		// Flex around the knuckle row. The right index rests alongside the stock.
		for (const TCHAR* Finger : {TEXT("index"), TEXT("middle"), TEXT("ring"), TEXT("pinky")})
		{
			for (int32 Joint = 1; Joint <= 3; ++Joint)
			{
				const int32 Bone = Find(*FString::Printf(TEXT("%s_0%d"), Finger, Joint));
				if (Bone == INDEX_NONE)
				{
					continue;
				}
				const FVector Axis = RelativeToPalm(Bone).InverseTransformVectorNoScale(Arm.PalmBasis.GetAxisZ());
				const float Angle = (Side && FCString::Strcmp(Finger, TEXT("index")) == 0)
					? 6.f : (Joint == 2 ? 54.f : 31.f);
				Arm.FingerRotations.Add(Bone, Ref[Bone].GetRotation() * FQuat(Axis, FMath::DegreesToRadians(Side ? -Angle : Angle)));
			}
		}
	}
}

void UHuntGripAnimInstance::NativePostEvaluateAnimation()
{
	Super::NativePostEvaluateAnimation();
	const AHuntCharacter* Hunter = Cast<AHuntCharacter>(TryGetPawnOwner());
	if (!Hunter || !Hunter->GetWinchester() || Hunter->GetWinchester()->GetGripWeight() <= 0.f)
	{
		return;
	}
	const UHuntWinchesterComponent* Weapon = Hunter->GetWinchester();
	USkeletalMeshComponent* Mesh = GetSkelMeshComponent();
	const FReferenceSkeleton& Skeleton = Mesh->GetSkeletalMeshAsset()->GetRefSkeleton();
	const FTransform WeaponToMesh = Weapon->GetComponentTransform().GetRelativeTransform(Mesh->GetComponentTransform());
	const float Weight = Weapon->GetGripWeight();

	// Game thread, after parallel evaluation and before the component swaps its pose buffers.
	TArray<FTransform>& Pose = Mesh->GetEditableComponentSpaceTransforms();
	const TArrayView<const FTransform> Local = Mesh->GetBoneSpaceTransformsView();
	if (Local.Num() != Pose.Num())
	{
		return;
	}
	for (int32 Side = 0; Side < 2; ++Side)
	{
		const FArm& Arm = Arms[Side];
		if (!Pose.IsValidIndex(Arm.Wrist))
		{
			continue;
		}
		FTransform Upper = Pose[Arm.Shoulder];
		FTransform Lower = Pose[Arm.Elbow];
		FTransform Hand = Pose[Arm.Wrist];
		const FTransform Goal = Weapon->GetWristTarget(Side != 0) * WeaponToMesh;
		const FVector Pole = Upper.GetLocation() + WeaponToMesh.TransformVectorNoScale(FVector(-20, Side ? 42 : -34, -70));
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
