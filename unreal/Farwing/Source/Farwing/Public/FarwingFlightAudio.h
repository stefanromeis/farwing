#pragma once

#include "CoreMinimal.h"
#include "Components/SynthComponent.h"
#include <atomic>
#include "FarwingFlightAudio.generated.h"

/**
 * Prozeduraler Flugsound, ohne Audiodateien (wie prototype/js/audio.js):
 * Fahrtwind und Dröhnen nach Tempo, Wüstenwind nach Wetter, Flügelschläge, Vario-Piepen im Aufwind
 * und ein Falkenruf (F). Der Vogel setzt die Werte jeden Frame; erzeugt wird im Audio-Thread.
 */
UCLASS(ClassGroup = Farwing, meta = (BlueprintSpawnableComponent))
class FARWING_API UFarwingFlightAudio : public USynthComponent
{
	GENERATED_BODY()

public:
	UFarwingFlightAudio(const FObjectInitializer& ObjectInitializer);

	/** Flugzustand: Tempo m/s, Querlage rad, Steigen m/s, Wind m/s, Böigkeit 0…1 */
	void SetFlightState(float SpeedMS, float RollRad, float ClimbMS, float WindMS, float Gustiness, bool bOnGround, float Volume, bool bVario);
	void Flap(float Strength);
	void Cry();
	/** dumpfer Aufprall mit Federrascheln (Fang) */
	void Impact();
	/** Krähen eines Raben, Lautstärke nach Entfernung 0…1 */
	void Raven(float Gain);
	/** Betteln der Jungen im Horst, Lautstärke 0…1 */
	void Chicks(float Gain);

protected:
	virtual bool Init(int32& SampleRate) override;
	virtual int32 OnGenerateAudio(float* OutAudio, int32 NumSamples) override;

private:
	// vom Spiel gesetzt
	std::atomic<float> TSpeed{0.f}, TRoll{0.f}, TClimb{0.f}, TWind{0.f}, TGust{0.f}, TVolume{0.8f};
	std::atomic<bool> TGround{false}, TVario{true};
	std::atomic<int32> FlapCount{0}, CryCount{0}, ImpactCount{0}, RavenCount{0}, ChickCount{0};
	std::atomic<float> RavenGainT{1.f}, ChickGainT{1.f};
	std::atomic<float> FlapStrength{1.f};
	std::atomic<int32> Heartbeat{0};

	// nur im Audio-Thread
	struct FPink { float B[7] = {}; uint32 Seed = 1; float Next(); };
	struct FSvf { float Ic1 = 0.f, Ic2 = 0.f, A1 = 0.f, A2 = 0.f, A3 = 0.f, K = 1.f;
		void Set(float Hz, float Q, float Rate); void Run(float X, float& Low, float& Band); };

	float Rate = 48000.f;
	FPink NRushL, NRushR, NRumble, NAmb, NFlap;
	FSvf FRushL, FRushR, FRumble, FAmb, FFlap, FCry;
	float SSpeed = 0.f, SRoll = 0.f, SWind = 0.f, SGust = 0.f, SVol = 0.f, SVarioGain = 0.f;
	float GustLfo = 0.f;
	float VarioPhase = 0.f, VarioClock = 0.f;
	int32 SeenFlaps = 0, SeenCries = 0, SeenBeat = 0;
	float StaleTime = 0.f;
	float FlapEnv = 1.f, FlapTime = 10.f, FlapAmp = 0.f, FlapHz = 800.f;
	float CryTime = 10.f, CryPhase = 0.f;
	int32 SeenImpacts = 0, SeenRavens = 0, SeenChicks = 0;
	FPink NImpact, NRaven;
	FSvf FImpact, FRustle, FRaven, FChick;
	float ImpactTime = 10.f, RavenTime = 10.f, RavenPhase = 0.f, RavenGain = 0.f, ChickTime = 10.f, ChickPhase = 0.f, ChickGain = 0.f;
};
