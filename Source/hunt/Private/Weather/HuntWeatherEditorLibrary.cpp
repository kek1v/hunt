// Copyright Epic Games, Inc. All Rights Reserved.

#include "Weather/HuntWeatherEditorLibrary.h"

#if WITH_EDITOR
#include "Debug/HuntLogChannels.h"
#include "Materials/MaterialInterface.h"
#include "NiagaraEditorUtilities.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraScript.h"
#include "NiagaraSpriteRendererProperties.h"
#include "NiagaraSystem.h"

namespace
{
	void TunePrecipitationRapidIterationParams(FVersionedNiagaraEmitterData& EmitterData, bool bIsRain)
	{
		TArray<UNiagaraScript*> Scripts;
		EmitterData.GetScripts(Scripts, false, true);

		for (UNiagaraScript* Script : Scripts)
		{
			if (!Script)
			{
				continue;
			}

			TArray<FNiagaraVariable> Vars;
			Script->RapidIterationParameters.GetParameters(Vars);
			for (const FNiagaraVariable& Var : Vars)
			{
				const FString Name = Var.GetName().ToString();
				const FNiagaraTypeDefinition& Type = Var.GetType();
				UE_LOG(LogHuntWorld, Verbose, TEXT("[WeatherNiagara] Param %s (%s)"), *Name, *Type.GetName());

				if (Type == FNiagaraTypeDefinition::GetFloatDef())
				{
					if (Name.EndsWith(TEXT(".SpawnRate")))
					{
						Script->RapidIterationParameters.SetParameterValue<float>(bIsRain ? 950.0f : 520.0f, Var, false);
					}
					else if (Name.EndsWith(TEXT(".Lifetime")) || Name.EndsWith(TEXT(".Lifetime Min")))
					{
						Script->RapidIterationParameters.SetParameterValue<float>(bIsRain ? 0.65f : 4.2f, Var, false);
					}
					else if (Name.EndsWith(TEXT(".Lifetime Max")))
					{
						Script->RapidIterationParameters.SetParameterValue<float>(bIsRain ? 1.15f : 6.4f, Var, false);
					}
					else if (Name.EndsWith(TEXT(".Uniform Sprite Size")) || Name.EndsWith(TEXT(".Uniform Sprite Size Min")))
					{
						// Rain uses a 1:14 thin streak UV mask in M_HuntRainDrop, so 30..48 cm yields crisp ~2.5x42 cm streaks.
						Script->RapidIterationParameters.SetParameterValue<float>(bIsRain ? 30.0f : 2.2f, Var, false);
					}
					else if (Name.EndsWith(TEXT(".Uniform Sprite Size Max")))
					{
						Script->RapidIterationParameters.SetParameterValue<float>(bIsRain ? 48.0f : 4.0f, Var, false);
					}
					else if (Name.EndsWith(TEXT(".Sphere Radius")))
					{
						Script->RapidIterationParameters.SetParameterValue<float>(bIsRain ? 1150.0f : 1300.0f, Var, false);
					}
					else if (Name.EndsWith(TEXT(".Aerodynamic Drag")) || Name.EndsWith(TEXT(".Drag")))
					{
						Script->RapidIterationParameters.SetParameterValue<float>(bIsRain ? 0.04f : 1.5f, Var, false);
					}
					else if (Name.EndsWith(TEXT(".Wind Speed Scale")))
					{
						Script->RapidIterationParameters.SetParameterValue<float>(bIsRain ? 1.0f : 0.45f, Var, false);
					}
					else if (Name.EndsWith(TEXT(".Noise Strength")))
					{
						Script->RapidIterationParameters.SetParameterValue<float>(bIsRain ? 12.0f : 90.0f, Var, false);
					}
				}
				else if (Type == FNiagaraTypeDefinition::GetVec2Def())
				{
					if (Name.Contains(TEXT("Sprite Size")) || Name.Contains(TEXT("SpriteSize")))
					{
						const FVector2f SizeVal = bIsRain ? FVector2f(36.0f, 36.0f) : FVector2f(3.2f, 3.2f);
						Script->RapidIterationParameters.SetParameterValue<FVector2f>(SizeVal, Var, false);
					}
				}
				else if (Type == FNiagaraTypeDefinition::GetVec3Def())
				{
					if (Name.EndsWith(TEXT(".Box Size")) || Name.EndsWith(TEXT(".BoxSize")))
					{
						const FVector3f BoxVal = bIsRain ? FVector3f(2200.0f, 2200.0f, 550.0f) : FVector3f(2400.0f, 2400.0f, 750.0f);
						Script->RapidIterationParameters.SetParameterValue<FVector3f>(BoxVal, Var, false);
					}
					else if (Name.EndsWith(TEXT(".Gravity")) || Name.EndsWith(TEXT(".Gravity Force")))
					{
						const FVector3f GravVal = bIsRain ? FVector3f(0.0f, 0.0f, -2600.0f) : FVector3f(0.0f, 0.0f, -55.0f);
						Script->RapidIterationParameters.SetParameterValue<FVector3f>(GravVal, Var, false);
					}
					else if (Name.EndsWith(TEXT(".Wind Speed")) || Name.EndsWith(TEXT(".Wind Velocity")) || Name.EndsWith(TEXT(".Wind Force")))
					{
						const FVector3f WindVal = bIsRain ? FVector3f(260.0f, 0.0f, -1550.0f) : FVector3f(85.0f, 35.0f, -95.0f);
						Script->RapidIterationParameters.SetParameterValue<FVector3f>(WindVal, Var, false);
					}
				}
			}
		}
	}
}

bool UHuntWeatherEditorLibrary::ConfigurePrecipitationSystem(
	UNiagaraSystem* InSystem,
	UMaterialInterface* InSpriteMaterial,
	bool bInIsRain)
{
	if (!InSystem || !InSpriteMaterial)
	{
		return false;
	}

	const TCHAR* TemplatePath = bInIsRain
		? TEXT("/Niagara/DefaultAssets/Templates/Emitters/BlowingParticles.BlowingParticles")
		: TEXT("/Niagara/DefaultAssets/Templates/Emitters/HangingParticulates.HangingParticulates");

	UNiagaraEmitter* TemplateEmitter = LoadObject<UNiagaraEmitter>(nullptr, TemplatePath);
	if (!TemplateEmitter)
	{
		UE_LOG(LogHuntWorld, Error, TEXT("Missing UE Niagara emitter template '%s'."), TemplatePath);
		return false;
	}

	InSystem->Modify();

	// Remove any existing emitters so rebuilds are cleanly idempotent.
	TSet<FGuid> ExistingIds;
	for (const FNiagaraEmitterHandle& Handle : InSystem->GetEmitterHandles())
	{
		ExistingIds.Add(Handle.GetId());
	}
	if (!ExistingIds.IsEmpty())
	{
		InSystem->RemoveEmitterHandlesById(ExistingIds);
	}

	const FGuid AddedId = FNiagaraEditorUtilities::AddEmitterToSystem(
		*InSystem,
		*TemplateEmitter,
		TemplateEmitter->GetExposedVersion().VersionGuid,
		true);

	if (!AddedId.IsValid())
	{
		UE_LOG(LogHuntWorld, Error, TEXT("AddEmitterToSystem failed for '%s'."), *InSystem->GetPathName());
		return false;
	}

	const FBox PrecipBounds(FVector(-2200.0, -2200.0, -1500.0), FVector(2200.0, 2200.0, 1500.0));
	InSystem->bFixedBounds = true;
	InSystem->SetFixedBounds(PrecipBounds);

	for (FNiagaraEmitterHandle& Handle : InSystem->GetEmitterHandles())
	{
		Handle.SetName(bInIsRain ? FName(TEXT("HuntRainStreaks")) : FName(TEXT("HuntSnowFlakes")), *InSystem);
		if (FVersionedNiagaraEmitterData* EmitterData = Handle.GetEmitterData())
		{
			EmitterData->SimTarget = ENiagaraSimTarget::CPUSim;
			EmitterData->CalculateBoundsMode = ENiagaraEmitterCalculateBoundMode::Fixed;
			EmitterData->FixedBounds = PrecipBounds;

			for (UNiagaraRendererProperties* Renderer : EmitterData->GetRenderers())
			{
				if (UNiagaraSpriteRendererProperties* SpriteRenderer = Cast<UNiagaraSpriteRendererProperties>(Renderer))
				{
					SpriteRenderer->Modify();
					SpriteRenderer->Material = InSpriteMaterial;
					SpriteRenderer->bCastShadows = false;
					SpriteRenderer->bSubImageBlend = false;
					SpriteRenderer->SubImageSize = FVector2D(1.0, 1.0);
					SpriteRenderer->FacingMode = ENiagaraSpriteFacingMode::FaceCamera;
					SpriteRenderer->Alignment = bInIsRain
						? ENiagaraSpriteAlignment::VelocityAligned
						: ENiagaraSpriteAlignment::Unaligned;
				}
			}

			TunePrecipitationRapidIterationParams(*EmitterData, bInIsRain);
		}
	}

	InSystem->RequestCompile(true);
	InSystem->WaitForCompilationComplete(false, false);
	InSystem->MarkPackageDirty();

	UE_LOG(
		LogHuntWorld,
		Log,
		TEXT("Configured precipitation Niagara system '%s' (%s) with material '%s'."),
		*InSystem->GetPathName(),
		bInIsRain ? TEXT("Rain") : TEXT("Snow"),
		*InSpriteMaterial->GetPathName());
	return true;
}
#endif
