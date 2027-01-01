// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "HuntCharacter.generated.h"

class UHuntWinchesterComponent;
class UCameraComponent;
class UCanvas;
class FDebugDisplayInfo;
class UHuntClimbComponent;
class UHuntFootPlacementComponent;
class UHuntInteractionComponent;
class UHuntStaminaComponent;
class UMaterialParameterCollection;
class UMaterialParameterCollectionInstance;
class UMotionWarpingComponent;
class UPrimitiveComponent;
class USkeletalMeshComponent;
class USpringArmComponent;
struct FHitResult;
struct FMinimalViewInfo;

/**
 * Current water immersion state of the player character.
 */
UENUM(BlueprintType)
enum class EHuntWaterState : uint8
{
	Dry,
	AnkleDeep,
	WaistDeep,
	Swimming
};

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
	Wading,
	Swimming,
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
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FHuntOnWaterStateChangedSignature, EHuntWaterState, NewState, EHuntWaterState, PreviousState);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FHuntOnUnderwaterStateChangedSignature, bool, bIsUnderwater);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FHuntOnWaterSplashSignature, const FVector&, SplashLocation, float, Intensity);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FHuntOnCameraPerspectiveChangedSignature, bool, bIsThirdPerson);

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
	AHuntCharacter(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	virtual void Tick(float InDeltaSeconds) override;
	virtual void CalcCamera(float InDeltaTime, FMinimalViewInfo& InOutResult) override;
	virtual void DisplayDebug(UCanvas* InCanvas, const FDebugDisplayInfo& InDebugDisplay, float& InOutYL, float& InOutYPos) override;

	/** Fires whenever the character transitions to a different locomotion gait. */
	UPROPERTY(BlueprintAssignable, Category = "Hunt|Locomotion")
	FHuntOnGaitChangedSignature OnGaitChanged;

	/** Fires when the capsule impacts geometry or physics objects above CollisionImpactMinSpeed. */
	UPROPERTY(BlueprintAssignable, Category = "Hunt|Collision")
	FHuntOnPhysicalImpactSignature OnPhysicalImpact;

	/** Fires whenever the player enters/leaves ankle, waist, or swimming water depth. */
	UPROPERTY(BlueprintAssignable, Category = "Hunt|Water")
	FHuntOnWaterStateChangedSignature OnWaterStateChanged;

	/** Fires whenever the eye-level camera crosses the water surface. */
	UPROPERTY(BlueprintAssignable, Category = "Hunt|Water")
	FHuntOnUnderwaterStateChangedSignature OnUnderwaterStateChanged;

	/** Fires on water entry and rhythmic wading/swimming steps for VFX/audio hookups. */
	UPROPERTY(BlueprintAssignable, Category = "Hunt|Water")
	FHuntOnWaterSplashSignature OnWaterSplash;

	/** Fires whenever the player toggles between First-Person and Third-Person camera perspective. */
	UPROPERTY(BlueprintAssignable, Category = "Hunt|Camera")
	FHuntOnCameraPerspectiveChangedSignature OnCameraPerspectiveChanged;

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

	/** Toggles between First-Person and Third-Person camera perspective. */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Camera")
	void ToggleCameraPerspective();

	/** Explicitly sets Third-Person (true) or First-Person (false) camera perspective. */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Camera")
	void SetThirdPersonEnabled(bool bInEnabled);

	UFUNCTION(BlueprintPure, Category = "Hunt|Camera")
	bool IsThirdPersonEnabled() const { return bIsThirdPerson; }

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

	UFUNCTION(BlueprintPure, Category = "Hunt|Water")
	EHuntWaterState GetWaterState() const { return CurrentWaterState; }

	UFUNCTION(BlueprintPure, Category = "Hunt|Water")
	float GetWaterImmersionDepth() const { return CurrentWaterDepth; }

	UFUNCTION(BlueprintPure, Category = "Hunt|Water")
	FVector GetWaterFlowVelocity() const { return CurrentWaterFlowVelocity; }

	UFUNCTION(BlueprintPure, Category = "Hunt|Water")
	bool IsCameraUnderwater() const { return bIsCameraUnderwater; }

	UCameraComponent* GetViewCameraComponent() const { return ViewCameraComponent; }

	UCameraComponent* GetThirdPersonCameraComponent() const { return ThirdPersonCameraComponent; }

	UCameraComponent* GetActiveCameraComponent() const;

	USpringArmComponent* GetThirdPersonSpringArm() const { return ThirdPersonSpringArm; }

	UHuntWinchesterComponent* GetWinchester() const { return Winchester; }

	USkeletalMeshComponent* GetFirstPersonMesh() const { return FirstPersonMesh; }

	UHuntStaminaComponent* GetStaminaComponent() const { return StaminaComponent; }

	UHuntInteractionComponent* GetInteractionComponent() const { return InteractionComponent; }

	UFUNCTION(BlueprintPure, Category = "Hunt|Locomotion")
	UHuntFootPlacementComponent* GetFootPlacementComponent() const { return FootPlacementComponent; }

	UFUNCTION(BlueprintPure, Category = "Hunt|Climb")
	UHuntClimbComponent* GetClimbComponent() const { return ClimbComponent; }

	UFUNCTION(BlueprintPure, Category = "Hunt|Climb")
	UMotionWarpingComponent* GetMotionWarpingComponent() const { return MotionWarpingComponent; }

	UFUNCTION(BlueprintPure, Category = "Hunt|Climb")
	bool IsClimbing() const;

	/** Returns true when animation and character rotation should face the camera (1P or 3P aiming/firing). */
	UFUNCTION(BlueprintPure, Category = "Hunt|Animation")
	bool WantsToStrafeForAnimation() const;

	/** Returns true when aim-offset / turn-in-place aiming posture is desired. */
	UFUNCTION(BlueprintPure, Category = "Hunt|Animation")
	bool WantsToAimForAnimation() const;

	/** Returns true when the character wants walk-pace locomotion (not running or sprinting). */
	UFUNCTION(BlueprintPure, Category = "Hunt|Animation")
	bool WantsToWalkForAnimation() const;

	/** Returns true when full top-end sprint gait is requested and active. */
	UFUNCTION(BlueprintPure, Category = "Hunt|Animation")
	bool WantsToSprintForAnimation() const;

	/** Returns GASP E_Gait enum index: 0 = Walk, 1 = Run, 2 = Sprint. */
	UFUNCTION(BlueprintPure, Category = "Hunt|Animation")
	int32 GetAnimationGaitIndex() const;

	/** Returns yaw-only facing intent for GASP Motion Matching (camera yaw in Strafe, movement yaw in OrientToMovement). */
	UFUNCTION(BlueprintPure, Category = "Hunt|Animation")
	FRotator GetAnimationOrientationIntent() const;

	bool IsJumpHeld() const { return bIsJumpHeld; }

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type InEndPlayReason) override;

	UFUNCTION()
	void HandleCapsuleHit(UPrimitiveComponent* InHitComponent, AActor* InOtherActor, UPrimitiveComponent* InOtherComp, FVector InNormalImpulse, const FHitResult& InHit);

	void ApplyMovementDefaultsImmediate();
	bool IsMovingForRotationMode() const;
	void UpdateRotationMode();
	void UpdateWaterInteraction(float InDeltaSeconds);
	void UpdateUnderwaterPostProcess(float InDeltaSeconds);
	void UpdateWaterRippleMPC(float InWorldTimeSeconds);
	void UpdateLocomotionGait(float InDeltaSeconds);
	bool HasForwardSprintIntent() const;
	bool CanSprintNow() const;
	float ComputeDirectionalSpeedMultiplier() const;
	float ComputePivotInertiaFactor() const;
	const FHuntGaitMovementProfile& GetTargetGaitProfile() const;
	void UpdateFirstPersonCamera(float InDeltaSeconds);
	void UpdateThirdPersonCamera(float InDeltaSeconds);
	void ApplyCameraPerspective();
	void UpdateCameraInertia(float InDeltaSeconds);

	/** Owner-only First-Person mesh copying pose from the full-body mesh for natural arms and visible legs. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Hunt|Character")
	TObjectPtr<USkeletalMeshComponent> FirstPersonMesh;

	/** First-person eye-level camera attached to the capsule. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Hunt|Camera")
	TObjectPtr<UCameraComponent> ViewCameraComponent;

	/** Spring arm positioning the over-the-shoulder Third-Person camera with collision pullback. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Hunt|Camera")
	TObjectPtr<USpringArmComponent> ThirdPersonSpringArm;

	/** Third-person camera attached to ThirdPersonSpringArm. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Hunt|Camera")
	TObjectPtr<UCameraComponent> ThirdPersonCameraComponent;

	/** Manages sprint/jump stamina consumption, regeneration delays, and exhaustion hysteresis. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Hunt|Stamina")
	TObjectPtr<UHuntStaminaComponent> StaminaComponent;

	/** Scans for nearby IHuntInteractable actors and executes player interaction intents. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Hunt|Interaction")
	TObjectPtr<UHuntInteractionComponent> InteractionComponent;

	/** Multi-probe procedural foot placement and small-rock ankle roll solver. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Hunt|Locomotion")
	TObjectPtr<UHuntFootPlacementComponent> FootPlacementComponent;

	/** Warps root-motion traversal montages cleanly onto detected obstacle ledges. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Hunt|Climb")
	TObjectPtr<UMotionWarpingComponent> MotionWarpingComponent;

	/** Detects climbable ledges/obstacles and plays warped GASP mantle/climb montages. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Hunt|Climb")
	TObjectPtr<UHuntClimbComponent> ClimbComponent;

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
	float CrouchedWalkSpeed = 180.0f;

	/** Speed multiplier when moving purely sideways (strafing). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Movement", meta = (ClampMin = "0.1", ClampMax = "1.0"))
	float StrafeSpeedMultiplier = 0.90f;

	/** Speed multiplier when moving purely backward. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Movement", meta = (ClampMin = "0.1", ClampMax = "1.0"))
	float BackwardSpeedMultiplier = 0.75f;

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
	float PivotFrictionScale = 0.78f;

	/** Multiplier applied to acceleration during sharp direction reversals. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Movement|Inertia", meta = (ClampMin = "0.1", ClampMax = "1.0", EditCondition = "bEnableMovementInertia"))
	float PivotAccelerationScale = 0.82f;

	/** Minimum horizontal speed (cm/s) before pivot counter-momentum takes effect. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Movement|Inertia", meta = (ClampMin = "0.0", EditCondition = "bEnableMovementInertia", Units = "cm/s"))
	float PivotInertiaMinSpeed = 80.0f;

	/** Forward camera X offset relative to capsule center while standing (cm). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Camera", meta = (Units = "cm"))
	float CameraForwardOffset = 15.0f;

	/** Forward camera X offset relative to capsule center while crouched (cm) to stay clear of the leaning torso. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Camera", meta = (Units = "cm"))
	float CrouchedCameraForwardOffset = 18.0f;

	/** Target camera Z offset relative to capsule center while standing (cm, eye level on SK_Survival_Character). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Camera", meta = (Units = "cm"))
	float StandingCameraHeightOffset = 71.0f;

	/** Target camera Z offset relative to capsule center while crouched (cm, eye level inside 58 cm half-height capsule). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Camera", meta = (Units = "cm"))
	float CrouchedCameraHeightOffset = 54.0f;

	/** Smoothing speed for eye-height transitions between standing and crouching. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Camera", meta = (ClampMin = "0.1"))
	float CameraHeightInterpSpeed = 10.0f;

	/** Default camera field of view in degrees. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Camera", meta = (ClampMin = "50.0", ClampMax = "120.0"))
	float DefaultFOV = 90.0f;

	/** Camera field of view while crouched (subtle stealth zoom-in). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Camera", meta = (ClampMin = "50.0", ClampMax = "120.0"))
	float CrouchedFOV = 85.0f;

	/** Camera field of view while actively sprinting. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Camera", meta = (ClampMin = "50.0", ClampMax = "130.0"))
	float SprintFOV = 96.0f;

	/** Interpolation speed for FOV transitions. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Camera", meta = (ClampMin = "0.1"))
	float FOVInterpSpeed = 8.0f;

	/** When true, starts gameplay in Third-Person view instead of First-Person. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Camera|ThirdPerson")
	bool bStartInThirdPerson = false;

	/** Default Third-Person spring arm distance (cm). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Camera|ThirdPerson", meta = (ClampMin = "80.0", Units = "cm"))
	float ThirdPersonArmLength = 260.0f;

	/** Third-Person spring arm distance while actively sprinting (cm). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Camera|ThirdPerson", meta = (ClampMin = "80.0", Units = "cm"))
	float ThirdPersonSprintArmLength = 295.0f;

	/** Third-Person spring arm distance while crouched (cm, slight zoom-in). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Camera|ThirdPerson", meta = (ClampMin = "80.0", Units = "cm"))
	float ThirdPersonCrouchedArmLength = 215.0f;

	/** Over-the-shoulder socket offset for the Third-Person camera (cm). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Camera|ThirdPerson", meta = (Units = "cm"))
	FVector ThirdPersonSocketOffset = FVector(0.0f, 48.0f, 12.0f);

	/** Over-the-shoulder socket offset while crouched (cm). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Camera|ThirdPerson", meta = (Units = "cm"))
	FVector ThirdPersonCrouchedSocketOffset = FVector(0.0f, 44.0f, 8.0f);

	/** Spring arm pivot Z offset relative to capsule center while standing (cm). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Camera|ThirdPerson", meta = (Units = "cm"))
	float ThirdPersonStandingHeightOffset = 68.0f;

	/** Spring arm pivot Z offset relative to capsule center while crouched (cm). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Camera|ThirdPerson", meta = (Units = "cm"))
	float ThirdPersonCrouchedHeightOffset = 42.0f;

	/** Default Third-Person camera field of view in degrees. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Camera|ThirdPerson", meta = (ClampMin = "50.0", ClampMax = "120.0"))
	float ThirdPersonFOV = 85.0f;

	/** Third-Person camera field of view while crouched (subtle stealth zoom-in). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Camera|ThirdPerson", meta = (ClampMin = "50.0", ClampMax = "120.0"))
	float ThirdPersonCrouchedFOV = 80.0f;

	/** Third-Person camera field of view while actively sprinting. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Camera|ThirdPerson", meta = (ClampMin = "50.0", ClampMax = "130.0"))
	float ThirdPersonSprintFOV = 91.0f;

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

	/** Water depth at which wading ankle drag begins (cm). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Water", meta = (ClampMin = "0.0", Units = "cm"))
	float AnkleWaterDepth = 10.0f;

	/** Water depth at which waist-deep heavy resistance begins (cm). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Water", meta = (ClampMin = "5.0", Units = "cm"))
	float WaistWaterDepth = 45.0f;

	/** Water depth at which character transitions into swimming mode (cm). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Water", meta = (ClampMin = "20.0", Units = "cm"))
	float SwimEnterDepth = 115.0f;

	/** Shallower depth required to exit swimming mode (hysteresis prevents flicker, cm). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Water", meta = (ClampMin = "10.0", Units = "cm"))
	float SwimExitDepth = 100.0f;

	/** Max walk speed multiplier in ankle-deep water. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Water", meta = (ClampMin = "0.2", ClampMax = "1.0"))
	float AnkleMaxSpeedMultiplier = 0.84f;

	/** Max walk speed multiplier in waist-deep water. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Water", meta = (ClampMin = "0.15", ClampMax = "1.0"))
	float WaistMaxSpeedMultiplier = 0.48f;

	/** Maximum water depth where sprinting is still permitted (cm). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Water", meta = (ClampMin = "0.0", Units = "cm"))
	float MaxSprintWaterDepth = 25.0f;

	/** Normal horizontal swim speed (cm/s). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Water", meta = (ClampMin = "50.0", Units = "cm/s"))
	float SwimSpeed = 210.0f;

	/** Fast/sprint swim speed (cm/s). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Water", meta = (ClampMin = "50.0", Units = "cm/s"))
	float FastSwimSpeed = 275.0f;

	/** Braking deceleration while swimming (cm/s^2). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Water", meta = (ClampMin = "50.0"))
	float SwimBrakingDeceleration = 340.0f;

	/** Vertical spring stiffness keeping the swimming player buoyant near the surface. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Water", meta = (ClampMin = "1.0"))
	float SwimSurfaceSpringStiffness = 18.0f;

	/** Vertical velocity damping for swimming buoyancy stability. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Water", meta = (ClampMin = "0.1"))
	float SwimSurfaceDamping = 6.5f;

	/** Target feet immersion depth while swimming so eyes stay comfortably above waves (cm). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Water", meta = (ClampMin = "60.0", Units = "cm"))
	float SwimTargetImmersionDepth = 132.0f;

	/** Fraction of river current applied to the player in ankle-deep water. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Water", meta = (ClampMin = "0.0", ClampMax = "1.5"))
	float CurrentAnkleFactor = 0.15f;

	/** Fraction of river current applied to the player in waist-deep water. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Water", meta = (ClampMin = "0.0", ClampMax = "1.5"))
	float CurrentWaistFactor = 0.55f;

	/** Fraction of river current applied to the player while swimming. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Water", meta = (ClampMin = "0.0", ClampMax = "1.5"))
	float CurrentSwimFactor = 0.92f;

	/** Coupling speed blending player velocity with river current push. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Water", meta = (ClampMin = "0.1"))
	float CurrentVelocityCoupling = 4.5f;

	/** Extra stamina drain per second while moving through waist-deep water. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Water", meta = (ClampMin = "0.0"))
	float WaistWadeStaminaDrain = 6.0f;

	/** Extra stamina drain per second while swimming calmly. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Water", meta = (ClampMin = "0.0"))
	float SwimStaminaDrain = 10.0f;

	/** Extra stamina drain per second while fast-swimming. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Water", meta = (ClampMin = "0.0"))
	float FastSwimStaminaDrain = 18.0f;

	/** Cooldown between splash events while wading/swimming (seconds). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Water", meta = (ClampMin = "0.05", Units = "s"))
	float WaterSplashCooldown = 0.42f;

	/** Material Parameter Collection driven every frame with player water ripple coordinates. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Hunt|Water")
	TObjectPtr<UMaterialParameterCollection> WaterRippleMPC;

private:
	UPROPERTY(VisibleAnywhere, Category="Hunt|Weapon")
	TObjectPtr<UHuntWinchesterComponent> Winchester;

	bool bIsQuietWalkActive = false;
	bool bIsSprintRequested = false;
	bool bIsJumpHeld = false;
	bool bIsCameraUnderwater = false;
	double LastCollisionImpactTime = -10.0;
	double LastWaterSplashTime = -10.0;
	EHuntGait LastBroadcastGait = EHuntGait::Idle;
	EHuntWaterState CurrentWaterState = EHuntWaterState::Dry;
	float CurrentWaterDepth = 0.0f;
	float CurrentWaterSurfaceZ = 0.0f;
	FVector CurrentWaterFlowVelocity = FVector::ZeroVector;
	FVector PreviousHorizontalVelocity = FVector::ZeroVector;
	FVector SmoothedLocalAcceleration = FVector::ZeroVector;
	float CurrentPivotInertiaFactor = 0.0f;
	float CurrentCameraBaseZ = 71.0f;
	float CurrentCameraForwardX = 15.0f;
	float CurrentBobPhase = 0.0f;
	float CurrentBobOffsetZ = 0.0f;
	float CurrentBobAmplitude = 1.6f;
	float CurrentBobFrequency = 7.5f;
	float CurrentTargetSpeed = 320.0f;
	float CurrentCameraInertiaRoll = 0.0f;
	float CurrentCameraInertiaPitch = 0.0f;
	float UnderwaterPostProcessWeight = 0.0f;
	TWeakObjectPtr<UMaterialParameterCollectionInstance> CachedWaterRippleMPCInst;
	bool bWaterRippleMPCActive = true;
	bool bIsThirdPerson = false;
	bool bIsTurningInPlace3P = false;
	float CurrentThirdPersonBaseZ = 68.0f;
};
