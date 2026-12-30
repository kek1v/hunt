#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "HuntRangeTarget.generated.h"

class UStaticMeshComponent;
class USoundBase;
struct FHuntShotResult;

/** The range plate faces local -X. Its origin is the centre of the scoring face. */
UCLASS()
class HUNT_API AHuntRangeTarget : public AActor
{
	GENERATED_BODY()

public:
	AHuntRangeTarget();
	virtual void OnConstruction(const FTransform& Transform) override;
	void RegisterImpact(FHuntShotResult& Result, const FVector& Listener);
	static constexpr double RadiusCm = 100.0;

private:
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UStaticMeshComponent> Plate;

	UPROPERTY(EditDefaultsOnly, Category="Audio")
	TObjectPtr<USoundBase> RingSound;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> Marks;

	int32 NextMark = 0;
};
