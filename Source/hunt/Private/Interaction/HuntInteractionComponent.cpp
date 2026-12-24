// Copyright Epic Games, Inc. All Rights Reserved.

#include "Interaction/HuntInteractionComponent.h"
#include "Camera/CameraComponent.h"
#include "CollisionQueryParams.h"
#include "CollisionShape.h"
#include "Debug/HuntLogChannels.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Controller.h"
#include "GameFramework/Pawn.h"
#include "Interaction/HuntInteractable.h"
#include "TimerManager.h"

UHuntInteractionComponent::UHuntInteractionComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	PrimaryComponentTick.bStartWithTickEnabled = false;
}

void UHuntInteractionComponent::BeginPlay()
{
	Super::BeginPlay();

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().SetTimer(
			FocusTraceTimerHandle,
			this,
			&ThisClass::PerformFocusTrace,
			TraceIntervalSeconds,
			true,
			0.05f);
	}
}

void UHuntInteractionComponent::EndPlay(const EEndPlayReason::Type InEndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(FocusTraceTimerHandle);
	}

	SetFocusedTarget(nullptr, FText::GetEmpty());
	Super::EndPlay(InEndPlayReason);
}

bool UHuntInteractionComponent::TryInteract()
{
	PerformFocusTrace();

	AActor* TargetActor = FocusedActor.Get();
	AActor* OwnerActor = GetOwner();
	if (!TargetActor || !OwnerActor || !TargetActor->GetClass()->ImplementsInterface(UHuntInteractable::StaticClass()))
	{
		return false;
	}

	if (!IHuntInteractable::Execute_CanInteract(TargetActor, OwnerActor))
	{
		SetFocusedTarget(nullptr, FText::GetEmpty());
		return false;
	}

	IHuntInteractable::Execute_Interact(TargetActor, OwnerActor);
	UE_LOG(LogHuntWorld, Log, TEXT("%s interacted with %s."), *OwnerActor->GetName(), *TargetActor->GetName());
	OnInteractionExecuted.Broadcast(TargetActor);

	PerformFocusTrace();
	return true;
}

void UHuntInteractionComponent::PerformFocusTrace()
{
	UWorld* World = GetWorld();
	AActor* OwnerActor = GetOwner();
	if (!World || !OwnerActor)
	{
		SetFocusedTarget(nullptr, FText::GetEmpty());
		return;
	}

	FVector TraceStart = FVector::ZeroVector;
	FVector TraceEnd = FVector::ZeroVector;
	if (!ResolveViewRay(TraceStart, TraceEnd))
	{
		SetFocusedTarget(nullptr, FText::GetEmpty());
		return;
	}

	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(HuntInteractionTrace), false, OwnerActor);

	FHitResult LineHit;
	const bool bLineBlocked = World->LineTraceSingleByChannel(LineHit, TraceStart, TraceEnd, TraceChannel, QueryParams);
	if (bLineBlocked)
	{
		AActor* HitActor = LineHit.GetActor();
		if (HitActor && HitActor->GetClass()->ImplementsInterface(UHuntInteractable::StaticClass()) &&
			IHuntInteractable::Execute_CanInteract(HitActor, OwnerActor))
		{
			SetFocusedTarget(HitActor, IHuntInteractable::Execute_GetInteractionPrompt(HitActor, OwnerActor));
			return;
		}
	}

	if (FallbackSphereRadius > KINDA_SMALL_NUMBER)
	{
		const FVector SweepEnd = bLineBlocked ? LineHit.ImpactPoint : TraceEnd;
		FHitResult SweepHit;
		const bool bSweepBlocked = World->SweepSingleByChannel(
			SweepHit,
			TraceStart,
			SweepEnd,
			FQuat::Identity,
			TraceChannel,
			FCollisionShape::MakeSphere(FallbackSphereRadius),
			QueryParams);

		if (bSweepBlocked)
		{
			AActor* HitActor = SweepHit.GetActor();
			if (HitActor && HitActor->GetClass()->ImplementsInterface(UHuntInteractable::StaticClass()) &&
				IHuntInteractable::Execute_CanInteract(HitActor, OwnerActor))
			{
				SetFocusedTarget(HitActor, IHuntInteractable::Execute_GetInteractionPrompt(HitActor, OwnerActor));
				return;
			}
		}
	}

	SetFocusedTarget(nullptr, FText::GetEmpty());
}

bool UHuntInteractionComponent::ResolveViewRay(FVector& OutStart, FVector& OutEnd) const
{
	const AActor* OwnerActor = GetOwner();
	if (!OwnerActor)
	{
		return false;
	}

	const UCameraComponent* ActiveCamera = nullptr;
	const UCameraComponent* FallbackCamera = nullptr;
	TInlineComponentArray<UCameraComponent*> CameraComponents(OwnerActor);
	for (const UCameraComponent* CameraComp : CameraComponents)
	{
		if (!FallbackCamera)
		{
			FallbackCamera = CameraComp;
		}
		if (CameraComp && CameraComp->IsActive())
		{
			ActiveCamera = CameraComp;
			break;
		}
	}

	if (!ActiveCamera)
	{
		ActiveCamera = FallbackCamera;
	}

	if (ActiveCamera)
	{
		OutStart = ActiveCamera->GetComponentLocation();
		const FVector ViewDir = ActiveCamera->GetForwardVector();
		const float ForwardOffset = FMath::Max(0.0f, static_cast<float>(FVector::DotProduct(OwnerActor->GetActorLocation() - OutStart, ViewDir)));
		OutEnd = OutStart + ViewDir * (InteractionDistance + ForwardOffset);
		return true;
	}

	if (const APawn* OwnerPawn = Cast<APawn>(OwnerActor))
	{
		if (const AController* Controller = OwnerPawn->GetController())
		{
			FVector ViewLocation = FVector::ZeroVector;
			FRotator ViewRotation = FRotator::ZeroRotator;
			Controller->GetPlayerViewPoint(ViewLocation, ViewRotation);
			OutStart = ViewLocation;
			OutEnd = OutStart + ViewRotation.Vector() * InteractionDistance;
			return true;
		}
	}

	return false;
}

void UHuntInteractionComponent::SetFocusedTarget(AActor* InNewActor, const FText& InNewPrompt)
{
	const bool bActorChanged = (FocusedActor.Get() != InNewActor);
	const bool bPromptChanged = !FocusedPrompt.EqualTo(InNewPrompt);
	if (!bActorChanged && !bPromptChanged)
	{
		return;
	}

	FocusedActor = InNewActor;
	FocusedPrompt = InNewActor ? InNewPrompt : FText::GetEmpty();
	OnFocusedInteractableChanged.Broadcast(FocusedActor.Get(), FocusedPrompt);
}
