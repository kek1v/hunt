#include "Weapons/HuntBallistics.h"

bool FHuntCartridge::IsValid() const
{
	return SpeedMps >= 10 && SpeedMps <= 1500 && DragPerMetre >= 0 && DragPerMetre <= 0.01f
		&& ZeroMetres >= 1 && ZeroMetres <= 500 && MassGrams >= 0.1f && MassGrams <= 30
		&& LifetimeSeconds >= 1 && LifetimeSeconds <= 10;
}

void FHuntFlight::Advance(double Dt, double GravityMps2, double DragPerMetre)
{
	// Midpoint integration with quadratic drag. Velocity remains in metres per second.
	auto Acceleration = [=](const FVector& V)
	{
		return FVector(0, 0, GravityMps2) - V * (DragPerMetre * V.Size());
	};
	const FVector HalfStep = VelocityMps + Acceleration(VelocityMps) * (0.5 * Dt);
	PositionCm += HalfStep * (Dt * 100.0);
	Metres += HalfStep.Size() * Dt;
	VelocityMps += Acceleration(HalfStep) * Dt;
	Seconds += Dt;
}
