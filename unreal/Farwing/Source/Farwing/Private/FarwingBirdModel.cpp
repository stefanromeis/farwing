#include "FarwingBirdModel.h"
#include "ProceduralMeshComponent.h"

namespace
{
	/** Ein Netzteil mit einem Material. Wird beidseitig ausgegeben, damit dünne Flächen (Flügel, Schwanz)
	 *  von oben und unten sichtbar sind und die Dreiecksreihenfolge keine Rolle spielt. */
	struct FPart
	{
		TArray<FVector> V;
		TArray<int32> T;

		int32 Add(const FVector& P) { return V.Add(P); }
		void Quad(int32 A, int32 B, int32 C, int32 D) { T.Append({ A, B, C, A, C, D }); }

		void Emit(UProceduralMeshComponent* Mesh, int32 Section) const
		{
			const int32 N = V.Num();
			TArray<FVector> Verts = V;
			Verts.Append(V);
			TArray<int32> Tris = T;
			for (int32 i = 0; i < T.Num(); i += 3)   // zweite Seite mit umgekehrter Reihenfolge
			{
				Tris.Append({ T[i] + N, T[i + 2] + N, T[i + 1] + N });
			}
			// glatte Normalen: sichtbar ist jeweils die Seite, für die (P1 − P2) × (P0 − P2) zum Betrachter zeigt
			// (im Spiel geprüft); so bekommt jede der beiden Seiten ihre eigene, nach außen zeigende Normale
			TArray<FVector> Normals;
			Normals.Init(FVector::ZeroVector, Verts.Num());
			for (int32 i = 0; i < Tris.Num(); i += 3)
			{
				const FVector& P0 = Verts[Tris[i]];
				const FVector& P1 = Verts[Tris[i + 1]];
				const FVector& P2 = Verts[Tris[i + 2]];
				const FVector Fn = FVector::CrossProduct(P1 - P2, P0 - P2);
				Normals[Tris[i]] += Fn; Normals[Tris[i + 1]] += Fn; Normals[Tris[i + 2]] += Fn;
			}
			for (FVector& Nrm : Normals) Nrm = Nrm.GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);

			TArray<FVector2D> UV;
			UV.Init(FVector2D::ZeroVector, Verts.Num());
			Mesh->CreateMeshSection(Section, Verts, Tris, Normals, UV, TArray<FColor>(), TArray<FProcMeshTangent>(), false);
		}
	};

	/** Querschnitt des Rumpfs an einer Stelle: Halbbreite, Halbhöhe, Mittelpunkt-Höhe */
	struct FStation { float X, HalfW, HalfH, Z; };

	FVector RingPoint(const FStation& S, float Angle)
	{
		// etwas flacher auf dem Rücken, voller am Bauch
		const float C = FMath::Cos(Angle), Sn = FMath::Sin(Angle);
		const float H = Sn >= 0.f ? S.HalfH * 0.9f : S.HalfH * 1.05f;
		return FVector(S.X, S.HalfW * C, S.Z + H * Sn);
	}

	void Loft(const TArray<FStation>& Stations, int32 Around, float A0, float A1, FPart& Part)
	{
		const int32 Base = Part.V.Num();
		for (const FStation& S : Stations)
		{
			for (int32 j = 0; j <= Around; ++j)
			{
				Part.Add(RingPoint(S, FMath::Lerp(A0, A1, static_cast<float>(j) / Around)));
			}
		}
		const int32 Row = Around + 1;
		for (int32 i = 0; i + 1 < Stations.Num(); ++i)
		{
			for (int32 j = 0; j < Around; ++j)
			{
				const int32 A = Base + i * Row + j;
				Part.Quad(A, A + Row, A + Row + 1, A + 1);
			}
		}
	}
}

void FarwingBirdModel::BuildBody(UProceduralMeshComponent* Mesh)
{
	// Rumpf vom Schwanzansatz (−X) bis zur Kopfspitze (+X)
	const TArray<FStation> Torso = {
		{ -21.f, 2.2f, 1.6f, 0.5f }, { -16.f, 4.2f, 3.4f, 0.2f }, { -9.f, 6.2f, 5.6f, 0.f },
		{ -2.f, 7.0f, 6.6f, 0.f },  { 4.f, 6.6f, 6.4f, 0.4f },   { 9.f, 5.0f, 5.0f, 1.2f },
		{ 12.f, 4.0f, 4.1f, 2.0f },
	};
	const TArray<FStation> Head = {
		{ 12.f, 4.0f, 4.1f, 2.0f }, { 15.f, 4.3f, 4.3f, 2.8f }, { 18.f, 4.0f, 3.9f, 3.1f },
		{ 20.5f, 2.9f, 2.9f, 3.0f }, { 22.f, 1.4f, 1.6f, 2.8f }, { 22.6f, 0.3f, 0.4f, 2.7f },
	};

	constexpr int32 Around = 10;   // je Halbkreis
	FPart Back, Belly, Hood, Throat, Beak;
	Loft(Torso, Around, 0.f, UE_PI, Back);              // Oberseite
	Loft(Torso, Around, UE_PI, UE_TWO_PI, Belly);       // Unterseite
	Loft(Head, Around, 0.15f, UE_PI - 0.15f, Hood);     // Kappe mit „Bartstreif“ an den Seiten
	Loft(Head, Around, UE_PI - 0.15f, UE_TWO_PI + 0.15f, Throat);

	// Hakenschnabel: kurzer, nach unten gebogener Kegel
	const int32 Seg = 8;
	const FVector Root(21.5f, 0.f, 2.4f);
	const int32 Tip = Beak.Add(FVector(25.2f, 0.f, 1.0f));
	const int32 RingStart = Beak.V.Num();
	for (int32 j = 0; j < Seg; ++j)
	{
		const float A = UE_TWO_PI * j / Seg;
		Beak.Add(Root + FVector(0.f, 1.1f * FMath::Cos(A), 1.0f * FMath::Sin(A)));
	}
	for (int32 j = 0; j < Seg; ++j)
	{
		Beak.T.Append({ RingStart + j, RingStart + (j + 1) % Seg, Tip });
	}
	// eingezogene Füße unter dem Bauch
	for (float Sy : { -2.2f, 2.2f })
	{
		const int32 A = Beak.Add(FVector(-6.f, Sy - 0.8f, -6.2f));
		const int32 B = Beak.Add(FVector(-6.f, Sy + 0.8f, -6.2f));
		const int32 C = Beak.Add(FVector(-13.f, Sy + 0.6f, -4.6f));
		const int32 D = Beak.Add(FVector(-13.f, Sy - 0.6f, -4.6f));
		Beak.Quad(A, B, C, D);
	}

	Mesh->ClearAllMeshSections();
	Back.Emit(Mesh, 0);
	Belly.Emit(Mesh, 1);
	Hood.Emit(Mesh, 2);
	Throat.Emit(Mesh, 3);
	Beak.Emit(Mesh, 4);
}

void FarwingBirdModel::BuildWing(UProceduralMeshComponent* Mesh, float Side)
{
	// Spitzer Falkenflügel: breiter Arm, Handgelenk bei ≈ 35 % nach vorn, lange spitze Handschwingen
	constexpr float Span = 50.f;
	constexpr int32 NS = 16, NC = 6;
	auto Leading = [](float T) { return T < 0.35f ? FMath::Lerp(5.f, 8.f, T / 0.35f) : 8.f - 24.f * FMath::Pow((T - 0.35f) / 0.65f, 1.5f); };
	auto Trailing = [](float T) { return T < 0.35f ? FMath::Lerp(-11.f, -13.f, T / 0.35f) : -13.f - 4.f * FMath::Square((T - 0.35f) / 0.65f); };

	FPart Upper, Lower, TipUpper;
	auto Point = [&](float T, float U, bool bTop)
	{
		const float Le = Leading(T), Te = FMath::Min(Trailing(T), Le - 1.f);
		const float X = FMath::Lerp(Le, Te, U);
		const float Camber = FMath::Sin(UE_PI * FMath::Pow(U, 0.7f)) * (bTop ? 1.6f : 0.35f) * (1.f - 0.75f * T);
		const float Z = T * 2.5f + Camber - (T * T) * 1.5f;   // leichte V-Stellung, Spitze wieder etwas tiefer
		return FVector(X, Side * (2.f + T * Span), Z);
	};
	auto Grid = [&](FPart& Part, int32 S0, int32 S1, bool bTop)
	{
		const int32 Base = Part.V.Num();
		for (int32 i = S0; i <= S1; ++i)
		{
			for (int32 j = 0; j <= NC; ++j)
			{
				Part.Add(Point(static_cast<float>(i) / NS, static_cast<float>(j) / NC, bTop));
			}
		}
		for (int32 i = 0; i < S1 - S0; ++i)
		{
			for (int32 j = 0; j < NC; ++j)
			{
				const int32 A = Base + i * (NC + 1) + j;
				Part.Quad(A, A + NC + 1, A + NC + 2, A + 1);
			}
		}
	};
	constexpr int32 TipFrom = 11;   // äußere Handschwingen dunkler
	Grid(Upper, 0, TipFrom, true);
	Grid(TipUpper, TipFrom, NS, true);
	Grid(Lower, 0, NS, false);

	Mesh->ClearAllMeshSections();
	Upper.Emit(Mesh, 0);
	Lower.Emit(Mesh, 1);
	TipUpper.Emit(Mesh, 2);
}

void FarwingBirdModel::BuildTail(UProceduralMeshComponent* Mesh)
{
	// Fächer: 18 cm lang, hinten 13 cm breit, leicht gerundet
	constexpr int32 NL = 6, NW = 8;
	FPart Upper, Lower;
	for (FPart* Part : { &Upper, &Lower })
	{
		const float Z = Part == &Upper ? 0.25f : -0.25f;
		const int32 Base = Part->V.Num();
		for (int32 i = 0; i <= NL; ++i)
		{
			const float S = static_cast<float>(i) / NL;
			for (int32 j = 0; j <= NW; ++j)
			{
				const float W = static_cast<float>(j) / NW * 2.f - 1.f;
				const float X = -18.f * S - 2.f * (1.f - W * W) * S;
				Part->Add(FVector(X, W * FMath::Lerp(2.5f, 6.5f, S), Z));
			}
		}
		for (int32 i = 0; i < NL; ++i)
		{
			for (int32 j = 0; j < NW; ++j)
			{
				const int32 A = Base + i * (NW + 1) + j;
				Part->Quad(A, A + NW + 1, A + NW + 2, A + 1);
			}
		}
	}
	Mesh->ClearAllMeshSections();
	Upper.Emit(Mesh, 0);
	Lower.Emit(Mesh, 1);
}
