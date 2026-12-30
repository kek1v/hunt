#pragma once

#include "CoreMinimal.h"
#include "HuntBallistics.generated.h"

/** Gameplay tuning in SI units. Convert only at UE world boundaries. */
USTRUCT(BlueprintType)
struct FHuntCartridge
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly, Category="Flight", meta=(ClampMin="10", ClampMax="1500"))
	float SpeedMps = 760.f;

	UPROPERTY(EditDefaultsOnly, Category="Flight", meta=(ClampMin="0", ClampMax="0.01"))
	float DragPerMetre = 0.00085f;

	UPROPERTY(EditDefaultsOnly, Category="Flight", meta=(ClampMin="1", ClampMax="500"))
	float ZeroMetres = 100.f;

	UPROPERTY(EditDefaultsOnly, Category="Flight", meta=(ClampMin="0.1", ClampMax="30"))
	float MassGrams = 10.f;

	UPROPERTY(EditDefaultsOnly, Category="Flight", meta=(ClampMin="1", ClampMax="10"))
	float LifetimeSeconds = 4.f;

	bool IsValid() const;
};

struct FHuntFlight
{
	FVector PositionCm = FVector::ZeroVector;
	FVector VelocityMps = FVector::ZeroVector;
	double Seconds = 0;
	double Metres = 0;
	int32 Shot = 0;

	void Advance(double Dt, double GravityMps2, double DragPerMetre, const FVector& WindVelocityMps = FVector::ZeroVector);
};

struct FHuntShotResult
{
	FHuntFlight Flight;
	FVector2D OffsetCm = FVector2D::ZeroVector;
	float EnergyJoules = 0;
	int32 Score = 0;
	bool bImpact = false;
};
