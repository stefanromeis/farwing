#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "FarwingVegetation.generated.h"

class UHierarchicalInstancedStaticMeshComponent;
class UMaterialInterface;
class UStaticMesh;

/**
 * Pflanzen: Dattelpalmen, Büsche und Schilf an den Ufern der Seen, einzelne Schirmakazien in der Wüste.
 * Die Meshes werden beim Start im Code gebaut (FarwingVegetation.cpp) und als Instanzen verteilt, gleiche
 * Welt bei jedem Start (fester Zufalls-Seed). Material: /Game/Farwing/Vegetation/M_Vegetation (Vertexfarben,
 * Wind über das Alpha der Vertexfarbe), von build_desert.py angelegt.
 */
UCLASS()
class FARWING_API AFarwingVegetation : public AActor
{
	GENERATED_BODY()

public:
	AFarwingVegetation();
	virtual void Tick(float DeltaSeconds) override;

	/** Palme mitten in der dichtesten Gruppe (für Testbilder); false, wenn es keine gibt */
	bool GetShowcaseSpot(FVector& OutWorldCm) const;
	bool IsBuilt() const { return bBuilt; }

	UPROPERTY(EditAnywhere, Category = "Vegetation") int32 Seed = 1907;
	UPROPERTY(EditAnywhere, Category = "Vegetation") int32 MaxPalms = 1400;
	UPROPERTY(EditAnywhere, Category = "Vegetation") int32 MaxBushes = 4000;
	UPROPERTY(EditAnywhere, Category = "Vegetation") int32 MaxReeds = 14000;
	UPROPERTY(EditAnywhere, Category = "Vegetation") int32 LoneTrees = 160;

private:
	void Build();
	UStaticMesh* MakeMesh(const struct FVegMesh& M, UMaterialInterface* Mat, const TCHAR* Name);
	UHierarchicalInstancedStaticMeshComponent* MakeInstances(UStaticMesh* Mesh, bool bShadow, float CullEndCm);
	bool TraceGround(const FVector2D& XY, float& OutZ, float& OutNormalZ) const;

	UPROPERTY(Transient) TArray<TObjectPtr<UHierarchicalInstancedStaticMeshComponent>> Sets;
	TArray<FVector> PalmSpots;
	bool bBuilt = false;
	bool bShown = true;
};
