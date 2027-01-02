#include "GlobalShader.h"
#include "Misc/CoreDelegates.h"
#include "Modules/ModuleManager.h"
#include "PostProcess/PostProcessMaterialInputs.h"
#include "RenderGraphBuilder.h"
#include "RenderUtils.h"
#include "RHIStaticStates.h"
#include "SceneViewExtension.h"
#include "ScreenPass.h"

namespace HuntRendering
{
static TAutoConsoleVariable<int32> CVarStabilizeFoliage(
	TEXT("hunt.Foliage.Stabilize"), 1,
	TEXT("Stabilize subpixel foliage after temporal upscaling."),
	ECVF_RenderThreadSafe);

class FStabilizeFoliagePS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FStabilizeFoliagePS);
	SHADER_USE_PARAMETER_STRUCT(FStabilizeFoliagePS, FGlobalShader);

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_STRUCT_REF(FViewUniformShaderParameters, View)
		SHADER_PARAMETER_RDG_UNIFORM_BUFFER(FSceneTextureUniformParameters, SceneTextures)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D, CurrentColor)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D, PreviousColor)
		SHADER_PARAMETER_SAMPLER(SamplerState, HistorySampler)
		SHADER_PARAMETER(FIntPoint, InputMin)
		SHADER_PARAMETER(FIntPoint, OutputMin)
		SHADER_PARAMETER(FIntPoint, OutputSize)
		SHADER_PARAMETER(uint32, HasHistory)
		SHADER_PARAMETER(uint32, CameraMoving)
		RENDER_TARGET_BINDING_SLOTS()
	END_SHADER_PARAMETER_STRUCT()

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return IsFeatureLevelSupported(Parameters.Platform, ERHIFeatureLevel::SM5)
			&& !IsForwardShadingEnabled(Parameters.Platform);
	}
};

IMPLEMENT_GLOBAL_SHADER(FStabilizeFoliagePS, "/Project/Private/StabilizeFoliage.usf", "MainPS", SF_Pixel);

class FFoliageViewExtension final : public FSceneViewExtensionBase
{
public:
	using FSceneViewExtensionBase::FSceneViewExtensionBase;

	void SubscribeToPostProcessingPass(EPostProcessingPass Pass, const FSceneView& View,
		FPostProcessingPassDelegateArray& Callbacks, bool bPassEnabled) override
	{
		if (Pass != EPostProcessingPass::Tonemap || !bPassEnabled || !View.bIsGameView ||
			!View.State || View.bIsSceneCapture || View.bIsPlanarReflection || View.Family->Views.Num() != 1 ||
			View.GetFeatureLevel() < ERHIFeatureLevel::SM5 || IsForwardShadingEnabled(View.GetShaderPlatform()))
		{
			return;
		}

		// Compare the physical camera, independent of the upscaler's changing sample positions.
		const FMatrix& WorldToView = View.ViewMatrices.GetWorldToView();
		const FMatrix& Projection = View.ViewMatrices.GetViewToClipNoAA();
		const bool bContinuous = CVarStabilizeFoliage.GetValueOnRenderThread() && !View.bCameraCut &&
			View.GetViewKey() == LastViewKey && View.Family->FrameCounter == LastFrame + 1 &&
			Projection.Equals(LastProjection, 1.e-6);
		const bool bCameraMoving = !WorldToView.Equals(LastWorldToView, 1.e-6);
		LastViewKey = View.GetViewKey();
		LastFrame = View.Family->FrameCounter;
		LastWorldToView = WorldToView;
		LastProjection = Projection;

		if (!bContinuous)
		{
			History.SafeRelease();
			return;
		}
		Callbacks.Add(FPostProcessingPassDelegate::CreateRaw(this, &FFoliageViewExtension::Stabilize, bCameraMoving));
	}

private:
	FScreenPassTexture Stabilize(FRDGBuilder& GraphBuilder, const FSceneView& View,
		const FPostProcessMaterialInputs& Inputs, bool bCameraMoving)
	{
		const FScreenPassTexture Color = FScreenPassTexture::CopyFromSlice(
			GraphBuilder, Inputs.GetInput(EPostProcessMaterialInput::SceneColor));
		FScreenPassRenderTarget Output = Inputs.OverrideOutput;
		if (!Output.IsValid())
		{
			Output = FScreenPassRenderTarget::CreateFromInput(GraphBuilder, Color,
				ERenderTargetLoadAction::ENoAction, TEXT("Hunt.FoliageColor"));
		}

		const FIntPoint Extent = Output.Texture->Desc.Extent;
		const bool bReuse = History.IsValid() && History->GetDesc().Extent == Extent &&
			HistoryRect == Output.ViewRect;
		FRDGTextureRef NextHistory = GraphBuilder.CreateTexture(FRDGTextureDesc::Create2D(
			Extent, PF_FloatRGBA, FClearValueBinding::None, TexCreate_RenderTargetable | TexCreate_ShaderResource),
			TEXT("Hunt.FoliageHistory"));

		auto* Parameters = GraphBuilder.AllocParameters<FStabilizeFoliagePS::FParameters>();
		Parameters->View = View.ViewUniformBuffer;
		Parameters->SceneTextures = Inputs.SceneTextures.SceneTextures;
		Parameters->CurrentColor = Color.Texture;
		Parameters->PreviousColor = bReuse ? GraphBuilder.RegisterExternalTexture(History) : Color.Texture;
		Parameters->HistorySampler = TStaticSamplerState<SF_Bilinear, AM_Clamp, AM_Clamp, AM_Clamp>::GetRHI();
		Parameters->HasHistory = bReuse;
		Parameters->CameraMoving = bCameraMoving;
		Parameters->InputMin = Color.ViewRect.Min;
		Parameters->OutputMin = Output.ViewRect.Min;
		Parameters->OutputSize = Output.ViewRect.Size();
		Parameters->RenderTargets[0] = Output.GetRenderTargetBinding();
		Parameters->RenderTargets[1] = FRenderTargetBinding(NextHistory, ERenderTargetLoadAction::ENoAction);

		TShaderMapRef<FStabilizeFoliagePS> Shader(GetGlobalShaderMap(View.GetShaderPlatform()));
		AddDrawScreenPass(GraphBuilder, RDG_EVENT_NAME("Hunt Stabilize Foliage"), View,
			FScreenPassTextureViewport(Output), FScreenPassTextureViewport(Color), Shader, Parameters);
		HistoryRect = Output.ViewRect;
		GraphBuilder.QueueTextureExtraction(NextHistory, &History);
		return Output;
	}

	TRefCountPtr<IPooledRenderTarget> History;
	FIntRect HistoryRect = FIntRect(0, 0, 0, 0);
	FMatrix LastWorldToView = FMatrix::Identity;
	FMatrix LastProjection = FMatrix::Identity;
	uint64 LastFrame = 0;
	uint32 LastViewKey = 0;
};
}

class FHuntRenderingModule final : public IModuleInterface
{
public:
	void StartupModule() override
	{
		// Global shaders register at PostConfigInit. View extensions require a live engine.
		FCoreDelegates::GetOnPostEngineInit().AddRaw(this, &FHuntRenderingModule::RegisterExtension);
	}

	void ShutdownModule() override
	{
		FCoreDelegates::GetOnPostEngineInit().RemoveAll(this);
		Extension.Reset();
	}

private:
	void RegisterExtension()
	{
		if (FApp::CanEverRender() && !IsRunningCommandlet())
		{
			Extension = FSceneViewExtensions::NewExtension<HuntRendering::FFoliageViewExtension>();
		}
	}

	TSharedPtr<HuntRendering::FFoliageViewExtension, ESPMode::ThreadSafe> Extension;
};

IMPLEMENT_MODULE(FHuntRenderingModule, HuntRendering)
