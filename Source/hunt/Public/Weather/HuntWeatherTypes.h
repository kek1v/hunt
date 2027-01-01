// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "HuntWeatherTypes.generated.h"

/**
 * High-level weather conditions calibrated for Northern Rockies / Montana hunting reserves.
 */
UENUM(BlueprintType)
enum class EHuntWeatherType : uint8
{
	Clear UMETA(DisplayName = "Clear"),
	PartlyCloudy UMETA(DisplayName = "Partly Cloudy"),
	Overcast UMETA(DisplayName = "Overcast"),
	Fog UMETA(DisplayName = "Fog"),
	LightRain UMETA(DisplayName = "Light Rain"),
	HeavyRain UMETA(DisplayName = "Heavy Rain"),
	Thunderstorm UMETA(DisplayName = "Thunderstorm"),
	Snow UMETA(DisplayName = "Snow")
};

/**
 * Lighting, cloud, fog, precipitation, and post-process parameters for a single weather state.
 */
USTRUCT(BlueprintType)
struct HUNT_API FHuntWeatherVisualSettings
{
	GENERATED_BODY()

	/** Multiplier applied to the baseline daylight sun intensity. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sun", meta = (ClampMin = "0.0", ClampMax = "2.0"))
	float SunIntensityScale = 1.0f;

	/** Sun color temperature in Kelvin during full daylight (blended warmer near sunrise/sunset). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sun", meta = (ClampMin = "2000.0", ClampMax = "10000.0"))
	float SunTemperatureK = 5900.0f;

	/** Angular diameter (deg) of the sun disk controlling shadow penumbra crispness (larger = softer overcast shadows). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sun", meta = (ClampMin = "0.2", ClampMax = "12.0"))
	float SunSourceAngle = 0.54f;

	/** Soft penumbra angle (deg) around the sun disk for VSM shadow softening. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sun", meta = (ClampMin = "0.0", ClampMax = "12.0"))
	float SunSourceSoftAngle = 0.45f;

	/** Lumen GI bounce multiplier driven by the directional sun light. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sun", meta = (ClampMin = "0.0", ClampMax = "3.0"))
	float SunIndirectLightingIntensity = 1.15f;

	/** Crepuscular light shaft intensity [0..1] when sun breaks through trees (0 in overcast/storm). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sun", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float LightShaftIntensity = 0.45f;

	/** Volumetric fog scattering intensity on the primary directional light. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sun", meta = (ClampMin = "0.0", ClampMax = "4.0"))
	float SunVolumetricScattering = 0.65f;

	/** Strength of volumetric cloud shadows cast onto terrain and atmosphere. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sun", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float SunCloudShadowStrength = 0.70f;

	/** Multiplier applied to the baseline sky light intensity. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sky", meta = (ClampMin = "0.0", ClampMax = "3.0"))
	float SkyLightIntensityScale = 1.0f;

	/** Tint color applied to the sky light. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sky")
	FLinearColor SkyLightColorTint = FLinearColor(1.0f, 1.0f, 1.0f, 1.0f);

	/** Volumetric fog scattering intensity on the sky light. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sky", meta = (ClampMin = "0.0", ClampMax = "4.0"))
	float SkyLightVolumetricScattering = 1.0f;

	/** Sky light indirect GI bounce multiplier (lifts dense conifer shadow readability). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sky", meta = (ClampMin = "0.2", ClampMax = "3.0"))
	float SkyLightIndirectIntensity = 1.15f;

	/** Subtle lower-hemisphere ground bounce color replacing crushed pure-black undersides. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sky")
	FLinearColor LowerHemisphereBounceColor = FLinearColor(0.058f, 0.065f, 0.050f, 1.0f);

	/** Volumetric cloud ambient occlusion strength applied onto the sky light [0..1]. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sky", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float CloudAmbientOcclusionStrength = 0.35f;

	/** Aerial perspective view-distance multiplier enhancing distant mountain ridge depth. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sky", meta = (ClampMin = "0.5", ClampMax = "3.0"))
	float AerialPerspectiveScale = 1.15f;

	/** Sky atmosphere Rayleigh scattering scale (blue sky clarity). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sky", meta = (ClampMin = "0.0", ClampMax = "2.0"))
	float RayleighScatteringScale = 0.0331f;

	/** Sky atmosphere Mie scattering scale (haze and moisture glow). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sky", meta = (ClampMin = "0.0", ClampMax = "0.1"))
	float MieScatteringScale = 0.003996f;

	/** Sky atmosphere Mie anisotropy (0 = diffuse overcast, 0.8+ = crisp sun halo). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sky", meta = (ClampMin = "0.0", ClampMax = "0.95"))
	float MieAnisotropy = 0.78f;

	/** Sky atmosphere ozone absorption scale enriching blue-hour twilight and deep mountain zenith. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sky", meta = (ClampMin = "0.0", ClampMax = "0.02"))
	float OtherAbsorptionScale = 0.0022f;

	/** Global volumetric cloud coverage [0..1]. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Clouds", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float CloudCoverage = 0.25f;

	/** Volumetric cloud optical density parameter (MI_MontanaOvercastCloud: Cloud_GlobalDensity). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Clouds", meta = (ClampMin = "0.001", ClampMax = "0.06"))
	float CloudDensity = 0.0115f;

	/** Blend toward dark storm cloud material profile [0..1]. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Clouds", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float StormCloudFactor = 0.0f;

	/** Primary cloud scattering albedo tint. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Clouds")
	FLinearColor CloudAlbedoColor = FLinearColor(0.88f, 0.90f, 0.94f, 0.36f);

	/** Four-channel cloud morphology weights (Layout_CloudType: stratus, stratocumulus, cumulus, high wisps). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Clouds")
	FLinearColor CloudTypeWeights = FLinearColor(0.35f, 0.55f, 1.45f, 0.40f);

	/** Volumetric cloud phase function controls (Phase_Controls: forward G1, back G2, blend, scale). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Clouds")
	FLinearColor CloudPhaseControls = FLinearColor(0.72f, -0.22f, 0.50f, 1.0f);

	/** Volumetric cloud multi-scattering approximation (Multiscatter_Controls: contribution, occlusion, eccentricity, scale). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Clouds")
	FLinearColor CloudMultiscatterControls = FLinearColor(0.75f, 0.45f, 0.52f, 1.0f);

	/** Volumetric cloud edge erosion noise octaves (Noise_Strength: macro, detail, micro, power). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Clouds")
	FLinearColor CloudNoiseStrength = FLinearColor(0.86f, 0.38f, 0.15f, 2.30f);

	/** Altitude (km) where the volumetric cloud layer begins. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Clouds", meta = (ClampMin = "0.3", ClampMax = "12.0"))
	float CloudBottomAltitudeKm = 2.2f;

	/** Vertical thickness (km) of the volumetric cloud layer. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Clouds", meta = (ClampMin = "0.5", ClampMax = "15.0"))
	float CloudLayerHeightKm = 5.0f;

	/** Global exponential height fog density. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Fog", meta = (ClampMin = "0.0", ClampMax = "0.1"))
	float FogDensity = 0.002f;

	/** Secondary low-lying valley/river fog layer density. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Fog", meta = (ClampMin = "0.0", ClampMax = "0.1"))
	float SecondFogDensity = 0.001f;

	/** Height falloff exponent for global exponential height fog. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Fog", meta = (ClampMin = "0.001", ClampMax = "1.0"))
	float FogHeightFalloff = 0.018f;

	/** Maximum opacity of distance fog [0..1]. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Fog", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float FogMaxOpacity = 0.72f;

	/** Distance from camera (cm) where exponential height fog starts. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Fog", meta = (ClampMin = "0.0", ClampMax = "20000.0", Units = "cm"))
	float FogStartDistance = 2000.0f;

	/** Volumetric fog extinction scale. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Fog", meta = (ClampMin = "0.1", ClampMax = "6.0"))
	float VolumetricFogExtinctionScale = 1.0f;

	/** Volumetric fog scattering anisotropy [-0.9..0.9]. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Fog", meta = (ClampMin = "-0.9", ClampMax = "0.9"))
	float VolumetricFogScatteringDistribution = 0.2f;

	/** Volumetric fog view distance (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Fog", meta = (ClampMin = "2000.0", ClampMax = "25000.0", Units = "cm"))
	float VolumetricFogDistance = 15000.0f;

	/** Albedo color used for volumetric fog and MPC_MontanaFog. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Fog")
	FLinearColor FogAlbedoColor = FLinearColor(0.76f, 0.80f, 0.86f, 1.0f);

	/** Multiplier for local/valley fog zones written to MPC_MontanaFog. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Fog", meta = (ClampMin = "0.0", ClampMax = "2.5"))
	float LocalFogIntensityScale = 0.35f;

	/** Ground mist density scalar written to MPC_MontanaFog.GroundFogDensity. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Fog", meta = (ClampMin = "0.0", ClampMax = "0.05"))
	float GroundFogDensity = 0.004f;

	/** Target rain intensity [0..1]. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Precipitation", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float RainIntensity = 0.0f;

	/** Target snow intensity [0..1]. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Precipitation", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float SnowIntensity = 0.0f;

	/** Average lightning strikes per real minute during this weather state (0 disables lightning). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Precipitation", meta = (ClampMin = "0.0", ClampMax = "30.0"))
	float LightningFrequencyPerMin = 0.0f;

	/** Minimum cooldown in real seconds between consecutive lightning strikes. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Precipitation", meta = (ClampMin = "1.0", ClampMax = "120.0"))
	float LightningMinIntervalSec = 8.0f;

	/** Equilibrium surface wetness [0..1] when this weather persists. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Surface", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float TargetWetness = 0.0f;

	/** Equilibrium snow ground cover [0..1] when this weather persists below freezing. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Surface", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float TargetSnowAccumulation = 0.0f;

	/** Subtle post-process exposure compensation bias offset in EV. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PostProcess", meta = (ClampMin = "-2.0", ClampMax = "2.0"))
	float ExposureBiasOffset = 0.0f;

	/** Post-process global color saturation multiplier. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PostProcess", meta = (ClampMin = "0.5", ClampMax = "1.3"))
	float SaturationScale = 1.0f;

	/** Post-process global color contrast multiplier. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PostProcess", meta = (ClampMin = "0.8", ClampMax = "1.2"))
	float ContrastScale = 1.0f;

	/** Post-process white balance temperature in Kelvin. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PostProcess", meta = (ClampMin = "4500.0", ClampMax = "8500.0"))
	float WhiteTempK = 6500.0f;

	/** Subtle natural bloom intensity for sunlit haze, water glint, and horizon glow. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PostProcess", meta = (ClampMin = "0.0", ClampMax = "1.5"))
	float BloomIntensity = 0.35f;

	/** Local exposure highlight compression scale (lower preserves bright cloud and sky detail). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PostProcess", meta = (ClampMin = "0.4", ClampMax = "1.0"))
	float LocalExposureHighlightContrast = 0.78f;

	/** Local exposure shadow compression scale (lower lifts dense conifer forest shadow readability). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PostProcess", meta = (ClampMin = "0.4", ClampMax = "1.0"))
	float LocalExposureShadowContrast = 0.72f;

	static FHuntWeatherVisualSettings Lerp(const FHuntWeatherVisualSettings& InA, const FHuntWeatherVisualSettings& InB, float InAlpha);
};

/**
 * Wind parameters in SI units (m/s) for ballistics, foliage animation, audio, and wildlife scent cones.
 */
USTRUCT(BlueprintType)
struct HUNT_API FHuntWeatherWindSettings
{
	GENERATED_BODY()

	/** Sustained wind speed in meters per second. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wind", meta = (ClampMin = "0.0", ClampMax = "40.0", Units = "m/s"))
	float BaseSpeedMps = 2.5f;

	/** Peak gust speed added on top of BaseSpeedMps in meters per second. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wind", meta = (ClampMin = "0.0", ClampMax = "30.0", Units = "m/s"))
	float GustSpeedAddMps = 1.5f;

	/** Dominant gust modulation frequency in Hz. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wind", meta = (ClampMin = "0.01", ClampMax = "1.0"))
	float GustFrequencyHz = 0.08f;

	/** Maximum temporary direction wander around prevailing bearing (degrees). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wind", meta = (ClampMin = "0.0", ClampMax = "90.0"))
	float DirectionVarianceDeg = 12.0f;

	/** Normalized atmospheric turbulence [0..1] affecting gusts, scent cone spread, and foliage flutter. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wind", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float Turbulence = 0.25f;

	static FHuntWeatherWindSettings Lerp(const FHuntWeatherWindSettings& InA, const FHuntWeatherWindSettings& InB, float InAlpha);
};

/**
 * Physical atmospheric and hunting-gameplay parameters for a weather state.
 */
USTRUCT(BlueprintType)
struct HUNT_API FHuntWeatherAtmosphereSettings
{
	GENERATED_BODY()

	/** Temperature offset (deg C) added to the diurnal base curve. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Atmosphere", meta = (ClampMin = "-30.0", ClampMax = "20.0"))
	float TemperatureOffsetC = 0.0f;

	/** Relative air humidity [0..1]. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Atmosphere", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float Humidity = 0.45f;

	/** Barometric sea-level pressure in hPa (lower values indicate storm fronts). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Atmosphere", meta = (ClampMin = "940.0", ClampMax = "1050.0"))
	float BarometricPressureHPa = 1016.0f;

	/** Authoritative daytime sighting distance in meters for wildlife AI vision and telemetry. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Gameplay", meta = (ClampMin = "25.0", ClampMax = "5000.0"))
	float VisibilityDistanceMeters = 2000.0f;

	/** Baseline ambient environmental noise [0..1] masking footsteps and calls for wildlife AI hearing. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Gameplay", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float AmbientNoiseLevel = 0.12f;

	/** Multiplier on scent cone dispersion/dilution (rain washes scent, calm humid air holds it tighter). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Gameplay", meta = (ClampMin = "0.1", ClampMax = "4.0"))
	float ScentDispersionScale = 1.0f;

	/** Rate (1/hour) at which precipitation degrades animal tracks in open terrain. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Gameplay", meta = (ClampMin = "0.0", ClampMax = "20.0"))
	float TrackWashoutRatePerHour = 0.05f;

	/** Multiplier on footstep loudness (wet ground/snow dampens crunch, dry clear weather amplifies it). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Gameplay", meta = (ClampMin = "0.2", ClampMax = "1.5"))
	float FootstepNoiseScale = 1.0f;

	static FHuntWeatherAtmosphereSettings Lerp(const FHuntWeatherAtmosphereSettings& InA, const FHuntWeatherAtmosphereSettings& InB, float InAlpha);
};

/**
 * Weighted Markov-chain transition from one weather preset to another.
 */
USTRUCT(BlueprintType)
struct HUNT_API FHuntWeatherTransitionRule
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Transition")
	EHuntWeatherType TargetWeather = EHuntWeatherType::PartlyCloudy;

	/** Relative probability weight among outgoing transitions from the source state. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Transition", meta = (ClampMin = "0.0", ClampMax = "100.0"))
	float Weight = 1.0f;

	/** Real-time duration in seconds over which parameters smoothly blend into TargetWeather. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Transition", meta = (ClampMin = "1.0", ClampMax = "600.0"))
	float TransitionDurationSeconds = 90.0f;
};

/**
 * Complete preset definition for one weather state inside a UHuntWeatherProfile.
 */
USTRUCT(BlueprintType)
struct HUNT_API FHuntWeatherPresetEntry
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Preset")
	EHuntWeatherType WeatherType = EHuntWeatherType::Clear;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Preset")
	FText DisplayName;

	/** Minimum real-time duration (seconds) this weather holds before selecting a new transition. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Duration", meta = (ClampMin = "10.0", ClampMax = "7200.0"))
	float MinDurationRealSeconds = 240.0f;

	/** Maximum real-time duration (seconds) this weather holds before selecting a new transition. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Duration", meta = (ClampMin = "10.0", ClampMax = "7200.0"))
	float MaxDurationRealSeconds = 540.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Visual")
	FHuntWeatherVisualSettings Visual;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wind")
	FHuntWeatherWindSettings Wind;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Atmosphere")
	FHuntWeatherAtmosphereSettings Atmosphere;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Transitions")
	TArray<FHuntWeatherTransitionRule> Transitions;
};

/**
 * Immutable runtime snapshot of global weather, time of day, wind, and hunting gameplay modifiers.
 * Single source of truth consumed by rendering, ballistics, wildlife sensory systems, tracks, and UI.
 */
USTRUCT(BlueprintType)
struct HUNT_API FHuntWeatherSnapshot
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Weather")
	EHuntWeatherType CurrentWeather = EHuntWeatherType::PartlyCloudy;

	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Weather")
	EHuntWeatherType TargetWeather = EHuntWeatherType::PartlyCloudy;

	/** Smoothed blend alpha [0..1] from CurrentWeather toward TargetWeather. */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Weather")
	float TransitionAlpha = 0.0f;

	/** Current in-game clock in hours [0..24). */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Weather|Time")
	float TimeOfDayHours = 9.5f;

	/** Elapsed in-game day counter starting at 1. */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Weather|Time")
	int32 DayNumber = 1;

	/** Solar elevation angle above the horizon in degrees (negative below horizon). */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Weather|Time")
	float SunElevationDeg = 31.0f;

	/** Solar compass azimuth in degrees (0 = North/+Y or configured world North, clockwise). */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Weather|Time")
	float SunAzimuthDeg = 128.0f;

	/** Lunar elevation angle above the horizon in degrees (negative below horizon). */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Weather|Time")
	float MoonElevationDeg = -31.0f;

	/** Lunar compass azimuth in degrees [0..360) clockwise from World North. */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Weather|Time")
	float MoonAzimuthDeg = 308.0f;

	/** True when the sun is below civil twilight (-6 deg elevation). */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Weather|Time")
	bool bIsNight = false;

	/** Unit horizontal world vector pointing in the direction the wind blows toward. */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Weather|Wind")
	FVector WindDirection = FVector(0.86f, 0.51f, 0.0f);

	/** Wind bearing in degrees [0..360) clockwise from World North (+X = East, -Y = North on Big Hole UTM). */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Weather|Wind")
	float WindAzimuthDeg = 120.0f;

	/** Instantaneous global wind speed (including gusts) in meters per second. */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Weather|Wind")
	float WindSpeedMps = 2.5f;

	/** Instantaneous 3D wind velocity vector in meters per second. */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Weather|Wind")
	FVector WindVelocityMps = FVector(2.15f, 1.275f, 0.0f);

	/** Instantaneous 3D wind velocity vector in centimeters per second (UE world units). */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Weather|Wind")
	FVector WindVelocityCmPerSec = FVector(215.0f, 127.5f, 0.0f);

	/** Normalized instantaneous gust factor [0..1]. */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Weather|Wind")
	float GustFactor = 0.0f;

	/** Normalized atmospheric wind turbulence [0..1]. */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Weather|Wind")
	float WindTurbulence = 0.25f;

	/** Datum air temperature in degrees Celsius. */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Weather|Atmosphere")
	float TemperatureC = 11.0f;

	/** Relative humidity [0..1]. */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Weather|Atmosphere")
	float Humidity = 0.55f;

	/** Barometric pressure in hPa. */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Weather|Atmosphere")
	float BarometricPressureHPa = 1014.0f;

	/** Authoritative visibility distance in meters (accounting for fog, precipitation, and darkness). */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Weather|Atmosphere")
	float VisibilityMeters = 1200.0f;

	/** Current rain intensity [0..1]. */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Weather|Precipitation")
	float RainIntensity = 0.0f;

	/** Current snow intensity [0..1]. */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Weather|Precipitation")
	float SnowIntensity = 0.0f;

	/** Combined precipitation intensity [0..1]. */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Weather|Precipitation")
	float PrecipitationIntensity = 0.0f;

	/** Accumulated ground and foliage surface wetness [0..1]. */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Weather|Surface")
	float SurfaceWetness = 0.0f;

	/** Accumulated ground snow cover [0..1]. */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Weather|Surface")
	float SnowAccumulation = 0.0f;

	/** Current volumetric cloud coverage [0..1]. */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Weather|Visual")
	float CloudCoverage = 0.35f;

	/** Current exponential height fog density. */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Weather|Visual")
	float FogDensity = 0.004f;

	/** Instantaneous lightning flash brightness [0..1]. */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Weather|Visual")
	float LightningFlashAlpha = 0.0f;

	/** Global ambient environmental noise masking [0..1] for wildlife hearing. */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Weather|Gameplay")
	float AmbientNoiseLevel = 0.15f;

	/** Scent dispersion multiplier for wildlife olfaction systems. */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Weather|Gameplay")
	float ScentDispersionScale = 1.0f;

	/** Rate (1/s) at which precipitation erodes animal tracks in open terrain. */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Weather|Gameplay")
	float TrackWashoutRatePerSec = 0.0f;

	/** Footstep noise multiplier caused by wet ground or snow cover. */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Weather|Gameplay")
	float FootstepNoiseScale = 1.0f;
};

/**
 * Location-aware weather query incorporating terrain altitude lapse rate, spatial gust waves,
 * and overhead canopy/structure shelter.
 */
USTRUCT(BlueprintType)
struct HUNT_API FHuntLocalWeatherQueryResult
{
	GENERATED_BODY()

	/** Altitude-adjusted air temperature in degrees Celsius at the queried location. */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Weather")
	float TemperatureC = 11.0f;

	/** Local 3D wind velocity in m/s (with elevation shear, spatial gusts, and shelter attenuation). */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Weather")
	FVector LocalWindVelocityMps = FVector::ZeroVector;

	/** Local wind speed in m/s. */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Weather")
	float LocalWindSpeedMps = 0.0f;

	/** Overhead shelter factor [0..1] (0 = open sky, 1 = fully sheltered under roof/rock/dense canopy). */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Weather")
	float ShelterFactor = 0.0f;

	/** True when ShelterFactor exceeds 0.5. */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Weather")
	bool bIsSheltered = false;

	/** Effective rain intensity at this location after shelter attenuation [0..1]. */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Weather")
	float EffectiveRainIntensity = 0.0f;

	/** Effective snow intensity at this location after shelter attenuation [0..1]. */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Weather")
	float EffectiveSnowIntensity = 0.0f;

	/** Effective sighting visibility distance in meters. */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Weather")
	float EffectiveVisibilityMeters = 1200.0f;

	/** Effective environmental ambient noise masking [0..1]. */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Weather")
	float EffectiveAmbientNoiseLevel = 0.15f;

	/** Effective track washout rate (1/s) at this location. */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Weather")
	float EffectiveTrackWashoutRatePerSec = 0.0f;

	/** Effective footstep noise multiplier at this location. */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Weather")
	float EffectiveFootstepNoiseScale = 1.0f;

	/** Downwind scent transport velocity (m/s) including dispersion weighting. */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Weather")
	FVector ScentDriftVelocityMps = FVector::ZeroVector;

	/** Half-angle (degrees) of the downwind scent dispersion cone based on local turbulence. */
	UPROPERTY(BlueprintReadOnly, Category = "Hunt|Weather")
	float ScentConeHalfAngleDeg = 18.0f;
};

/**
 * Versioned serializable weather state for SaveGame compatibility.
 */
USTRUCT(BlueprintType)
struct HUNT_API FHuntWeatherSaveState
{
	GENERATED_BODY()

	static constexpr int32 CurrentSchemaVersion = 1;

	UPROPERTY(SaveGame, EditAnywhere, BlueprintReadWrite, Category = "Hunt|Weather|Save")
	int32 SchemaVersion = CurrentSchemaVersion;

	UPROPERTY(SaveGame, EditAnywhere, BlueprintReadWrite, Category = "Hunt|Weather|Save")
	int32 RandomSeed = 406512;

	UPROPERTY(SaveGame, EditAnywhere, BlueprintReadWrite, Category = "Hunt|Weather|Save")
	float TimeOfDayHours = 9.5f;

	UPROPERTY(SaveGame, EditAnywhere, BlueprintReadWrite, Category = "Hunt|Weather|Save")
	int32 DayNumber = 1;

	UPROPERTY(SaveGame, EditAnywhere, BlueprintReadWrite, Category = "Hunt|Weather|Save")
	EHuntWeatherType CurrentWeather = EHuntWeatherType::PartlyCloudy;

	UPROPERTY(SaveGame, EditAnywhere, BlueprintReadWrite, Category = "Hunt|Weather|Save")
	EHuntWeatherType TargetWeather = EHuntWeatherType::PartlyCloudy;

	UPROPERTY(SaveGame, EditAnywhere, BlueprintReadWrite, Category = "Hunt|Weather|Save")
	float TransitionAlpha = 0.0f;

	UPROPERTY(SaveGame, EditAnywhere, BlueprintReadWrite, Category = "Hunt|Weather|Save")
	float TransitionDurationSeconds = 90.0f;

	UPROPERTY(SaveGame, EditAnywhere, BlueprintReadWrite, Category = "Hunt|Weather|Save")
	float RemainingStateDurationSeconds = 300.0f;

	UPROPERTY(SaveGame, EditAnywhere, BlueprintReadWrite, Category = "Hunt|Weather|Save")
	float PrevailingWindAzimuthDeg = 120.0f;

	UPROPERTY(SaveGame, EditAnywhere, BlueprintReadWrite, Category = "Hunt|Weather|Save")
	float SurfaceWetness = 0.0f;

	UPROPERTY(SaveGame, EditAnywhere, BlueprintReadWrite, Category = "Hunt|Weather|Save")
	float SnowAccumulation = 0.0f;

	UPROPERTY(SaveGame, EditAnywhere, BlueprintReadWrite, Category = "Hunt|Weather|Save")
	bool bDynamicWeatherEnabled = true;

	UPROPERTY(SaveGame, EditAnywhere, BlueprintReadWrite, Category = "Hunt|Weather|Save")
	bool bTimeProgressionEnabled = true;
};

/**
 * Optional manual visual overrides applied on top of the blended weather preset (e.g. from the in-game settings menu).
 */
USTRUCT(BlueprintType)
struct HUNT_API FHuntWeatherVisualOverrides
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hunt|Weather")
	bool bOverrideCloudCoverage = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hunt|Weather", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float CloudCoverage = 0.35f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hunt|Weather")
	bool bOverrideFogDensity = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hunt|Weather", meta = (ClampMin = "0.0005", ClampMax = "0.04"))
	float FogDensity = 0.004f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hunt|Weather")
	bool bOverrideRainIntensity = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hunt|Weather", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float RainIntensity = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hunt|Weather")
	bool bOverrideSnowIntensity = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hunt|Weather", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float SnowIntensity = 0.0f;

	bool HasAnyOverride() const
	{
		return bOverrideCloudCoverage || bOverrideFogDensity || bOverrideRainIntensity || bOverrideSnowIntensity;
	}
};

namespace HuntWeather
{
	HUNT_API const TCHAR* LexToString(EHuntWeatherType InType);
	HUNT_API bool TryParseWeatherType(const FString& InText, EHuntWeatherType& OutType);
	HUNT_API const TCHAR* CompassLabelFromAzimuth(float InAzimuthDeg);
}
