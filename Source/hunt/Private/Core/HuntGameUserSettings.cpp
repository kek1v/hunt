// Copyright Epic Games, Inc. All Rights Reserved.

#include "Core/HuntGameUserSettings.h"

#include "DLSSLibrary.h"
#include "DynamicRHI.h"
#include "Engine/Engine.h"
#include "HAL/IConsoleManager.h"
#include "Interfaces/IPluginManager.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Modules/ModuleManager.h"

namespace HuntUserSettingsInternal
{
	void SetCVarInt(const TCHAR* Name, int32 Value)
	{
		if (IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(Name))
		{
			CVar->Set(Value, ECVF_SetByGameOverride);
		}
	}

	void SetCVarFloat(const TCHAR* Name, float Value)
	{
		if (IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(Name))
		{
			CVar->Set(Value, ECVF_SetByGameOverride);
		}
	}

	bool HasCVar(const TCHAR* Name)
	{
		return IConsoleManager::Get().FindConsoleVariable(Name) != nullptr;
	}

	bool CanQueryDLSSRuntime()
	{
		return GEngine != nullptr
			&& FApp::CanEverRender()
			&& FModuleManager::Get().IsModuleLoaded(TEXT("DLSS"))
			&& FModuleManager::Get().IsModuleLoaded(TEXT("DLSSBlueprint"));
	}

	UDLSSMode ToPluginDLSSMode(EHuntDLSSQualityMode InQualityMode)
	{
		switch (InQualityMode)
		{
		case EHuntDLSSQualityMode::Auto: return UDLSSMode::Auto;
		case EHuntDLSSQualityMode::DLAA: return UDLSSMode::DLAA;
		case EHuntDLSSQualityMode::Quality: return UDLSSMode::Quality;
		case EHuntDLSSQualityMode::Balanced: return UDLSSMode::Balanced;
		case EHuntDLSSQualityMode::Performance: return UDLSSMode::Performance;
		case EHuntDLSSQualityMode::UltraPerformance: return UDLSSMode::UltraPerformance;
		default: return UDLSSMode::Quality;
		}
	}

	void DisableAllFSRCvars()
	{
		SetCVarInt(TEXT("r.FidelityFX.FSR.Enabled"), 0);
		SetCVarInt(TEXT("r.FidelityFX.FSR3.Enabled"), 0);
		SetCVarInt(TEXT("r.FidelityFX.FSR2.Enabled"), 0);
		SetCVarInt(TEXT("r.FidelityFX.FI.Enabled"), 0);
	}

	void DisableAllDLSSCvars()
	{
		if (CanQueryDLSSRuntime() && UDLSSLibrary::IsDLSSRREnabled())
		{
			UDLSSLibrary::EnableDLSSRR(false);
		}
		SetCVarInt(TEXT("r.NGX.DLSS.DenoiserMode"), 0);
		SetCVarInt(TEXT("r.NGX.DLSS.Enable"), 0);
	}

	template <typename EnumType>
	EnumType ClampEnumValue(EnumType InValue, EnumType InMaxValid, EnumType InFallback)
	{
		const uint8 Raw = static_cast<uint8>(InValue);
		return Raw <= static_cast<uint8>(InMaxValid) ? InValue : InFallback;
	}

	/**
	 * Temporarily disables synchronous landscape grass spawning (grass.Enable = 0) while
	 * flushing console variable sinks.
	 *
	 * In UE 5.9, GrassCVarSinkFunction() calls ULandscapeSubsystem::RegenerateGrass with
	 * .bFlushGrass = true, .bForceSync = true whenever grass.CullDistanceScale,
	 * grass.densityScale, r.DetailMode, or r.Nanite changes.
	 * If a map is loaded with zero streaming/rendered cameras (Frame 0 startup, headless
	 * -NullRHI tests, or pre-render worlds), ALandscapeProxy::UpdateGrass() treats every
	 * loaded landscape tile as distance 0.0 and synchronously generates grass across the
	 * entire 32x32 km world, causing 100+ GB RAM OOM. Even with a live camera, bForceSync
	 * stalls the Game Thread. With grass.Enable temporarily 0, RegenerateGrass() still
	 * flushes stale grass instances and updates GrassCVarSinkFunction()'s cached values,
	 * while ULandscapeSubsystem::Tick() streams grass back in asynchronously around real
	 * cameras once grass.Enable is restored.
	 */
	struct FScopedDeferSyncLandscapeGrassRebuild
	{
		static const FName& GetOverrideTag()
		{
			static const FName OverrideTag(TEXT("HuntDeferSyncGrassRebuild"));
			return OverrideTag;
		}

		IConsoleVariable* GrassEnableCVar = nullptr;
		int32 PreviousGrassEnable = 1;
		bool bUsedTempOverride = false;
		bool bUsedCurrentPriorityOverride = false;

		FScopedDeferSyncLandscapeGrassRebuild()
		{
			GrassEnableCVar = IConsoleManager::Get().FindConsoleVariable(TEXT("grass.Enable"));
			if (!GrassEnableCVar)
			{
				return;
			}

			PreviousGrassEnable = GrassEnableCVar->GetInt();
			if (PreviousGrassEnable == 0)
			{
				return;
			}

			const EConsoleVariableFlags CurrentSetBy =
				static_cast<EConsoleVariableFlags>(GrassEnableCVar->GetFlags() & ECVF_SetByMask);
			if (CurrentSetBy < ECVF_SetByConsole)
			{
				GrassEnableCVar->Set(
					0,
					static_cast<EConsoleVariableFlags>(ECVF_SetByTemp | ECVF_Set_NoSinkCall_Unsafe),
					GetOverrideTag());
				bUsedTempOverride = true;
			}
			else
			{
				GrassEnableCVar->SetWithCurrentPriority(0);
				bUsedCurrentPriorityOverride = true;
			}
		}

		~FScopedDeferSyncLandscapeGrassRebuild()
		{
			if (!GrassEnableCVar)
			{
				return;
			}

			if (bUsedTempOverride)
			{
				GrassEnableCVar->Unset(
					static_cast<EConsoleVariableFlags>(ECVF_SetByTemp | ECVF_Set_NoSinkCall_Unsafe),
					GetOverrideTag());
			}
			else if (bUsedCurrentPriorityOverride)
			{
				GrassEnableCVar->SetWithCurrentPriority(PreviousGrassEnable);
			}
		}
	};
}

float UHuntGameUserSettings::ClampMouseSensitivity(float InValue)
{
	const float Clamped = FMath::Clamp(InValue, MinMouseSensitivity, MaxMouseSensitivity);
	return FMath::RoundToFloat(Clamped * 100.0f) / 100.0f;
}

int32 UHuntGameUserSettings::ClampGrassDistanceQuality(int32 InQuality)
{
	return FMath::Clamp(InQuality, MinGrassDistanceQuality, MaxGrassDistanceQuality);
}

float UHuntGameUserSettings::ClampSharpness(float InValue)
{
	const float Clamped = FMath::Clamp(InValue, MinSharpness, MaxSharpness);
	return FMath::RoundToFloat(Clamped * 100.0f) / 100.0f;
}

float UHuntGameUserSettings::ClampTSRScreenPercentage(float InPercentage)
{
	return FMath::RoundToFloat(FMath::Clamp(InPercentage, MinTSRScreenPercentage, MaxTSRScreenPercentage));
}

float UHuntGameUserSettings::GetGrassCullDistanceScaleForQuality(int32 InQuality)
{
	static constexpr float Scales[5] = { 1.00f, 1.50f, 2.00f, 2.50f, 3.25f };
	return Scales[ClampGrassDistanceQuality(InQuality)];
}

float UHuntGameUserSettings::GetNaniteMaxPixelsPerEdgeForQuality(int32 InViewDistanceQuality)
{
	static constexpr float EdgePixels[5] = { 3.00f, 2.25f, 1.75f, 1.50f, 1.00f };
	return EdgePixels[FMath::Clamp(InViewDistanceQuality, 0, 4)];
}

float UHuntGameUserSettings::GetLumenReflectionMaxRoughnessForQuality(int32 InReflectionQuality)
{
	static constexpr float MaxRoughness[5] = { 0.15f, 0.15f, 0.20f, 0.25f, 0.40f };
	return MaxRoughness[FMath::Clamp(InReflectionQuality, 0, 4)];
}

int32 UHuntGameUserSettings::GetNGXDLSSPresetCVarValue(EHuntDLSSVersion InVersion)
{
	switch (InVersion)
	{
	case EHuntDLSSVersion::Auto: return 0;
	case EHuntDLSSVersion::DLSS3_PresetE: return 5;
	case EHuntDLSSVersion::DLSS3_PresetF: return 6;
	case EHuntDLSSVersion::DLSS4_PresetJ: return 10;
	case EHuntDLSSVersion::DLSS4_PresetK: return 11;
	case EHuntDLSSVersion::DLSS45_PresetL: return 12;
	case EHuntDLSSVersion::DLSS45_PresetM: return 13;
	default: return 11;
	}
}

int32 UHuntGameUserSettings::GetNGXDLSSRRPresetCVarValue(EHuntDLSSRRVersion InVersion)
{
	switch (InVersion)
	{
	case EHuntDLSSRRVersion::Auto: return 0;
	case EHuntDLSSRRVersion::PresetD: return 4;
	case EHuntDLSSRRVersion::PresetE: return 5;
	case EHuntDLSSRRVersion::PresetF: return 6;
	default: return 0;
	}
}

float UHuntGameUserSettings::GetDLSSScreenPercentageForQuality(EHuntDLSSQualityMode InQualityMode, FIntPoint InDisplayResolution)
{
	const FIntPoint EffectiveRes = (InDisplayResolution.X > 0 && InDisplayResolution.Y > 0)
		? InDisplayResolution
		: FIntPoint(1920, 1080);

	if (HuntUserSettingsInternal::CanQueryDLSSRuntime() && UDLSSLibrary::IsDLSSSupported())
	{
		bool bIsSupported = false;
		float OptimalScreenPercentage = 0.0f;
		bool bIsFixedScreenPercentage = false;
		float MinScreenPercentage = 33.3333f;
		float MaxScreenPercentage = 100.0f;
		float OptimalSharpness = 0.0f;

		UDLSSLibrary::GetDLSSModeInformation(
			HuntUserSettingsInternal::ToPluginDLSSMode(InQualityMode),
			FVector2D(static_cast<double>(EffectiveRes.X), static_cast<double>(EffectiveRes.Y)),
			bIsSupported,
			OptimalScreenPercentage,
			bIsFixedScreenPercentage,
			MinScreenPercentage,
			MaxScreenPercentage,
			OptimalSharpness);

		if (OptimalScreenPercentage >= 30.0f && OptimalScreenPercentage <= 100.0f)
		{
			return OptimalScreenPercentage;
		}
	}

	switch (InQualityMode)
	{
	case EHuntDLSSQualityMode::Auto:
	{
		const int64 PixelCount = static_cast<int64>(EffectiveRes.X) * static_cast<int64>(EffectiveRes.Y);
		if (PixelCount >= 3840LL * 2160LL)
		{
			return 50.0f;
		}
		if (PixelCount >= 2560LL * 1440LL)
		{
			return 58.0f;
		}
		return 66.6667f;
	}
	case EHuntDLSSQualityMode::DLAA: return 100.0f;
	case EHuntDLSSQualityMode::Quality: return 66.6667f;
	case EHuntDLSSQualityMode::Balanced: return 58.0f;
	case EHuntDLSSQualityMode::Performance: return 50.0f;
	case EHuntDLSSQualityMode::UltraPerformance: return 33.3333f;
	default: return 66.6667f;
	}
}

float UHuntGameUserSettings::GetFSRScreenPercentageForQuality(EHuntFSRQualityMode InQualityMode)
{
	switch (InQualityMode)
	{
	case EHuntFSRQualityMode::NativeAA: return 100.0f;
	case EHuntFSRQualityMode::Quality: return 66.6667f;
	case EHuntFSRQualityMode::Balanced: return 58.8235f;
	case EHuntFSRQualityMode::Performance: return 50.0f;
	case EHuntFSRQualityMode::UltraPerformance: return 33.3333f;
	default: return 66.6667f;
	}
}

float UHuntGameUserSettings::GetTSRScreenPercentageForQuality(EHuntTSRQualityMode InQualityMode, float InCustomPercentage)
{
	switch (InQualityMode)
	{
	case EHuntTSRQualityMode::Native: return 100.0f;
	case EHuntTSRQualityMode::Quality: return 66.6667f;
	case EHuntTSRQualityMode::Balanced: return 58.0f;
	case EHuntTSRQualityMode::Performance: return 50.0f;
	case EHuntTSRQualityMode::UltraPerformance: return 33.3333f;
	case EHuntTSRQualityMode::Custom: return ClampTSRScreenPercentage(InCustomPercentage);
	default: return 66.6667f;
	}
}

TArray<FIntPoint> UHuntGameUserSettings::GetSupportedDisplayResolutions(EWindowMode::Type InWindowMode, FIntPoint InCurrentResolution)
{
	TArray<FIntPoint> Resolutions;
	const bool bCanQueryRHI = FApp::CanEverRender()
		&& GDynamicRHI != nullptr
		&& FCString::Stricmp(GDynamicRHI->GetName(), TEXT("Null")) != 0;

	if (bCanQueryRHI)
	{
		if (InWindowMode == EWindowMode::Windowed)
		{
			UKismetSystemLibrary::GetConvenientWindowedResolutions(Resolutions);
		}
		else
		{
			UKismetSystemLibrary::GetSupportedFullscreenResolutions(Resolutions);
		}
	}

	FIntPoint DesktopRes = FIntPoint::ZeroValue;
	if (const UGameUserSettings* Settings = UGameUserSettings::GetGameUserSettings())
	{
		DesktopRes = Settings->GetDesktopResolution();
	}

	// Filter to practical desktop UI resolutions while keeping common presets available in headless/test runs.
	Resolutions.RemoveAll([](const FIntPoint& Res)
	{
		return Res.X < 1280 || Res.Y < 720;
	});

	static const FIntPoint StandardPresets[] = {
		FIntPoint(1280, 720),
		FIntPoint(1600, 900),
		FIntPoint(1920, 1080),
		FIntPoint(2560, 1080),
		FIntPoint(2560, 1440),
		FIntPoint(3440, 1440),
		FIntPoint(3840, 2160)
	};

	if (Resolutions.IsEmpty())
	{
		for (const FIntPoint& Preset : StandardPresets)
		{
			if (DesktopRes.X <= 0 || DesktopRes.Y <= 0 || (Preset.X <= DesktopRes.X && Preset.Y <= DesktopRes.Y))
			{
				Resolutions.AddUnique(Preset);
			}
		}
	}

	if (DesktopRes.X >= 1280 && DesktopRes.Y >= 720)
	{
		Resolutions.AddUnique(DesktopRes);
	}
	if (InCurrentResolution.X >= 640 && InCurrentResolution.Y >= 480)
	{
		Resolutions.AddUnique(InCurrentResolution);
	}
	if (Resolutions.IsEmpty())
	{
		Resolutions.Add(FIntPoint(1920, 1080));
	}

	// Deduplicate and sort ascending by width, then height.
	TArray<FIntPoint> UniqueResolutions;
	UniqueResolutions.Reserve(Resolutions.Num());
	for (const FIntPoint& Res : Resolutions)
	{
		UniqueResolutions.AddUnique(Res);
	}
	UniqueResolutions.Sort([](const FIntPoint& A, const FIntPoint& B)
	{
		return A.X != B.X ? (A.X < B.X) : (A.Y < B.Y);
	});
	return UniqueResolutions;
}

FIntPoint UHuntGameUserSettings::ResolveSafeDisplayResolution(FIntPoint InRequestedResolution, EWindowMode::Type InWindowMode)
{
	if (InRequestedResolution.X >= 640 && InRequestedResolution.Y >= 480)
	{
		return InRequestedResolution;
	}

	if (const UGameUserSettings* Settings = UGameUserSettings::GetGameUserSettings())
	{
		const FIntPoint DesktopRes = Settings->GetDesktopResolution();
		if (DesktopRes.X >= 640 && DesktopRes.Y >= 480)
		{
			return DesktopRes;
		}
	}

	return FIntPoint(1920, 1080);
}

bool UHuntGameUserSettings::IsDLSSPluginInstalled()
{
	const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("DLSS"));
	return Plugin.IsValid() && Plugin->IsEnabled();
}

bool UHuntGameUserSettings::IsDLSSSupported()
{
	return HuntUserSettingsInternal::CanQueryDLSSRuntime() && UDLSSLibrary::IsDLSSSupported();
}

bool UHuntGameUserSettings::IsDLSSRRSupported()
{
	return HuntUserSettingsInternal::CanQueryDLSSRuntime() && UDLSSLibrary::IsDLSSRRSupported();
}

FString UHuntGameUserSettings::GetDLSSPluginVersionString()
{
	if (const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("DLSS")))
	{
		const FPluginDescriptor& Descriptor = Plugin->GetDescriptor();
		if (!Descriptor.VersionName.IsEmpty())
		{
			return Descriptor.VersionName;
		}
	}
	return FString();
}

bool UHuntGameUserSettings::IsFSRPluginAvailable()
{
	using namespace HuntUserSettingsInternal;
	return HasCVar(TEXT("r.FidelityFX.FSR.Enabled"))
		|| HasCVar(TEXT("r.FidelityFX.FSR3.Enabled"))
		|| HasCVar(TEXT("r.FidelityFX.FSR2.Enabled"));
}

bool UHuntGameUserSettings::IsFSRVersionAvailable(EHuntFSRVersion InVersion)
{
	using namespace HuntUserSettingsInternal;
	switch (InVersion)
	{
	case EHuntFSRVersion::Auto:
		return IsFSRPluginAvailable();
	case EHuntFSRVersion::FSR4:
		return HasCVar(TEXT("r.FidelityFX.FSR.RequestProvider"))
			|| HasCVar(TEXT("r.FidelityFX.FSR4.RequestProvider"))
			|| HasCVar(TEXT("r.FidelityFX.FSR.Enabled"));
	case EHuntFSRVersion::FSR3:
		return HasCVar(TEXT("r.FidelityFX.FSR3.Enabled"))
			|| HasCVar(TEXT("r.FidelityFX.FSR.RequestProvider"))
			|| HasCVar(TEXT("r.FidelityFX.FSR.Enabled"));
	case EHuntFSRVersion::FSR2:
		return HasCVar(TEXT("r.FidelityFX.FSR2.Enabled"));
	default:
		return false;
	}
}

bool UHuntGameUserSettings::IsFSRFrameGenerationAvailable()
{
	return HuntUserSettingsInternal::HasCVar(TEXT("r.FidelityFX.FI.Enabled"));
}

FString UHuntGameUserSettings::GetFSRPluginVersionString()
{
	static const TCHAR* CandidatePluginNames[] = {
		TEXT("FSR"),
		TEXT("FSR4"),
		TEXT("FSR3"),
		TEXT("FSR2"),
		TEXT("FidelityFX")
	};
	for (const TCHAR* PluginName : CandidatePluginNames)
	{
		if (const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(PluginName))
		{
			if (Plugin->IsEnabled())
			{
				const FPluginDescriptor& Descriptor = Plugin->GetDescriptor();
				return !Descriptor.VersionName.IsEmpty()
					? FString::Printf(TEXT("%s %s"), PluginName, *Descriptor.VersionName)
					: FString(PluginName);
			}
		}
	}

	if (HuntUserSettingsInternal::HasCVar(TEXT("r.FidelityFX.FSR.Enabled")))
	{
		return TEXT("FSR 3/4 Unified");
	}
	if (HuntUserSettingsInternal::HasCVar(TEXT("r.FidelityFX.FSR3.Enabled")))
	{
		return TEXT("FSR 3.x");
	}
	if (HuntUserSettingsInternal::HasCVar(TEXT("r.FidelityFX.FSR2.Enabled")))
	{
		return TEXT("FSR 2.x");
	}
	return FString();
}

UHuntGameUserSettings* UHuntGameUserSettings::GetHuntGameUserSettings()
{
	return Cast<UHuntGameUserSettings>(UGameUserSettings::GetGameUserSettings());
}

void UHuntGameUserSettings::SetMouseSensitivity(float InSensitivity)
{
	MouseSensitivity = ClampMouseSensitivity(InSensitivity);
}

void UHuntGameUserSettings::SetAimMouseSensitivity(float InSensitivity)
{
	AimMouseSensitivity = ClampMouseSensitivity(InSensitivity);
}

void UHuntGameUserSettings::SetGrassDistanceQuality(int32 InQuality)
{
	GrassDistanceQuality = ClampGrassDistanceQuality(InQuality);
}

float UHuntGameUserSettings::GetGrassCullDistanceScale() const
{
	return GetGrassCullDistanceScaleForQuality(GrassDistanceQuality);
}

void UHuntGameUserSettings::SetUpscalerMethod(EHuntUpscalerMethod InMethod)
{
	UpscalerMethod = HuntUserSettingsInternal::ClampEnumValue(InMethod, EHuntUpscalerMethod::FSR, EHuntUpscalerMethod::DLSS);
}

void UHuntGameUserSettings::SetDLSSQualityMode(EHuntDLSSQualityMode InQualityMode)
{
	DLSSQualityMode = HuntUserSettingsInternal::ClampEnumValue(InQualityMode, EHuntDLSSQualityMode::UltraPerformance, EHuntDLSSQualityMode::Quality);
}

void UHuntGameUserSettings::SetDLSSVersion(EHuntDLSSVersion InVersion)
{
	DLSSVersion = HuntUserSettingsInternal::ClampEnumValue(InVersion, EHuntDLSSVersion::DLSS45_PresetM, EHuntDLSSVersion::DLSS4_PresetK);
}

void UHuntGameUserSettings::SetDLSSSharpness(float InSharpness)
{
	DLSSSharpness = ClampSharpness(InSharpness);
}

void UHuntGameUserSettings::SetDLSSAutoExposureEnabled(bool bInEnabled)
{
	bDLSSAutoExposure = bInEnabled;
}

void UHuntGameUserSettings::SetDLSSRayReconstructionEnabled(bool bInEnabled)
{
	bDLSSRayReconstruction = bInEnabled;
}

void UHuntGameUserSettings::SetDLSSRRVersion(EHuntDLSSRRVersion InVersion)
{
	DLSSRRVersion = HuntUserSettingsInternal::ClampEnumValue(InVersion, EHuntDLSSRRVersion::PresetF, EHuntDLSSRRVersion::Auto);
}

void UHuntGameUserSettings::SetFSRVersion(EHuntFSRVersion InVersion)
{
	FSRVersion = HuntUserSettingsInternal::ClampEnumValue(InVersion, EHuntFSRVersion::FSR4, EHuntFSRVersion::Auto);
}

void UHuntGameUserSettings::SetFSRQualityMode(EHuntFSRQualityMode InQualityMode)
{
	FSRQualityMode = HuntUserSettingsInternal::ClampEnumValue(InQualityMode, EHuntFSRQualityMode::UltraPerformance, EHuntFSRQualityMode::Quality);
}

void UHuntGameUserSettings::SetFSRSharpness(float InSharpness)
{
	FSRSharpness = ClampSharpness(InSharpness);
}

void UHuntGameUserSettings::SetFSRFrameGenerationEnabled(bool bInEnabled)
{
	bFSRFrameGeneration = bInEnabled;
}

void UHuntGameUserSettings::SetFSRAutoExposureEnabled(bool bInEnabled)
{
	bFSRAutoExposure = bInEnabled;
}

void UHuntGameUserSettings::SetTSRQualityMode(EHuntTSRQualityMode InQualityMode)
{
	TSRQualityMode = HuntUserSettingsInternal::ClampEnumValue(InQualityMode, EHuntTSRQualityMode::Custom, EHuntTSRQualityMode::Quality);
}

void UHuntGameUserSettings::SetTSRScreenPercentage(float InPercentage)
{
	TSRScreenPercentage = ClampTSRScreenPercentage(InPercentage);
}

float UHuntGameUserSettings::GetEffectiveUpscalerScreenPercentage() const
{
	switch (UpscalerMethod)
	{
	case EHuntUpscalerMethod::Off:
		return 100.0f;
	case EHuntUpscalerMethod::TSR:
		return GetTSRScreenPercentageForQuality(TSRQualityMode, TSRScreenPercentage);
	case EHuntUpscalerMethod::DLSS:
		return GetDLSSScreenPercentageForQuality(DLSSQualityMode, GetScreenResolution());
	case EHuntUpscalerMethod::FSR:
		return GetFSRScreenPercentageForQuality(FSRQualityMode);
	default:
		return 100.0f;
	}
}

void UHuntGameUserSettings::ApplyDisplaySettings(bool bCheckForCommandLineOverrides)
{
	const EWindowMode::Type TargetWindowMode = GetFullscreenMode();
	const FIntPoint SafeResolution = ResolveSafeDisplayResolution(GetScreenResolution(), TargetWindowMode);
	SetScreenResolution(SafeResolution);

	// Never resize the Unreal Editor mainframe while running in PIE or a commandlet; standalone -game has GIsEditor == false.
	if (!GIsEditor && !IsRunningCommandlet() && FApp::CanEverRender())
	{
		ApplyResolutionSettings(bCheckForCommandLineOverrides);
	}
	ConfirmVideoMode();
}

void UHuntGameUserSettings::ApplyUpscalingSettings() const
{
	using namespace HuntUserSettingsInternal;

	// In PlayMaxFPS mode, screen percentage and upscaling overrides are controlled by the launch script.
	if (FParse::Param(FCommandLine::Get(), TEXT("HuntMaxFPS")))
	{
		return;
	}

	switch (UpscalerMethod)
	{
	case EHuntUpscalerMethod::Off:
	{
		DisableAllDLSSCvars();
		DisableAllFSRCvars();
		SetCVarInt(TEXT("r.AntiAliasingMethod"), 2);
		SetCVarInt(TEXT("r.TemporalAA.Upscaler"), 0);
		SetCVarInt(TEXT("r.TemporalAA.Upsampling"), 0);
		SetCVarFloat(TEXT("r.ScreenPercentage"), 100.0f);
		SetCVarFloat(TEXT("r.Tonemapper.Sharpen"), 0.0f);
		break;
	}
	case EHuntUpscalerMethod::TSR:
	{
		DisableAllDLSSCvars();
		DisableAllFSRCvars();
		SetCVarInt(TEXT("r.AntiAliasingMethod"), 4);
		SetCVarInt(TEXT("r.TemporalAA.Upscaler"), 1);
		SetCVarInt(TEXT("r.TemporalAA.Upsampling"), 1);
		SetCVarFloat(TEXT("r.ScreenPercentage"), GetTSRScreenPercentageForQuality(TSRQualityMode, TSRScreenPercentage));
		SetCVarFloat(TEXT("r.Tonemapper.Sharpen"), 0.0f);
		break;
	}
	case EHuntUpscalerMethod::DLSS:
	{
		DisableAllFSRCvars();

		const float TargetScreenPercentage = GetDLSSScreenPercentageForQuality(DLSSQualityMode, GetScreenResolution());
		const bool bRuntimeDLSSAvailable = CanQueryDLSSRuntime()
			? UDLSSLibrary::IsDLSSSupported()
			: (!FApp::CanEverRender() && HasCVar(TEXT("r.NGX.DLSS.Enable")));
		if (!bRuntimeDLSSAvailable)
		{
			// Graceful fallback to Unreal TSR on non-RTX hardware so render scale stays effective.
			DisableAllDLSSCvars();
			SetCVarInt(TEXT("r.AntiAliasingMethod"), 4);
			SetCVarInt(TEXT("r.TemporalAA.Upscaler"), 1);
			SetCVarInt(TEXT("r.TemporalAA.Upsampling"), 1);
			SetCVarFloat(TEXT("r.ScreenPercentage"), TargetScreenPercentage);
			SetCVarFloat(TEXT("r.Tonemapper.Sharpen"), DLSSSharpness);
			break;
		}

		SetCVarInt(TEXT("r.AntiAliasingMethod"), 2);
		SetCVarInt(TEXT("r.TemporalAA.Upscaler"), 1);
		SetCVarInt(TEXT("r.TemporalAA.Upsampling"), 1);
		SetCVarFloat(TEXT("r.ScreenPercentage"), TargetScreenPercentage);
		SetCVarInt(TEXT("r.NGX.DLSS.Preset"), GetNGXDLSSPresetCVarValue(DLSSVersion));
		SetCVarInt(TEXT("r.NGX.DLSS.AutoExposure"), bDLSSAutoExposure ? 1 : 0);
		SetCVarInt(TEXT("r.NGX.DLSSRR.Preset"), GetNGXDLSSRRPresetCVarValue(DLSSRRVersion));
		SetCVarFloat(TEXT("r.Tonemapper.Sharpen"), DLSSSharpness);

		if (CanQueryDLSSRuntime() && UDLSSLibrary::IsDLSSSupported())
		{
			UDLSSLibrary::EnableDLSS(true);
		}
		SetCVarInt(TEXT("r.NGX.DLSS.Enable"), 1);

		const bool bEnableRR = bDLSSRayReconstruction
			&& (CanQueryDLSSRuntime() ? UDLSSLibrary::IsDLSSRRSupported() : !FApp::CanEverRender());
		if (CanQueryDLSSRuntime() && UDLSSLibrary::IsDLSSRRSupported())
		{
			UDLSSLibrary::EnableDLSSRR(bEnableRR);
		}
		else if (CanQueryDLSSRuntime() && UDLSSLibrary::IsDLSSRREnabled())
		{
			UDLSSLibrary::EnableDLSSRR(false);
		}
		SetCVarInt(TEXT("r.NGX.DLSS.DenoiserMode"), bEnableRR ? 1 : 0);
		break;
	}
	case EHuntUpscalerMethod::FSR:
	{
		DisableAllDLSSCvars();
		DisableAllFSRCvars();

		const float TargetScreenPercentage = GetFSRScreenPercentageForQuality(FSRQualityMode);
		const int32 QualityIndex = static_cast<int32>(FSRQualityMode);
		const bool bSharpenOn = FSRSharpness > KINDA_SMALL_NUMBER;
		const bool bHasUnifiedFSR = HasCVar(TEXT("r.FidelityFX.FSR.Enabled"));
		const bool bHasFSR3 = HasCVar(TEXT("r.FidelityFX.FSR3.Enabled"));
		const bool bHasFSR2 = HasCVar(TEXT("r.FidelityFX.FSR2.Enabled"));

		if (bHasUnifiedFSR || bHasFSR3 || bHasFSR2)
		{
			SetCVarInt(TEXT("r.AntiAliasingMethod"), 2);
			SetCVarInt(TEXT("r.TemporalAA.Upscaler"), 1);
			SetCVarInt(TEXT("r.TemporalAA.Upsampling"), 1);
			SetCVarFloat(TEXT("r.ScreenPercentage"), TargetScreenPercentage);
			SetCVarFloat(TEXT("r.Tonemapper.Sharpen"), 0.0f);

			const bool bUseFSR2 = (FSRVersion == EHuntFSRVersion::FSR2 && bHasFSR2)
				|| (!bHasUnifiedFSR && !bHasFSR3 && bHasFSR2);
			const bool bUseStandaloneFSR3 = !bUseFSR2 && ((FSRVersion == EHuntFSRVersion::FSR3 && bHasFSR3 && !bHasUnifiedFSR)
				|| (!bHasUnifiedFSR && bHasFSR3));

			if (bUseFSR2)
			{
				SetCVarInt(TEXT("r.FidelityFX.FSR2.Enabled"), 1);
				SetCVarInt(TEXT("r.FidelityFX.FSR2.QualityMode"), QualityIndex);
				SetCVarInt(TEXT("r.FidelityFX.FSR2.Sharpen"), bSharpenOn ? 1 : 0);
				SetCVarFloat(TEXT("r.FidelityFX.FSR2.Sharpness"), FSRSharpness);
				SetCVarInt(TEXT("r.FidelityFX.FSR2.AutoExposure"), bFSRAutoExposure ? 1 : 0);
			}
			else if (bUseStandaloneFSR3)
			{
				SetCVarInt(TEXT("r.FidelityFX.FSR3.Enabled"), 1);
				SetCVarInt(TEXT("r.FidelityFX.FSR3.QualityMode"), QualityIndex);
				SetCVarInt(TEXT("r.FidelityFX.FSR3.Sharpen"), bSharpenOn ? 1 : 0);
				SetCVarFloat(TEXT("r.FidelityFX.FSR3.Sharpness"), FSRSharpness);
				SetCVarInt(TEXT("r.FidelityFX.FSR3.AutoExposure"), bFSRAutoExposure ? 1 : 0);
				SetCVarInt(TEXT("r.FidelityFX.FI.Enabled"), bFSRFrameGeneration ? 1 : 0);
			}
			else
			{
				const int32 RequestedProvider = (FSRVersion == EHuntFSRVersion::FSR3) ? 3
					: (FSRVersion == EHuntFSRVersion::FSR4 ? 4 : 0);
				SetCVarInt(TEXT("r.FidelityFX.FSR.RequestProvider"), RequestedProvider);
				SetCVarInt(TEXT("r.FidelityFX.FSR4.RequestProvider"), RequestedProvider);
				SetCVarInt(TEXT("r.FidelityFX.FSR.Enabled"), 1);
				SetCVarInt(TEXT("r.FidelityFX.FSR.QualityMode"), QualityIndex);
				SetCVarInt(TEXT("r.FidelityFX.FSR.Sharpen"), bSharpenOn ? 1 : 0);
				SetCVarFloat(TEXT("r.FidelityFX.FSR.Sharpness"), FSRSharpness);
				SetCVarInt(TEXT("r.FidelityFX.FSR.AutoExposure"), bFSRAutoExposure ? 1 : 0);
				SetCVarInt(TEXT("r.FidelityFX.FI.Enabled"), bFSRFrameGeneration ? 1 : 0);
			}
		}
		else
		{
			// No AMD FidelityFX FSR plugin is currently installed: fall back cleanly to Unreal TSR
			// at the selected FSR quality scale while keeping all FSR user settings persisted.
			SetCVarInt(TEXT("r.AntiAliasingMethod"), 4);
			SetCVarInt(TEXT("r.TemporalAA.Upscaler"), 1);
			SetCVarInt(TEXT("r.TemporalAA.Upsampling"), 1);
			SetCVarFloat(TEXT("r.ScreenPercentage"), TargetScreenPercentage);
			SetCVarFloat(TEXT("r.Tonemapper.Sharpen"), FSRSharpness);
		}
		break;
	}
	}
}

void UHuntGameUserSettings::FlushConsoleVariableSinksSafely()
{
	HuntUserSettingsInternal::FScopedDeferSyncLandscapeGrassRebuild GrassSyncGuard;
	IConsoleManager::Get().CallAllConsoleVariableSinks();
}

void UHuntGameUserSettings::ApplyGrassDistanceScaleInternal(bool bFlushSinksIfChanged) const
{
	if (IConsoleVariable* GrassCullCVar = IConsoleManager::Get().FindConsoleVariable(TEXT("grass.CullDistanceScale")))
	{
		const float TargetScale = GetGrassCullDistanceScale();
		const bool bValueChanged = !FMath::IsNearlyEqual(GrassCullCVar->GetFloat(), TargetScale, KINDA_SMALL_NUMBER);

		// Use ECVF_SetByGameOverride so user settings override DefaultEngine.ini [SystemSettings]
		// while still allowing interactive console overrides during debugging.
		GrassCullCVar->Set(TargetScale, ECVF_SetByGameOverride);

		if (bFlushSinksIfChanged && bValueChanged)
		{
			FlushConsoleVariableSinksSafely();
		}
	}
}

void UHuntGameUserSettings::ApplyGrassDistanceScale() const
{
	ApplyGrassDistanceScaleInternal(/*bFlushSinksIfChanged=*/true);
}

void UHuntGameUserSettings::ApplyCustomRenderCVarsInternal(bool bFlushGrassSinkIfChanged) const
{
	ApplyGrassDistanceScaleInternal(bFlushGrassSinkIfChanged);

	// In PlayMaxFPS mode, view distance, Lumen reflection, and screen percentage overrides are managed by the launch script.
	if (FParse::Param(FCommandLine::Get(), TEXT("HuntMaxFPS")))
	{
		return;
	}

	if (IConsoleVariable* NaniteEdgeCVar = IConsoleManager::Get().FindConsoleVariable(TEXT("r.Nanite.MaxPixelsPerEdge")))
	{
		NaniteEdgeCVar->Set(
			GetNaniteMaxPixelsPerEdgeForQuality(ScalabilityQuality.ViewDistanceQuality),
			ECVF_SetByGameOverride);
	}

	if (IConsoleVariable* ReflectionRoughnessCVar = IConsoleManager::Get().FindConsoleVariable(TEXT("r.Lumen.Reflections.MaxRoughnessToTrace")))
	{
		ReflectionRoughnessCVar->Set(
			GetLumenReflectionMaxRoughnessForQuality(ScalabilityQuality.ReflectionQuality),
			ECVF_SetByGameOverride);
	}

	ApplyUpscalingSettings();
}

void UHuntGameUserSettings::ApplyCustomRenderCVars() const
{
	ApplyCustomRenderCVarsInternal(/*bFlushGrassSinkIfChanged=*/true);
}

void UHuntGameUserSettings::ApplyNonResolutionSettings()
{
	// Suppress blocking bForceSync grass rebuilds across both Scalability::SetQualityLevels()
	// and ApplyCustomRenderCVars() sink flushes. Flushing sinks before returning ensures
	// GrassCVarSinkFunction() caches the saved grass.CullDistanceScale during UGameEngine::Init()
	// before any World Partition map loads (preventing Frame-0 zero-camera 100+ GB RAM OOM).
	HuntUserSettingsInternal::FScopedDeferSyncLandscapeGrassRebuild GrassSyncGuard;
	Super::ApplyNonResolutionSettings();
	ApplyCustomRenderCVarsInternal(/*bFlushGrassSinkIfChanged=*/false);
	IConsoleManager::Get().CallAllConsoleVariableSinks();
}

void UHuntGameUserSettings::SetToDefaults()
{
	Super::SetToDefaults();
	MouseSensitivity = DefaultMouseSensitivity;
	AimMouseSensitivity = DefaultMouseSensitivity;
	GrassDistanceQuality = DefaultGrassDistanceQuality;

	UpscalerMethod = EHuntUpscalerMethod::DLSS;
	DLSSQualityMode = EHuntDLSSQualityMode::Quality;
	DLSSVersion = EHuntDLSSVersion::DLSS4_PresetK;
	DLSSSharpness = DefaultDLSSSharpness;
	bDLSSAutoExposure = true;
	bDLSSRayReconstruction = false;
	DLSSRRVersion = EHuntDLSSRRVersion::Auto;

	FSRVersion = EHuntFSRVersion::Auto;
	FSRQualityMode = EHuntFSRQualityMode::Quality;
	FSRSharpness = DefaultFSRSharpness;
	bFSRFrameGeneration = false;
	bFSRAutoExposure = true;

	TSRQualityMode = EHuntTSRQualityMode::Quality;
	TSRScreenPercentage = DefaultTSRScreenPercentage;
}

void UHuntGameUserSettings::LoadSettings(bool bForceReload)
{
	Super::LoadSettings(bForceReload);
	SanitizeSettings();
}

void UHuntGameUserSettings::SanitizeSettings()
{
	MouseSensitivity = ClampMouseSensitivity(MouseSensitivity);
	AimMouseSensitivity = ClampMouseSensitivity(AimMouseSensitivity);
	GrassDistanceQuality = ClampGrassDistanceQuality(GrassDistanceQuality);

	SetUpscalerMethod(UpscalerMethod);
	SetDLSSQualityMode(DLSSQualityMode);
	SetDLSSVersion(DLSSVersion);
	SetDLSSSharpness(DLSSSharpness);
	SetDLSSRRVersion(DLSSRRVersion);

	SetFSRVersion(FSRVersion);
	SetFSRQualityMode(FSRQualityMode);
	SetFSRSharpness(FSRSharpness);

	SetTSRQualityMode(TSRQualityMode);
	SetTSRScreenPercentage(TSRScreenPercentage);
}
