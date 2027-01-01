#pragma once

#include "CoreMinimal.h"
#include "Components/SceneComponent.h"
#include "Weapons/HuntBallistics.h"
#include "HuntWinchesterComponent.generated.h"

class AHuntCharacter;
class USoundBase;
class UStaticMesh;
class UStaticMeshComponent;
struct FMinimalViewInfo;

/** Rifle space is X forward, Y right, Z up. All distances are in cm. */
UCLASS()
class HUNT_API UHuntWinchesterComponent : public USceneComponent
{
	GENERATED_BODY()

public:
	static constexpr float ScopeThreshold = 0.82f;
	UHuntWinchesterComponent();
	virtual void BeginPlay() override;

	void UpdatePose(const AHuntCharacter& Hunter, float DeltaSeconds);
	void ApplyZoom(FMinimalViewInfo& View) const;

	UFUNCTION(BlueprintCallable, Category = "Winchester|Handling")
	void SetAimHeld(bool bHeld) { bAimHeld = bHeld; }

	UFUNCTION(BlueprintCallable, Category = "Winchester|Handling")
	void CycleBolt();
	void Fire();
	int32 GetRounds() const { return Rounds; }
	bool NeedsBolt() const { return bSpent; }
	TConstArrayView<FVector> GetTrail() const { return Trail; }
	float GetTrailAlpha() const { return 1.f - FMath::SmoothStep(.7f, 2.2f, TimeSinceImpact); }
	int32 GetShots() const { return ShotCount; }
	int32 GetHits() const { return HitCount; }
	int32 GetScore() const { return Score; }
	const FHuntShotResult& GetLastResult() const { return LastResult; }
	float GetZeroMetres() const { return Cartridge.ZeroMetres; }
	float GetAimAlpha() const;
	/** Effective 3P raised-shoulder aim alpha attenuated while the torso is still turning toward the camera. */
	float GetThirdPersonAimPoseAlpha() const { return ThirdPersonAimPoseAlpha; }

	UFUNCTION(BlueprintPure, Category = "Winchester|Handling")
	bool IsAimHeld() const { return bAimHeld; }
	bool HasRecentFireIntent() const { return RecentFireTimer > 0.f; }
	float GetGripWeight() const { return GripWeight; }
	float GetLookScale() const;
	bool IsThroughScope() const;
	bool IsCycling() const { return CycleTime >= 0.f; }
	static FRotator GripRotation(bool bRight);
	static FRotator BoltGripRotation();
	float GetBoltReach() const { return Reach; }
	FTransform GetWristTarget(bool bRight) const;

private:
	void SimulateShots(float DeltaSeconds);
	void ResolveShot(const FHuntFlight& Flight, const FHitResult& Hit);

	UPROPERTY(EditDefaultsOnly, Category="Winchester|Ballistics")
	FHuntCartridge Cartridge;

	UPROPERTY(EditDefaultsOnly, Category="Winchester|Handling", meta=(ClampMin="1", ClampMax="20"))
	int32 Capacity = 5;

	UPROPERTY(EditDefaultsOnly, Category="Winchester|Audio")
	TObjectPtr<USoundBase> ShotSound;

	UPROPERTY(EditDefaultsOnly, Category="Winchester|Audio")
	TObjectPtr<USoundBase> BoltSound;

	UPROPERTY(EditDefaultsOnly, Category="Winchester|Audio")
	TObjectPtr<USoundBase> DrySound;

	UPROPERTY(EditDefaultsOnly, Category="Winchester|Ballistics")
	bool bShowTrail = true;

	UPROPERTY(EditDefaultsOnly, Category="Winchester|Ballistics")
	bool bApplyWeatherWind = true;

	TArray<FVector> Trail;
	float TimeSinceImpact = 0.f;
	TArray<FHuntFlight> Shots;
	FHuntShotResult LastResult;
	int32 ShotCount = 0;
	int32 HitCount = 0;
	int32 Score = 0;
	int32 Rounds = 0;
	bool bSpent = false;
	float KickAge = 1.f;
	float Kick = 0.f;

	UPROPERTY(EditDefaultsOnly, Category="Winchester|Handling", meta=(ClampMin="0.1", Units="s"))
	float RaiseTime = 0.34f;

	UPROPERTY(EditDefaultsOnly, Category="Winchester|Handling", meta=(ClampMin="0.5", Units="s"))
	float CycleDuration = 1.18f;

	UPROPERTY(EditDefaultsOnly, Category="Winchester|Handling", meta=(ClampMin="10", ClampMax="60"))
	float ScopeFOV = 24.f;

	UPROPERTY(EditDefaultsOnly, Category="Winchester|Grip")
	FVector RightWrist = FVector(-35.6, 7.8, -2.8);

	UPROPERTY(EditDefaultsOnly, Category="Winchester|Grip")
	FVector LeftWrist = FVector(-4.95, -5.54, -1.63);

	UPROPERTY()
	TArray<TObjectPtr<UStaticMesh>> Meshes;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> Parts;

	bool bAimHeld = false;
	bool bThirdPerson = false;
	bool bCanHandle = false;
	float Raise = 0.f;
	float GripWeight = 0.f;
	float Sprint = 0.f;
	float StepPhase = 0.f;
	float SupportRoll = 0.f;
	float ReadyWeight = 0.f;
	FRotator LastView = FRotator::ZeroRotator;
	FVector2D TurnLag = FVector2D::ZeroVector;
	bool bViewInitialized = false;
	float CycleTime = -1.f;
	float Reach = 0.f;
	float RecentFireTimer = 0.f;
	float ThirdPersonAimPoseAlpha = 0.f;
	float CalmWalkChestAlpha = 0.f;
	bool bHasSmoothedChestZ = false;
	double SmoothedChestZ = 0.0;
	FTransform BoltMotion = FTransform::Identity;
};
