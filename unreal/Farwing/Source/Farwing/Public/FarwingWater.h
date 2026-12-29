#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "FarwingWater.generated.h"

class UProceduralMeshComponent;
class UMaterialInterface;

/**
 * Seen und Flüsse: baut beim Start aus SourceArt/Terrain/water.r16 (tools/terrain/generate_heightmap.py)
 * Wasserflächen über dem Landscape auf. Die Fläche reicht etwas unter das Ufer, sichtbar ist sie nur dort,
 * wo das Gelände tiefer liegt als der Wasserspiegel.
 *
 * Material: /Game/Farwing/Landscape/M_Water (von build_desert.py angelegt), sonst ein einfaches Blau.
 */
UCLASS()
class FARWING_API AFarwingWater : public AActor
{
	GENERATED_BODY()

public:
	AFarwingWater();

	/** Wasserspiegel (Welt-Z in cm) an einer Stelle; false, wenn dort kein Wasser ist */
	bool GetWaterZ(const FVector& WorldCm, float& OutZ) const;

	/** Für jeden Rasterpunkt mit Wasserspiegel (Seen und ein schmaler Uferstreifen): Welt-XY und Spiegel-Z in cm */
	void ForEachWaterPoint(TFunctionRef<void(const FVector& WorldXY, float LevelZ)> Fn) const;

	/** Rasterabstand in cm */
	float GetCellSizeCm() const { return static_cast<float>(GridToWorld.GetScale3D().X); }

	/** Weltbereich des Rasters (deckt das Landscape ab); leer, wenn keine Daten geladen sind */
	FBox GetWorldBounds() const;

	/** Datei relativ zum Projektordner */
	UPROPERTY(EditAnywhere, Category = "Wasser")
	FString DataFile = TEXT("SourceArt/Terrain/water.r16");

	UPROPERTY(EditAnywhere, Category = "Wasser")
	TSoftObjectPtr<UMaterialInterface> Material;

	/** Rasterzellen je Kachel (eine Mesh-Section) */
	UPROPERTY(EditAnywhere, Category = "Wasser")
	int32 TileCells = 64;

protected:
	virtual void BeginPlay() override;

private:
	bool LoadData();
	void BuildMesh();
	float LevelCm(int32 X, int32 Y) const;   // < −1e8 = kein Wasser

	UPROPERTY(VisibleAnywhere, Category = "Komponenten") TObjectPtr<UProceduralMeshComponent> Mesh;

	TArray<uint16> Levels;
	int32 N = 0;              // Punkte pro Seite
	FTransform GridToWorld;   // Rasterindex (x, y) → Welt (cm), aus dem Landscape
};
