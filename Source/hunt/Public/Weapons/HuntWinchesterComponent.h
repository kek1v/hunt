#pragma once

#include "CoreMinimal.h"
#include "Components/SceneComponent.h"
#include "HuntWinchesterComponent.generated.h"

class AHuntCharacter;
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
	void SetAimHeld(bool bHeld) { bAimHeld = bHeld; }
	void CycleBolt();
	float GetAimAlpha() const;
	float GetGripWeight() const { return GripWeight; }
	float GetLookScale() const;
	bool IsThroughScope() const;
	bool IsCycling() const { return CycleTime >= 0.f; }
	FTransform GetWristTarget(bool bRight) const;

private:
	UPROPERTY(EditDefaultsOnly, Category="Winchester|Handling", meta=(ClampMin="0.1", Units="s"))
	float RaiseTime = 0.34f;

	UPROPERTY(EditDefaultsOnly, Category="Winchester|Handling", meta=(ClampMin="0.5", Units="s"))
	float CycleDuration = 1.18f;

	UPROPERTY(EditDefaultsOnly, Category="Winchester|Handling", meta=(ClampMin="10", ClampMax="60"))
	float ScopeFOV = 24.f;

	UPROPERTY(EditDefaultsOnly, Category="Winchester|Grip")
	FVector RightWrist = FVector(-31.5, 4.3, -1.5);

	UPROPERTY(EditDefaultsOnly, Category="Winchester|Grip")
	FVector LeftWrist = FVector(-6.5, -3.6, 0.2);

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
	float BreathPhase = 0.f;
	float CycleTime = -1.f;
	float Reach = 0.f;
	FTransform BoltMotion = FTransform::Identity;
};
