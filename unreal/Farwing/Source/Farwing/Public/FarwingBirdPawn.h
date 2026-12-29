#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Pawn.h"
#include "FarwingBirdDefinition.h"
#include "FarwingThermals.h"
#include "FarwingBirdPawn.generated.h"

class USceneComponent;
class USpringArmComponent;
class UCameraComponent;
class UStaticMeshComponent;
class UProceduralMeshComponent;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UFarwingTrackerReceiver;
class UFarwingFlightAudio;
class AFarwingWater;

UENUM(BlueprintType)
enum class EFarwingControlMode : uint8
{
	/** Webcam-Tracker (Kopf bzw. Arme + Kopf), Tastatur und Gamepad zusätzlich */
	Tracker,
	/** Nur Tastatur und Gamepad */
	Keyboard,
};

/** Gewünschte Steuerung in einem Bild, normiert. */
USTRUCT(BlueprintType)
struct FFarwingFlightInput
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, Category = "Flug") float Pitch = 0.f;  // + steigen
	UPROPERTY(BlueprintReadWrite, Category = "Flug") float Roll = 0.f;   // + rechts
	UPROPERTY(BlueprintReadWrite, Category = "Flug") float Look = 0.f;   // + nach rechts schauen
	UPROPERTY(BlueprintReadWrite, Category = "Flug") float Flap = 0.f;
	UPROPERTY(BlueprintReadWrite, Category = "Flug") float Tuck = 0.f;
};

/** Aufzeichenbarer Zustand pro Bild, Grundlage für spätere Wiederholungen und Videos. */
USTRUCT(BlueprintType)
struct FFarwingFlightState
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Flug") double Time = 0.0;
	UPROPERTY(BlueprintReadOnly, Category = "Flug") FVector Location = FVector::ZeroVector;
	UPROPERTY(BlueprintReadOnly, Category = "Flug") FRotator Rotation = FRotator::ZeroRotator;
	UPROPERTY(BlueprintReadOnly, Category = "Flug") float SpeedMS = 0.f;
	UPROPERTY(BlueprintReadOnly, Category = "Flug") float FlapPhase = 0.f;
	UPROPERTY(BlueprintReadOnly, Category = "Flug") float FlapAmount = 0.f;
	UPROPERTY(BlueprintReadOnly, Category = "Flug") float Tuck = 0.f;
	UPROPERTY(BlueprintReadOnly, Category = "Flug") bool bGrounded = false;
};

/**
 * Der spielbare Vogel. Energiebasiertes Flugmodell aus dem Browser-Prototyp (prototype/js/flight.js):
 * Höhe ↔ Geschwindigkeit, Strömungsabriss, Sturzflug, Wind, Hangaufwind, Landen.
 *
 * Steuerung: W/S nicken · A/D rollen · Leertaste schlagen · Shift Sturzflug · Q/E umschauen · R Reset · Tab Steuerungsart · H Hilfe
 * Gamepad: linker Stick · rechter Trigger schlagen · linker Trigger Sturzflug · rechter Stick umschauen
 */
UCLASS()
class FARWING_API AFarwingBirdPawn : public APawn
{
	GENERATED_BODY()

public:
	AFarwingBirdPawn();

	virtual void Tick(float DeltaSeconds) override;

	/** Vogelart. Leer = DefaultFlight wird benutzt */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Farwing")
	TObjectPtr<UFarwingBirdDefinition> Bird;

	/** Flugwerte, falls keine Vogelart gesetzt ist */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Farwing")
	FFarwingFlightParams DefaultFlight;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Farwing")
	EFarwingControlMode ControlMode = EFarwingControlMode::Tracker;

	/** Starthöhe über dem Boden (m) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Farwing")
	float StartHeightM = 150.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Farwing")
	float StartSpeedMS = 19.f;

	/** Grundwind in m/s (Weltkoordinaten) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Farwing|Wind")
	FVector WindMS = FVector(3.0, 1.5, 0.0);

	/** Böigkeit, 0 = gleichmäßig */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Farwing|Wind", meta = (ClampMin = "0", ClampMax = "1"))
	float Gustiness = 0.35f;

	/** Zusätzlicher Aufwind von außen (m/s), z. B. Thermik-System oder Schwarm */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Farwing|Wind")
	float ExternalLiftMS = 0.f;

	/** Thermik: Aufwindschläuche, die mit dem Wind treiben */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Farwing|Wind")
	bool bThermals = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Farwing|Wind")
	FFarwingThermalField Thermals;

	/** Alte Textanzeige oben links (das HUD ersetzt sie) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Farwing")
	bool bShowDebugHud = false;

	UFUNCTION(BlueprintPure, Category = "Farwing")
	FFarwingFlightState GetFlightState() const;

	UFUNCTION(BlueprintCallable, Category = "Farwing")
	void ResetFlight();
	void FaceSun();
	void UpdateAudio();
	int32 LastFlapCycle = 0;

	UFUNCTION(BlueprintPure, Category = "Farwing") float GetSpeedMS() const { return Speed; }
	UFUNCTION(BlueprintPure, Category = "Farwing") float GetHeightAboveGroundM() const { return AGL; }
	UFUNCTION(BlueprintPure, Category = "Farwing") float GetClimbRateMS() const { return Climb; }
	UFUNCTION(BlueprintPure, Category = "Farwing") bool IsGrounded() const { return bGrounded; }
	UFUNCTION(BlueprintPure, Category = "Farwing") float GetUpdraftMS() const { return Updraft; }
	UFUNCTION(BlueprintPure, Category = "Farwing") float GetWindSpeedMS() const { return WindSpeed; }
	UFUNCTION(BlueprintPure, Category = "Farwing") float GetTuck() const { return Tuck; }
	UFUNCTION(BlueprintPure, Category = "Farwing") float GetHeadingDeg() const;
	UFUNCTION(BlueprintPure, Category = "Farwing") double GetSimTime() const { return SimTime; }
	/** Aktueller Wind samt Böen (m/s) */
	UFUNCTION(BlueprintPure, Category = "Farwing") FVector GetWindVectorMS() const { return CurrentWind; }
	UFUNCTION(BlueprintPure, Category = "Farwing") FFarwingThermalSample GetThermal() const { return Thermal; }
	UFUNCTION(BlueprintPure, Category = "Farwing") bool IsTrackerConnected() const;
	UFUNCTION(BlueprintPure, Category = "Farwing") bool IsHelpVisible() const { return bShowHelp; }
	UFUNCTION(BlueprintCallable, Category = "Farwing") void SetHelpVisible(bool bVisible) { bShowHelp = bVisible; HelpTimer = -1.f; }

	/** Kamera fest einstellen (Abstand in cm, Blickwinkel um den Vogel in Grad), z. B. für Fotos; ArmLength ≤ 0 hebt es auf */
	/** Vogel an eine Stelle setzen (HeightM über Grund, Tempo in m/s), z. B. für Testbilder */
	UFUNCTION(BlueprintCallable, Category = "Farwing") void PlaceBird(FVector WorldCm, float YawDeg, float HeightM, float SpeedMS);

	UFUNCTION(BlueprintCallable, Category = "Farwing") void SetCameraOverride(float ArmLength, float OrbitYawDeg, float OrbitPitchDeg = -10.f)
	{
		CamOverrideArm = ArmLength; CamOverrideYaw = OrbitYawDeg; CamOverridePitch = OrbitPitchDeg;
	}

protected:
	virtual void BeginPlay() override;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Komponenten") TObjectPtr<USceneComponent> Root;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Komponenten") TObjectPtr<UStaticMeshComponent> BodyMesh;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Komponenten") TObjectPtr<USceneComponent> ShoulderL;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Komponenten") TObjectPtr<USceneComponent> ShoulderR;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Komponenten") TObjectPtr<UProceduralMeshComponent> BodyProc;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Komponenten") TObjectPtr<UProceduralMeshComponent> TailProc;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Komponenten") TObjectPtr<UProceduralMeshComponent> WingL;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Komponenten") TObjectPtr<UProceduralMeshComponent> WingR;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Komponenten") TObjectPtr<USpringArmComponent> CameraBoom;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Komponenten") TObjectPtr<UCameraComponent> Camera;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Komponenten") TObjectPtr<UFarwingTrackerReceiver> Tracker;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Komponenten") TObjectPtr<UFarwingFlightAudio> Audio;

private:
	const FFarwingFlightParams& Params() const;
	FFarwingFlightInput GatherInput(float Dt);
	void StepFlight(float Dt, const FFarwingFlightInput& In);
	bool TraceGround(const FVector& AtCm, float& OutGroundZCm) const;
	float GroundZ(const FVector& AtCm) const;
	void UpdateVisuals(float Dt, float LookInput);
	void UpdateTrails(float Dt);
	void DrawHud(const FFarwingFlightInput& In) const;

	void BuildProceduralBird();

	UPROPERTY(Transient) TArray<TObjectPtr<UMaterialInstanceDynamic>> BirdMats;
	UPROPERTY(Transient) TObjectPtr<UMaterialInterface> TrailMat;
	UPROPERTY(VisibleAnywhere, Category = "Komponenten") TObjectPtr<UProceduralMeshComponent> Trails[2];

	struct FTrailPoint { FVector Pos; FVector Span; float Born; float Strength; };
	TArray<FTrailPoint> TrailPoints[2];
	float TrailStrength = 0.f, TrailClock = 0.f, LastTrailSample = -1.f;
	UPROPERTY(Transient) mutable TObjectPtr<AFarwingWater> Water;

	// Zustand. Winkel in Radiant, Geschwindigkeiten in m/s, Position in cm (Unreal-Einheiten)
	FVector PosCm = FVector::ZeroVector;
	FVector StartCm = FVector::ZeroVector;
	float FallbackGroundZ = 0.f;
	float Yaw = 0.f, Pitch = 0.f, Roll = 0.f;
	float Speed = 0.f, Tuck = 0.f, FlapAmt = 0.f, FlapPhase = 0.f;
	float Climb = 0.f, AGL = 0.f, Updraft = 0.f, WindSpeed = 0.f;
	bool bGrounded = false;
	bool bShowHelp = true;
	float HelpTimer = 12.f;
	FFarwingThermalSample Thermal;
	FVector CurrentWind = FVector::ZeroVector;
	float CamOverrideArm = 0.f, CamOverrideYaw = 0.f, CamOverridePitch = -10.f;
	double SimTime = 0.0;
	float KbPitch = 0.f, KbRoll = 0.f, KbLook = 0.f, LookSmoothed = 0.f;
};
