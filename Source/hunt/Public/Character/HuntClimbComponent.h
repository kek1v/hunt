// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Engine/EngineTypes.h"
#include "HuntClimbComponent.generated.h"

class AActor;
class AHuntCharacter;
class UAnimInstance;
class UAnimMontage;
class UPrimitiveComponent;

/**
 * Type of traversal climb selected based on detected ledge height.
 */
UENUM(BlueprintType)
enum class EHuntClimbType : uint8
{
	None,
	Mantle,
	HighClimb
};

/**
 * World-space geometric description of a climbable obstacle ledge.
 */
USTRUCT(BlueprintType)
struct HUNT_API FHuntClimbLedgeInfo
{
	GENERATED_BODY()

	/** World-space point on the front rim of the ledge (Z = top surface height). */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Climb")
	FVector FrontLedgeLocation = FVector::ZeroVector;

	/** World-space actor-facing rotation aligned into the ledge (yaw only). */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Climb")
	FRotator FrontLedgeRotation = FRotator::ZeroRotator;

	/** Verified clear standing capsule center on top of the obstacle. */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Climb")
	FVector TopStandLocation = FVector::ZeroVector;

	/** Vertical height from the character's current feet to the top ledge surface (cm). */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Climb")
	float LedgeHeight = 0.0f;

	/** Selected climb motion category for this ledge height. */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Climb")
	EHuntClimbType ClimbType = EHuntClimbType::None;

	/** Actor providing the obstacle surface (if any). */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Climb")
	TWeakObjectPtr<AActor> ObstacleActor;

	/** Component providing the obstacle surface (if any). */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Climb")
	TWeakObjectPtr<UPrimitiveComponent> ObstacleComponent;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FHuntOnClimbStartedSignature, EHuntClimbType, ClimbType, float, LedgeHeight);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FHuntOnClimbEndedSignature, bool, bInterrupted);

/**
 * Geometry-driven climbing and mantling component using UMotionWarpingComponent and
 * GASP traversal montages (DefaultSlot, FrontLedge SkewWarp target).
 * Allows AHuntCharacter to climb onto boulders, ledges, logs, and props that cannot be jumped onto directly.
 */
UCLASS(ClassGroup = (Hunt), meta = (BlueprintSpawnableComponent))
class HUNT_API UHuntClimbComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UHuntClimbComponent();

	virtual void TickComponent(float InDeltaTime, ELevelTick InTickType, FActorComponentTickFunction* InThisTickFunction) override;
	virtual void EndPlay(const EEndPlayReason::Type InEndPlayReason) override;

	/** Fires when a mantle or high climb starts. */
	UPROPERTY(BlueprintAssignable, Category = "Hunt|Climb")
	FHuntOnClimbStartedSignature OnClimbStarted;

	/** Fires when a mantle or high climb finishes or is interrupted. */
	UPROPERTY(BlueprintAssignable, Category = "Hunt|Climb")
	FHuntOnClimbEndedSignature OnClimbEnded;

	/** Attempts to detect a climbable ledge ahead and start a warped climb montage. */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Climb")
	bool TryStartClimb();

	/** Interrupts any active climb and restores movement/collision state cleanly. */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Climb")
	void CancelClimb();

	UFUNCTION(BlueprintPure, Category = "Hunt|Climb")
	bool IsClimbing() const { return bIsClimbing; }

	UFUNCTION(BlueprintPure, Category = "Hunt|Climb")
	bool IsBlendingPostClimbYaw() const { return bIsBlendingPostClimbYaw; }

	UFUNCTION(BlueprintPure, Category = "Hunt|Climb")
	EHuntClimbType GetActiveClimbType() const { return ActiveClimbType; }

	UFUNCTION(BlueprintPure, Category = "Hunt|Climb")
	const FHuntClimbLedgeInfo& GetActiveLedgeInfo() const { return ActiveLedgeInfo; }

	/** Returns true once the climb montage enters its early blend-out window so move input can exit smoothly. */
	bool IsInEarlyExitWindow() const;

	/** Notifies the climb component when jump input is held/released so tick only runs while needed. */
	void NotifyJumpInputChanged(bool bInJumpHeld);

protected:
	virtual void BeginPlay() override;

	/** Minimum ledge height (cm) above feet to trigger a climb from the ground. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Climb|Detection", meta = (ClampMin = "20.0", Units = "cm"))
	float MinClimbHeightGround = 68.0f;

	/** Minimum ledge height (cm) above feet to catch a ledge while airborne. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Climb|Detection", meta = (ClampMin = "10.0", Units = "cm"))
	float MinClimbHeightAir = 40.0f;

	/** Maximum ledge height (cm) above feet that can be climbed. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Climb|Detection", meta = (ClampMin = "80.0", Units = "cm"))
	float MaxClimbHeight = 255.0f;

	/** Ledge height threshold (cm) separating Mantle from HighClimb montages. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Climb|Detection", meta = (ClampMin = "80.0", Units = "cm"))
	float HighClimbHeightThreshold = 155.0f;

	/** Forward sweep distance (cm) to probe for an obstacle face. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Climb|Detection", meta = (ClampMin = "30.0", Units = "cm"))
	float MaxWallProbeDistance = 110.0f;

	/** Extra forward sweep reach (cm) granted when sprinting into an obstacle. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Climb|Detection", meta = (ClampMin = "0.0", Units = "cm"))
	float SprintWallProbeBonus = 20.0f;

	/** Minimum dot product between character forward and inward wall normal required to engage a climb. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Climb|Detection", meta = (ClampMin = "0.0", ClampMax = "0.95"))
	float MinFacingWallDot = 0.45f;

	/** Maximum allowed Z component of wall impact normal (excludes walkable slopes). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Climb|Detection", meta = (ClampMin = "0.0", ClampMax = "0.9"))
	float MaxWallSurfaceNormalZ = 0.65f;

	/** Minimum allowed Z component of top ledge surface normal. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Climb|Detection", meta = (ClampMin = "0.3", ClampMax = "1.0"))
	float MinTopSurfaceNormalZ = 0.70f;

	/** Inward horizontal inset (cm) behind the wall face used to probe the top ledge surface. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Climb|Detection", meta = (ClampMin = "5.0", Units = "cm"))
	float LedgeForwardInset = 32.0f;

	/** Inward horizontal inset (cm) behind the front rim for standing clearance verification. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Climb|Detection", meta = (ClampMin = "10.0", Units = "cm"))
	float StandingClearanceInset = 42.0f;

	/** Stamina consumed when executing a Mantle climb. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Climb|Stamina", meta = (ClampMin = "0.0"))
	float MantleStaminaCost = 14.0f;

	/** Stamina consumed when executing a HighClimb. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Climb|Stamina", meta = (ClampMin = "0.0"))
	float HighClimbStaminaCost = 22.0f;

	/** Polling interval (s) for mid-air ledge catch while jump is held. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Climb|Detection", meta = (ClampMin = "0.01", Units = "s"))
	float AirCatchPollInterval = 0.06f;

	/** Fraction of active montage length after which movement input may pass through to trigger blend-out. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Climb", meta = (ClampMin = "0.1", ClampMax = "1.0"))
	float EarlyExitMontageFraction = 0.68f;

	/** Smooth inertial blend-out duration (s) when exiting a climb directly into movement. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Climb|Animation", meta = (ClampMin = "0.1", Units = "s"))
	float ClimbWalkExitBlendOutDuration = 0.38f;

	/** Smooth inertial blend-out duration (s) when letting a climb settle naturally into idle. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Climb|Animation", meta = (ClampMin = "0.1", Units = "s"))
	float ClimbIdleBlendOutDuration = 0.35f;

	/** Interpolation speed used to smoothly align actor yaw back to camera yaw after climb finishes. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Climb|Animation", meta = (ClampMin = "1.0"))
	float PostClimbYawBlendSpeed = 10.0f;

	/** Maximum duration (s) for post-climb yaw alignment before snapping/restoring controller yaw directly. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Climb|Animation", meta = (ClampMin = "0.05", Units = "s"))
	float MaxPostClimbYawBlendDuration = 0.45f;

	/** Safety timeout (s) ensuring climbing state always exits even if a montage delegate is dropped. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Climb", meta = (ClampMin = "0.5", Units = "s"))
	float MaxClimbSafetyDuration = 3.6f;

	/** Motion Warping target name expected by GASP traversal montages. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Climb|Animation")
	FName FrontLedgeWarpTargetName = FName(TEXT("FrontLedge"));

	/** Montages used for medium-height obstacles (~68-155 cm). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Climb|Animation")
	TArray<TObjectPtr<UAnimMontage>> MantleMontages;

	/** Montages used for tall obstacles (~155-255 cm). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Climb|Animation")
	TArray<TObjectPtr<UAnimMontage>> HighClimbMontages;

private:
	bool DetectClimbableLedge(FHuntClimbLedgeInfo& OutLedge) const;
	UAnimMontage* SelectMontageForClimb(EHuntClimbType InClimbType);
	void FinishClimb(bool bInInterrupted);
	void TriggerSmoothClimbBlendOut(UAnimInstance* InAnimInstance, UAnimMontage* InMontage, float InBlendOutDuration);
	void HandleMontageBlendingOut(UAnimMontage* InMontage, bool bInInterrupted);
	void HandleMontageEnded(UAnimMontage* InMontage, bool bInInterrupted);
	void UpdateTickEnabled();

	TWeakObjectPtr<AHuntCharacter> CachedCharacter;
	TWeakObjectPtr<UAnimMontage> ActiveMontage;
	bool bIsClimbing = false;
	bool bClimbBlendOutTriggered = false;
	bool bIsBlendingPostClimbYaw = false;
	bool bJumpHeldForAirCatch = false;
	float PostClimbYawBlendElapsed = 0.0f;
	EHuntClimbType ActiveClimbType = EHuntClimbType::None;
	float ActiveClimbElapsed = 0.0f;
	float ActiveMontageDuration = 0.0f;
	float AirCatchPollAccumulator = 0.0f;
	bool bSavedUseControllerRotationYaw = true;
	ECollisionEnabled::Type SavedCapsuleCollision = ECollisionEnabled::QueryAndPhysics;
	int32 MontageAlternationIndex = 0;
	FHuntClimbLedgeInfo ActiveLedgeInfo;
};
