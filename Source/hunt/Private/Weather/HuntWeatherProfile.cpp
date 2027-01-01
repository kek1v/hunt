// Copyright Epic Games, Inc. All Rights Reserved.

#include "Weather/HuntWeatherProfile.h"

#include "Materials/MaterialInterface.h"
#include "Materials/MaterialParameterCollection.h"
#include "NiagaraSystem.h"
#include "Sound/SoundBase.h"

#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

namespace HuntWeather
{
	const TCHAR* LexToString(EHuntWeatherType InType)
	{
		switch (InType)
		{
		case EHuntWeatherType::Clear: return TEXT("Clear");
		case EHuntWeatherType::PartlyCloudy: return TEXT("PartlyCloudy");
		case EHuntWeatherType::Overcast: return TEXT("Overcast");
		case EHuntWeatherType::Fog: return TEXT("Fog");
		case EHuntWeatherType::LightRain: return TEXT("LightRain");
		case EHuntWeatherType::HeavyRain: return TEXT("HeavyRain");
		case EHuntWeatherType::Thunderstorm: return TEXT("Thunderstorm");
		case EHuntWeatherType::Snow: return TEXT("Snow");
		default: return TEXT("Unknown");
		}
	}

	bool TryParseWeatherType(const FString& InText, EHuntWeatherType& OutType)
	{
		const FString Trimmed = InText.TrimStartAndEnd();
		if (Trimmed.IsEmpty())
		{
			return false;
		}

		static const TPair<const TCHAR*, EHuntWeatherType> Pairs[] = {
			{ TEXT("Clear"), EHuntWeatherType::Clear },
			{ TEXT("PartlyCloudy"), EHuntWeatherType::PartlyCloudy },
			{ TEXT("Cloudy"), EHuntWeatherType::PartlyCloudy },
			{ TEXT("Overcast"), EHuntWeatherType::Overcast },
			{ TEXT("Fog"), EHuntWeatherType::Fog },
			{ TEXT("Mist"), EHuntWeatherType::Fog },
			{ TEXT("LightRain"), EHuntWeatherType::LightRain },
			{ TEXT("Rain"), EHuntWeatherType::LightRain },
			{ TEXT("Drizzle"), EHuntWeatherType::LightRain },
			{ TEXT("HeavyRain"), EHuntWeatherType::HeavyRain },
			{ TEXT("Downpour"), EHuntWeatherType::HeavyRain },
			{ TEXT("Thunderstorm"), EHuntWeatherType::Thunderstorm },
			{ TEXT("Storm"), EHuntWeatherType::Thunderstorm },
			{ TEXT("Snow"), EHuntWeatherType::Snow },
			{ TEXT("Snowfall"), EHuntWeatherType::Snow }
		};

		for (const auto& Pair : Pairs)
		{
			if (Trimmed.Equals(Pair.Key, ESearchCase::IgnoreCase))
			{
				OutType = Pair.Value;
				return true;
			}
		}

		if (Trimmed.IsNumeric())
		{
			const int32 Index = FCString::Atoi(*Trimmed);
			if (Index >= 0 && Index <= static_cast<int32>(EHuntWeatherType::Snow))
			{
				OutType = static_cast<EHuntWeatherType>(Index);
				return true;
			}
		}

		return false;
	}

	const TCHAR* CompassLabelFromAzimuth(float InAzimuthDeg)
	{
		static const TCHAR* Labels[8] = {
			TEXT("N"), TEXT("NE"), TEXT("E"), TEXT("SE"),
			TEXT("S"), TEXT("SW"), TEXT("W"), TEXT("NW")
		};
		const float Wrapped = FMath::Fmod(FMath::Fmod(InAzimuthDeg, 360.0f) + 360.0f, 360.0f);
		const int32 Sector = FMath::RoundToInt(Wrapped / 45.0f) & 7;
		return Labels[Sector];
	}
}

FHuntWeatherVisualSettings FHuntWeatherVisualSettings::Lerp(
	const FHuntWeatherVisualSettings& InA,
	const FHuntWeatherVisualSettings& InB,
	float InAlpha)
{
	const float A = FMath::Clamp(InAlpha, 0.0f, 1.0f);
	FHuntWeatherVisualSettings Out;
	Out.SunIntensityScale = FMath::Lerp(InA.SunIntensityScale, InB.SunIntensityScale, A);
	Out.SunTemperatureK = FMath::Lerp(InA.SunTemperatureK, InB.SunTemperatureK, A);
	Out.SunSourceAngle = FMath::Lerp(InA.SunSourceAngle, InB.SunSourceAngle, A);
	Out.SunSourceSoftAngle = FMath::Lerp(InA.SunSourceSoftAngle, InB.SunSourceSoftAngle, A);
	Out.SunIndirectLightingIntensity = FMath::Lerp(InA.SunIndirectLightingIntensity, InB.SunIndirectLightingIntensity, A);
	Out.LightShaftIntensity = FMath::Lerp(InA.LightShaftIntensity, InB.LightShaftIntensity, A);
	Out.SunVolumetricScattering = FMath::Lerp(InA.SunVolumetricScattering, InB.SunVolumetricScattering, A);
	Out.SunCloudShadowStrength = FMath::Lerp(InA.SunCloudShadowStrength, InB.SunCloudShadowStrength, A);
	Out.SkyLightIntensityScale = FMath::Lerp(InA.SkyLightIntensityScale, InB.SkyLightIntensityScale, A);
	Out.SkyLightColorTint = FMath::Lerp(InA.SkyLightColorTint, InB.SkyLightColorTint, A);
	Out.SkyLightVolumetricScattering = FMath::Lerp(InA.SkyLightVolumetricScattering, InB.SkyLightVolumetricScattering, A);
	Out.SkyLightIndirectIntensity = FMath::Lerp(InA.SkyLightIndirectIntensity, InB.SkyLightIndirectIntensity, A);
	Out.LowerHemisphereBounceColor = FMath::Lerp(InA.LowerHemisphereBounceColor, InB.LowerHemisphereBounceColor, A);
	Out.CloudAmbientOcclusionStrength = FMath::Lerp(InA.CloudAmbientOcclusionStrength, InB.CloudAmbientOcclusionStrength, A);
	Out.AerialPerspectiveScale = FMath::Lerp(InA.AerialPerspectiveScale, InB.AerialPerspectiveScale, A);
	Out.RayleighScatteringScale = FMath::Lerp(InA.RayleighScatteringScale, InB.RayleighScatteringScale, A);
	Out.MieScatteringScale = FMath::Lerp(InA.MieScatteringScale, InB.MieScatteringScale, A);
	Out.MieAnisotropy = FMath::Lerp(InA.MieAnisotropy, InB.MieAnisotropy, A);
	Out.OtherAbsorptionScale = FMath::Lerp(InA.OtherAbsorptionScale, InB.OtherAbsorptionScale, A);
	Out.CloudCoverage = FMath::Lerp(InA.CloudCoverage, InB.CloudCoverage, A);
	Out.CloudDensity = FMath::Lerp(InA.CloudDensity, InB.CloudDensity, A);
	Out.StormCloudFactor = FMath::Lerp(InA.StormCloudFactor, InB.StormCloudFactor, A);
	Out.CloudAlbedoColor = FMath::Lerp(InA.CloudAlbedoColor, InB.CloudAlbedoColor, A);
	Out.CloudTypeWeights = FMath::Lerp(InA.CloudTypeWeights, InB.CloudTypeWeights, A);
	Out.CloudPhaseControls = FMath::Lerp(InA.CloudPhaseControls, InB.CloudPhaseControls, A);
	Out.CloudMultiscatterControls = FMath::Lerp(InA.CloudMultiscatterControls, InB.CloudMultiscatterControls, A);
	Out.CloudNoiseStrength = FMath::Lerp(InA.CloudNoiseStrength, InB.CloudNoiseStrength, A);
	Out.CloudBottomAltitudeKm = FMath::Lerp(InA.CloudBottomAltitudeKm, InB.CloudBottomAltitudeKm, A);
	Out.CloudLayerHeightKm = FMath::Lerp(InA.CloudLayerHeightKm, InB.CloudLayerHeightKm, A);
	Out.FogDensity = FMath::Lerp(InA.FogDensity, InB.FogDensity, A);
	Out.SecondFogDensity = FMath::Lerp(InA.SecondFogDensity, InB.SecondFogDensity, A);
	Out.FogHeightFalloff = FMath::Lerp(InA.FogHeightFalloff, InB.FogHeightFalloff, A);
	Out.FogMaxOpacity = FMath::Lerp(InA.FogMaxOpacity, InB.FogMaxOpacity, A);
	Out.FogStartDistance = FMath::Lerp(InA.FogStartDistance, InB.FogStartDistance, A);
	Out.VolumetricFogExtinctionScale = FMath::Lerp(InA.VolumetricFogExtinctionScale, InB.VolumetricFogExtinctionScale, A);
	Out.VolumetricFogScatteringDistribution = FMath::Lerp(InA.VolumetricFogScatteringDistribution, InB.VolumetricFogScatteringDistribution, A);
	Out.VolumetricFogDistance = FMath::Lerp(InA.VolumetricFogDistance, InB.VolumetricFogDistance, A);
	Out.FogAlbedoColor = FMath::Lerp(InA.FogAlbedoColor, InB.FogAlbedoColor, A);
	Out.LocalFogIntensityScale = FMath::Lerp(InA.LocalFogIntensityScale, InB.LocalFogIntensityScale, A);
	Out.GroundFogDensity = FMath::Lerp(InA.GroundFogDensity, InB.GroundFogDensity, A);
	Out.RainIntensity = FMath::Lerp(InA.RainIntensity, InB.RainIntensity, A);
	Out.SnowIntensity = FMath::Lerp(InA.SnowIntensity, InB.SnowIntensity, A);
	Out.LightningFrequencyPerMin = FMath::Lerp(InA.LightningFrequencyPerMin, InB.LightningFrequencyPerMin, A);
	Out.LightningMinIntervalSec = FMath::Lerp(InA.LightningMinIntervalSec, InB.LightningMinIntervalSec, A);
	Out.TargetWetness = FMath::Lerp(InA.TargetWetness, InB.TargetWetness, A);
	Out.TargetSnowAccumulation = FMath::Lerp(InA.TargetSnowAccumulation, InB.TargetSnowAccumulation, A);
	Out.ExposureBiasOffset = FMath::Lerp(InA.ExposureBiasOffset, InB.ExposureBiasOffset, A);
	Out.SaturationScale = FMath::Lerp(InA.SaturationScale, InB.SaturationScale, A);
	Out.ContrastScale = FMath::Lerp(InA.ContrastScale, InB.ContrastScale, A);
	Out.WhiteTempK = FMath::Lerp(InA.WhiteTempK, InB.WhiteTempK, A);
	Out.BloomIntensity = FMath::Lerp(InA.BloomIntensity, InB.BloomIntensity, A);
	Out.LocalExposureHighlightContrast = FMath::Lerp(InA.LocalExposureHighlightContrast, InB.LocalExposureHighlightContrast, A);
	Out.LocalExposureShadowContrast = FMath::Lerp(InA.LocalExposureShadowContrast, InB.LocalExposureShadowContrast, A);
	return Out;
}

FHuntWeatherWindSettings FHuntWeatherWindSettings::Lerp(
	const FHuntWeatherWindSettings& InA,
	const FHuntWeatherWindSettings& InB,
	float InAlpha)
{
	const float A = FMath::Clamp(InAlpha, 0.0f, 1.0f);
	FHuntWeatherWindSettings Out;
	Out.BaseSpeedMps = FMath::Lerp(InA.BaseSpeedMps, InB.BaseSpeedMps, A);
	Out.GustSpeedAddMps = FMath::Lerp(InA.GustSpeedAddMps, InB.GustSpeedAddMps, A);
	Out.GustFrequencyHz = FMath::Lerp(InA.GustFrequencyHz, InB.GustFrequencyHz, A);
	Out.DirectionVarianceDeg = FMath::Lerp(InA.DirectionVarianceDeg, InB.DirectionVarianceDeg, A);
	Out.Turbulence = FMath::Lerp(InA.Turbulence, InB.Turbulence, A);
	return Out;
}

FHuntWeatherAtmosphereSettings FHuntWeatherAtmosphereSettings::Lerp(
	const FHuntWeatherAtmosphereSettings& InA,
	const FHuntWeatherAtmosphereSettings& InB,
	float InAlpha)
{
	const float A = FMath::Clamp(InAlpha, 0.0f, 1.0f);
	FHuntWeatherAtmosphereSettings Out;
	Out.TemperatureOffsetC = FMath::Lerp(InA.TemperatureOffsetC, InB.TemperatureOffsetC, A);
	Out.Humidity = FMath::Lerp(InA.Humidity, InB.Humidity, A);
	Out.BarometricPressureHPa = FMath::Lerp(InA.BarometricPressureHPa, InB.BarometricPressureHPa, A);
	Out.VisibilityDistanceMeters = FMath::Lerp(InA.VisibilityDistanceMeters, InB.VisibilityDistanceMeters, A);
	Out.AmbientNoiseLevel = FMath::Lerp(InA.AmbientNoiseLevel, InB.AmbientNoiseLevel, A);
	Out.ScentDispersionScale = FMath::Lerp(InA.ScentDispersionScale, InB.ScentDispersionScale, A);
	Out.TrackWashoutRatePerHour = FMath::Lerp(InA.TrackWashoutRatePerHour, InB.TrackWashoutRatePerHour, A);
	Out.FootstepNoiseScale = FMath::Lerp(InA.FootstepNoiseScale, InB.FootstepNoiseScale, A);
	return Out;
}

UHuntWeatherProfile::UHuntWeatherProfile()
{
	WeatherMPC = TSoftObjectPtr<UMaterialParameterCollection>(
		FSoftObjectPath(TEXT("/Game/Environment/Weather/MPC_HuntWeather.MPC_HuntWeather")));
	CloudMaterial = TSoftObjectPtr<UMaterialInterface>(
		FSoftObjectPath(TEXT("/Game/Environment/Atmosphere/MI_MontanaOvercastCloud.MI_MontanaOvercastCloud")));
	SkyDomeMaterial = TSoftObjectPtr<UMaterialInterface>(
		FSoftObjectPath(TEXT("/Game/Environment/Weather/M_HuntSkyDome.M_HuntSkyDome")));
	RainNiagaraSystem = TSoftObjectPtr<UNiagaraSystem>(
		FSoftObjectPath(TEXT("/Game/Environment/Weather/NS_HuntRain.NS_HuntRain")));
	SnowNiagaraSystem = TSoftObjectPtr<UNiagaraSystem>(
		FSoftObjectPath(TEXT("/Game/Environment/Weather/NS_HuntSnow.NS_HuntSnow")));

	WindCalmLoopSound = TSoftObjectPtr<USoundBase>(
		FSoftObjectPath(TEXT("/Game/Audio/Ambient/Starter_Wind05.Starter_Wind05")));
	WindStrongLoopSound = TSoftObjectPtr<USoundBase>(
		FSoftObjectPath(TEXT("/Game/Audio/Ambient/Starter_Wind06.Starter_Wind06")));
	RainLightLoopSound = TSoftObjectPtr<USoundBase>(
		FSoftObjectPath(TEXT("/Game/Audio/Weather/SFX_HuntRainLight.SFX_HuntRainLight")));
	RainHeavyLoopSound = TSoftObjectPtr<USoundBase>(
		FSoftObjectPath(TEXT("/Game/Audio/Weather/SFX_HuntRainHeavy.SFX_HuntRainHeavy")));

	ThunderSounds.Add(TSoftObjectPtr<USoundBase>(
		FSoftObjectPath(TEXT("/Game/Audio/Weather/SFX_HuntThunder_01.SFX_HuntThunder_01"))));
	ThunderSounds.Add(TSoftObjectPtr<USoundBase>(
		FSoftObjectPath(TEXT("/Game/Audio/Weather/SFX_HuntThunder_02.SFX_HuntThunder_02"))));

	PopulateDefaultMontanaPresets();
}

void UHuntWeatherProfile::PopulateDefaultMontanaPresets()
{
	Presets.Reset(8);

	auto AddRule = [](FHuntWeatherPresetEntry& Entry, EHuntWeatherType Target, float Weight, float DurationSec)
	{
		FHuntWeatherTransitionRule Rule;
		Rule.TargetWeather = Target;
		Rule.Weight = Weight;
		Rule.TransitionDurationSeconds = DurationSec;
		Entry.Transitions.Add(Rule);
	};

	// 1. Clear — crisp Northern Rockies high-pressure sky, sculpted fair-weather cumulus, deep mountain visibility.
	{
		FHuntWeatherPresetEntry Entry;
		Entry.WeatherType = EHuntWeatherType::Clear;
		Entry.DisplayName = NSLOCTEXT("HuntWeather", "Clear", "Clear");
		Entry.MinDurationRealSeconds = 300.0f;
		Entry.MaxDurationRealSeconds = 600.0f;

		Entry.Visual.SunIntensityScale = 1.0f;
		Entry.Visual.SunTemperatureK = 5750.0f;
		Entry.Visual.SunSourceAngle = 0.56f;
		Entry.Visual.SunSourceSoftAngle = 0.55f;
		Entry.Visual.SunIndirectLightingIntensity = 1.35f;
		Entry.Visual.LightShaftIntensity = 0.52f;
		Entry.Visual.SunVolumetricScattering = 0.72f;
		Entry.Visual.SunCloudShadowStrength = 0.48f;
		Entry.Visual.SkyLightIntensityScale = 1.08f;
		Entry.Visual.SkyLightColorTint = FLinearColor(0.95f, 0.98f, 1.03f, 1.0f);
		Entry.Visual.SkyLightVolumetricScattering = 0.95f;
		Entry.Visual.SkyLightIndirectIntensity = 1.25f;
		Entry.Visual.LowerHemisphereBounceColor = FLinearColor(0.115f, 0.128f, 0.088f, 1.0f);
		Entry.Visual.CloudAmbientOcclusionStrength = 0.14f;
		Entry.Visual.AerialPerspectiveScale = 1.08f;
		Entry.Visual.RayleighScatteringScale = 0.0345f;
		Entry.Visual.MieScatteringScale = 0.0024f;
		Entry.Visual.MieAnisotropy = 0.85f;
		Entry.Visual.OtherAbsorptionScale = 0.0026f;
		Entry.Visual.CloudCoverage = 0.18f;
		Entry.Visual.CloudDensity = 0.0125f;
		Entry.Visual.StormCloudFactor = 0.0f;
		Entry.Visual.CloudAlbedoColor = FLinearColor(0.96f, 0.97f, 0.99f, 0.36f);
		Entry.Visual.CloudTypeWeights = FLinearColor(0.20f, 0.32f, 1.38f, 0.48f);
		Entry.Visual.CloudPhaseControls = FLinearColor(0.76f, -0.22f, 0.52f, 1.0f);
		Entry.Visual.CloudMultiscatterControls = FLinearColor(0.74f, 0.44f, 0.52f, 1.0f);
		Entry.Visual.CloudNoiseStrength = FLinearColor(0.85f, 0.40f, 0.16f, 2.25f);
		Entry.Visual.CloudBottomAltitudeKm = 2.6f;
		Entry.Visual.CloudLayerHeightKm = 4.8f;
		Entry.Visual.FogDensity = 0.0009f;
		Entry.Visual.SecondFogDensity = 0.0012f;
		Entry.Visual.FogHeightFalloff = 0.038f;
		Entry.Visual.FogMaxOpacity = 0.48f;
		Entry.Visual.FogStartDistance = 3600.0f;
		Entry.Visual.VolumetricFogExtinctionScale = 0.65f;
		Entry.Visual.VolumetricFogScatteringDistribution = 0.38f;
		Entry.Visual.VolumetricFogDistance = 15000.0f;
		Entry.Visual.FogAlbedoColor = FLinearColor(0.80f, 0.86f, 0.94f, 1.0f);
		Entry.Visual.LocalFogIntensityScale = 0.18f;
		Entry.Visual.GroundFogDensity = 0.002f;
		Entry.Visual.ExposureBiasOffset = 0.0f;
		Entry.Visual.SaturationScale = 1.03f;
		Entry.Visual.ContrastScale = 1.02f;
		Entry.Visual.WhiteTempK = 6520.0f;
		Entry.Visual.BloomIntensity = 0.32f;
		Entry.Visual.LocalExposureHighlightContrast = 0.78f;
		Entry.Visual.LocalExposureShadowContrast = 0.68f;

		Entry.Wind.BaseSpeedMps = 2.0f;
		Entry.Wind.GustSpeedAddMps = 1.2f;
		Entry.Wind.GustFrequencyHz = 0.06f;
		Entry.Wind.DirectionVarianceDeg = 10.0f;
		Entry.Wind.Turbulence = 0.18f;

		Entry.Atmosphere.TemperatureOffsetC = 2.0f;
		Entry.Atmosphere.Humidity = 0.36f;
		Entry.Atmosphere.BarometricPressureHPa = 1022.0f;
		Entry.Atmosphere.VisibilityDistanceMeters = 3500.0f;
		Entry.Atmosphere.AmbientNoiseLevel = 0.08f;
		Entry.Atmosphere.ScentDispersionScale = 0.95f;
		Entry.Atmosphere.TrackWashoutRatePerHour = 0.02f;
		Entry.Atmosphere.FootstepNoiseScale = 1.05f;

		AddRule(Entry, EHuntWeatherType::PartlyCloudy, 0.70f, 95.0f);
		AddRule(Entry, EHuntWeatherType::Fog, 0.18f, 110.0f);
		AddRule(Entry, EHuntWeatherType::Clear, 0.12f, 60.0f);
		Presets.Add(Entry);
	}

	// 2. PartlyCloudy — sculpted Rocky Mountain cumulus over Big Hole Valley, crisp blue zenith, living cloud shadows.
	{
		FHuntWeatherPresetEntry Entry;
		Entry.WeatherType = EHuntWeatherType::PartlyCloudy;
		Entry.DisplayName = NSLOCTEXT("HuntWeather", "PartlyCloudy", "Partly Cloudy");
		Entry.MinDurationRealSeconds = 260.0f;
		Entry.MaxDurationRealSeconds = 520.0f;

		Entry.Visual.SunIntensityScale = 0.90f;
		Entry.Visual.SunTemperatureK = 5780.0f;
		Entry.Visual.SunSourceAngle = 0.85f;
		Entry.Visual.SunSourceSoftAngle = 1.05f;
		Entry.Visual.SunIndirectLightingIntensity = 1.28f;
		Entry.Visual.LightShaftIntensity = 0.42f;
		Entry.Visual.SunVolumetricScattering = 0.62f;
		Entry.Visual.SunCloudShadowStrength = 0.62f;
		Entry.Visual.SkyLightIntensityScale = 1.15f;
		Entry.Visual.SkyLightColorTint = FLinearColor(0.94f, 0.97f, 1.02f, 1.0f);
		Entry.Visual.SkyLightVolumetricScattering = 1.0f;
		Entry.Visual.SkyLightIndirectIntensity = 1.28f;
		Entry.Visual.LowerHemisphereBounceColor = FLinearColor(0.105f, 0.118f, 0.086f, 1.0f);
		Entry.Visual.CloudAmbientOcclusionStrength = 0.24f;
		Entry.Visual.AerialPerspectiveScale = 1.14f;
		Entry.Visual.RayleighScatteringScale = 0.0335f;
		Entry.Visual.MieScatteringScale = 0.0034f;
		Entry.Visual.MieAnisotropy = 0.80f;
		Entry.Visual.OtherAbsorptionScale = 0.0024f;
		Entry.Visual.CloudCoverage = 0.40f;
		Entry.Visual.CloudDensity = 0.0155f;
		Entry.Visual.StormCloudFactor = 0.04f;
		Entry.Visual.CloudAlbedoColor = FLinearColor(0.94f, 0.96f, 0.99f, 0.36f);
		Entry.Visual.CloudTypeWeights = FLinearColor(0.35f, 0.55f, 1.45f, 0.40f);
		Entry.Visual.CloudPhaseControls = FLinearColor(0.72f, -0.22f, 0.50f, 1.0f);
		Entry.Visual.CloudMultiscatterControls = FLinearColor(0.75f, 0.46f, 0.52f, 1.0f);
		Entry.Visual.CloudNoiseStrength = FLinearColor(0.86f, 0.38f, 0.15f, 2.30f);
		Entry.Visual.CloudBottomAltitudeKm = 2.1f;
		Entry.Visual.CloudLayerHeightKm = 5.4f;
		Entry.Visual.FogDensity = 0.0018f;
		Entry.Visual.SecondFogDensity = 0.0020f;
		Entry.Visual.FogHeightFalloff = 0.032f;
		Entry.Visual.FogMaxOpacity = 0.58f;
		Entry.Visual.FogStartDistance = 2600.0f;
		Entry.Visual.VolumetricFogExtinctionScale = 0.85f;
		Entry.Visual.VolumetricFogScatteringDistribution = 0.28f;
		Entry.Visual.VolumetricFogDistance = 15000.0f;
		Entry.Visual.FogAlbedoColor = FLinearColor(0.78f, 0.84f, 0.91f, 1.0f);
		Entry.Visual.LocalFogIntensityScale = 0.38f;
		Entry.Visual.GroundFogDensity = 0.0045f;
		Entry.Visual.ExposureBiasOffset = 0.0f;
		Entry.Visual.SaturationScale = 1.02f;
		Entry.Visual.ContrastScale = 1.01f;
		Entry.Visual.WhiteTempK = 6500.0f;
		Entry.Visual.BloomIntensity = 0.34f;
		Entry.Visual.LocalExposureHighlightContrast = 0.78f;
		Entry.Visual.LocalExposureShadowContrast = 0.70f;

		Entry.Wind.BaseSpeedMps = 3.6f;
		Entry.Wind.GustSpeedAddMps = 2.4f;
		Entry.Wind.GustFrequencyHz = 0.09f;
		Entry.Wind.DirectionVarianceDeg = 16.0f;
		Entry.Wind.Turbulence = 0.32f;

		Entry.Atmosphere.TemperatureOffsetC = 0.5f;
		Entry.Atmosphere.Humidity = 0.52f;
		Entry.Atmosphere.BarometricPressureHPa = 1015.0f;
		Entry.Atmosphere.VisibilityDistanceMeters = 2200.0f;
		Entry.Atmosphere.AmbientNoiseLevel = 0.16f;
		Entry.Atmosphere.ScentDispersionScale = 1.05f;
		Entry.Atmosphere.TrackWashoutRatePerHour = 0.04f;
		Entry.Atmosphere.FootstepNoiseScale = 1.0f;

		AddRule(Entry, EHuntWeatherType::Clear, 0.34f, 95.0f);
		AddRule(Entry, EHuntWeatherType::Overcast, 0.44f, 85.0f);
		AddRule(Entry, EHuntWeatherType::Fog, 0.12f, 100.0f);
		AddRule(Entry, EHuntWeatherType::LightRain, 0.10f, 80.0f);
		Presets.Add(Entry);
	}

	// 3. Overcast — textured Northern Rockies stratocumulus deck (visible cloud structure, not flat fog wash).
	{
		FHuntWeatherPresetEntry Entry;
		Entry.WeatherType = EHuntWeatherType::Overcast;
		Entry.DisplayName = NSLOCTEXT("HuntWeather", "Overcast", "Overcast");
		Entry.MinDurationRealSeconds = 240.0f;
		Entry.MaxDurationRealSeconds = 480.0f;

		Entry.Visual.SunIntensityScale = 0.38f;
		Entry.Visual.SunTemperatureK = 6250.0f;
		Entry.Visual.SunSourceAngle = 3.4f;
		Entry.Visual.SunSourceSoftAngle = 4.2f;
		Entry.Visual.SunIndirectLightingIntensity = 1.12f;
		Entry.Visual.LightShaftIntensity = 0.0f;
		Entry.Visual.SunVolumetricScattering = 0.24f;
		Entry.Visual.SunCloudShadowStrength = 0.58f;
		Entry.Visual.SkyLightIntensityScale = 1.48f;
		Entry.Visual.SkyLightColorTint = FLinearColor(0.92f, 0.94f, 0.98f, 1.0f);
		Entry.Visual.SkyLightVolumetricScattering = 1.15f;
		Entry.Visual.SkyLightIndirectIntensity = 1.35f;
		Entry.Visual.LowerHemisphereBounceColor = FLinearColor(0.095f, 0.106f, 0.094f, 1.0f);
		Entry.Visual.CloudAmbientOcclusionStrength = 0.24f;
		Entry.Visual.AerialPerspectiveScale = 1.25f;
		Entry.Visual.RayleighScatteringScale = 0.025f;
		Entry.Visual.MieScatteringScale = 0.0068f;
		Entry.Visual.MieAnisotropy = 0.42f;
		Entry.Visual.OtherAbsorptionScale = 0.0018f;
		Entry.Visual.CloudCoverage = 0.72f;
		Entry.Visual.CloudDensity = 0.0195f;
		Entry.Visual.StormCloudFactor = 0.20f;
		Entry.Visual.CloudAlbedoColor = FLinearColor(0.78f, 0.81f, 0.86f, 0.36f);
		Entry.Visual.CloudTypeWeights = FLinearColor(0.95f, 1.25f, 0.85f, 0.20f);
		Entry.Visual.CloudPhaseControls = FLinearColor(0.50f, -0.18f, 0.45f, 1.0f);
		Entry.Visual.CloudMultiscatterControls = FLinearColor(0.76f, 0.42f, 0.45f, 1.0f);
		Entry.Visual.CloudNoiseStrength = FLinearColor(0.88f, 0.30f, 0.12f, 2.45f);
		Entry.Visual.CloudBottomAltitudeKm = 1.55f;
		Entry.Visual.CloudLayerHeightKm = 5.8f;
		Entry.Visual.FogDensity = 0.0055f;
		Entry.Visual.SecondFogDensity = 0.0052f;
		Entry.Visual.FogHeightFalloff = 0.022f;
		Entry.Visual.FogMaxOpacity = 0.78f;
		Entry.Visual.FogStartDistance = 1400.0f;
		Entry.Visual.VolumetricFogExtinctionScale = 1.05f;
		Entry.Visual.VolumetricFogScatteringDistribution = 0.16f;
		Entry.Visual.VolumetricFogDistance = 15000.0f;
		Entry.Visual.FogAlbedoColor = FLinearColor(0.76f, 0.80f, 0.85f, 1.0f);
		Entry.Visual.LocalFogIntensityScale = 0.78f;
		Entry.Visual.GroundFogDensity = 0.009f;
		Entry.Visual.ExposureBiasOffset = 0.06f;
		Entry.Visual.SaturationScale = 0.96f;
		Entry.Visual.ContrastScale = 1.00f;
		Entry.Visual.WhiteTempK = 6480.0f;
		Entry.Visual.BloomIntensity = 0.22f;
		Entry.Visual.LocalExposureHighlightContrast = 0.82f;
		Entry.Visual.LocalExposureShadowContrast = 0.78f;

		Entry.Wind.BaseSpeedMps = 4.5f;
		Entry.Wind.GustSpeedAddMps = 2.8f;
		Entry.Wind.GustFrequencyHz = 0.10f;
		Entry.Wind.DirectionVarianceDeg = 18.0f;
		Entry.Wind.Turbulence = 0.40f;

		Entry.Atmosphere.TemperatureOffsetC = -2.0f;
		Entry.Atmosphere.Humidity = 0.72f;
		Entry.Atmosphere.BarometricPressureHPa = 1008.0f;
		Entry.Atmosphere.VisibilityDistanceMeters = 900.0f;
		Entry.Atmosphere.AmbientNoiseLevel = 0.24f;
		Entry.Atmosphere.ScentDispersionScale = 1.15f;
		Entry.Atmosphere.TrackWashoutRatePerHour = 0.08f;
		Entry.Atmosphere.FootstepNoiseScale = 0.96f;

		AddRule(Entry, EHuntWeatherType::PartlyCloudy, 0.28f, 90.0f);
		AddRule(Entry, EHuntWeatherType::LightRain, 0.34f, 75.0f);
		AddRule(Entry, EHuntWeatherType::Fog, 0.22f, 95.0f);
		AddRule(Entry, EHuntWeatherType::Snow, 0.16f, 100.0f);
		Presets.Add(Entry);
	}

	// 4. Fog — dense Montana river-valley mist (~150 m visibility, matches MONTANA_FOG_SYSTEM baseline).
	{
		FHuntWeatherPresetEntry Entry;
		Entry.WeatherType = EHuntWeatherType::Fog;
		Entry.DisplayName = NSLOCTEXT("HuntWeather", "Fog", "Dense Fog");
		Entry.MinDurationRealSeconds = 200.0f;
		Entry.MaxDurationRealSeconds = 420.0f;

		Entry.Visual.SunIntensityScale = 0.24f;
		Entry.Visual.SunTemperatureK = 6400.0f;
		Entry.Visual.SunSourceAngle = 4.4f;
		Entry.Visual.SunSourceSoftAngle = 5.2f;
		Entry.Visual.SunIndirectLightingIntensity = 1.00f;
		Entry.Visual.LightShaftIntensity = 0.0f;
		Entry.Visual.SunVolumetricScattering = 0.22f;
		Entry.Visual.SunCloudShadowStrength = 0.55f;
		Entry.Visual.SkyLightIntensityScale = 1.42f;
		Entry.Visual.SkyLightColorTint = FLinearColor(0.91f, 0.94f, 0.96f, 1.0f);
		Entry.Visual.SkyLightVolumetricScattering = 1.25f;
		Entry.Visual.SkyLightIndirectIntensity = 1.36f;
		Entry.Visual.LowerHemisphereBounceColor = FLinearColor(0.094f, 0.104f, 0.108f, 1.0f);
		Entry.Visual.CloudAmbientOcclusionStrength = 0.22f;
		Entry.Visual.AerialPerspectiveScale = 1.45f;
		Entry.Visual.RayleighScatteringScale = 0.022f;
		Entry.Visual.MieScatteringScale = 0.018f;
		Entry.Visual.MieAnisotropy = 0.18f;
		Entry.Visual.OtherAbsorptionScale = 0.0016f;
		Entry.Visual.CloudCoverage = 0.68f;
		Entry.Visual.CloudDensity = 0.016f;
		Entry.Visual.StormCloudFactor = 0.14f;
		Entry.Visual.CloudAlbedoColor = FLinearColor(0.78f, 0.82f, 0.86f, 0.36f);
		Entry.Visual.CloudTypeWeights = FLinearColor(1.05f, 1.15f, 0.55f, 0.15f);
		Entry.Visual.CloudPhaseControls = FLinearColor(0.38f, -0.15f, 0.45f, 1.0f);
		Entry.Visual.CloudMultiscatterControls = FLinearColor(0.82f, 0.32f, 0.42f, 1.0f);
		Entry.Visual.CloudNoiseStrength = FLinearColor(0.86f, 0.24f, 0.10f, 2.50f);
		Entry.Visual.CloudBottomAltitudeKm = 1.2f;
		Entry.Visual.CloudLayerHeightKm = 4.8f;
		Entry.Visual.FogDensity = 0.026f;
		Entry.Visual.SecondFogDensity = 0.016f;
		Entry.Visual.FogHeightFalloff = 0.012f;
		Entry.Visual.FogMaxOpacity = 0.96f;
		Entry.Visual.FogStartDistance = 420.0f;
		Entry.Visual.VolumetricFogExtinctionScale = 1.50f;
		Entry.Visual.VolumetricFogScatteringDistribution = 0.14f;
		Entry.Visual.VolumetricFogDistance = 15000.0f;
		Entry.Visual.FogAlbedoColor = FLinearColor(0.79f, 0.82f, 0.86f, 1.0f);
		Entry.Visual.LocalFogIntensityScale = 1.35f;
		Entry.Visual.GroundFogDensity = 0.016f;
		Entry.Visual.TargetWetness = 0.25f;
		Entry.Visual.ExposureBiasOffset = 0.0f;
		Entry.Visual.SaturationScale = 0.88f;
		Entry.Visual.ContrastScale = 0.96f;
		Entry.Visual.WhiteTempK = 6250.0f;
		Entry.Visual.BloomIntensity = 0.28f;
		Entry.Visual.LocalExposureHighlightContrast = 0.84f;
		Entry.Visual.LocalExposureShadowContrast = 0.82f;

		Entry.Wind.BaseSpeedMps = 1.1f;
		Entry.Wind.GustSpeedAddMps = 0.7f;
		Entry.Wind.GustFrequencyHz = 0.04f;
		Entry.Wind.DirectionVarianceDeg = 22.0f;
		Entry.Wind.Turbulence = 0.12f;

		Entry.Atmosphere.TemperatureOffsetC = -3.0f;
		Entry.Atmosphere.Humidity = 0.96f;
		Entry.Atmosphere.BarometricPressureHPa = 1011.0f;
		Entry.Atmosphere.VisibilityDistanceMeters = 150.0f;
		Entry.Atmosphere.AmbientNoiseLevel = 0.10f;
		Entry.Atmosphere.ScentDispersionScale = 0.72f;
		Entry.Atmosphere.TrackWashoutRatePerHour = 0.12f;
		Entry.Atmosphere.FootstepNoiseScale = 0.90f;

		AddRule(Entry, EHuntWeatherType::Overcast, 0.45f, 105.0f);
		AddRule(Entry, EHuntWeatherType::PartlyCloudy, 0.30f, 115.0f);
		AddRule(Entry, EHuntWeatherType::LightRain, 0.25f, 85.0f);
		Presets.Add(Entry);
	}

	// 5. LightRain — steady mountain drizzle, dark sculpted rainclouds overhead, cool valley mist below.
	{
		FHuntWeatherPresetEntry Entry;
		Entry.WeatherType = EHuntWeatherType::LightRain;
		Entry.DisplayName = NSLOCTEXT("HuntWeather", "LightRain", "Light Rain");
		Entry.MinDurationRealSeconds = 200.0f;
		Entry.MaxDurationRealSeconds = 420.0f;

		Entry.Visual.SunIntensityScale = 0.24f;
		Entry.Visual.SunTemperatureK = 6500.0f;
		Entry.Visual.SunSourceAngle = 3.8f;
		Entry.Visual.SunSourceSoftAngle = 4.6f;
		Entry.Visual.SunIndirectLightingIntensity = 0.98f;
		Entry.Visual.LightShaftIntensity = 0.0f;
		Entry.Visual.SunVolumetricScattering = 0.18f;
		Entry.Visual.SunCloudShadowStrength = 0.76f;
		Entry.Visual.SkyLightIntensityScale = 1.28f;
		Entry.Visual.SkyLightColorTint = FLinearColor(0.86f, 0.91f, 0.96f, 1.0f);
		Entry.Visual.SkyLightVolumetricScattering = 1.15f;
		Entry.Visual.SkyLightIndirectIntensity = 1.30f;
		Entry.Visual.LowerHemisphereBounceColor = FLinearColor(0.078f, 0.088f, 0.092f, 1.0f);
		Entry.Visual.CloudAmbientOcclusionStrength = 0.28f;
		Entry.Visual.AerialPerspectiveScale = 1.36f;
		Entry.Visual.RayleighScatteringScale = 0.022f;
		Entry.Visual.MieScatteringScale = 0.011f;
		Entry.Visual.MieAnisotropy = 0.26f;
		Entry.Visual.OtherAbsorptionScale = 0.0018f;
		Entry.Visual.CloudCoverage = 0.76f;
		Entry.Visual.CloudDensity = 0.022f;
		Entry.Visual.StormCloudFactor = 0.42f;
		Entry.Visual.CloudAlbedoColor = FLinearColor(0.64f, 0.69f, 0.76f, 0.36f);
		Entry.Visual.CloudTypeWeights = FLinearColor(0.92f, 1.30f, 1.05f, 0.20f);
		Entry.Visual.CloudPhaseControls = FLinearColor(0.48f, -0.18f, 0.46f, 1.0f);
		Entry.Visual.CloudMultiscatterControls = FLinearColor(0.68f, 0.50f, 0.44f, 1.0f);
		Entry.Visual.CloudNoiseStrength = FLinearColor(0.88f, 0.32f, 0.14f, 2.40f);
		Entry.Visual.CloudBottomAltitudeKm = 1.35f;
		Entry.Visual.CloudLayerHeightKm = 6.2f;
		Entry.Visual.FogDensity = 0.0072f;
		Entry.Visual.SecondFogDensity = 0.0075f;
		Entry.Visual.FogHeightFalloff = 0.024f;
		Entry.Visual.FogMaxOpacity = 0.78f;
		Entry.Visual.FogStartDistance = 1000.0f;
		Entry.Visual.VolumetricFogExtinctionScale = 1.20f;
		Entry.Visual.VolumetricFogScatteringDistribution = 0.15f;
		Entry.Visual.VolumetricFogDistance = 14000.0f;
		Entry.Visual.FogAlbedoColor = FLinearColor(0.70f, 0.75f, 0.82f, 1.0f);
		Entry.Visual.LocalFogIntensityScale = 0.90f;
		Entry.Visual.GroundFogDensity = 0.011f;
		Entry.Visual.RainIntensity = 0.42f;
		Entry.Visual.TargetWetness = 0.78f;
		Entry.Visual.ExposureBiasOffset = -0.04f;
		Entry.Visual.SaturationScale = 0.91f;
		Entry.Visual.ContrastScale = 0.99f;
		Entry.Visual.WhiteTempK = 6180.0f;
		Entry.Visual.BloomIntensity = 0.24f;
		Entry.Visual.LocalExposureHighlightContrast = 0.82f;
		Entry.Visual.LocalExposureShadowContrast = 0.78f;

		Entry.Wind.BaseSpeedMps = 5.4f;
		Entry.Wind.GustSpeedAddMps = 3.2f;
		Entry.Wind.GustFrequencyHz = 0.12f;
		Entry.Wind.DirectionVarianceDeg = 20.0f;
		Entry.Wind.Turbulence = 0.50f;

		Entry.Atmosphere.TemperatureOffsetC = -3.5f;
		Entry.Atmosphere.Humidity = 0.88f;
		Entry.Atmosphere.BarometricPressureHPa = 1002.0f;
		Entry.Atmosphere.VisibilityDistanceMeters = 520.0f;
		Entry.Atmosphere.AmbientNoiseLevel = 0.46f;
		Entry.Atmosphere.ScentDispersionScale = 1.55f;
		Entry.Atmosphere.TrackWashoutRatePerHour = 1.8f;
		Entry.Atmosphere.FootstepNoiseScale = 0.78f;

		AddRule(Entry, EHuntWeatherType::Overcast, 0.40f, 80.0f);
		AddRule(Entry, EHuntWeatherType::HeavyRain, 0.34f, 65.0f);
		AddRule(Entry, EHuntWeatherType::Fog, 0.16f, 95.0f);
		AddRule(Entry, EHuntWeatherType::Thunderstorm, 0.10f, 60.0f);
		Presets.Add(Entry);
	}

	// 6. HeavyRain — driving rain, brooding sculpted storm clouds visible overhead, readable wet forest floor.
	{
		FHuntWeatherPresetEntry Entry;
		Entry.WeatherType = EHuntWeatherType::HeavyRain;
		Entry.DisplayName = NSLOCTEXT("HuntWeather", "HeavyRain", "Heavy Rain");
		Entry.MinDurationRealSeconds = 150.0f;
		Entry.MaxDurationRealSeconds = 320.0f;

		Entry.Visual.SunIntensityScale = 0.15f;
		Entry.Visual.SunTemperatureK = 6700.0f;
		Entry.Visual.SunSourceAngle = 4.8f;
		Entry.Visual.SunSourceSoftAngle = 5.5f;
		Entry.Visual.SunIndirectLightingIntensity = 0.90f;
		Entry.Visual.LightShaftIntensity = 0.0f;
		Entry.Visual.SunVolumetricScattering = 0.14f;
		Entry.Visual.SunCloudShadowStrength = 0.82f;
		Entry.Visual.SkyLightIntensityScale = 1.18f;
		Entry.Visual.SkyLightColorTint = FLinearColor(0.79f, 0.85f, 0.92f, 1.0f);
		Entry.Visual.SkyLightVolumetricScattering = 1.2f;
		Entry.Visual.SkyLightIndirectIntensity = 1.28f;
		Entry.Visual.LowerHemisphereBounceColor = FLinearColor(0.068f, 0.076f, 0.086f, 1.0f);
		Entry.Visual.CloudAmbientOcclusionStrength = 0.32f;
		Entry.Visual.AerialPerspectiveScale = 1.46f;
		Entry.Visual.RayleighScatteringScale = 0.018f;
		Entry.Visual.MieScatteringScale = 0.015f;
		Entry.Visual.MieAnisotropy = 0.18f;
		Entry.Visual.OtherAbsorptionScale = 0.0016f;
		Entry.Visual.CloudCoverage = 0.80f;
		Entry.Visual.CloudDensity = 0.026f;
		Entry.Visual.StormCloudFactor = 0.62f;
		Entry.Visual.CloudAlbedoColor = FLinearColor(0.52f, 0.57f, 0.65f, 0.36f);
		Entry.Visual.CloudTypeWeights = FLinearColor(0.95f, 1.35f, 1.35f, 0.22f);
		Entry.Visual.CloudPhaseControls = FLinearColor(0.46f, -0.20f, 0.46f, 1.0f);
		Entry.Visual.CloudMultiscatterControls = FLinearColor(0.62f, 0.56f, 0.42f, 1.0f);
		Entry.Visual.CloudNoiseStrength = FLinearColor(0.90f, 0.36f, 0.15f, 2.35f);
		Entry.Visual.CloudBottomAltitudeKm = 1.15f;
		Entry.Visual.CloudLayerHeightKm = 6.8f;
		Entry.Visual.FogDensity = 0.0095f;
		Entry.Visual.SecondFogDensity = 0.011f;
		Entry.Visual.FogHeightFalloff = 0.024f;
		Entry.Visual.FogMaxOpacity = 0.80f;
		Entry.Visual.FogStartDistance = 720.0f;
		Entry.Visual.VolumetricFogExtinctionScale = 1.40f;
		Entry.Visual.VolumetricFogScatteringDistribution = 0.13f;
		Entry.Visual.VolumetricFogDistance = 12500.0f;
		Entry.Visual.FogAlbedoColor = FLinearColor(0.60f, 0.65f, 0.72f, 1.0f);
		Entry.Visual.LocalFogIntensityScale = 1.05f;
		Entry.Visual.GroundFogDensity = 0.013f;
		Entry.Visual.RainIntensity = 0.85f;
		Entry.Visual.TargetWetness = 1.0f;
		Entry.Visual.ExposureBiasOffset = -0.10f;
		Entry.Visual.SaturationScale = 0.88f;
		Entry.Visual.ContrastScale = 1.02f;
		Entry.Visual.WhiteTempK = 6050.0f;
		Entry.Visual.BloomIntensity = 0.24f;
		Entry.Visual.LocalExposureHighlightContrast = 0.82f;
		Entry.Visual.LocalExposureShadowContrast = 0.76f;

		Entry.Wind.BaseSpeedMps = 8.8f;
		Entry.Wind.GustSpeedAddMps = 5.5f;
		Entry.Wind.GustFrequencyHz = 0.16f;
		Entry.Wind.DirectionVarianceDeg = 24.0f;
		Entry.Wind.Turbulence = 0.74f;

		Entry.Atmosphere.TemperatureOffsetC = -5.0f;
		Entry.Atmosphere.Humidity = 0.96f;
		Entry.Atmosphere.BarometricPressureHPa = 995.0f;
		Entry.Atmosphere.VisibilityDistanceMeters = 260.0f;
		Entry.Atmosphere.AmbientNoiseLevel = 0.78f;
		Entry.Atmosphere.ScentDispersionScale = 2.4f;
		Entry.Atmosphere.TrackWashoutRatePerHour = 6.0f;
		Entry.Atmosphere.FootstepNoiseScale = 0.68f;

		AddRule(Entry, EHuntWeatherType::LightRain, 0.50f, 70.0f);
		AddRule(Entry, EHuntWeatherType::Thunderstorm, 0.30f, 50.0f);
		AddRule(Entry, EHuntWeatherType::Overcast, 0.20f, 90.0f);
		Presets.Add(Entry);
	}

	// 7. Thunderstorm — towering anvil cloud cover, squall gusts, dramatic lightning flashes, delayed thunder rolls.
	{
		FHuntWeatherPresetEntry Entry;
		Entry.WeatherType = EHuntWeatherType::Thunderstorm;
		Entry.DisplayName = NSLOCTEXT("HuntWeather", "Thunderstorm", "Thunderstorm");
		Entry.MinDurationRealSeconds = 120.0f;
		Entry.MaxDurationRealSeconds = 260.0f;

		Entry.Visual.SunIntensityScale = 0.12f;
		Entry.Visual.SunTemperatureK = 6900.0f;
		Entry.Visual.SunSourceAngle = 5.5f;
		Entry.Visual.SunSourceSoftAngle = 6.0f;
		Entry.Visual.SunIndirectLightingIntensity = 0.86f;
		Entry.Visual.LightShaftIntensity = 0.0f;
		Entry.Visual.SunVolumetricScattering = 0.12f;
		Entry.Visual.SunCloudShadowStrength = 0.80f;
		Entry.Visual.SkyLightIntensityScale = 1.08f;
		Entry.Visual.SkyLightColorTint = FLinearColor(0.72f, 0.79f, 0.89f, 1.0f);
		Entry.Visual.SkyLightVolumetricScattering = 1.25f;
		Entry.Visual.SkyLightIndirectIntensity = 1.26f;
		Entry.Visual.LowerHemisphereBounceColor = FLinearColor(0.056f, 0.066f, 0.082f, 1.0f);
		Entry.Visual.CloudAmbientOcclusionStrength = 0.36f;
		Entry.Visual.AerialPerspectiveScale = 1.55f;
		Entry.Visual.RayleighScatteringScale = 0.015f;
		Entry.Visual.MieScatteringScale = 0.017f;
		Entry.Visual.MieAnisotropy = 0.16f;
		Entry.Visual.OtherAbsorptionScale = 0.0016f;
		Entry.Visual.CloudCoverage = 0.86f;
		Entry.Visual.CloudDensity = 0.028f;
		Entry.Visual.StormCloudFactor = 0.84f;
		Entry.Visual.CloudAlbedoColor = FLinearColor(0.40f, 0.45f, 0.54f, 0.36f);
		Entry.Visual.CloudTypeWeights = FLinearColor(1.05f, 1.38f, 1.48f, 0.25f);
		Entry.Visual.CloudPhaseControls = FLinearColor(0.42f, -0.22f, 0.46f, 1.0f);
		Entry.Visual.CloudMultiscatterControls = FLinearColor(0.58f, 0.60f, 0.40f, 1.0f);
		Entry.Visual.CloudNoiseStrength = FLinearColor(0.90f, 0.38f, 0.16f, 2.30f);
		Entry.Visual.CloudBottomAltitudeKm = 1.3f;
		Entry.Visual.CloudLayerHeightKm = 7.0f;
		Entry.Visual.FogDensity = 0.0115f;
		Entry.Visual.SecondFogDensity = 0.0125f;
		Entry.Visual.FogHeightFalloff = 0.022f;
		Entry.Visual.FogMaxOpacity = 0.84f;
		Entry.Visual.FogStartDistance = 600.0f;
		Entry.Visual.VolumetricFogExtinctionScale = 1.55f;
		Entry.Visual.VolumetricFogScatteringDistribution = 0.12f;
		Entry.Visual.VolumetricFogDistance = 11500.0f;
		Entry.Visual.FogAlbedoColor = FLinearColor(0.48f, 0.54f, 0.63f, 1.0f);
		Entry.Visual.LocalFogIntensityScale = 1.15f;
		Entry.Visual.GroundFogDensity = 0.014f;
		Entry.Visual.RainIntensity = 1.0f;
		Entry.Visual.LightningFrequencyPerMin = 3.2f;
		Entry.Visual.LightningMinIntervalSec = 7.0f;
		Entry.Visual.TargetWetness = 1.0f;
		Entry.Visual.ExposureBiasOffset = -0.15f;
		Entry.Visual.SaturationScale = 0.82f;
		Entry.Visual.ContrastScale = 1.05f;
		Entry.Visual.WhiteTempK = 5950.0f;
		Entry.Visual.BloomIntensity = 0.28f;
		Entry.Visual.LocalExposureHighlightContrast = 0.82f;
		Entry.Visual.LocalExposureShadowContrast = 0.74f;

		Entry.Wind.BaseSpeedMps = 12.0f;
		Entry.Wind.GustSpeedAddMps = 8.5f;
		Entry.Wind.GustFrequencyHz = 0.22f;
		Entry.Wind.DirectionVarianceDeg = 32.0f;
		Entry.Wind.Turbulence = 0.92f;

		Entry.Atmosphere.TemperatureOffsetC = -6.0f;
		Entry.Atmosphere.Humidity = 0.98f;
		Entry.Atmosphere.BarometricPressureHPa = 986.0f;
		Entry.Atmosphere.VisibilityDistanceMeters = 190.0f;
		Entry.Atmosphere.AmbientNoiseLevel = 0.92f;
		Entry.Atmosphere.ScentDispersionScale = 3.0f;
		Entry.Atmosphere.TrackWashoutRatePerHour = 9.0f;
		Entry.Atmosphere.FootstepNoiseScale = 0.62f;

		AddRule(Entry, EHuntWeatherType::HeavyRain, 0.60f, 55.0f);
		AddRule(Entry, EHuntWeatherType::LightRain, 0.30f, 75.0f);
		AddRule(Entry, EHuntWeatherType::Overcast, 0.10f, 90.0f);
		Presets.Add(Entry);
	}

	// 8. Snow — crisp Montana mountain snowfall, bright snowy ground bounce, sculpted winter clouds.
	{
		FHuntWeatherPresetEntry Entry;
		Entry.WeatherType = EHuntWeatherType::Snow;
		Entry.DisplayName = NSLOCTEXT("HuntWeather", "Snow", "Snowfall");
		Entry.MinDurationRealSeconds = 220.0f;
		Entry.MaxDurationRealSeconds = 460.0f;

		Entry.Visual.SunIntensityScale = 0.30f;
		Entry.Visual.SunTemperatureK = 6850.0f;
		Entry.Visual.SunSourceAngle = 3.6f;
		Entry.Visual.SunSourceSoftAngle = 4.5f;
		Entry.Visual.SunIndirectLightingIntensity = 1.18f;
		Entry.Visual.LightShaftIntensity = 0.0f;
		Entry.Visual.SunVolumetricScattering = 0.22f;
		Entry.Visual.SunCloudShadowStrength = 0.68f;
		Entry.Visual.SkyLightIntensityScale = 1.50f;
		Entry.Visual.SkyLightColorTint = FLinearColor(0.92f, 0.95f, 1.0f, 1.0f);
		Entry.Visual.SkyLightVolumetricScattering = 1.25f;
		Entry.Visual.SkyLightIndirectIntensity = 1.38f;
		Entry.Visual.LowerHemisphereBounceColor = FLinearColor(0.145f, 0.158f, 0.180f, 1.0f);
		Entry.Visual.CloudAmbientOcclusionStrength = 0.24f;
		Entry.Visual.AerialPerspectiveScale = 1.34f;
		Entry.Visual.RayleighScatteringScale = 0.024f;
		Entry.Visual.MieScatteringScale = 0.013f;
		Entry.Visual.MieAnisotropy = 0.22f;
		Entry.Visual.OtherAbsorptionScale = 0.0018f;
		Entry.Visual.CloudCoverage = 0.84f;
		Entry.Visual.CloudDensity = 0.019f;
		Entry.Visual.StormCloudFactor = 0.26f;
		Entry.Visual.CloudAlbedoColor = FLinearColor(0.86f, 0.90f, 0.96f, 0.36f);
		Entry.Visual.CloudTypeWeights = FLinearColor(1.05f, 1.25f, 0.78f, 0.22f);
		Entry.Visual.CloudPhaseControls = FLinearColor(0.46f, -0.18f, 0.46f, 1.0f);
		Entry.Visual.CloudMultiscatterControls = FLinearColor(0.80f, 0.38f, 0.44f, 1.0f);
		Entry.Visual.CloudNoiseStrength = FLinearColor(0.88f, 0.28f, 0.11f, 2.45f);
		Entry.Visual.CloudBottomAltitudeKm = 1.3f;
		Entry.Visual.CloudLayerHeightKm = 5.5f;
		Entry.Visual.FogDensity = 0.014f;
		Entry.Visual.SecondFogDensity = 0.010f;
		Entry.Visual.FogHeightFalloff = 0.016f;
		Entry.Visual.FogMaxOpacity = 0.90f;
		Entry.Visual.FogStartDistance = 750.0f;
		Entry.Visual.VolumetricFogExtinctionScale = 1.30f;
		Entry.Visual.VolumetricFogScatteringDistribution = 0.18f;
		Entry.Visual.VolumetricFogDistance = 13500.0f;
		Entry.Visual.FogAlbedoColor = FLinearColor(0.86f, 0.90f, 0.96f, 1.0f);
		Entry.Visual.LocalFogIntensityScale = 0.85f;
		Entry.Visual.GroundFogDensity = 0.011f;
		Entry.Visual.SnowIntensity = 0.75f;
		Entry.Visual.TargetWetness = 0.15f;
		Entry.Visual.TargetSnowAccumulation = 0.85f;
		Entry.Visual.ExposureBiasOffset = 0.06f;
		Entry.Visual.SaturationScale = 0.88f;
		Entry.Visual.ContrastScale = 0.98f;
		Entry.Visual.WhiteTempK = 6180.0f;
		Entry.Visual.BloomIntensity = 0.32f;
		Entry.Visual.LocalExposureHighlightContrast = 0.82f;
		Entry.Visual.LocalExposureShadowContrast = 0.82f;

		Entry.Wind.BaseSpeedMps = 4.2f;
		Entry.Wind.GustSpeedAddMps = 3.0f;
		Entry.Wind.GustFrequencyHz = 0.09f;
		Entry.Wind.DirectionVarianceDeg = 22.0f;
		Entry.Wind.Turbulence = 0.45f;

		Entry.Atmosphere.TemperatureOffsetC = -13.5f;
		Entry.Atmosphere.Humidity = 0.82f;
		Entry.Atmosphere.BarometricPressureHPa = 1004.0f;
		Entry.Atmosphere.VisibilityDistanceMeters = 320.0f;
		Entry.Atmosphere.AmbientNoiseLevel = 0.28f;
		Entry.Atmosphere.ScentDispersionScale = 0.85f;
		Entry.Atmosphere.TrackWashoutRatePerHour = 1.2f;
		Entry.Atmosphere.FootstepNoiseScale = 0.72f;

		AddRule(Entry, EHuntWeatherType::Overcast, 0.50f, 95.0f);
		AddRule(Entry, EHuntWeatherType::Clear, 0.25f, 120.0f);
		AddRule(Entry, EHuntWeatherType::Fog, 0.25f, 100.0f);
		Presets.Add(Entry);
	}
}

const FHuntWeatherPresetEntry* UHuntWeatherProfile::FindPreset(EHuntWeatherType InWeatherType) const
{
	for (const FHuntWeatherPresetEntry& Entry : Presets)
	{
		if (Entry.WeatherType == InWeatherType)
		{
			return &Entry;
		}
	}
	return Presets.IsEmpty() ? nullptr : &Presets[0];
}

float UHuntWeatherProfile::EvaluateBaseDiurnalTemperatureC(float InTimeOfDayHours) const
{
	const float WrappedHours = FMath::Fmod(FMath::Fmod(InTimeOfDayHours, 24.0f) + 24.0f, 24.0f);
	// Realistic continental diurnal curve: minimum near 05:00, maximum near 15:00.
	const float PhaseRad = (WrappedHours - 15.0f) * (UE_TWO_PI / 24.0f);
	const float CosineNorm = 0.5f * (1.0f + FMath::Cos(PhaseRad));
	return FMath::Lerp(BaseNightLowTempC, BaseDayHighTempC, CosineNorm);
}

#if WITH_EDITOR
EDataValidationResult UHuntWeatherProfile::IsDataValid(FDataValidationContext& Context) const
{
	const EDataValidationResult SuperResult = Super::IsDataValid(Context);
	bool bHasError = (SuperResult == EDataValidationResult::Invalid);

	if (Presets.IsEmpty())
	{
		Context.AddError(FText::FromString(TEXT("UHuntWeatherProfile requires at least one weather preset.")));
		return EDataValidationResult::Invalid;
	}

	TSet<EHuntWeatherType> SeenTypes;
	for (const FHuntWeatherPresetEntry& Entry : Presets)
	{
		if (SeenTypes.Contains(Entry.WeatherType))
		{
			Context.AddError(FText::FromString(FString::Printf(
				TEXT("Duplicate weather preset for %s."),
				HuntWeather::LexToString(Entry.WeatherType))));
			bHasError = true;
		}
		SeenTypes.Add(Entry.WeatherType);

		if (Entry.MaxDurationRealSeconds < Entry.MinDurationRealSeconds)
		{
			Context.AddError(FText::FromString(FString::Printf(
				TEXT("Preset %s has MaxDurationRealSeconds < MinDurationRealSeconds."),
				HuntWeather::LexToString(Entry.WeatherType))));
			bHasError = true;
		}

		float TotalWeight = 0.0f;
		for (const FHuntWeatherTransitionRule& Rule : Entry.Transitions)
		{
			TotalWeight += FMath::Max(0.0f, Rule.Weight);
			if (Rule.TransitionDurationSeconds <= 0.0f)
			{
				Context.AddError(FText::FromString(FString::Printf(
					TEXT("Preset %s has non-positive TransitionDurationSeconds."),
					HuntWeather::LexToString(Entry.WeatherType))));
				bHasError = true;
			}
		}

		if (bEnableDynamicWeatherByDefault && Entry.Transitions.Num() > 0 && TotalWeight <= KINDA_SMALL_NUMBER)
		{
			Context.AddWarning(FText::FromString(FString::Printf(
				TEXT("Preset %s transitions have zero total weight."),
				HuntWeather::LexToString(Entry.WeatherType))));
		}
	}

	if (!SeenTypes.Contains(DefaultStartWeather))
	{
		Context.AddError(FText::FromString(FString::Printf(
			TEXT("DefaultStartWeather (%s) is not present in Presets."),
			HuntWeather::LexToString(DefaultStartWeather))));
		bHasError = true;
	}

	for (const FHuntWeatherPresetEntry& Entry : Presets)
	{
		for (const FHuntWeatherTransitionRule& Rule : Entry.Transitions)
		{
			if (!SeenTypes.Contains(Rule.TargetWeather))
			{
				Context.AddError(FText::FromString(FString::Printf(
					TEXT("Preset %s transitions to missing weather preset %s."),
					HuntWeather::LexToString(Entry.WeatherType),
					HuntWeather::LexToString(Rule.TargetWeather))));
				bHasError = true;
			}
		}
	}

	if (BaseDayHighTempC < BaseNightLowTempC)
	{
		Context.AddWarning(FText::FromString(TEXT("BaseDayHighTempC is lower than BaseNightLowTempC.")));
	}

	return bHasError ? EDataValidationResult::Invalid : EDataValidationResult::Valid;
}
#endif
