#include "Weapons/HuntBallistics.h"

bool FHuntCartridge::IsValid() const
{
	return SpeedMps >= 10 && SpeedMps <= 1500 && DragPerMetre >= 0 && DragPerMetre <= 0.01f
		&& ZeroMetres >= 1 && ZeroMetres <= 500 && MassGrams >= 0.1f && MassGrams <= 30
		&& LifetimeSeconds >= 1 && LifetimeSeconds <= 10;
}

void FHuntFlight::Advance(double Dt, double GravityMps2, double DragPerMetre, const FVector& WindVelocityMps)
{
	// Midpoint integration with quadratic drag relative to air mass. Velocity remains in metres per second.
	auto Acceleration = [=](const FVector& V)
	{
		const FVector Relative = V - WindVelocityMps;
		return FVector(0, 0, GravityMps2) - Relative * (DragPerMetre * Relative.Size());
	};
	const FVector HalfStep = VelocityMps + Acceleration(VelocityMps) * (0.5 * Dt);
	PositionCm += HalfStep * (Dt * 100.0);
	Metres += HalfStep.Size() * Dt;
	VelocityMps += Acceleration(HalfStep) * Dt;
	Seconds += Dt;
}
