#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "FarwingBirdDefinition.generated.h"

class UStaticMesh;

/** Flugwerte eines Vogels. Einheiten: Meter, Sekunden, Grad. */
USTRUCT(BlueprintType)
struct FFarwingFlightParams
{
	GENERATED_BODY()

	/** Maximale Querneigung beim Kurvenflug */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Steuerung", meta = (ClampMin = "10", ClampMax = "85"))
	float MaxRollDeg = 60.f;

	/** Maximaler Steigwinkel */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Steuerung", meta = (ClampMin = "5", ClampMax = "60"))
	float MaxClimbDeg = 31.f;

	/** Maximaler Sinkwinkel im Sturzflug */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Steuerung", meta = (ClampMin = "20", ClampMax = "89"))
	float MaxDiveDeg = 72.f;

	/** Wie schnell der Vogel in die gewünschte Querneigung geht (1/s) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Steuerung")
	float RollResponse = 2.4f;

	/** Wie schnell der Vogel den gewünschten Anstellwinkel erreicht (1/s) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Steuerung")
	float PitchResponse = 1.8f;

	/** Unterhalb dieser Geschwindigkeit reißt die Strömung ab (m/s) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Aerodynamik")
	float StallSpeed = 9.5f;

	/** Luftwiderstand mit ausgebreiteten Flügeln. 0,0026 → Gleiten ohne Eingabe mit ~50 km/h */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Aerodynamik")
	float DragSpread = 0.0026f;

	/** Luftwiderstand mit angelegten Flügeln (bestimmt die Sturzflug-Endgeschwindigkeit) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Aerodynamik")
	float DragTucked = 0.00075f;

	/** Höchstgeschwindigkeit (m/s) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Aerodynamik")
	float MaxSpeed = 125.f;

	/** Vortrieb beim Flügelschlag (m/s²) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Flügelschlag")
	float FlapThrust = 13.f;

	/** Ab dieser Geschwindigkeit bringt Schlagen keinen Vortrieb mehr (m/s) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Flügelschlag")
	float FlapSpeedLimit = 48.f;

	/** Direkter Auftrieb beim Schlagen (m/s) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Flügelschlag")
	float FlapLift = 1.2f;

	/** Schlagfrequenz (Hz) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Flügelschlag")
	float FlapFrequency = 4.2f;
};

/**
 * Beschreibt eine spielbare Vogelart. Ein neuer Vogel ist ein neues Asset dieses Typs, kein neuer Code.
 * Im Editor: Content Browser → Rechtsklick → Miscellaneous → Data Asset → FarwingBirdDefinition.
 */
UCLASS(BlueprintType)
class FARWING_API UFarwingBirdDefinition : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vogel")
	FText DisplayName = NSLOCTEXT("Farwing", "Falcon", "Wanderfalke");

	/** Spannweite in Metern (für Darstellung und Kamera-Abstand) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vogel")
	float WingspanM = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vogel")
	FFarwingFlightParams Flight;

	/** Optionales Modell. Ohne Modell wird ein einfacher Platzhalter-Vogel gezeigt */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Darstellung")
	TObjectPtr<UStaticMesh> Mesh;

	virtual FPrimaryAssetId GetPrimaryAssetId() const override
	{
		return FPrimaryAssetId(TEXT("FarwingBird"), GetFName());
	}
};
