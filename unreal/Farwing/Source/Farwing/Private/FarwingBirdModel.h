#pragma once

#include "CoreMinimal.h"

class UProceduralMeshComponent;

/**
 * Prozedurales Falkenmodell (Wanderfalke, ≈ 45 cm Körper, ≈ 1,1 m Spannweite), bis ein echtes
 * Modell mit Federn und Skelett kommt. Alle Maße in cm, Blickrichtung +X, oben +Z.
 *
 * Farben: Rücken/Oberseite schiefergrau, Bauch/Unterseite hell, Kopfkappe und Flügelspitzen fast schwarz,
 * Schnabel und Füße gelb. Welche Mesh-Section welche Farbe bekommt, steht in den *Slots-Tabellen.
 */
namespace FarwingBirdModel
{
	enum ESlot : int32 { Back = 0, Belly = 1, Hood = 2, Beak = 3, SlotCount = 4 };

	/** Farbe je Mesh-Section */
	inline const ESlot BodySlots[] = { Back, Belly, Hood, Belly, Beak };
	inline const ESlot WingSlots[] = { Back, Belly, Hood };
	inline const ESlot TailSlots[] = { Back, Belly };

	void BuildBody(UProceduralMeshComponent* Mesh);

	/** Side = +1 rechter Flügel (Spannweite entlang +Y), −1 linker Flügel */
	void BuildWing(UProceduralMeshComponent* Mesh, float Side);

	/** Schwanzfächer, Ansatz im Ursprung, nach −X */
	void BuildTail(UProceduralMeshComponent* Mesh);
}
