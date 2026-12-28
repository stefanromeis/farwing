#pragma once

#include "CoreMinimal.h"
#include "FarwingThermals.generated.h"

/** Ergebnis einer Thermik-Abfrage an einem Punkt. */
USTRUCT(BlueprintType)
struct FFarwingThermalSample
{
	GENERATED_BODY()

	/** Vertikale Luftbewegung durch Thermik (m/s), negativ = Absinken am Rand */
	UPROPERTY(BlueprintReadOnly, Category = "Thermik") float LiftMS = 0.f;

	/** Gibt es in Reichweite einen kräftigen Bart? */
	UPROPERTY(BlueprintReadOnly, Category = "Thermik") bool bHasNearest = false;

	/** Mitte des nächsten kräftigen Barts (Welt, cm, Höhe des Abfragepunkts) */
	UPROPERTY(BlueprintReadOnly, Category = "Thermik") FVector NearestCm = FVector::ZeroVector;

	/** Steigen in der Mitte dieses Barts (m/s) */
	UPROPERTY(BlueprintReadOnly, Category = "Thermik") float NearestStrengthMS = 0.f;
};

/**
 * Deterministisches Thermikfeld: Aufwindschläuche („Bärte“) auf einem verzerrten Raster, die mit dem Wind
 * treiben, entstehen und wieder vergehen. Jeder Bart hat einen warmen Kern und einen leicht sinkenden Rand.
 * Gleiche Zeit und gleicher Ort ergeben immer dasselbe – wichtig für Wiederholungen und Videos.
 */
USTRUCT(BlueprintType)
struct FFarwingThermalField
{
	GENERATED_BODY()

	/** Rasterweite (m): im Mittel ein Bart pro Zelle mal Coverage */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Thermik") float CellM = 650.f;

	/** Anteil der Zellen mit Bart */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Thermik", meta = (ClampMin = "0", ClampMax = "1")) float Coverage = 0.55f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Thermik") float MinLiftMS = 1.5f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Thermik") float MaxLiftMS = 4.5f;

	/** Kernradius am Boden (m); wächst mit der Höhe */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Thermik") float MinRadiusM = 40.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Thermik") float MaxRadiusM = 95.f;

	/** Obergrenze der Thermik über Grund (m) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Thermik") float TopM = 1100.f;

	/** Lebensdauer eines Barts (s), danach entsteht er neu */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Thermik") float CycleS = 300.f;

	/** Suchradius für den Hinweis auf den nächsten Bart (m) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Thermik") float HintRangeM = 700.f;

	FFarwingThermalSample Sample(const FVector& PosCm, float AglM, double TimeS, const FVector& WindMS) const;
};
