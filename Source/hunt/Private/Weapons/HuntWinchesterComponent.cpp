#include "Weapons/HuntWinchesterComponent.h"

#include "Camera/CameraComponent.h"
#include "Character/HuntCharacter.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Debug/HuntLogChannels.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundBase.h"
#include "Weapons/HuntRangeTarget.h"
#include "Weather/HuntWeatherSubsystem.h"
#include "Wildlife/HuntAnimalCharacter.h"
#include "Wildlife/HuntWildlifeSubsystem.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	enum EPart { Stock, Bolt, Sleeve, Count };
	// Field 01 meshes share one pivot in centimetres (+X forward, +Y right, +Z up).
	constexpr double BoreHeight = 6.3;
	constexpr double OpticHeight = 11.14;
	const FVector BoltAxis(-26.91, 0, BoreHeight);
	const FVector Knob(-28.91, 4.37, 1.96);
	// The wrist is measured from the knob centre in the closed pose.
	const FVector BoltWristOffset(-4.9, 6.52, -2.36);

	float Window(float T, float A, float B, float C, float D)
	{
		return FMath::SmoothStep(A, B, T) - FMath::SmoothStep(C, D, T);
	}
}

UHuntWinchesterComponent::UHuntWinchesterComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	static ConstructorHelpers::FObjectFinder<USoundBase> Shot(TEXT("/Game/WeaponsAndGear/Winchester70/Audio/S_W70_Shot.S_W70_Shot"));
	static ConstructorHelpers::FObjectFinder<USoundBase> Action(TEXT("/Game/WeaponsAndGear/Winchester70/Audio/S_W70_Bolt.S_W70_Bolt"));
	static ConstructorHelpers::FObjectFinder<USoundBase> Empty(TEXT("/Game/WeaponsAndGear/Winchester70/Audio/S_W70_Dry.S_W70_Dry"));
	ShotSound = Shot.Object;
	BoltSound = Action.Object;
	DrySound = Empty.Object;
	static const TCHAR* Names[] = {
		TEXT("SM_FieldRifle"),
		TEXT("SM_FieldBolt"),
		TEXT("SM_FieldSlide")
	};
	static_assert(UE_ARRAY_COUNT(Names) == Count);
	for (const TCHAR* Name : Names)
	{
		const FString Path = FString::Printf(TEXT("/Game/WeaponsAndGear/FieldRifle/FieldRifle/StaticMeshes/%s.%s"), Name, Name);
		ConstructorHelpers::FObjectFinder<UStaticMesh> Mesh(*Path);
		Meshes.Add(Mesh.Object);
	}
}

void UHuntWinchesterComponent::BeginPlay()
{
	Super::BeginPlay();
	Rounds = Capacity;
	if (!Cartridge.IsValid() || Capacity < 1 || Capacity > 20)
	{
		UE_LOG(LogHuntPlayer, Error, TEXT("Invalid Winchester ammunition settings"));
		return;
	}
	if (Meshes.Num() != Count || Meshes.Contains(nullptr))
	{
		UE_LOG(LogHuntPlayer, Error, TEXT("Field 01 is missing mesh assets"));
		return;
	}
	for (UStaticMesh* Mesh : Meshes)
	{
		UStaticMeshComponent* Part = NewObject<UStaticMeshComponent>(GetOwner());
		Part->SetupAttachment(this);
		Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Part->SetGenerateOverlapEvents(false);
		Part->SetCanEverAffectNavigation(false);
		Part->SetStaticMesh(Mesh);
		Part->SetVisibility(false);
		Part->RegisterComponent();
		Parts.Add(Part);
	}
}

float UHuntWinchesterComponent::GetAimAlpha() const
{
	return FMath::SmoothStep(0.f, 1.f, Raise);
}

bool UHuntWinchesterComponent::IsThroughScope() const
{
	return !bThirdPerson && GetAimAlpha() >= ScopeThreshold;
}

float UHuntWinchesterComponent::GetLookScale() const
{
	return FMath::Lerp(1.f, bThirdPerson ? 0.65f : ScopeFOV / 85.f, GetAimAlpha());
}

void UHuntWinchesterComponent::ApplyZoom(FMinimalViewInfo& View) const
{
	// Change the projection of the near meshes together. Leave the world and scope FOV alone.
	if (!bThirdPerson)
	{
		View.FirstPersonFOV = FMath::Lerp(View.FirstPersonFOV, 76.f, ReadyWeight);
	}
	View.Rotation.Pitch += Kick * 1.65f;
	View.FOV = FMath::Lerp(View.FOV, bThirdPerson ? 54.f : ScopeFOV, GetAimAlpha());
}

void UHuntWinchesterComponent::CycleBolt()
{
	if (bCanHandle && !IsCycling() && GripWeight >= 1.f)
	{
		CycleTime = 0.f;
	}
}

void UHuntWinchesterComponent::UpdatePose(const AHuntCharacter& Hunter, float DeltaSeconds)
{
	if (Parts.Num() != Count)
	{
		return;
	}

	if (!Trail.IsEmpty() && LastResult.Flight.Shot == ShotCount)
	{
		TimeSinceImpact += DeltaSeconds;
		if (GetTrailAlpha() <= 0.f) Trail.Reset();
	}
	if (!Shots.IsEmpty()) SimulateShots(DeltaSeconds);
	KickAge = FMath::Min(1.f, KickAge + DeltaSeconds);
	Kick = Window(KickAge, 0.f, .046f, .052f, .36f);
	RecentFireTimer = FMath::Max(0.f, RecentFireTimer - DeltaSeconds);

	const bool bUnavailable = Hunter.IsClimbing() || Hunter.GetWaterState() == EHuntWaterState::Swimming
		|| !Hunter.IsPlayerControlled();
	const bool bRunning = Hunter.IsSprinting();
	bThirdPerson = Hunter.IsThirdPersonEnabled();
	bCanHandle = !bUnavailable && !bRunning && !Hunter.GetCharacterMovement()->IsFalling();
	GripWeight = FMath::FInterpConstantTo(GripWeight, bUnavailable ? 0.f : 1.f, DeltaSeconds, 4.f);
	Sprint = FMath::FInterpConstantTo(Sprint, bRunning ? 1.f : 0.f, DeltaSeconds, 5.f);

	if (IsCycling())
	{
		const float PreviousTime = CycleTime;
		CycleTime += DeltaSeconds / CycleDuration;
		if (!bUnavailable && PreviousTime < .18f && CycleTime >= .18f)
		{
			UGameplayStatics::PlaySound2D(this, BoltSound, .55f, 1.24f / CycleDuration);
			if (UWorld* World = GetWorld())
			{
				if (UHuntWildlifeSubsystem* WildlifeSub = World->GetSubsystem<UHuntWildlifeSubsystem>())
				{
					WildlifeSub->EmitSimpleStimulus(
						Hunter.GetActorLocation(),
						EHuntStimulusKind::BoltAction,
						0.58f,
						4800.0f,
						GetOwner());
				}
			}
		}
		if (CycleTime >= 1.f || bUnavailable)
		{
			if (!bUnavailable)
			{
				if (Rounds == 0) Rounds = Capacity;
				bSpent = false;
			}
			CycleTime = -1.f;
		}
	}
	const bool bAim = bAimHeld && bCanHandle && !IsCycling() && GripWeight >= 1.f;
	const float RaiseRate = bAim ? (1.f / RaiseTime) : ((IsCycling() ? 3.2f : 1.35f) / RaiseTime);
	Raise = FMath::FInterpConstantTo(Raise, bAim ? 1.f : 0.f, DeltaSeconds, RaiseRate);
	const float Aim = GetAimAlpha();
	const float Speed = FMath::Min(1.f, float(Hunter.GetVelocity().Size2D() / 260.0));
	StepPhase = FMath::Fmod(StepPhase + DeltaSeconds * Speed * (7.2f + Sprint * 3.0f), UE_TWO_PI);
	const float Lift = Window(CycleTime, 0.19f, 0.34f, 0.69f, 0.83f);
	const float Pull = Window(CycleTime, 0.34f, 0.49f, 0.54f, 0.69f);
	// Establish contact before the lift and hold it through the entire return stroke.
	Reach = Window(CycleTime, 0.f, .19f, .83f, 1.f);
	const FQuat Turn(FVector::ForwardVector, FMath::DegreesToRadians(65.f * Lift));
	const FVector Slide(-8.2f * Pull, 0, 0);
	BoltMotion = FTransform(Turn, BoltAxis - Turn.RotateVector(BoltAxis) + Slide);
	Parts[Bolt]->SetRelativeTransform(BoltMotion);
	Parts[Sleeve]->SetRelativeLocation(Slide);

	// Keep the optic axis centred at full raise.
	const float Free = 1.f - Aim;
	const float Lower = 1.f - GripWeight;
	const float Bob = (0.68f + 0.45f * Sprint) * Speed * FMath::Sin(2.f * StepPhase);
	const float Sway = (0.76f + 0.50f * Sprint) * Speed * FMath::Sin(StepPhase);
	// Pivot about the contact patch instead of sliding the palm along the wood.
	SupportRoll = 2.4f * Speed * Free * GripWeight * (1.f - Reach) * FMath::Sin(StepPhase - .55f);
	// Keep both ends of the scope in view and show the side of the stock. During the
	// bolt stroke, present the action further forward to leave room for the right cuff.
	const float Present = Window(CycleTime, 0.f, .15f, .80f, 1.f);
	ReadyWeight = Free * GripWeight * (1.f - Sprint) * (1.f - Present);
	const FVector CarryPosition = FMath::Lerp(FVector(55, 6.7, -15.8), FVector(41.5, 4.5, -25), Sprint);
	const FVector Ready = FMath::Lerp(CarryPosition, FVector(57, 3, -22), Present)
		+ FVector(4.5 * Pull, Sway, Bob - 1.5 * Pull);
	const float AimPos = IsCycling() ? FMath::SmoothStep(0.65f, 1.0f, Aim) : Aim;
	const FVector Offset = FMath::Lerp(Ready, FVector(45.0, 0, -OpticHeight), AimPos)
		+ FVector(-3.8 * Kick, 0, 1.2 * Kick - Lower * 24);
	// Use the same current control rotation as the pawn camera. GetBaseAimRotation
	// reads the previous camera cache during character tick, introducing a frame of lag.
	FRotator View = Hunter.GetViewRotation().GetNormalized();
	const FRotator Delta = (View - LastView).GetNormalized();
	LastView = View;
	if (!bViewInitialized || bThirdPerson || DeltaSeconds <= UE_SMALL_NUMBER
		|| DeltaSeconds > .15f || FMath::Abs(Delta.Yaw) > 45 || FMath::Abs(Delta.Pitch) > 45)
	{
		TurnLag = FVector2D::ZeroVector;
	}
	else
	{
		const FVector2D SpeedDps = FVector2D(Delta.Yaw, Delta.Pitch) / DeltaSeconds;
		const FVector2D Target = (-.0025 * SpeedDps).GetClampedToMaxSize(.42);
		TurnLag += (Target - TurnLag) * (1. - FMath::Exp(-17. * DeltaSeconds));
	}
	bViewInitialized = !bThirdPerson;
	const FRotator CarryAngle = FMath::Lerp(FRotator(2.1, -15.5, -8.5), FRotator(-11.5, -36.5, -16), Sprint);
	const FRotator ReadyAngle = FMath::Lerp(CarryAngle, FRotator(3.5, -15, -12), Present);
	const FRotator Carry(
		4.2 * Kick + (ReadyAngle.Pitch + Bob * .65 + TurnLag.Y + 1.5 * Pull) * Free - 32.0 * Lower,
		(ReadyAngle.Yaw + Sway * .8 + TurnLag.X) * Free,
		(ReadyAngle.Roll + Sway * .9) * Free);
	if (bThirdPerson)
	{
		View.Pitch = FMath::Clamp(View.Pitch, -48.0, 52.0);
		const FQuat LocalView = Hunter.GetActorQuat().Inverse() * View.Quaternion();

		// Anchor position and un-aimed yaw to the animated skeleton (OffsetRootBone root + spine_05)
		// so the rifle stays locked across the hunter's chest during pivots, turns, starts, stops,
		// crouch, jump, and landing instead of snapping to the capsule yaw or floating at 1P eye height.
		FVector ChestLocal(0.0, 0.0, Hunter.bIsCrouched ? 4.0 : 38.0);
		FQuat BodyRot = FQuat::Identity;
		if (const USkeletalMeshComponent* SourceMesh = Hunter.GetMesh())
		{
			if (SourceMesh->DoesSocketExist(TEXT("spine_05")))
			{
				const FVector SpineWS = SourceMesh->GetSocketLocation(TEXT("spine_05"));
				const FVector SpineLocal = Hunter.GetActorTransform().InverseTransformPosition(SpineWS);
				double ChestZ = SpineLocal.Z + 8.0;
				const float Speed2D = static_cast<float>(Hunter.GetVelocity().Size2D());
				const bool bCanSoftWalk = Hunter.GetCharacterMovement() && Hunter.GetCharacterMovement()->IsMovingOnGround()
					&& !Hunter.bIsCrouched && !bRunning && !bUnavailable;
				const float TargetWalkAlpha = bCanSoftWalk
					? (FMath::SmoothStep(20.0f, 85.0f, Speed2D) * (1.0f - FMath::SmoothStep(240.0f, 330.0f, Speed2D)))
					: 0.0f;
				CalmWalkChestAlpha = FMath::FInterpTo(CalmWalkChestAlpha, TargetWalkAlpha, DeltaSeconds, 6.0f);
				if (!bHasSmoothedChestZ)
				{
					SmoothedChestZ = ChestZ;
					bHasSmoothedChestZ = true;
				}
				else
				{
					SmoothedChestZ = FMath::FInterpTo(SmoothedChestZ, ChestZ, DeltaSeconds, CalmWalkChestAlpha > 0.05f ? 2.2f : 12.0f);
				}
				if (CalmWalkChestAlpha > 0.005f)
				{
					ChestZ += FMath::Clamp((SmoothedChestZ - ChestZ) * 0.72 * CalmWalkChestAlpha, -4.5, 4.5);
				}
				ChestLocal = FVector(
					FMath::Clamp(SpineLocal.X, -45.0, 45.0),
					FMath::Clamp(SpineLocal.Y, -45.0, 45.0),
					ChestZ);
			}
			if (SourceMesh->DoesSocketExist(TEXT("root")))
			{
				// Mesh space is rotated -90 deg around Z relative to actor space (+Y mesh == +X actor).
				const FQuat RootLocal = Hunter.GetActorQuat().Inverse()
					* SourceMesh->GetSocketQuaternion(TEXT("root"))
					* FRotator(0.0, 90.0, 0.0).Quaternion();
				BodyRot = FRotator(0.0, RootLocal.Rotator().Yaw, 0.0).Quaternion();
			}
		}

		// Constrain the rifle strictly to an anatomical shoulder cone in front of the live animated torso
		// so turning rapidly or aiming from 180 deg behind can never twist arms or stock through the chest.
		const double BodyYaw = BodyRot.Rotator().Yaw;
		const double ViewYaw = LocalView.Rotator().Yaw;
		const double YawDelta = FMath::FindDeltaAngleDegrees(BodyYaw, ViewYaw);
		const float AbsYawDelta = static_cast<float>(FMath::Abs(YawDelta));
		const float AlignAlpha = 1.0f - FMath::SmoothStep(40.0f, 95.0f, AbsYawDelta);
		const float ConeFade = 1.0f - FMath::SmoothStep(115.0f, 165.0f, AbsYawDelta);
		const float AimPose = Aim * AlignAlpha;
		const float Free3P = 1.0f - AimPose;
		ThirdPersonAimPoseAlpha = AimPose;

		const float Bob3P = (0.65f + 0.75f * Sprint) * Speed * FMath::Sin(2.f * StepPhase);
		const float Sway3P = (0.85f + 0.75f * Sprint) * Speed * FMath::Sin(StepPhase);
		const FVector Ready3P(
			39.5 + 1.5 * Reach + 1.0 * Sprint,
			3.5 + Sway3P - 1.0 * Sprint + 4.0 * Reach,
			-23.5 + Bob3P + 1.5 * Sprint + 5.0 * Reach);
		// Keep the longer Field 01 butt pad at the shoulder.
		const FVector Aim3P(58.0, 13.5, 0.0);
		const FVector Offset3P = FMath::Lerp(Ready3P, Aim3P, AimPose)
			+ FVector(-3.8 * Kick, 0.0, 1.2 * Kick - Lower * 22.0);
		const FRotator Carry3P(
			4.2 * Kick + (-12.0 - 1.5 * Sprint + 6.0 * Reach + Bob3P * 1.1) * Free3P - 24.0 * Lower,
			(-28.0 - 5.0 * Sprint + 12.0 * Reach + Sway3P * 1.1) * Free3P,
			(-8.0 - 3.0 * Sprint) * Free3P - 6.0 * Reach);

		const float FacingAlpha = FMath::Max(
			FMath::SmoothStep(0.0f, 0.65f, Aim),
			RecentFireTimer > 0.f ? 1.0f : 0.0f);
		const double DesiredYawOffset = FMath::Clamp(YawDelta, -24.0, 32.0) * FacingAlpha * ConeFade;
		const double DesiredPitch = View.Pitch * FacingAlpha * AlignAlpha;
		const FQuat BaseRot = FRotator(DesiredPitch, BodyYaw + DesiredYawOffset, 0.0).Quaternion();
		// Pitch the raised rifle about shoulder height.
		const FVector ShoulderLift(0, 0, 18.7 * AimPose);
		SetRelativeLocationAndRotation(ChestLocal + ShoulderLift + BaseRot.RotateVector(Offset3P),
			BaseRot * Carry3P.Quaternion());
	}
	else
	{
		ThirdPersonAimPoseAlpha = Aim;
		// When glancing straight up/down without aiming, limit un-aimed rifle pitch so arms never over-extend
		// or pull sleeves into the upper viewport; full pitch blends back smoothly on aim or shot.
		const float FullPitchAlpha = FMath::Max(Aim, RecentFireTimer > 0.f ? 1.f : 0.f);
		FRotator CarryView = View;
		CarryView.Pitch = FMath::Lerp(FMath::Clamp(View.Pitch, -55.0, 40.0), View.Pitch, FullPitchAlpha);
		const FVector Eye = Hunter.GetViewCameraComponent()->GetRelativeLocation();
		const FQuat LocalView = Hunter.GetActorQuat().Inverse() * CarryView.Quaternion();
		SetRelativeLocationAndRotation(Eye + LocalView.RotateVector(Offset), LocalView * Carry.Quaternion());
	}
	const bool bShowParts = !IsThroughScope() && GripWeight > 0.f;
	const auto Mode = bThirdPerson ? EFirstPersonPrimitiveType::None : EFirstPersonPrimitiveType::FirstPerson;
	for (UStaticMeshComponent* Part : Parts)
	{
		if (Part->FirstPersonPrimitiveType != Mode)
		{
			Part->SetFirstPersonPrimitiveType(Mode);
			Part->SetCastShadow(bThirdPerson);
		}
		if (Part->IsVisible() != bShowParts)
		{
			Part->SetVisibility(bShowParts);
		}
	}
}

FRotator UHuntWinchesterComponent::GripRotation(bool bRight)
{
	return bRight ? FRotator(10, -16, 0) : FRotator(-4, 54, -88);
}

FRotator UHuntWinchesterComponent::BoltGripRotation()
{
	return FRotator(10, -11, -3);
}

FTransform UHuntWinchesterComponent::GetWristTarget(bool bRight) const
{
	// Local X points along the palm, Z towards the index finger.
	if (!bRight)
	{
		// As the forearm rises to shoulder height, roll the whole support hand
		// about the fore-end. The fingers keep their contact with the wood.
		const FVector SupportAxis(0, 0, 4.2);
		const double Roll = bThirdPerson ? 23. * ThirdPersonAimPoseAlpha : FMath::Lerp(23., 9., ReadyWeight);
		const FQuat Cradle(FVector::ForwardVector, FMath::DegreesToRadians(Roll + SupportRoll));
		// Seat the first-person glove on the thicker section behind the sling loop.
		const FVector Wrist = bThirdPerson ? LeftWrist : LeftWrist + FVector(-2.2, 0, .45);
		return FTransform(Cradle * GripRotation(false).Quaternion(),
			SupportAxis + Cradle.RotateVector(Wrist - SupportAxis));
	}
	if (Reach <= 0.f)
	{
		return FTransform(GripRotation(true), RightWrist);
	}

	// Follow the knob and roll partway with the lever about
	// the contact point, so the wrist stays relaxed while the fingers hold on.
	const FVector Handle = BoltMotion.TransformPosition(Knob);
	const FQuat Roll = FQuat::Slerp(FQuat::Identity, BoltMotion.GetRotation(), .18);
	const FVector Contact = Handle + Roll.RotateVector(BoltWristOffset);
	const double Clearance = 4.0 * Reach * (1.0 - Reach);
	const FVector Wrist = FMath::Lerp(RightWrist, Contact, Reach) + FVector(-2, 5.0, 1.4) * Clearance;
	const FQuat Rotation = FQuat::Slerp(GripRotation(true).Quaternion(), Roll * BoltGripRotation().Quaternion(), Reach);
	return FTransform(Rotation, Wrist);
}

void UHuntWinchesterComponent::Fire()
{
	const AHuntCharacter* Hunter = Cast<AHuntCharacter>(GetOwner());
	const APlayerController* Player = Hunter ? Cast<APlayerController>(Hunter->GetController()) : nullptr;
	if (!Player || !bCanHandle || GripWeight < 1.f || IsCycling() || Hunter->IsSprinting()
		|| Hunter->IsClimbing() || Hunter->GetCharacterMovement()->IsFalling()
		|| Hunter->GetWaterState() == EHuntWaterState::Swimming)
	{
		return;
	}
	if (bSpent || Rounds <= 0)
	{
		UGameplayStatics::PlaySound2D(this, DrySound, .35f);
		return;
	}

	FVector Camera;
	FRotator Sight;
	Player->GetPlayerViewPoint(Camera, Sight);
	// The imported bore runs 6.3 cm above the local mesh pivot.
	const double TipX = Meshes[Stock]->GetBoundingBox().Max.X;
	const FVector Muzzle = GetComponentTransform().TransformPosition(FVector(TipX, 0, BoreHeight));
	FVector ToZero = Camera + Sight.Vector() * (100. * Cartridge.ZeroMetres) - Muzzle;
	// Compensate only at the configured sight zero, never at the actual target range.
	const double Time = ToZero.Size() * .01 / Cartridge.SpeedMps;
	ToZero.Z -= .5 * GetWorld()->GetGravityZ() * Time * Time;

	FHuntFlight Flight;
	Trail.Reset();
	TimeSinceImpact = 0.f;
	Flight.Shot = ++ShotCount;
	Flight.PositionCm = Muzzle;
	Flight.VelocityMps = ToZero.GetSafeNormal() * Cartridge.SpeedMps;
	bSpent = true;
	--Rounds;
	KickAge = 0.f;
	RecentFireTimer = 0.75f;
	UGameplayStatics::PlaySoundAtLocation(this, ShotSound, Muzzle, .86f, FMath::FRandRange(.97f, 1.03f));
	if (UWorld* World = GetWorld())
	{
		if (UHuntWildlifeSubsystem* WildlifeSub = World->GetSubsystem<UHuntWildlifeSubsystem>())
		{
			WildlifeSub->EmitSimpleStimulus(
				Muzzle,
				EHuntStimulusKind::Gunshot,
				1.0f,
				80000.0f,
				GetOwner(),
				Flight.VelocityMps.GetSafeNormal());
		}
	}

	// Prevent shooting through cover when the cosmetic barrel clips through it.
	FCollisionQueryParams Query(SCENE_QUERY_STAT(HuntBore), true, Hunter);
	FHitResult Block;
	if (GetWorld()->LineTraceSingleByChannel(Block, Hunter->GetPawnViewLocation(), Muzzle, ECC_Visibility, Query))
	{
		Flight.PositionCm = Block.ImpactPoint;
		ResolveShot(Flight, Block);
		return;
	}
	if (bShowTrail) Trail.Add(Muzzle);
	Shots.Add(Flight);
}

void UHuntWinchesterComponent::SimulateShots(float DeltaSeconds)
{
	UWorld* World = GetWorld();
	const double Gravity = World->GetGravityZ() * .01;
	const UHuntWeatherSubsystem* WeatherSub = bApplyWeatherWind ? World->GetSubsystem<UHuntWeatherSubsystem>() : nullptr;
	UHuntWildlifeSubsystem* WildlifeSub = World->GetSubsystem<UHuntWildlifeSubsystem>();
	FCollisionQueryParams Query(SCENE_QUERY_STAT(HuntBullet), true, GetOwner());
	Query.bReturnPhysicalMaterial = true;
	for (int32 I = Shots.Num() - 1; I >= 0; --I)
	{
		FHuntFlight& Flight = Shots[I];
		double Remaining = FMath::Min(double(DeltaSeconds), Cartridge.LifetimeSeconds - Flight.Seconds);
		FHitResult Hit;
		while (Remaining > 0)
		{
			const double Step = FMath::Min(1. / 120., Remaining);
			const FHuntFlight Previous = Flight;
			const FVector WindMps = WeatherSub ? WeatherSub->GetWindVelocityAtLocationMps(Flight.PositionCm) : FVector::ZeroVector;
			Flight.Advance(Step, Gravity, Cartridge.DragPerMetre, WindMps);
			if (World->LineTraceSingleByChannel(Hit, Previous.PositionCm, Flight.PositionCm, ECC_Visibility, Query))
			{
				Flight = Previous;
				Flight.Advance(Step * Hit.Time, Gravity, Cartridge.DragPerMetre, WindMps);
				Flight.PositionCm = Hit.ImpactPoint;
				if (WildlifeSub)
				{
					WildlifeSub->NotifyBulletTrajectorySegment(Previous.PositionCm, Flight.PositionCm, GetOwner());
				}
				if (Flight.Shot == ShotCount && bShowTrail) Trail.Add(Flight.PositionCm);
				break;
			}
			if (WildlifeSub)
			{
				WildlifeSub->NotifyBulletTrajectorySegment(Previous.PositionCm, Flight.PositionCm, GetOwner());
			}
			// Keep only the most recent actual flight. Sample by distance, not frame rate.
			if (Flight.Shot == ShotCount && !Trail.IsEmpty() &&
				(FVector::DistSquared(Trail.Last(), Flight.PositionCm) >= FMath::Square(300.) ||
				Flight.Seconds >= Cartridge.LifetimeSeconds - UE_SMALL_NUMBER))
			{
				Trail.Add(Flight.PositionCm);
			}
			Remaining -= Step;
		}
		if (Hit.bBlockingHit || Flight.Seconds >= Cartridge.LifetimeSeconds - UE_SMALL_NUMBER)
		{
			ResolveShot(Flight, Hit);
			Shots.RemoveAtSwap(I);
		}
	}
}

void UHuntWinchesterComponent::ResolveShot(const FHuntFlight& Flight, const FHitResult& Hit)
{
	FHuntShotResult Result;
	Result.Flight = Flight;
	Result.EnergyJoules = .0005 * Cartridge.MassGrams * Flight.VelocityMps.SizeSquared();
	Result.bImpact = Hit.bBlockingHit;
	if (AHuntRangeTarget* Target = Cast<AHuntRangeTarget>(Hit.GetActor()))
	{
		Target->RegisterImpact(Result, GetOwner()->GetActorLocation());
		++HitCount;
		Score += Result.Score;
	}
	else if (AHuntAnimalCharacter* Animal = Cast<AHuntAnimalCharacter>(Hit.GetActor()))
	{
		Animal->NotifyProjectileHit(Hit.ImpactPoint, Flight.VelocityMps.GetSafeNormal(), GetOwner());
	}
	if (Hit.bBlockingHit)
	{
		if (UWorld* World = GetWorld())
		{
			if (UHuntWildlifeSubsystem* WildlifeSub = World->GetSubsystem<UHuntWildlifeSubsystem>())
			{
				WildlifeSub->EmitSimpleStimulus(
					Hit.ImpactPoint,
					EHuntStimulusKind::BulletImpact,
					0.85f,
					9500.0f,
					GetOwner(),
					Flight.VelocityMps.GetSafeNormal());
			}
		}
	}
	if (Flight.Shot > LastResult.Flight.Shot)
	{
		LastResult = Result;
	}
	UE_LOG(LogHuntPlayer, Log, TEXT("Shot %d: %s | %.2f m %.3f s %.1f m/s | score %d"),
		Flight.Shot, *GetNameSafe(Hit.GetActor()), Flight.Metres, Flight.Seconds, Flight.VelocityMps.Size(), Result.Score);
}
