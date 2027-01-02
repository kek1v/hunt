// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "HuntWildlifeTypes.generated.h"

class AActor;

/**
 * Escalation tier for wildlife threat perception and defensive response.
 */
UENUM(BlueprintType)
enum class EHuntAnimalAlertLevel : uint8
{
	Calm UMETA(DisplayName = "Calm"),
	Suspicious UMETA(DisplayName = "Suspicious"),
	Alert UMETA(DisplayName = "Alert"),
	Fleeing UMETA(DisplayName = "Fleeing")
};

/**
 * Fine-grained behavioral activity driving locomotion, posture, animation, and micro-bouts.
 */
UENUM(BlueprintType)
enum class EHuntAnimalActivity : uint8
{
	Idle UMETA(DisplayName = "Idle"),
	Foraging UMETA(DisplayName = "Foraging"),
	BrowsingMove UMETA(DisplayName = "Browsing Move"),
	VigilanceScan UMETA(DisplayName = "Vigilance Scan"),
	Drinking UMETA(DisplayName = "Drinking"),
	Bedding UMETA(DisplayName = "Bedding"),
	Traveling UMETA(DisplayName = "Traveling"),
	Investigating UMETA(DisplayName = "Investigating"),
	AlarmBarking UMETA(DisplayName = "Alarm Barking"),
	Fleeing UMETA(DisplayName = "Fleeing"),
	PauseLookBack UMETA(DisplayName = "Pause Look Back"),
	Evading UMETA(DisplayName = "Evading")
};

/**
 * Target locomotion gait mapped to distinct speeds, accelerations, turn rates, and anim states.
 */
UENUM(BlueprintType)
enum class EHuntAnimalGait : uint8
{
	Stopped UMETA(DisplayName = "Stopped"),
	BrowseWalk UMETA(DisplayName = "Browse Walk"),
	Walk UMETA(DisplayName = "Walk"),
	Trot UMETA(DisplayName = "Trot"),
	BoundFlee UMETA(DisplayName = "Bound Flee")
};

/**
 * Dominant sensory channel that generated or escalated a threat perception.
 */
UENUM(BlueprintType)
enum class EHuntSensoryChannel : uint8
{
	None UMETA(DisplayName = "None"),
	Vision UMETA(DisplayName = "Vision"),
	Hearing UMETA(DisplayName = "Hearing"),
	Smell UMETA(DisplayName = "Smell"),
	SocialAlarm UMETA(DisplayName = "Social Alarm"),
	Impact UMETA(DisplayName = "Impact"),
	WeatherThunder UMETA(DisplayName = "Weather Thunder")
};

/**
 * Discrete world stimulus emitted by players, weapons, weather, or conspecific wildlife.
 */
UENUM(BlueprintType)
enum class EHuntStimulusKind : uint8
{
	Footstep UMETA(DisplayName = "Footstep"),
	BrushRustle UMETA(DisplayName = "Brush Rustle"),
	WaterSplash UMETA(DisplayName = "Water Splash"),
	BoltAction UMETA(DisplayName = "Bolt Action"),
	Gunshot UMETA(DisplayName = "Gunshot"),
	BulletImpact UMETA(DisplayName = "Bullet Impact"),
	BulletNearMiss UMETA(DisplayName = "Bullet Near Miss"),
	AlarmBark UMETA(DisplayName = "Alarm Bark"),
	VisualFlee UMETA(DisplayName = "Visual Flee"),
	Thunder UMETA(DisplayName = "Thunder"),
	PhysicalImpact UMETA(DisplayName = "Physical Impact")
};

/**
 * Transient sensory event published to UHuntWildlifeSubsystem and consumed by wildlife brains.
 */
USTRUCT(BlueprintType)
struct HUNT_API FHuntWildlifeStimulus
{
	GENERATED_BODY()

	/** World-space origin of the stimulus (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hunt|Wildlife|AI")
	FVector WorldLocation = FVector::ZeroVector;

	/** Optional unit direction (e.g., bullet flight direction or fleeing direction). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hunt|Wildlife|AI")
	FVector Direction = FVector::ZeroVector;

	/** Actor that emitted the stimulus (may be null for environmental thunder). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hunt|Wildlife|AI")
	TWeakObjectPtr<AActor> SourceActor;

	/** Classification governing sensory curve, escalation speed, and acoustic masking rules. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hunt|Wildlife|AI")
	EHuntStimulusKind Kind = EHuntStimulusKind::Footstep;

	/** Normalized loudness or salience intensity (typically [0..1], >1 for extreme shocks). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hunt|Wildlife|AI", meta = (ClampMin = "0.0", ClampMax = "2.0"))
	float Intensity = 0.5f;

	/** Maximum effective detection distance in centimeters before weather/terrain attenuation. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hunt|Wildlife|AI", meta = (ClampMin = "50.0", Units = "cm"))
	float MaxRangeCm = 6000.0f;

	/** Simulation timestamp in seconds when the stimulus was emitted. */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Wildlife|AI")
	double TimestampSeconds = 0.0;

	/** Monotonic sequence identifier assigned by UHuntWildlifeSubsystem to avoid dropping same-frame events. */
	uint64 SequenceId = 0;

	/** Optional wildlife social group id of the emitter (INDEX_NONE for player/environment). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hunt|Wildlife|AI")
	int32 SourceGroupId = INDEX_NONE;
};

/**
 * Lingering airborne scent packet left behind by a hunter and transported downwind by weather.
 */
USTRUCT(BlueprintType)
struct HUNT_API FHuntScentTrailNode
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Wildlife|AI")
	FVector WorldLocation = FVector::ZeroVector;

	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Wildlife|AI")
	double TimestampSeconds = 0.0;

	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Wildlife|AI")
	float BaseStrength = 1.0f;

	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Wildlife|AI")
	TWeakObjectPtr<AActor> SourceActor;
};

/**
 * Internal biological needs and stress/wariness drives governing calm polyphasic behavior.
 */
USTRUCT(BlueprintType)
struct HUNT_API FHuntAnimalNeeds
{
	GENERATED_BODY()

	/** Feeding drive [0..1]; satisfied by browsing/foraging bouts. */
	UPROPERTY(SaveGame, EditAnywhere, BlueprintReadWrite, Category = "Hunt|Wildlife|AI", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float Hunger = 0.48f;

	/** Hydration drive [0..1]; rises slowly and draws the deer toward shallow water edges. */
	UPROPERTY(SaveGame, EditAnywhere, BlueprintReadWrite, Category = "Hunt|Wildlife|AI", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float Thirst = 0.25f;

	/** Rumination / bedding drive [0..1]; rises after foraging and peaks midday and deep night. */
	UPROPERTY(SaveGame, EditAnywhere, BlueprintReadWrite, Category = "Hunt|Wildlife|AI", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float Fatigue = 0.22f;

	/** Short-term acute stress [0..1] spiked by flight, gunshots, or close threats. */
	UPROPERTY(SaveGame, EditAnywhere, BlueprintReadWrite, Category = "Hunt|Wildlife|AI", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float Stress = 0.0f;

	/** Slow-decaying post-scare wariness [0..1] increasing scan cadence and cover bias. */
	UPROPERTY(SaveGame, EditAnywhere, BlueprintReadWrite, Category = "Hunt|Wildlife|AI", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float Wariness = 0.0f;
};

/**
 * Deterministic per-individual personality variation so neighboring roe deer do not behave identically.
 */
USTRUCT(BlueprintType)
struct HUNT_API FHuntAnimalTemperament
{
	GENERATED_BODY()

	/** 0 = skittish/flights immediately, 1 = slightly steadier under mild ambiguity. */
	UPROPERTY(SaveGame, EditAnywhere, BlueprintReadWrite, Category = "Hunt|Wildlife|AI", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float Boldness = 0.5f;

	/** Willingness to pause/assess faint unconfirmed visual or auditory cues (never overrides human scent). */
	UPROPERTY(SaveGame, EditAnywhere, BlueprintReadWrite, Category = "Hunt|Wildlife|AI", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float Curiosity = 0.45f;

	/** Higher values increase baseline head-up vigilance scanning frequency. */
	UPROPERTY(SaveGame, EditAnywhere, BlueprintReadWrite, Category = "Hunt|Wildlife|AI", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float VigilanceBias = 0.5f;

	/** Strength of loose spacing attraction toward other members of the same small family group. */
	UPROPERTY(SaveGame, EditAnywhere, BlueprintReadWrite, Category = "Hunt|Wildlife|AI", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float SocialCohesion = 0.6f;

	/** Radius (cm) of the individual's familiar philopatric home range. */
	UPROPERTY(SaveGame, EditAnywhere, BlueprintReadWrite, Category = "Hunt|Wildlife|AI", meta = (ClampMin = "3000.0", Units = "cm"))
	float HomeRangeRadiusCm = 24000.0f;
};

/**
 * Consolidated sensory threat picture maintained by a wildlife AI brain.
 */
USTRUCT(BlueprintType)
struct HUNT_API FHuntPerceivedThreat
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Wildlife|AI")
	FVector LastKnownLocation = FVector::ZeroVector;

	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Wildlife|AI")
	FVector ThreatDirection = FVector::ForwardVector;

	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Wildlife|AI")
	TWeakObjectPtr<AActor> SourceActor;

	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Wildlife|AI")
	EHuntSensoryChannel DominantChannel = EHuntSensoryChannel::None;

	/** Unified threat awareness [0..1] driving Calm -> Suspicious -> Alert -> Fleeing transitions. */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Wildlife|AI")
	float Awareness = 0.0f;

	/** Instantaneous normalized visual detection signal [0..1]. */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Wildlife|AI")
	float VisionSignal = 0.0f;

	/** Instantaneous normalized auditory detection signal [0..1]. */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Wildlife|AI")
	float HearingSignal = 0.0f;

	/** Instantaneous normalized olfactory (scent) detection signal [0..1]. */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Wildlife|AI")
	float ScentSignal = 0.0f;

	/** Instantaneous normalized social alarm signal [0..1]. */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Wildlife|AI")
	float SocialSignal = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Wildlife|AI")
	double LastPerceivedTimeSeconds = -1000.0;

	/** True when the threat has been confirmed by human scent (suppresses curious investigation). */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Wildlife|AI")
	bool bConfirmedByScent = false;

	/** True when the threat involved a gunshot, near miss, or direct physical impact. */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Wildlife|AI")
	bool bConfirmedByShock = false;

	void Reset()
	{
		LastKnownLocation = FVector::ZeroVector;
		ThreatDirection = FVector::ForwardVector;
		SourceActor.Reset();
		DominantChannel = EHuntSensoryChannel::None;
		Awareness = 0.0f;
		VisionSignal = 0.0f;
		HearingSignal = 0.0f;
		ScentSignal = 0.0f;
		SocialSignal = 0.0f;
		LastPerceivedTimeSeconds = -1000.0;
		bConfirmedByScent = false;
		bConfirmedByShock = false;
	}
};

/**
 * Temporary spatial memory of an area where a threat, scent plume, or gunshot occurred.
 */
USTRUCT(BlueprintType)
struct HUNT_API FHuntDangerZoneMemory
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Wildlife|AI")
	FVector WorldLocation = FVector::ZeroVector;

	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Wildlife|AI")
	float RadiusCm = 15000.0f;

	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Wildlife|AI")
	float Severity = 0.5f;

	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Wildlife|AI")
	double ExpireTimeSeconds = 0.0;
};

/**
 * Versioned serializable AI state for SaveGame compatibility.
 */
USTRUCT(BlueprintType)
struct HUNT_API FHuntAnimalAISaveState
{
	GENERATED_BODY()

	static constexpr int32 CurrentSchemaVersion = 1;

	UPROPERTY(SaveGame, EditAnywhere, BlueprintReadWrite, Category = "Hunt|Wildlife|Save")
	int32 SchemaVersion = CurrentSchemaVersion;

	UPROPERTY(SaveGame, EditAnywhere, BlueprintReadWrite, Category = "Hunt|Wildlife|Save")
	int32 RandomSeed = 204811;

	UPROPERTY(SaveGame, EditAnywhere, BlueprintReadWrite, Category = "Hunt|Wildlife|Save")
	int32 GroupId = INDEX_NONE;

	UPROPERTY(SaveGame, EditAnywhere, BlueprintReadWrite, Category = "Hunt|Wildlife|Save")
	FVector HomeAnchorLocation = FVector::ZeroVector;

	UPROPERTY(SaveGame, EditAnywhere, BlueprintReadWrite, Category = "Hunt|Wildlife|Save")
	EHuntAnimalAlertLevel AlertLevel = EHuntAnimalAlertLevel::Calm;

	UPROPERTY(SaveGame, EditAnywhere, BlueprintReadWrite, Category = "Hunt|Wildlife|Save")
	EHuntAnimalActivity Activity = EHuntAnimalActivity::Foraging;

	UPROPERTY(SaveGame, EditAnywhere, BlueprintReadWrite, Category = "Hunt|Wildlife|Save")
	FHuntAnimalNeeds Needs;

	UPROPERTY(SaveGame, EditAnywhere, BlueprintReadWrite, Category = "Hunt|Wildlife|Save")
	FHuntAnimalTemperament Temperament;

	UPROPERTY(SaveGame, EditAnywhere, BlueprintReadWrite, Category = "Hunt|Wildlife|Save")
	FVector LastThreatLocation = FVector::ZeroVector;

	UPROPERTY(SaveGame, EditAnywhere, BlueprintReadWrite, Category = "Hunt|Wildlife|Save")
	float Awareness = 0.0f;

	UPROPERTY(SaveGame, EditAnywhere, BlueprintReadWrite, Category = "Hunt|Wildlife|Save")
	bool bHasThreatMemory = false;
};

namespace HuntWildlife
{
	HUNT_API const TCHAR* LexToString(EHuntAnimalAlertLevel InLevel);
	HUNT_API const TCHAR* LexToString(EHuntAnimalActivity InActivity);
	HUNT_API const TCHAR* LexToString(EHuntAnimalGait InGait);
	HUNT_API const TCHAR* LexToString(EHuntSensoryChannel InChannel);
	HUNT_API const TCHAR* LexToString(EHuntStimulusKind InKind);
}
