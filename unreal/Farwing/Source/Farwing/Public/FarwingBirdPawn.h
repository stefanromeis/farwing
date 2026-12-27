#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Pawn.h"
#include "FarwingBirdDefinition.h"
#include "FarwingBirdPawn.generated.h"

class USceneComponent;
class USpringArmComponent;
class UCameraComponent;
class UStaticMeshComponent;
class UMaterialInstanceDynamic;
class UFarwingTrackerReceiver;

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
 * Steuerung: W/S nicken · A/D rollen · Leertaste schlagen · Shift Sturzflug · Q/E umschauen · R Reset · Tab Steuerungsart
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

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Farwing")
	bool bShowDebugHud = true;

	UFUNCTION(BlueprintPure, Category = "Farwing")
	FFarwingFlightState GetFlightState() const;

	UFUNCTION(BlueprintCallable, Category = "Farwing")
	void ResetFlight();

	UFUNCTION(BlueprintPure, Category = "Farwing") float GetSpeedMS() const { return Speed; }
	UFUNCTION(BlueprintPure, Category = "Farwing") float GetHeightAboveGroundM() const { return AGL; }
	UFUNCTION(BlueprintPure, Category = "Farwing") float GetClimbRateMS() const { return Climb; }
	UFUNCTION(BlueprintPure, Category = "Farwing") bool IsGrounded() const { return bGrounded; }

protected:
	virtual void BeginPlay() override;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Komponenten") TObjectPtr<USceneComponent> Root;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Komponenten") TObjectPtr<UStaticMeshComponent> BodyMesh;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Komponenten") TObjectPtr<USceneComponent> ShoulderL;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Komponenten") TObjectPtr<USceneComponent> ShoulderR;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Komponenten") TObjectPtr<UStaticMeshComponent> WingL;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Komponenten") TObjectPtr<UStaticMeshComponent> WingR;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Komponenten") TObjectPtr<USpringArmComponent> CameraBoom;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Komponenten") TObjectPtr<UCameraComponent> Camera;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Komponenten") TObjectPtr<UFarwingTrackerReceiver> Tracker;

private:
	const FFarwingFlightParams& Params() const;
	FFarwingFlightInput GatherInput(float Dt);
	void StepFlight(float Dt, const FFarwingFlightInput& In);
	bool TraceGround(const FVector& AtCm, float& OutGroundZCm) const;
	float GroundZ(const FVector& AtCm) const;
	void UpdateVisuals(float Dt, float LookInput);
	void DrawHud(const FFarwingFlightInput& In) const;

	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> BodyMat;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> WingMat;

	// Zustand. Winkel in Radiant, Geschwindigkeiten in m/s, Position in cm (Unreal-Einheiten)
	FVector PosCm = FVector::ZeroVector;
	FVector StartCm = FVector::ZeroVector;
	float FallbackGroundZ = 0.f;
	float Yaw = 0.f, Pitch = 0.f, Roll = 0.f;
	float Speed = 0.f, Tuck = 0.f, FlapAmt = 0.f, FlapPhase = 0.f;
	float Climb = 0.f, AGL = 0.f, Updraft = 0.f, WindSpeed = 0.f;
	bool bGrounded = false;
	double SimTime = 0.0;
	float KbPitch = 0.f, KbRoll = 0.f, KbLook = 0.f, LookSmoothed = 0.f;
};
