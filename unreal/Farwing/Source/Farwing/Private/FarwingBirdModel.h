#pragma once

#include "CoreMinimal.h"

class UProceduralMeshComponent;
class UMaterialInterface;

/**
 * Prozedurales Vogelmodell (Wanderfalke, ≈ 45 cm Körper, ≈ 1,1 m Spannweite), bis ein echtes
 * Modell mit Federn und Skelett kommt. Alle Maße in cm, Blickrichtung +X, oben +Z.
 *
 * Die Gefiederzeichnung (Bänderung, Bartstreif, Augen, Schwanzbinden, dunkle Handschwingen) steckt in den
 * Vertexfarben (sRGB). Das Material /Game/Farwing/Birds/M_BirdVertex (von build_desert.py angelegt) zeigt sie an.
 * Fehlt es, bekommt jede Mesh-Section eine Grundfarbe aus der Palette (siehe *Slots-Tabellen).
 */
namespace FarwingBirdModel
{
	enum ESlot : int32 { Back = 0, Belly = 1, Hood = 2, Beak = 3, SlotCount = 4 };

	/** Farbe je Mesh-Section (nur ohne Vertexfarben-Material) */
	inline const ESlot BodySlots[] = { Back, Belly, Hood, Belly, Beak };
	inline const ESlot WingSlots[] = { Back, Belly, Hood };
	inline const ESlot TailSlots[] = { Back, Belly };

	/** Farben einer Vogelart (linear) */
	struct FPalette
	{
		FLinearColor Back, BackDark, Belly, Bars, Hood, Cheek, Beak, BeakTip;
		float Barring = 1.f;        // Stärke der Querbänderung am Bauch und unter den Flügeln
		bool bMalarStripe = true;   // Bartstreif und dunkle Kappe (Falke)

		static FPalette Falcon();
		static FPalette Buzzard();
		static FPalette Dove();
		static FPalette Raven();

		FLinearColor Slot(ESlot S) const;
	};

	void BuildBody(UProceduralMeshComponent* Mesh, const FPalette& Pal);

	/** Side = +1 rechter Flügel (Spannweite entlang +Y), −1 linker Flügel */
	void BuildWing(UProceduralMeshComponent* Mesh, float Side, const FPalette& Pal);

	/** Schwanzfächer, Ansatz im Ursprung, nach −X */
	void BuildTail(UProceduralMeshComponent* Mesh, const FPalette& Pal);

	/** Bein mit Fuß, Hüfte im Ursprung, Fuß bei Z = −LegLength (nur am Boden sichtbar) */
	constexpr float LegLength = 7.5f;
	void BuildLeg(UProceduralMeshComponent* Mesh, const FPalette& Pal);

	/** Flügelspitze in Flügel-Koordinaten (für Strömungslinien) */
	FVector WingTip(float Side);

	/** Vertexfarben-Material, nullptr wenn build_desert.py es noch nicht angelegt hat */
	UMaterialInterface* LoadVertexMaterial();
}
