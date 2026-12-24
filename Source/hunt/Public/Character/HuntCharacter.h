// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "HuntCharacter.generated.h"

class UCameraComponent;
class UCanvas;
class FDebugDisplayInfo;
class UHuntInteractionComponent;
class UHuntStaminaComponent;
class UPrimitiveComponent;
class USkeletalMeshComponent;
struct FHitResult;
struct FMinimalViewInfo;

/**
 * Current locomotion gait of the player character.
 * Used as a single source of truth for movement speed, camera feel, UI, and future noise/stealth systems.
 */
UENUM(BlueprintType)
enum class EHuntGait : uint8
{
	Idle,
	Crouched,
	QuietWalk,
	Walk,
	Sprint,
	InAir
};

/**
 * Data-driven movement and camera-feel parameters for a single locomotion gait.
 * Configured in BP_HuntCharacter as the single source of truth for Walk, QuietWalk, and Sprint.
 */
USTRUCT(BlueprintType)
struct HUNT_API FHuntGaitMovementProfile
{
	GENERATED_BODY()

	/** Target horizontal movement speed in cm/s. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Movement", meta = (ClampMin = "10.0", Units = "cm/s"))
	float MaxSpeed = 320.0f;

	/** Maximum ground acceleration in cm/s^2. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Movement", meta = (ClampMin = "50.0"))
	float MaxAcceleration = 650.0f;

	/** Braking deceleration when stopping on the ground in cm/s^2. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Movement", meta = (ClampMin = "50.0"))
	float BrakingDeceleration = 650.0f;

	/** Ground friction affecting responsiveness and turn crispness while accelerating. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Movement", meta = (ClampMin = "0.1"))
	float GroundFriction = 4.5f;

	/** Separate friction coefficient applied when braking (no movement input) to control coasting inertia. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Movement", meta = (ClampMin = "0.0"))
	float BrakingFriction = 2.5f;

	/** Vertical head bob amplitude in cm for this gait. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Camera", meta = (ClampMin = "0.0", Units = "cm"))
	float BobAmplitude = 1.6f;

	/** Head bob oscillation frequency in cycles/sec for this gait. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Camera", meta = (ClampMin = "0.1"))
	float BobFrequency = 7.5f;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FHuntOnGaitChangedSignature, EHuntGait, NewGait, EHuntGait, PreviousGait);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_FourParams(FHuntOnPhysicalImpactSignature, AActor*, OtherActor, UPrimitiveComponent*, OtherComp, const FHitResult&, HitResult, float, ImpactSpeed);

/**
 * Base First-Person player character handling physical locomotion, gait/stance transitions,
 * smooth camera eye-height interpolation, Sprint FOV response, and optional subtle head bob.
 * Input reading and look sensitivity are owned by AHuntPlayerController.
 */
UCLASS()
class HUNT_API AHuntCharacter : public ACharacter
{
	GENERATED_BODY()

public:
	AHuntCharacter();

	virtual void Tick(float InDeltaSeconds) override;
	virtual void CalcCamera(float InDeltaTime, FMinimalViewInfo& InOutResult) override;
	virtual void DisplayDebug(UCanvas* InCanvas, const FDebugDisplayInfo& InDebugDisplay, float& InOutYL, float& InOutYPos) override;

	/** Fires whenever the character transitions to a different locomotion gait. */
	UPROPERTY(BlueprintAssignable, Category = "Hunt|Locomotion")
	FHuntOnGaitChangedSignature OnGaitChanged;

	/** Fires when the capsule impacts geometry or physics objects above CollisionImpactMinSpeed. */
	UPROPERTY(BlueprintAssignable, Category = "Hunt|Collision")
	FHuntOnPhysicalImpactSignature OnPhysicalImpact;

	/** Applies 2D movement intent (X = Right, Y = Forward). */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Locomotion")
	void ApplyMoveInput(const FVector2D& InMovementVector);

	/** Applies 2D look rotation intent (X = Yaw, Y = Pitch). */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Locomotion")
	void ApplyLookInput(const FVector2D& InLookAxisVector);

	/** Begins jump action (exits crouch first if crouched). */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Locomotion")
	void StartJumpInput();

	/** Ends jump action. */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Locomotion")
	void StopJumpInput();

	/** Toggles crouch stance if permitted by movement component. */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Stance")
	void ToggleCrouchInput();

	/** Enables or disables quiet/slow stalking walk speed. */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Stance")
	void SetQuietWalkEnabled(bool bInEnabled);

	/** Enables or disables sprint input state. */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Stance")
	void SetSprintEnabled(bool bInEnabled);

	/** Attempts to interact with the currently focused world object. */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Interaction")
	bool TryInteractInput();

	UFUNCTION(BlueprintPure, Category = "Hunt|Stance")
	bool IsQuietWalkEnabled() const { return bIsQuietWalkActive; }

	UFUNCTION(BlueprintPure, Category = "Hunt|Stance")
	bool IsSprintRequested() const { return bIsSprintRequested; }

	/** Returns true when the character is actually moving forward at sprint gait on the ground. */
	UFUNCTION(BlueprintPure, Category = "Hunt|Stance")
	bool IsSprinting() const;

	UFUNCTION(BlueprintPure, Category = "Hunt|Locomotion")
	EHuntGait GetCurrentGait() const;

	/** Returns current direction-change / pivot inertia intensity in [0, 1]. */
	UFUNCTION(BlueprintPure, Category = "Hunt|Locomotion")
	float GetPivotInertiaFactor() const { return CurrentPivotInertiaFactor; }

	UCameraComponent* GetViewCameraComponent() const { return ViewCameraComponent; }

	USkeletalMeshComponent* GetFirstPersonMesh() const { return FirstPersonMesh; }

	UHuntStaminaComponent* GetStaminaComponent() const { return StaminaComponent; }

	UHuntInteractionComponent* GetInteractionComponent() const { return InteractionComponent; }

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type InEndPlayReason) override;

	UFUNCTION()
	void HandleCapsuleHit(UPrimitiveComponent* InHitComponent, AActor* InOtherActor, UPrimitiveComponent* InOtherComp, FVector InNormalImpulse, const FHitResult& InHit);

	void ApplyMovementDefaultsImmediate();
	void UpdateLocomotionGait(float InDeltaSeconds);
	bool HasForwardSprintIntent() const;
	bool CanSprintNow() const;
	float ComputeDirectionalSpeedMultiplier() const;
	float ComputePivotInertiaFactor() const;
	const FHuntGaitMovementProfile& GetTargetGaitProfile() const;
	void UpdateFirstPersonCamera(float InDeltaSeconds);
	void UpdateCameraInertia(float InDeltaSeconds);

	/** Owner-only First-Person mesh copying pose from the full-body mesh for natural arms and visible legs. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Hunt|Character")
	TObjectPtr<USkeletalMeshComponent> FirstPersonMesh;

	/** First-person eye-level camera attached to the capsule. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Hunt|Camera")
	TObjectPtr<UCameraComponent> ViewCameraComponent;

	/** Manages sprint/jump stamina consumption, regeneration delays, and exhaustion hysteresis. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Hunt|Stamina")
	TObjectPtr<UHuntStaminaComponent> StaminaComponent;

	/** Scans for nearby IHuntInteractable actors and executes player interaction intents. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Hunt|Interaction")
	TObjectPtr<UHuntInteractionComponent> InteractionComponent;

	/** Default upright walking locomotion profile. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Movement")
	FHuntGaitMovementProfile WalkProfile;

	/** Quiet/slow stalking locomotion profile. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Movement")
	FHuntGaitMovementProfile QuietWalkProfile;

	/** Forward sprint locomotion profile. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Movement")
	FHuntGaitMovementProfile SprintProfile;

	/** Movement speed while crouched in cm/s. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Movement", meta = (ClampMin = "10.0", Units = "cm/s"))
	float CrouchedWalkSpeed = 140.0f;

	/** Speed multiplier when moving purely sideways (strafing). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Movement", meta = (ClampMin = "0.1", ClampMax = "1.0"))
	float StrafeSpeedMultiplier = 0.85f;

	/** Speed multiplier when moving purely backward. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Movement", meta = (ClampMin = "0.1", ClampMax = "1.0"))
	float BackwardSpeedMultiplier = 0.70f;

	/** Minimum dot product between input direction and actor forward required to sprint. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Movement", meta = (ClampMin = "0.0", ClampMax = "0.99"))
	float SprintMinForwardDot = 0.6f;

	/** Interpolation speed for smooth transitions between gait movement profiles. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Movement", meta = (ClampMin = "0.5"))
	float GaitTransitionInterpSpeed = 8.0f;

	/** Enables physically-driven coasting and pivot counter-momentum inertia. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Movement|Inertia")
	bool bEnableMovementInertia = true;

	/** Multiplier applied to ground friction during sharp direction reversals (lower = heavier pivot slide). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Movement|Inertia", meta = (ClampMin = "0.1", ClampMax = "1.0", EditCondition = "bEnableMovementInertia"))
	float PivotFrictionScale = 0.45f;

	/** Multiplier applied to acceleration during sharp direction reversals. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Movement|Inertia", meta = (ClampMin = "0.1", ClampMax = "1.0", EditCondition = "bEnableMovementInertia"))
	float PivotAccelerationScale = 0.55f;

	/** Minimum horizontal speed (cm/s) before pivot counter-momentum takes effect. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Movement|Inertia", meta = (ClampMin = "0.0", EditCondition = "bEnableMovementInertia", Units = "cm/s"))
	float PivotInertiaMinSpeed = 80.0f;

	/** Forward camera X offset relative to capsule center (cm) to avoid clipping inside chest/head. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Camera", meta = (Units = "cm"))
	float CameraForwardOffset = 12.0f;

	/** Target camera Z offset relative to capsule center while standing (cm). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Camera", meta = (Units = "cm"))
	float StandingCameraHeightOffset = 64.0f;

	/** Target camera Z offset relative to capsule center while crouched (cm). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Camera", meta = (Units = "cm"))
	float CrouchedCameraHeightOffset = 32.0f;

	/** Smoothing speed for eye-height transitions between standing and crouching. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Camera", meta = (ClampMin = "0.1"))
	float CameraHeightInterpSpeed = 10.0f;

	/** Default camera field of view in degrees. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Camera", meta = (ClampMin = "50.0", ClampMax = "120.0"))
	float DefaultFOV = 90.0f;

	/** Camera field of view while actively sprinting. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Camera", meta = (ClampMin = "50.0", ClampMax = "130.0"))
	float SprintFOV = 96.0f;

	/** Interpolation speed for FOV transitions. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Camera", meta = (ClampMin = "0.1"))
	float FOVInterpSpeed = 8.0f;

	/** Enables subtle vertical head bob while moving on the ground. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Camera")
	bool bEnableHeadBob = true;

	/** Vertical bob amplitude while moving crouched (cm). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Camera", meta = (ClampMin = "0.0", EditCondition = "bEnableHeadBob", Units = "cm"))
	float CrouchedBobAmplitude = 0.55f;

	/** Head bob oscillation frequency while moving crouched (cycles/sec). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Camera", meta = (ClampMin = "0.1", EditCondition = "bEnableHeadBob"))
	float CrouchedBobFrequency = 4.8f;

	/** Enables subtle inertial roll and pitch lean from movement acceleration/braking. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Camera|Inertia")
	bool bEnableCameraInertia = true;

	/** Maximum inertial camera roll angle in degrees during lateral movement. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Camera|Inertia", meta = (ClampMin = "0.0", ClampMax = "5.0", EditCondition = "bEnableCameraInertia"))
	float CameraInertiaMaxRoll = 1.35f;

	/** Maximum inertial camera pitch angle in degrees during forward acceleration/braking. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Camera|Inertia", meta = (ClampMin = "0.0", ClampMax = "5.0", EditCondition = "bEnableCameraInertia"))
	float CameraInertiaMaxPitch = 1.0f;

	/** Interpolation speed for camera inertia roll/pitch smoothing. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Camera|Inertia", meta = (ClampMin = "0.5", EditCondition = "bEnableCameraInertia"))
	float CameraInertiaInterpSpeed = 6.0f;

	/** Minimum horizontal impact speed (cm/s) required to emit OnPhysicalImpact and camera jolt. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Collision", meta = (ClampMin = "50.0", Units = "cm/s"))
	float CollisionImpactMinSpeed = 220.0f;

	/** Cooldown between consecutive collision impact responses (seconds). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Collision", meta = (ClampMin = "0.05", Units = "s"))
	float CollisionImpactCooldown = 0.25f;

	/** Maximum downward camera pitch jolt (degrees) on hard capsule impact. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Collision", meta = (ClampMin = "0.0", ClampMax = "5.0"))
	float CollisionImpactCameraBumpDegrees = 1.8f;

private:
	bool bIsQuietWalkActive = false;
	bool bIsSprintRequested = false;
	double LastCollisionImpactTime = -10.0;
	EHuntGait LastBroadcastGait = EHuntGait::Idle;
	FVector PreviousHorizontalVelocity = FVector::ZeroVector;
	FVector SmoothedLocalAcceleration = FVector::ZeroVector;
	float CurrentPivotInertiaFactor = 0.0f;
	float CurrentCameraBaseZ = 64.0f;
	float CurrentBobPhase = 0.0f;
	float CurrentBobOffsetZ = 0.0f;
	float CurrentBobAmplitude = 1.6f;
	float CurrentBobFrequency = 7.5f;
	float CurrentTargetSpeed = 320.0f;
	float CurrentCameraInertiaRoll = 0.0f;
	float CurrentCameraInertiaPitch = 0.0f;
};
