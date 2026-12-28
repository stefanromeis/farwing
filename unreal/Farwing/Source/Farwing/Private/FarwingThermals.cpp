#include "FarwingThermals.h"

namespace
{
	uint32 Hash(int32 X, int32 Y, uint32 Salt)
	{
		uint32 H = static_cast<uint32>(X) * 0x8da6b343u ^ static_cast<uint32>(Y) * 0xd8163841u ^ Salt * 0xcb1ab31fu;
		H ^= H >> 15; H *= 0x2c1b3c6du; H ^= H >> 12; H *= 0x297a2d39u; H ^= H >> 15;
		return H;
	}

	float Rand01(int32 X, int32 Y, uint32 Salt)
	{
		return static_cast<float>(Hash(X, Y, Salt) & 0xffffff) / static_cast<float>(0xffffff);
	}
}

FFarwingThermalSample FFarwingThermalField::Sample(const FVector& PosCm, float AglM, double TimeS, const FVector& WindMS) const
{
	FFarwingThermalSample Out;
	if (CellM <= 1.f || Coverage <= 0.f) return Out;

	// Bärte treiben mit dem Wind (etwas langsamer als der Wind selbst); in dieses Bezugssystem umrechnen
	const double DriftX = WindMS.X * 0.8 * TimeS, DriftY = WindMS.Y * 0.8 * TimeS;
	const double Px = PosCm.X / 100.0 - DriftX, Py = PosCm.Y / 100.0 - DriftY;
	const int32 Cx = FMath::FloorToInt32(Px / CellM), Cy = FMath::FloorToInt32(Py / CellM);

	const float Height = FMath::Max(AglM, 0.f);
	const float Top = 1.f - FMath::SmoothStep(TopM * 0.6f, TopM, Height);
	const float Base = 0.35f + 0.65f * FMath::SmoothStep(0.f, 60.f, Height);   // am Boden noch schmal und schwach
	const int32 Reach = FMath::CeilToInt32(HintRangeM / CellM);
	float BestDist = HintRangeM;

	for (int32 Dy = -Reach; Dy <= Reach; ++Dy)
	{
		for (int32 Dx = -Reach; Dx <= Reach; ++Dx)
		{
			const int32 X = Cx + Dx, Y = Cy + Dy;
			// Lebenszyklus: jede Zelle bekommt pro Zyklus neu gewürfelt, ob und wo ein Bart steht
			const float Offset = Rand01(X, Y, 7);
			const double Phase = TimeS / CycleS + Offset;
			const int32 Gen = FMath::FloorToInt32(Phase);
			const float Life = static_cast<float>(Phase - Gen);
			const uint32 G = static_cast<uint32>(Gen) * 16u;
			if (Rand01(X, Y, G + 1) > Coverage) continue;

			const double Mx = (X + 0.15 + 0.7 * Rand01(X, Y, G + 2)) * CellM;
			const double My = (Y + 0.15 + 0.7 * Rand01(X, Y, G + 3)) * CellM;
			// aufbauen, halten, abklingen
			const float Envelope = FMath::SmoothStep(0.f, 0.15f, Life) * (1.f - FMath::SmoothStep(0.75f, 1.f, Life));
			const float Strength = FMath::Lerp(MinLiftMS, MaxLiftMS, Rand01(X, Y, G + 4)) * Envelope * Top * Base;
			if (Strength <= 0.05f) continue;

			const float R = FMath::Lerp(MinRadiusM, MaxRadiusM, Rand01(X, Y, G + 5)) * (1.f + Height / 900.f);
			const float D = static_cast<float>(FMath::Sqrt(FMath::Square(Px - Mx) + FMath::Square(Py - My)));
			const float Core = FMath::Exp(-FMath::Square(D / R));
			const float Ring = FMath::Exp(-FMath::Square((D - 1.7f * R) / (0.5f * R)));
			Out.LiftMS += Strength * Core - Strength * 0.22f * Ring;

			if (Strength > 1.2f && D < BestDist)
			{
				BestDist = D;
				Out.bHasNearest = true;
				Out.NearestStrengthMS = Strength;
				Out.NearestCm = FVector((Mx + DriftX) * 100.0, (My + DriftY) * 100.0, PosCm.Z);
			}
		}
	}
	return Out;
}
