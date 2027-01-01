// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameUserSettings.h"
#include "HuntGameUserSettings.generated.h"

/** Primary spatial/temporal upscaling method selected by the user. */
UENUM(BlueprintType)
enum class EHuntUpscalerMethod : uint8
{
	Off UMETA(DisplayName = "Off (Native TAA)"),
	TSR UMETA(DisplayName = "Unreal TSR"),
	DLSS UMETA(DisplayName = "NVIDIA DLSS"),
	FSR UMETA(DisplayName = "AMD FSR")
};

/** Quality tier for NVIDIA DLSS Super Resolution / DLAA. */
UENUM(BlueprintType)
enum class EHuntDLSSQualityMode : uint8
{
	Auto UMETA(DisplayName = "Auto"),
	DLAA UMETA(DisplayName = "DLAA (100%)"),
	Quality UMETA(DisplayName = "Quality"),
	Balanced UMETA(DisplayName = "Balanced"),
	Performance UMETA(DisplayName = "Performance"),
	UltraPerformance UMETA(DisplayName = "Ultra Performance")
};

/** NVIDIA DLSS Super Resolution model generation / NGX preset selection (r.NGX.DLSS.Preset). */
UENUM(BlueprintType)
enum class EHuntDLSSVersion : uint8
{
	Auto UMETA(DisplayName = "Auto (SDK Default)"),
	DLSS3_PresetE UMETA(DisplayName = "DLSS 3.x CNN (Preset E)"),
	DLSS3_PresetF UMETA(DisplayName = "DLSS 3.x CNN (Preset F)"),
	DLSS4_PresetJ UMETA(DisplayName = "DLSS 4.0 Transformer (Preset J)"),
	DLSS4_PresetK UMETA(DisplayName = "DLSS 4.0 Transformer (Preset K)"),
	DLSS45_PresetL UMETA(DisplayName = "DLSS 4.5 Transformer v2 (Preset L)"),
	DLSS45_PresetM UMETA(DisplayName = "DLSS 4.5 Transformer v2 (Preset M)")
};

/** NVIDIA DLSS Ray Reconstruction model preset selection (r.NGX.DLSSRR.Preset). */
UENUM(BlueprintType)
enum class EHuntDLSSRRVersion : uint8
{
	Auto UMETA(DisplayName = "Auto (SDK Default)"),
	PresetD UMETA(DisplayName = "RR Transformer (Preset D)"),
	PresetE UMETA(DisplayName = "RR Transformer + DoF (Preset E)"),
	PresetF UMETA(DisplayName = "RR 2.0 Default (Preset F)")
};

/** AMD FidelityFX Super Resolution version / provider selection. */
UENUM(BlueprintType)
enum class EHuntFSRVersion : uint8
{
	Auto UMETA(DisplayName = "Auto"),
	FSR2 UMETA(DisplayName = "FSR 2.x"),
	FSR3 UMETA(DisplayName = "FSR 3.1"),
	FSR4 UMETA(DisplayName = "FSR 4")
};

/** Quality tier for AMD FidelityFX Super Resolution (matches FidelityFX QualityMode 0..4). */
UENUM(BlueprintType)
enum class EHuntFSRQualityMode : uint8
{
	NativeAA UMETA(DisplayName = "Native AA (100%)"),
	Quality UMETA(DisplayName = "Quality"),
	Balanced UMETA(DisplayName = "Balanced"),
	Performance UMETA(DisplayName = "Performance"),
	UltraPerformance UMETA(DisplayName = "Ultra Performance")
};

/** Quality tier for Unreal Engine Temporal Super Resolution (TSR). */
UENUM(BlueprintType)
enum class EHuntTSRQualityMode : uint8
{
	Native UMETA(DisplayName = "Native (100%)"),
	Quality UMETA(DisplayName = "Quality"),
	Balanced UMETA(DisplayName = "Balanced"),
	Performance UMETA(DisplayName = "Performance"),
	UltraPerformance UMETA(DisplayName = "Ultra Performance"),
	Custom UMETA(DisplayName = "Custom")
};

/** Project user settings extending UGameUserSettings with display, upscaling (DLSS/FSR/TSR), input, and grass settings. */
UCLASS(Config = GameUserSettings)
class HUNT_API UHuntGameUserSettings : public UGameUserSettings
{
	GENERATED_BODY()

public:
	static constexpr float MinMouseSensitivity = 0.10f;
	static constexpr float MaxMouseSensitivity = 4.00f;
	static constexpr float DefaultMouseSensitivity = 1.00f;
	static constexpr float MouseSensitivityStep = 0.05f;

	static constexpr int32 MinGrassDistanceQuality = 0;
	static constexpr int32 MaxGrassDistanceQuality = 4;
	static constexpr int32 DefaultGrassDistanceQuality = 3;

	static constexpr float MinSharpness = 0.00f;
	static constexpr float MaxSharpness = 1.00f;
	static constexpr float SharpnessStep = 0.05f;
	static constexpr float DefaultDLSSSharpness = 0.00f;
	static constexpr float DefaultFSRSharpness = 0.20f;

	static constexpr float MinTSRScreenPercentage = 35.0f;
	static constexpr float MaxTSRScreenPercentage = 100.0f;
	static constexpr float TSRScreenPercentageStep = 5.0f;
	static constexpr float DefaultTSRScreenPercentage = 67.0f;

	static float ClampMouseSensitivity(float InValue);
	static int32 ClampGrassDistanceQuality(int32 InQuality);
	static float ClampSharpness(float InValue);
	static float ClampTSRScreenPercentage(float InPercentage);
	static float GetGrassCullDistanceScaleForQuality(int32 InQuality);
	static float GetNaniteMaxPixelsPerEdgeForQuality(int32 InViewDistanceQuality);
	static float GetLumenReflectionMaxRoughnessForQuality(int32 InReflectionQuality);

	/** Maps EHuntDLSSVersion to the corresponding r.NGX.DLSS.Preset CVar integer value. */
	static int32 GetNGXDLSSPresetCVarValue(EHuntDLSSVersion InVersion);

	/** Maps EHuntDLSSRRVersion to the corresponding r.NGX.DLSSRR.Preset CVar integer value. */
	static int32 GetNGXDLSSRRPresetCVarValue(EHuntDLSSRRVersion InVersion);

	/** Returns the target render screen percentage for the given DLSS quality mode and display resolution. */
	static float GetDLSSScreenPercentageForQuality(EHuntDLSSQualityMode InQualityMode, FIntPoint InDisplayResolution);

	/** Returns the target render screen percentage for the given FSR quality mode. */
	static float GetFSRScreenPercentageForQuality(EHuntFSRQualityMode InQualityMode);

	/** Returns the target render screen percentage for the given TSR quality mode and custom percentage. */
	static float GetTSRScreenPercentageForQuality(EHuntTSRQualityMode InQualityMode, float InCustomPercentage);

	/** Enumerates sorted, deduplicated display resolutions for the current monitor/RHI plus safe fallbacks. */
	static TArray<FIntPoint> GetSupportedDisplayResolutions(EWindowMode::Type InWindowMode, FIntPoint InCurrentResolution = FIntPoint::ZeroValue);

	/** Sanitizes a requested display resolution against valid bounds and desktop metrics. */
	static FIntPoint ResolveSafeDisplayResolution(FIntPoint InRequestedResolution, EWindowMode::Type InWindowMode);

	/** Returns true when the NVIDIA DLSS plugin is present and enabled in the project. */
	static bool IsDLSSPluginInstalled();

	/** Returns true when NVIDIA DLSS Super Resolution is supported by the active GPU/driver/RHI. */
	static bool IsDLSSSupported();

	/** Returns true when NVIDIA DLSS Ray Reconstruction is supported by the active GPU/driver/RHI. */
	static bool IsDLSSRRSupported();

	/** Returns the installed NVIDIA DLSS plugin version string (e.g. "8.9.1-NGX310.9.16"). */
	static FString GetDLSSPluginVersionString();

	/** Returns true when any AMD FidelityFX FSR runtime plugin CVars are registered. */
	static bool IsFSRPluginAvailable();

	/** Returns true when the requested AMD FSR generation is exposed by an installed FSR plugin. */
	static bool IsFSRVersionAvailable(EHuntFSRVersion InVersion);

	/** Returns true when AMD FidelityFX Frame Interpolation (FSR Frame Generation) is available. */
	static bool IsFSRFrameGenerationAvailable();

	/** Returns a short version/status string for the detected AMD FSR plugin, or empty if none is installed. */
	static FString GetFSRPluginVersionString();

	/** Returns the active game user settings cast to UHuntGameUserSettings, or nullptr if unavailable. */
	UFUNCTION(BlueprintPure, Category = "Hunt|Settings")
	static UHuntGameUserSettings* GetHuntGameUserSettings();

	/** Returns the mouse look sensitivity multiplier when not aiming (hip-fire). */
	UFUNCTION(BlueprintPure, Category = "Hunt|Settings")
	float GetMouseSensitivity() const { return MouseSensitivity; }

	/** Sets the mouse look sensitivity multiplier when not aiming (hip-fire). */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Settings")
	void SetMouseSensitivity(float InSensitivity);

	/** Returns the mouse look sensitivity multiplier while aiming down sights / through scope. */
	UFUNCTION(BlueprintPure, Category = "Hunt|Settings")
	float GetAimMouseSensitivity() const { return AimMouseSensitivity; }

	/** Sets the mouse look sensitivity multiplier while aiming down sights / through scope. */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Settings")
	void SetAimMouseSensitivity(float InSensitivity);

	/** Returns the grass draw distance preset index (0 = Low .. 4 = Cinematic). */
	UFUNCTION(BlueprintPure, Category = "Hunt|Settings")
	int32 GetGrassDistanceQuality() const { return GrassDistanceQuality; }

	/** Sets the grass draw distance preset index (0 = Low .. 4 = Cinematic). */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Settings")
	void SetGrassDistanceQuality(int32 InQuality);

	/** Returns the grass.CullDistanceScale multiplier corresponding to GrassDistanceQuality. */
	UFUNCTION(BlueprintPure, Category = "Hunt|Settings")
	float GetGrassCullDistanceScale() const;

	/** Returns the active upscaling method (Off / TSR / DLSS / FSR). */
	UFUNCTION(BlueprintPure, Category = "Hunt|Settings|Upscaling")
	EHuntUpscalerMethod GetUpscalerMethod() const { return UpscalerMethod; }

	/** Sets the active upscaling method (Off / TSR / DLSS / FSR). */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Settings|Upscaling")
	void SetUpscalerMethod(EHuntUpscalerMethod InMethod);

	/** Returns the DLSS quality mode. */
	UFUNCTION(BlueprintPure, Category = "Hunt|Settings|Upscaling")
	EHuntDLSSQualityMode GetDLSSQualityMode() const { return DLSSQualityMode; }

	/** Sets the DLSS quality mode. */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Settings|Upscaling")
	void SetDLSSQualityMode(EHuntDLSSQualityMode InQualityMode);

	/** Returns the selected DLSS model generation / preset. */
	UFUNCTION(BlueprintPure, Category = "Hunt|Settings|Upscaling")
	EHuntDLSSVersion GetDLSSVersion() const { return DLSSVersion; }

	/** Sets the selected DLSS model generation / preset. */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Settings|Upscaling")
	void SetDLSSVersion(EHuntDLSSVersion InVersion);

	/** Returns the post-process sharpness used with DLSS (0.00 - 1.00). */
	UFUNCTION(BlueprintPure, Category = "Hunt|Settings|Upscaling")
	float GetDLSSSharpness() const { return DLSSSharpness; }

	/** Sets the post-process sharpness used with DLSS (0.00 - 1.00). */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Settings|Upscaling")
	void SetDLSSSharpness(float InSharpness);

	/** Returns whether DLSS internal auto-exposure is enabled. */
	UFUNCTION(BlueprintPure, Category = "Hunt|Settings|Upscaling")
	bool IsDLSSAutoExposureEnabled() const { return bDLSSAutoExposure; }

	/** Sets whether DLSS internal auto-exposure is enabled. */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Settings|Upscaling")
	void SetDLSSAutoExposureEnabled(bool bInEnabled);

	/** Returns whether DLSS Ray Reconstruction is requested. */
	UFUNCTION(BlueprintPure, Category = "Hunt|Settings|Upscaling")
	bool IsDLSSRayReconstructionEnabled() const { return bDLSSRayReconstruction; }

	/** Sets whether DLSS Ray Reconstruction is requested. */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Settings|Upscaling")
	void SetDLSSRayReconstructionEnabled(bool bInEnabled);

	/** Returns the selected DLSS Ray Reconstruction preset. */
	UFUNCTION(BlueprintPure, Category = "Hunt|Settings|Upscaling")
	EHuntDLSSRRVersion GetDLSSRRVersion() const { return DLSSRRVersion; }

	/** Sets the selected DLSS Ray Reconstruction preset. */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Settings|Upscaling")
	void SetDLSSRRVersion(EHuntDLSSRRVersion InVersion);

	/** Returns the selected AMD FSR version / provider. */
	UFUNCTION(BlueprintPure, Category = "Hunt|Settings|Upscaling")
	EHuntFSRVersion GetFSRVersion() const { return FSRVersion; }

	/** Sets the selected AMD FSR version / provider. */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Settings|Upscaling")
	void SetFSRVersion(EHuntFSRVersion InVersion);

	/** Returns the selected AMD FSR quality mode. */
	UFUNCTION(BlueprintPure, Category = "Hunt|Settings|Upscaling")
	EHuntFSRQualityMode GetFSRQualityMode() const { return FSRQualityMode; }

	/** Sets the selected AMD FSR quality mode. */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Settings|Upscaling")
	void SetFSRQualityMode(EHuntFSRQualityMode InQualityMode);

	/** Returns the RCAS sharpening strength used with AMD FSR (0.00 - 1.00). */
	UFUNCTION(BlueprintPure, Category = "Hunt|Settings|Upscaling")
	float GetFSRSharpness() const { return FSRSharpness; }

	/** Sets the RCAS sharpening strength used with AMD FSR (0.00 - 1.00). */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Settings|Upscaling")
	void SetFSRSharpness(float InSharpness);

	/** Returns whether AMD FSR Frame Generation (Frame Interpolation) is requested. */
	UFUNCTION(BlueprintPure, Category = "Hunt|Settings|Upscaling")
	bool IsFSRFrameGenerationEnabled() const { return bFSRFrameGeneration; }

	/** Sets whether AMD FSR Frame Generation (Frame Interpolation) is requested. */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Settings|Upscaling")
	void SetFSRFrameGenerationEnabled(bool bInEnabled);

	/** Returns whether AMD FSR internal auto-exposure is enabled. */
	UFUNCTION(BlueprintPure, Category = "Hunt|Settings|Upscaling")
	bool IsFSRAutoExposureEnabled() const { return bFSRAutoExposure; }

	/** Sets whether AMD FSR internal auto-exposure is enabled. */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Settings|Upscaling")
	void SetFSRAutoExposureEnabled(bool bInEnabled);

	/** Returns the Unreal TSR quality preset. */
	UFUNCTION(BlueprintPure, Category = "Hunt|Settings|Upscaling")
	EHuntTSRQualityMode GetTSRQualityMode() const { return TSRQualityMode; }

	/** Sets the Unreal TSR quality preset. */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Settings|Upscaling")
	void SetTSRQualityMode(EHuntTSRQualityMode InQualityMode);

	/** Returns the custom TSR screen percentage (35 - 100%). */
	UFUNCTION(BlueprintPure, Category = "Hunt|Settings|Upscaling")
	float GetTSRScreenPercentage() const { return TSRScreenPercentage; }

	/** Sets the custom TSR screen percentage (35 - 100%). */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Settings|Upscaling")
	void SetTSRScreenPercentage(float InPercentage);

	/** Returns the active render scale percentage implied by the current upscaler and quality settings. */
	UFUNCTION(BlueprintPure, Category = "Hunt|Settings|Upscaling")
	float GetEffectiveUpscalerScreenPercentage() const;

	/** Safely applies screen resolution and window mode without resizing the Unreal Editor mainframe during PIE. */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Settings|Display")
	void ApplyDisplaySettings(bool bCheckForCommandLineOverrides = false);

	/** Pushes upscaler selection (Off / TSR / DLSS / FSR), version/presets, and sub-settings to live CVars. */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Settings|Upscaling")
	void ApplyUpscalingSettings() const;

	/** Pushes GrassDistanceQuality to the live grass.CullDistanceScale CVar. */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Settings")
	void ApplyGrassDistanceScale() const;

	/** Pushes custom non-ECVF_Scalability CVars (grass distance, Nanite edge budget, Lumen roughness, upscaling). */
	UFUNCTION(BlueprintCallable, Category = "Hunt|Settings")
	void ApplyCustomRenderCVars() const;

	/** Flushes console variable sinks while suppressing UE's blocking bForceSync grass rebuild. */
	static void FlushConsoleVariableSinksSafely();

	virtual void ApplyNonResolutionSettings() override;
	virtual void SetToDefaults() override;
	virtual void LoadSettings(bool bForceReload = false) override;

protected:
	void ApplyGrassDistanceScaleInternal(bool bFlushSinksIfChanged) const;
	void ApplyCustomRenderCVarsInternal(bool bFlushGrassSinkIfChanged) const;
	void SanitizeSettings();

	/** Un-aimed (hip-fire) mouse sensitivity multiplier saved to GameUserSettings.ini. */
	UPROPERTY(Config)
	float MouseSensitivity = DefaultMouseSensitivity;

	/** Aimed (ADS / scope) mouse sensitivity multiplier saved to GameUserSettings.ini. */
	UPROPERTY(Config)
	float AimMouseSensitivity = DefaultMouseSensitivity;

	/** Grass draw distance quality level (0 = 1.0x, 1 = 1.5x, 2 = 2.0x, 3 = 2.5x, 4 = 3.25x). */
	UPROPERTY(Config)
	int32 GrassDistanceQuality = DefaultGrassDistanceQuality;

	/** Active upscaler method saved to GameUserSettings.ini. */
	UPROPERTY(Config)
	EHuntUpscalerMethod UpscalerMethod = EHuntUpscalerMethod::DLSS;

	/** NVIDIA DLSS quality tier. */
	UPROPERTY(Config)
	EHuntDLSSQualityMode DLSSQualityMode = EHuntDLSSQualityMode::Quality;

	/** NVIDIA DLSS model generation / preset (defaults to Preset K matching DefaultEngine.ini). */
	UPROPERTY(Config)
	EHuntDLSSVersion DLSSVersion = EHuntDLSSVersion::DLSS4_PresetK;

	/** Optional post-process sharpness when using DLSS (0.00 - 1.00). */
	UPROPERTY(Config)
	float DLSSSharpness = DefaultDLSSSharpness;

	/** Enables DLSS internal auto-exposure (r.NGX.DLSS.AutoExposure). */
	UPROPERTY(Config)
	bool bDLSSAutoExposure = true;

	/** Requests DLSS Ray Reconstruction denoiser when supported (r.NGX.DLSS.DenoiserMode). */
	UPROPERTY(Config)
	bool bDLSSRayReconstruction = false;

	/** Selected DLSS Ray Reconstruction preset (r.NGX.DLSSRR.Preset). */
	UPROPERTY(Config)
	EHuntDLSSRRVersion DLSSRRVersion = EHuntDLSSRRVersion::Auto;

	/** Selected AMD FSR version / provider (Auto / FSR 2.x / FSR 3.1 / FSR 4). */
	UPROPERTY(Config)
	EHuntFSRVersion FSRVersion = EHuntFSRVersion::Auto;

	/** Selected AMD FSR quality preset (Native AA .. Ultra Performance). */
	UPROPERTY(Config)
	EHuntFSRQualityMode FSRQualityMode = EHuntFSRQualityMode::Quality;

	/** RCAS sharpening strength for AMD FSR (0.00 - 1.00). */
	UPROPERTY(Config)
	float FSRSharpness = DefaultFSRSharpness;

	/** Requests AMD FSR Frame Generation / Frame Interpolation when supported (r.FidelityFX.FI.Enabled). */
	UPROPERTY(Config)
	bool bFSRFrameGeneration = false;

	/** Enables AMD FSR internal auto-exposure. */
	UPROPERTY(Config)
	bool bFSRAutoExposure = true;

	/** Selected Unreal TSR quality preset. */
	UPROPERTY(Config)
	EHuntTSRQualityMode TSRQualityMode = EHuntTSRQualityMode::Quality;

	/** Custom render resolution percentage when TSRQualityMode is Custom (35 - 100%). */
	UPROPERTY(Config)
	float TSRScreenPercentage = DefaultTSRScreenPercentage;
};
