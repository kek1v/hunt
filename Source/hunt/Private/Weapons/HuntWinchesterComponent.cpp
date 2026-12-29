#include "Weapons/HuntWinchesterComponent.h"

#include "Camera/CameraComponent.h"
#include "Character/HuntCharacter.h"
#include "Components/StaticMeshComponent.h"
#include "Debug/HuntLogChannels.h"
#include "Engine/StaticMesh.h"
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

	const bool bUnavailable = Hunter.IsClimbing() || Hunter.GetWaterState() == EHuntWaterState::Swimming
		|| !Hunter.IsPlayerControlled();
	const bool bRunning = Hunter.IsSprinting();
	bThirdPerson = Hunter.IsThirdPersonEnabled();
	bCanHandle = !bUnavailable && !bRunning && !Hunter.GetCharacterMovement()->IsFalling();
	GripWeight = FMath::FInterpConstantTo(GripWeight, bUnavailable ? 0.f : 1.f, DeltaSeconds, 4.f);
	Sprint = FMath::FInterpConstantTo(Sprint, bRunning ? 1.f : 0.f, DeltaSeconds, 5.f);

	if (IsCycling())
	{
		CycleTime += DeltaSeconds / CycleDuration;
		if (CycleTime >= 1.f || bUnavailable)
		{
			CycleTime = -1.f;
		}
	}
	const bool bAim = bAimHeld && bCanHandle && !IsCycling() && GripWeight >= 1.f;
	Raise = FMath::FInterpConstantTo(Raise, bAim ? 1.f : 0.f, DeltaSeconds, (bAim ? 1.f : 1.35f) / RaiseTime);
	const float Aim = GetAimAlpha();
	const float Speed = FMath::Min(1.f, float(Hunter.GetVelocity().Size2D() / 320.0));
	StepPhase = FMath::Fmod(StepPhase + DeltaSeconds * Speed * (8.f + Sprint * 3.f), UE_TWO_PI);
	BreathPhase = FMath::Fmod(BreathPhase + DeltaSeconds * 1.55f, UE_TWO_PI);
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
	const float Bob = 0.28f * FMath::Sin(BreathPhase) + 0.45f * Speed * FMath::Sin(2.f * StepPhase);
	const float Sway = 0.6f * Speed * FMath::Sin(StepPhase);
	const FVector Ready(35 + 1.5 * Reach, 11 + Sway - 4 * Sprint, -18 + Bob - 5 * Sprint);
	const FVector Offset = FMath::Lerp(Ready, FVector(33, 0, -10.58), Aim) - FVector(0, 0, Lower * 24);
	const FRotator Carry((-8 - 14 * Sprint + Bob) * Free - 32 * Lower,
		(-9 - 20 * Sprint + Sway) * Free, -6 * Free - 8 * Reach);
	FRotator View = Hunter.GetBaseAimRotation();
	View.Pitch = FRotator::NormalizeAxis(View.Pitch);
	FVector Eye = Hunter.GetViewCameraComponent()->GetRelativeLocation();
	if (bThirdPerson)
	{
		View.Pitch = FMath::Clamp(View.Pitch, -48.0, 52.0);
		Eye.X = 5;
	}
	const FQuat LocalView = Hunter.GetActorQuat().Inverse() * View.Quaternion();
	SetRelativeLocationAndRotation(Eye + LocalView.RotateVector(Offset), LocalView * Carry.Quaternion());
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

FTransform UHuntWinchesterComponent::GetWristTarget(bool bRight) const
{
	// Local X points along the palm, Z towards the index finger.
	if (!bRight)
	{
		return FTransform(FRotator(7, 32, -82), LeftWrist);
	}
	const FVector Handle = BoltMotion.TransformPosition(Knob);
	FVector Wrist = FMath::Lerp(RightWrist, Handle + FVector(-6.5, 3.7, -1.2), Reach);
	Wrist.Y += 3.5 * FMath::Sin(UE_PI * Reach);
	return FTransform(FRotator(12, -8 - 12 * Reach, 6), Wrist);
}
