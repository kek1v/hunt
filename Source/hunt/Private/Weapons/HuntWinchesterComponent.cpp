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
#include "GameFramework/CharacterMovementComponent.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	enum EPart { Stock, Tube, Glass, Bolt, Sleeve, Extractor, Count };
	// The GLB stores each pivot in the same model space, along -Y.
	const FQuat AssetRotation = FRotator(0, 90, 0).Quaternion();
	const FVector BoltAxis(-13.33, 0, 6.3);
	const FVector Knob(-27.9, 2.7, 1.2);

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
		TEXT("Winchester_M70_WinchesterM70Material_0"),
		TEXT("Winchester_M70_Scope_ScopeMaterial_0"),
		TEXT("Winchester_M70_Scope_ScopeGlassMaterial_0"),
		TEXT("Winchester_M70_BreechBolt_WinchesterM70Material_0"),
		TEXT("Winchester_M70_BreechBoltSleeve_WinchesterM70Material_0"),
		TEXT("Winchester_M70_Extractor_WinchesterM70Material_0")
	};
	static_assert(UE_ARRAY_COUNT(Names) == Count);
	for (const TCHAR* Name : Names)
	{
		const FString Path = FString::Printf(TEXT("/Game/WeaponsAndGear/Winchester70/GLB/Winchester70/StaticMeshes/%s.%s"), Name, Name);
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
		UE_LOG(LogHuntPlayer, Error, TEXT("Winchester Model 70 is missing mesh assets"));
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
		Part->SetRelativeRotation(AssetRotation);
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
	Raise = FMath::FInterpConstantTo(Raise, bAim ? 1.f : 0.f, DeltaSeconds, (bAim ? 1.f : 1.35f) / RaiseTime);
	const float Aim = GetAimAlpha();
	const float Speed = FMath::Min(1.f, float(Hunter.GetVelocity().Size2D() / 320.0));
	StepPhase = FMath::Fmod(StepPhase + DeltaSeconds * Speed * (8.f + Sprint * 3.f), UE_TWO_PI);
	const float Lift = Window(CycleTime, 0.19f, 0.34f, 0.69f, 0.83f);
	const float Pull = Window(CycleTime, 0.34f, 0.49f, 0.54f, 0.69f);
	Reach = Window(CycleTime, 0.02f, 0.19f, 0.83f, 1.f);
	const FQuat Turn(FVector::ForwardVector, FMath::DegreesToRadians(65.f * Lift));
	const FVector Slide(-8.2f * Pull, 0, 0);
	BoltMotion = FTransform(Turn, BoltAxis - Turn.RotateVector(BoltAxis) + Slide);
	Parts[Bolt]->SetRelativeTransform(FTransform(AssetRotation) * BoltMotion);
	Parts[Sleeve]->SetRelativeLocation(Slide);
	Parts[Extractor]->SetRelativeLocation(Slide);

	// Keep the optic axis (10.58 cm above the model origin) centred at full raise.
	const float Free = 1.f - Aim;
	const float Lower = 1.f - GripWeight;
	const float Bob = 0.22f * Speed * FMath::Sin(2.f * StepPhase);
	const float Sway = 0.28f * Speed * FMath::Sin(StepPhase);
	// Relaxed two-handed casual hunter carry: held comfortably forward and low-diagonal across the body
	// so the optic/receiver sit well clear of the face and the walnut forend reads naturally in peripheral view.
	const FVector Ready(
		46.5 + 1.5 * Reach - 1.5 * Sprint,
		9.0 + Sway - 6.0 * Sprint,
		-23.5 + Bob - 6.0 * Sprint);
	const FVector Offset = FMath::Lerp(Ready, FVector(33, 0, -10.58), Aim)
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
	const FRotator Carry(
		4.2 * Kick + (-7.5 - 8.5 * Sprint + Bob + TurnLag.Y) * Free - 32.0 * Lower,
		(-25.0 - 14.0 * Sprint + Sway + TurnLag.X) * Free,
		(-11.0 - 4.0 * Sprint) * Free - 8.0 * Reach);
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
				ChestLocal = FVector(
					FMath::Clamp(SpineLocal.X, -45.0, 45.0),
					FMath::Clamp(SpineLocal.Y, -45.0, 45.0),
					SpineLocal.Z + 8.0);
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

		const float Bob3P = 0.35f * Speed * FMath::Sin(2.f * StepPhase);
		const float Sway3P = 0.55f * Speed * FMath::Sin(StepPhase);
		const FVector Ready3P(
			43.5 + 1.5 * Reach - 2.0 * Sprint,
			0.5 + Sway3P - 2.5 * Sprint + 4.0 * Reach,
			-27.5 + Bob3P - 2.0 * Sprint + 5.0 * Reach);
		const FVector Aim3P(43.5, 11.5, 1.5);
		const FVector Offset3P = FMath::Lerp(Ready3P, Aim3P, Aim)
			+ FVector(-3.8 * Kick, 0.0, 1.2 * Kick - Lower * 22.0);
		const FRotator Carry3P(
			4.2 * Kick + (-12.0 - 4.0 * Sprint + 6.0 * Reach + Bob3P * 1.5) * Free - 24.0 * Lower,
			(-30.0 - 8.0 * Sprint + 12.0 * Reach + Sway3P * 1.5) * Free,
			(-9.0 - 3.0 * Sprint) * Free - 6.0 * Reach);

		// Keep low-ready carry in animated body space during 3P OrientToMovement so camera orbiting
		// and OffsetRootBone pivots never twist the rifle across the torso; smoothly align to view when aiming/firing.
		const float FacingAlpha = FMath::Max(
			FMath::SmoothStep(0.0f, 0.65f, Aim),
			RecentFireTimer > 0.f ? 1.0f : 0.0f);
		const FQuat BaseRot = FQuat::Slerp(BodyRot, LocalView, FacingAlpha);
		SetRelativeLocationAndRotation(ChestLocal + BaseRot.RotateVector(Offset3P), BaseRot * Carry3P.Quaternion());
	}
	else
	{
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
	return bRight ? FRotator(10, -16, 0) : FRotator(10, 79, -88);
}

FTransform UHuntWinchesterComponent::GetWristTarget(bool bRight) const
{
	// Local X points along the palm, Z towards the index finger.
	if (!bRight)
	{
		return FTransform(GripRotation(false), LeftWrist);
	}
	const FVector Handle = BoltMotion.TransformPosition(Knob);
	FVector Wrist = FMath::Lerp(RightWrist, Handle + FVector(-6.5, 3.7, -1.2), Reach);
	Wrist.Y += 3.5 * FMath::Sin(UE_PI * Reach);
	return FTransform(GripRotation(true) + FRotator(2, -4, 6) * Reach, Wrist);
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
	const double TipX = -Meshes[Stock]->GetBoundingBox().Min.Y;
	const FVector Muzzle = GetComponentTransform().TransformPosition(FVector(TipX, 0, 6.3));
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
			Flight.Advance(Step, Gravity, Cartridge.DragPerMetre);
			if (World->LineTraceSingleByChannel(Hit, Previous.PositionCm, Flight.PositionCm, ECC_Visibility, Query))
			{
				Flight = Previous;
				Flight.Advance(Step * Hit.Time, Gravity, Cartridge.DragPerMetre);
				Flight.PositionCm = Hit.ImpactPoint;
				if (Flight.Shot == ShotCount && bShowTrail) Trail.Add(Flight.PositionCm);
				break;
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
	if (Flight.Shot > LastResult.Flight.Shot)
	{
		LastResult = Result;
	}
	UE_LOG(LogHuntPlayer, Log, TEXT("Shot %d: %s | %.2f m %.3f s %.1f m/s | score %d"),
		Flight.Shot, *GetNameSafe(Hit.GetActor()), Flight.Metres, Flight.Seconds, Flight.VelocityMps.Size(), Result.Score);
}
