#include "FarwingFlightAudio.h"

UFarwingFlightAudio::UFarwingFlightAudio(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	NumChannels = 2;
	bAllowSpatialization = false;   // Sound sitzt „im Kopf“ des Spielers, nicht an einer Stelle der Welt
	bAutoActivate = true;
	NRushR.Seed = 7; NRumble.Seed = 13; NAmb.Seed = 29; NFlap.Seed = 101; NImpact.Seed = 211; NRaven.Seed = 307;
}

bool UFarwingFlightAudio::Init(int32& SampleRate)
{
	NumChannels = 2;
	Rate = static_cast<float>(SampleRate);
	return true;
}

void UFarwingFlightAudio::SetFlightState(float SpeedMS, float RollRad, float ClimbMS, float WindMS, float Gustiness, bool bOnGround, float Volume, bool bVario)
{
	TSpeed = SpeedMS; TRoll = RollRad; TClimb = ClimbMS; TWind = WindMS; TGust = Gustiness;
	TGround = bOnGround; TVolume = Volume; TVario = bVario;
	++Heartbeat;
}

void UFarwingFlightAudio::Flap(float Strength)
{
	FlapStrength = FMath::Clamp(Strength, 0.f, 1.f);
	++FlapCount;
}

void UFarwingFlightAudio::Cry()
{
	++CryCount;
}

void UFarwingFlightAudio::Impact()
{
	++ImpactCount;
}

void UFarwingFlightAudio::Raven(float Gain)
{
	RavenGainT = FMath::Clamp(Gain, 0.f, 1.f);
	++RavenCount;
}

void UFarwingFlightAudio::Chicks(float Gain)
{
	ChickGainT = FMath::Clamp(Gain, 0.f, 1.f);
	++ChickCount;
}

// rosa Rauschen (Paul Kellet), eigener schneller Zufallsgenerator je Stimme
float UFarwingFlightAudio::FPink::Next()
{
	Seed = Seed * 1664525u + 1013904223u;
	const float W = static_cast<float>(Seed >> 8) * (2.f / 16777216.f) - 1.f;
	B[0] = 0.99886f * B[0] + W * 0.0555179f; B[1] = 0.99332f * B[1] + W * 0.0750759f;
	B[2] = 0.969f * B[2] + W * 0.153852f;    B[3] = 0.8665f * B[3] + W * 0.3104856f;
	B[4] = 0.55f * B[4] + W * 0.5329522f;    B[5] = -0.7616f * B[5] - W * 0.016898f;
	const float Out = (B[0] + B[1] + B[2] + B[3] + B[4] + B[5] + B[6] + W * 0.5362f) * 0.11f;
	B[6] = W * 0.115926f;
	return Out;
}

// Zustandsvariablen-Filter (Zavalishin): stabil auch bei laufend geänderter Frequenz
void UFarwingFlightAudio::FSvf::Set(float Hz, float Q, float SampleRate)
{
	const float G = FMath::Tan(UE_PI * FMath::Clamp(Hz, 20.f, SampleRate * 0.45f) / SampleRate);
	K = 1.f / Q;
	A1 = 1.f / (1.f + G * (G + K)); A2 = G * A1; A3 = G * A2;
}

void UFarwingFlightAudio::FSvf::Run(float X, float& Low, float& Band)
{
	const float V3 = X - Ic2;
	const float V1 = A1 * Ic1 + A2 * V3;
	const float V2 = Ic2 + A2 * Ic1 + A3 * V3;
	Ic1 = 2.f * V1 - Ic1; Ic2 = 2.f * V2 - Ic2;
	Low = V2; Band = V1;
}

int32 UFarwingFlightAudio::OnGenerateAudio(float* OutAudio, int32 NumSamples)
{
	const int32 Frames = NumSamples / 2;
	const float Dt = 1.f / Rate;
	const float BlockDt = Frames * Dt;
	auto Smooth = [BlockDt](float& S, float T, float Tau) { S += (T - S) * (1.f - FMath::Exp(-BlockDt / Tau)); };

	// Werte je Block glätten, sonst knackt es
	Smooth(SSpeed, TSpeed.load(), 0.15f);
	Smooth(SRoll, TRoll.load(), 0.2f);
	Smooth(SWind, TWind.load(), 0.4f);
	Smooth(SGust, TGust.load(), 0.5f);
	// Spiel pausiert (Vogel tickt nicht mehr) → leise ausblenden
	if (const int32 B = Heartbeat.load(); B != SeenBeat) { SeenBeat = B; StaleTime = 0.f; } else StaleTime += BlockDt;
	Smooth(SVol, StaleTime > 0.25f ? 0.f : TVolume.load(), 0.1f);
	const float Climb = TClimb.load();
	const bool bGround = TGround.load();

	GustLfo += BlockDt;
	const float Gust = 1.f + SGust * 0.5f * (FMath::Sin(GustLfo * 0.7f) * 0.6f + FMath::Sin(GustLfo * 2.3f + 1.f) * 0.4f);

	// Fahrtwind: wird mit dem Tempo heller und lauter, im Sturzflug ein Pfeifen
	const float S = FMath::Clamp(SSpeed / 55.f, 0.f, 1.2f);
	const float RushHz = 250.f + S * 1500.f;
	const float RushGain = (0.012f + S * S * 0.55f + S * 0.05f) * (0.85f + 0.3f * (Gust - 1.f) * 2.f) * (bGround ? 0.2f : 1.f);
	const float Pan = FMath::Clamp(-SRoll * 0.5f, -0.6f, 0.6f);
	const float GainL = RushGain * (1.f - FMath::Max(0.f, Pan)), GainR = RushGain * (1.f + FMath::Min(0.f, Pan));
	FRushL.Set(RushHz * 0.97f, 0.7f, Rate);
	FRushR.Set(RushHz * 1.03f, 0.7f, Rate);
	// tiefes Dröhnen bei hohem Tempo
	FRumble.Set(150.f + S * 60.f, 0.9f, Rate);
	const float RumbleGain = (0.02f + S * S * 0.45f) * (bGround ? 0.f : 1.f);
	// Wüstenwind: Umgebung, im Sandsturm kräftig
	const float Storm = FMath::Clamp((SWind - 5.f) / 6.f, 0.f, 1.f);
	FAmb.Set(220.f + SWind * 22.f + (Gust - 1.f) * 240.f, 1.3f, Rate);
	const float AmbGain = (0.035f + SWind * 0.006f + Storm * 0.3f) * (0.7f + 0.6f * FMath::Clamp(Gust - 0.5f, 0.f, 1.f));

	// Vario: Piepen im Aufwind, schneller und höher je stärker
	const bool bVarioOn = TVario.load() && Climb > 0.4f && !bGround;
	const float VarioPeriod = FMath::Max(0.12f, 0.55f - Climb * 0.08f);
	const float VarioHz = 520.f + FMath::Min(Climb, 6.f) * 90.f;

	// Ereignisse
	if (const int32 F = FlapCount.load(); F != SeenFlaps)
	{
		SeenFlaps = F;
		FlapTime = 0.f;
		FlapAmp = 0.1f + 0.16f * FlapStrength.load();        // leises Wusch, liegt unter dem Fahrtwind
		FlapHz = 650.f + static_cast<float>(NFlap.Seed % 300u);
	}
	FFlap.Set(FlapHz, 0.9f, Rate);
	if (const int32 C = CryCount.load(); C != SeenCries) { SeenCries = C; CryTime = 0.f; }
	FCry.Set(2700.f, 6.f, Rate);
	if (const int32 C = ImpactCount.load(); C != SeenImpacts) { SeenImpacts = C; ImpactTime = 0.f; }
	if (const int32 C = RavenCount.load(); C != SeenRavens) { SeenRavens = C; RavenTime = 0.f; RavenGain = RavenGainT.load(); }
	if (const int32 C = ChickCount.load(); C != SeenChicks) { SeenChicks = C; ChickTime = 0.f; ChickGain = ChickGainT.load(); }
	FImpact.Set(140.f, 0.8f, Rate);
	FRustle.Set(1800.f, 1.2f, Rate);
	FRaven.Set(1150.f, 2.2f, Rate);
	FChick.Set(3400.f, 5.f, Rate);

	const float Master = FMath::Clamp(SVol, 0.f, 1.f) * 1.4f;
	for (int32 i = 0; i < Frames; ++i)
	{
		float Lo, Bp, L = 0.f, R = 0.f;

		FRushL.Run(NRushL.Next(), Lo, Bp); L += Bp * GainL;
		FRushR.Run(NRushR.Next(), Lo, Bp); R += Bp * GainR;
		FRumble.Run(NRumble.Next(), Lo, Bp); L += Lo * RumbleGain; R += Lo * RumbleGain;
		FAmb.Run(NAmb.Next(), Lo, Bp); L += Bp * AmbGain * 0.9f; R += Bp * AmbGain * 1.1f;

		// Flügelschlag: gefiltertes Rauschen, 30 ms an, 200 ms aus
		if (FlapTime < 0.3f)
		{
			const float Env = FlapTime < 0.03f ? FlapTime / 0.03f : FMath::Exp(-(FlapTime - 0.03f) * 28.f);
			FFlap.Run(NFlap.Next(), Lo, Bp);
			L += Bp * Env * FlapAmp; R += Bp * Env * FlapAmp;
			FlapTime += Dt;
		}

		// Vario
		const float VTarget = bVarioOn && VarioClock < VarioPeriod * 0.5f ? 0.05f : 0.f;
		SVarioGain += (VTarget - SVarioGain) * 0.004f;
		if (SVarioGain > 1e-5f || bVarioOn)
		{
			VarioPhase = FMath::Fmod(VarioPhase + VarioHz * Dt, 1.f);
			const float V = FMath::Sin(VarioPhase * UE_TWO_PI) * SVarioGain;
			L += V; R += V;
		}
		VarioClock = bVarioOn ? FMath::Fmod(VarioClock + Dt, VarioPeriod) : 0.f;

		// Falkenruf: drei kurze, fallende Schreie (Sägezahn durch Bandpass)
		if (CryTime < 0.78f)
		{
			const int32 Note = FMath::FloorToInt32(CryTime / 0.26f);
			const float T = CryTime - Note * 0.26f;
			if (T < 0.2f)
			{
				const float Hz = 3100.f * FMath::Pow(2250.f / 3100.f, FMath::Min(T / 0.18f, 1.f));
				CryPhase = FMath::Fmod(CryPhase + Hz * Dt, 1.f);
				const float Saw = CryPhase * 2.f - 1.f;
				FCry.Run(Saw, Lo, Bp);
				const float Env = T < 0.02f ? T / 0.02f : FMath::Exp(-(T - 0.02f) * 25.f);
				L += Bp * Env * 0.35f; R += Bp * Env * 0.35f;
			}
			CryTime += Dt;
		}

		// Fang: tiefer Schlag, danach Federrascheln
		if (ImpactTime < 0.7f)
		{
			const float N = NImpact.Next();
			FImpact.Run(N, Lo, Bp);
			const float Thump = Lo * FMath::Exp(-ImpactTime * 16.f) * 2.2f;
			FRustle.Run(N, Lo, Bp);
			const float Rustle = Bp * FMath::Exp(-ImpactTime * 5.f) * (0.6f + 0.4f * FMath::Sin(ImpactTime * 160.f)) * 0.35f;
			L += Thump + Rustle; R += Thump + Rustle * 0.8f;
			ImpactTime += Dt;
		}

		// Rabe: zwei raue „Kraa“ (Sägezahn mit Rauschen durch Bandpass, leicht fallend)
		if (RavenTime < 0.62f)
		{
			const int32 Note = RavenTime < 0.3f ? 0 : 1;
			const float T = RavenTime - Note * 0.32f;
			if (T >= 0.f && T < 0.24f)
			{
				const float Hz = (Note == 0 ? 420.f : 380.f) * (1.f - 0.15f * T / 0.24f);
				RavenPhase = FMath::Fmod(RavenPhase + Hz * Dt, 1.f);
				FRaven.Run(RavenPhase * 2.f - 1.f + NRaven.Next() * 0.6f, Lo, Bp);
				const float Env = (T < 0.02f ? T / 0.02f : 1.f) * FMath::Clamp((0.24f - T) / 0.06f, 0.f, 1.f);
				L += Bp * Env * 0.3f * RavenGain; R += Bp * Env * 0.26f * RavenGain;
			}
			RavenTime += Dt;
		}

		// Junge: schnelle, hohe Bettelrufe
		if (ChickTime < 0.9f)
		{
			const float T = FMath::Fmod(ChickTime, 0.15f);
			if (T < 0.07f)
			{
				const float Hz = 3300.f + 500.f * T / 0.07f;
				ChickPhase = FMath::Fmod(ChickPhase + Hz * Dt, 1.f);
				FChick.Run(FMath::Sin(ChickPhase * UE_TWO_PI), Lo, Bp);
				const float Env = FMath::Sin(UE_PI * T / 0.07f);
				L += Bp * Env * 0.12f * ChickGain; R += Bp * Env * 0.12f * ChickGain;
			}
			ChickTime += Dt;
		}

		// weich begrenzen statt übersteuern
		OutAudio[2 * i] = FMath::Tanh(L * Master);
		OutAudio[2 * i + 1] = FMath::Tanh(R * Master);
	}
	return NumSamples;
}
