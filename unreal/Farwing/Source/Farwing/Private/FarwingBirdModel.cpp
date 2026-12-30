#include "FarwingBirdModel.h"
#include "ProceduralMeshComponent.h"
#include "Materials/MaterialInterface.h"

namespace FarwingBirdModel
{
	FPalette FPalette::Falcon()
	{
		FPalette P;
		P.Back = FLinearColor(0.05f, 0.058f, 0.07f);       // schiefergrau
		P.BackDark = FLinearColor(0.02f, 0.022f, 0.028f);
		P.Belly = FLinearColor(0.55f, 0.48f, 0.38f);       // cremefarben
		P.Bars = FLinearColor(0.06f, 0.055f, 0.05f);
		P.Hood = FLinearColor(0.012f, 0.012f, 0.014f);     // Kappe, Bartstreif, Handschwingen
		P.Cheek = FLinearColor(0.64f, 0.60f, 0.52f);       // Wange und Kehle
		P.Beak = FLinearColor(0.85f, 0.60f, 0.08f);        // Wachshaut, Augenring, Füße
		P.BeakTip = FLinearColor(0.05f, 0.06f, 0.075f);
		P.Barring = 1.f;
		P.bMalarStripe = true;
		return P;
	}

	FPalette FPalette::Dove()
	{
		FPalette P;
		P.Back = FLinearColor(0.36f, 0.38f, 0.43f);        // hell taubengrau – hebt sich vom Sand und vom Himmel ab
		P.BackDark = FLinearColor(0.06f, 0.06f, 0.07f);    // dunkle Flügelbinden und Spitzen
		P.Belly = FLinearColor(0.62f, 0.63f, 0.66f);       // helle Unterseite blitzt beim Flügelschlag
		P.Bars = FLinearColor(0.08f, 0.08f, 0.09f);
		P.Hood = FLinearColor(0.07f, 0.09f, 0.09f);        // Hals mit grünlichem Schimmer
		P.Cheek = FLinearColor(0.12f, 0.14f, 0.15f);
		P.Beak = FLinearColor(0.10f, 0.08f, 0.08f);
		P.BeakTip = FLinearColor(0.35f, 0.30f, 0.28f);
		P.Barring = 0.f;
		P.bMalarStripe = false;
		return P;
	}

	FPalette FPalette::Raven()
	{
		FPalette P;
		P.Back = FLinearColor(0.012f, 0.012f, 0.016f);     // schwarz mit leichtem Blauschimmer
		P.BackDark = FLinearColor(0.006f, 0.006f, 0.008f);
		P.Belly = FLinearColor(0.018f, 0.018f, 0.022f);
		P.Bars = FLinearColor(0.01f, 0.01f, 0.012f);
		P.Hood = FLinearColor(0.008f, 0.008f, 0.01f);
		P.Cheek = FLinearColor(0.015f, 0.015f, 0.018f);
		P.Beak = FLinearColor(0.01f, 0.01f, 0.012f);
		P.BeakTip = FLinearColor(0.01f, 0.01f, 0.012f);
		P.Barring = 0.f;
		P.bMalarStripe = false;
		return P;
	}

	FPalette FPalette::Buzzard()
	{
		FPalette P;
		P.Back = FLinearColor(0.075f, 0.042f, 0.022f);
		P.BackDark = FLinearColor(0.035f, 0.02f, 0.012f);
		P.Belly = FLinearColor(0.36f, 0.25f, 0.15f);
		P.Bars = FLinearColor(0.10f, 0.06f, 0.03f);
		P.Hood = FLinearColor(0.045f, 0.028f, 0.016f);
		P.Cheek = FLinearColor(0.30f, 0.20f, 0.12f);
		P.Beak = FLinearColor(0.60f, 0.50f, 0.15f);
		P.BeakTip = FLinearColor(0.04f, 0.04f, 0.045f);
		P.Barring = 0.7f;
		P.bMalarStripe = false;
		return P;
	}

	FLinearColor FPalette::Slot(ESlot S) const
	{
		switch (S)
		{
		case ESlot::Back: return Back;
		case ESlot::Belly: return Belly;
		case ESlot::Hood: return Hood;
		default: return Beak;
		}
	}

	UMaterialInterface* LoadVertexMaterial()
	{
		return LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Farwing/Birds/M_BirdVertex.M_BirdVertex"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	}

	FVector WingTip(float Side)
	{
		return FVector(-16.5f, Side * 52.f, 1.f);
	}
}

namespace
{
	using FarwingBirdModel::FPalette;

	/** weicher Übergang von 0 bei A nach 1 bei B (A > B: fallend) */
	float Smooth(float A, float B, float X) { return A <= B ? FMath::SmoothStep(A, B, X) : 1.f - FMath::SmoothStep(B, A, X); }
	float Wave(float X, float Period, float Phase = 0.f) { return 0.5f + 0.5f * FMath::Sin(X * UE_TWO_PI / Period + Phase); }
	FLinearColor Mix(const FLinearColor& A, const FLinearColor& B, float T) { return FMath::Lerp(A, B, FMath::Clamp(T, 0.f, 1.f)); }

	/** Ein Netzteil mit einem Material und Vertexfarben. Wird beidseitig ausgegeben, damit dünne Flächen
	 *  (Flügel, Schwanz) von oben und unten sichtbar sind und die Dreiecksreihenfolge keine Rolle spielt. */
	struct FPart
	{
		TArray<FVector> V;
		TArray<FColor> C;
		TArray<int32> T;

		int32 Add(const FVector& P, const FLinearColor& Col)
		{
			C.Add(Col.ToFColor(true));   // sRGB: das Material entzerrt mit Potenz 2,2, so bleiben dunkle Töne fein abgestuft
			return V.Add(P);
		}
		void Quad(int32 A, int32 B, int32 Cc, int32 D) { T.Append({ A, B, Cc, A, Cc, D }); }

		void Emit(UProceduralMeshComponent* Mesh, int32 Section) const
		{
			const int32 N = V.Num();
			TArray<FVector> Verts = V;
			Verts.Append(V);
			TArray<FColor> Colors = C;
			Colors.Append(C);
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
			Mesh->CreateMeshSection(Section, Verts, Tris, Normals, UV, Colors, TArray<FProcMeshTangent>(), false);
		}
	};

	/** Querschnitt des Rumpfs an einer Stelle: Halbbreite, Halbhöhe, Mittelpunkt-Höhe */
	struct FStation { float X, HalfW, HalfH, Z; };

	/** feiner unterteilen (≈ Step cm), damit die Zeichnung in den Vertexfarben Platz hat */
	TArray<FStation> Resample(const TArray<FStation>& In, float Step)
	{
		TArray<FStation> Out;
		for (int32 i = 0; i + 1 < In.Num(); ++i)
		{
			const FStation& A = In[i];
			const FStation& B = In[i + 1];
			const int32 N = FMath::Max(1, FMath::CeilToInt32((B.X - A.X) / Step));
			for (int32 k = 0; k < N; ++k)
			{
				const float T = FMath::SmoothStep(0.f, 1.f, static_cast<float>(k) / N) * 0.5f + static_cast<float>(k) / N * 0.5f;
				Out.Add({ FMath::Lerp(A.X, B.X, static_cast<float>(k) / N), FMath::Lerp(A.HalfW, B.HalfW, T),
					FMath::Lerp(A.HalfH, B.HalfH, T), FMath::Lerp(A.Z, B.Z, T) });
			}
		}
		Out.Add(In.Last());
		return Out;
	}

	FVector RingPoint(const FStation& S, float Angle)
	{
		// etwas flacher auf dem Rücken, voller am Bauch
		const float C = FMath::Cos(Angle), Sn = FMath::Sin(Angle);
		const float H = Sn >= 0.f ? S.HalfH * 0.9f : S.HalfH * 1.05f;
		return FVector(S.X, S.HalfW * C, S.Z + H * Sn);
	}

	template <typename FPaint>
	void Loft(const TArray<FStation>& Stations, int32 Around, float A0, float A1, FPart& Part, FPaint Paint)
	{
		const int32 Base = Part.V.Num();
		for (const FStation& S : Stations)
		{
			for (int32 j = 0; j <= Around; ++j)
			{
				const FVector P = RingPoint(S, FMath::Lerp(A0, A1, static_cast<float>(j) / Around));
				Part.Add(P, Paint(P, S));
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

	/** Kopfoberfläche: Y-Abstand bei (X, Z) aus den Querschnitten */
	float SurfaceY(const TArray<FStation>& St, float X, float Z)
	{
		int32 i = 0;
		while (i + 2 < St.Num() && St[i + 1].X < X) ++i;
		const float T = FMath::Clamp((X - St[i].X) / FMath::Max(St[i + 1].X - St[i].X, 0.01f), 0.f, 1.f);
		const float HalfW = FMath::Lerp(St[i].HalfW, St[i + 1].HalfW, T);
		const float H = FMath::Lerp(St[i].HalfH, St[i + 1].HalfH, T) * 0.9f;
		const float Zc = FMath::Lerp(St[i].Z, St[i + 1].Z, T);
		const float S = FMath::Clamp((Z - Zc) / FMath::Max(H, 0.1f), -1.f, 1.f);
		return HalfW * FMath::Sqrt(1.f - S * S);
	}

	/** Auge: runde Scheibe, an die Kopfseite angeschmiegt, dunkle Pupille, beim Falken gelber Augenring */
	void AddEye(FPart& Part, const TArray<FStation>& Head, float X, float Z, float Side, const FPalette& Pal)
	{
		constexpr int32 Seg = 12;
		const FLinearColor Iris(0.008f, 0.006f, 0.005f);
		auto On = [&](float Dx, float Dz, float Lift) { return FVector(X + Dx, Side * (SurfaceY(Head, X + Dx, Z + Dz) + Lift), Z + Dz); };
		const int32 C0 = Part.Add(On(0.f, 0.f, 0.12f), Iris);
		const int32 Inner = Part.V.Num();
		for (int32 j = 0; j < Seg; ++j)
		{
			const float A = UE_TWO_PI * j / Seg;
			Part.Add(On(0.7f * FMath::Cos(A), 0.7f * FMath::Sin(A), 0.1f), Iris);
		}
		const int32 Outer = Part.V.Num();
		for (int32 j = 0; j < Seg; ++j)
		{
			const float A = UE_TWO_PI * j / Seg;
			Part.Add(On(1.05f * FMath::Cos(A), 1.05f * FMath::Sin(A), 0.04f), Pal.bMalarStripe ? Pal.Beak : Pal.Hood);
		}
		for (int32 j = 0; j < Seg; ++j)
		{
			const int32 N = (j + 1) % Seg;
			Part.T.Append({ C0, Inner + j, Inner + N });
			Part.Quad(Inner + j, Outer + j, Outer + N, Inner + N);
		}
	}
}

void FarwingBirdModel::BuildBody(UProceduralMeshComponent* Mesh, const FPalette& Pal)
{
	// Rumpf vom Schwanzansatz (−X) bis zur Kopfspitze (+X)
	const TArray<FStation> Torso = Resample({
		{ -21.f, 2.2f, 1.6f, 0.5f }, { -16.f, 4.2f, 3.4f, 0.2f }, { -9.f, 6.2f, 5.6f, 0.f },
		{ -2.f, 7.0f, 6.6f, 0.f },  { 4.f, 6.6f, 6.4f, 0.4f },   { 9.f, 5.0f, 5.0f, 1.2f },
		{ 12.f, 4.0f, 4.1f, 2.0f },
	}, 0.7f);
	const TArray<FStation> Head = Resample({
		{ 12.f, 4.0f, 4.1f, 2.0f }, { 15.f, 4.3f, 4.3f, 2.8f }, { 18.f, 4.0f, 3.9f, 3.1f },
		{ 20.5f, 2.9f, 2.9f, 3.0f }, { 22.f, 1.4f, 1.6f, 2.8f }, { 22.6f, 0.3f, 0.4f, 2.7f },
	}, 0.5f);

	// Rücken: Schiefergrau mit dunkleren Federsäumen, zum Nacken in die Kappe übergehend
	auto PaintBack = [&Pal](const FVector& P, const FStation&)
	{
		FLinearColor C = Mix(Pal.Back, Pal.BackDark, 0.45f * Smooth(0.6f, 0.9f, Wave(P.X + FMath::Abs(P.Y) * 0.35f, 2.6f)));
		return Mix(C, Pal.bMalarStripe ? Pal.Hood : Pal.BackDark, Smooth(7.f, 11.5f, P.X));
	};
	// Bauch: hell, Brust nur getupft, Bauch und Flanken quer gebändert
	auto PaintBelly = [&Pal](const FVector& P, const FStation& S)
	{
		const float Bars = Smooth(0.58f, 0.85f, Wave(P.X, 2.2f)) * Smooth(8.f, 3.f, P.X);
		const float Spots = Smooth(0.7f, 0.9f, Wave(P.X, 1.8f) * Wave(P.Y, 1.6f, 1.f)) * Smooth(2.f, 5.f, P.X) * Smooth(11.f, 8.f, P.X);
		const float Side = Smooth(0.55f, 0.95f, FMath::Abs(P.Y) / FMath::Max(S.HalfW, 0.1f));   // Flanken dunkler
		FLinearColor C = Mix(Pal.Belly, Pal.Bars, (0.8f * Bars + 0.6f * Spots) * Pal.Barring);
		return Mix(C, Pal.Back, Side * 0.35f * Smooth(10.f, 6.f, P.X));
	};
	// Kappe; beim Falken heller Wangenfleck hinter dem Bartstreif
	auto PaintHood = [&Pal](const FVector& P, const FStation&)
	{
		if (!Pal.bMalarStripe) return Mix(Pal.Back, Pal.BackDark, 0.5f);
		const float Cheek = Smooth(12.5f, 13.8f, P.X) * Smooth(16.6f, 15.4f, P.X) * Smooth(3.4f, 2.4f, P.Z);
		return Mix(Pal.Hood, Pal.Cheek, Cheek);
	};
	// Kehle hell, beim Falken mit breitem schwarzem Bartstreif unter dem Auge
	auto PaintThroat = [&Pal](const FVector& P, const FStation& S)
	{
		if (!Pal.bMalarStripe) return Mix(Pal.Belly, Pal.Back, 0.3f);
		const float Malar = Smooth(0.42f, 0.62f, FMath::Abs(P.Y) / FMath::Max(S.HalfW, 0.1f))
			* Smooth(15.2f, 16.4f, P.X) * Smooth(21.2f, 20.f, P.X);
		return Mix(Pal.Cheek, Pal.Hood, Malar);
	};

	constexpr int32 Around = 22;   // je Halbkreis
	FPart BackP, BellyP, HoodP, ThroatP, BeakP;
	Loft(Torso, Around, 0.f, UE_PI, BackP, PaintBack);
	Loft(Torso, Around, UE_PI, UE_TWO_PI, BellyP, PaintBelly);
	Loft(Head, Around, 0.15f, UE_PI - 0.15f, HoodP, PaintHood);
	Loft(Head, Around, UE_PI - 0.15f, UE_TWO_PI + 0.15f, ThroatP, PaintThroat);

	// Hakenschnabel: gelbe Wachshaut an der Wurzel, dunkle, nach unten gebogene Spitze
	auto BeakCol = [&Pal](float X) { return Mix(Pal.Beak, Pal.BeakTip, Smooth(22.3f, 23.4f, X)); };
	constexpr int32 Seg = 10, Rings = 5;
	const int32 BeakBase = BeakP.V.Num();
	for (int32 r = 0; r < Rings; ++r)
	{
		const float T = static_cast<float>(r) / Rings;
		const FVector C = FVector(21.3f, 0.f, 2.5f) + FVector(3.6f * T, 0.f, -1.1f * T * T - 0.2f * T);
		const float Rad = 1.15f * (1.f - T * 0.85f);
		for (int32 j = 0; j < Seg; ++j)
		{
			const float A = UE_TWO_PI * j / Seg;
			const FVector P = C + FVector(0.f, Rad * FMath::Cos(A), Rad * 0.95f * FMath::Sin(A));
			BeakP.Add(P, BeakCol(P.X));
		}
	}
	const int32 Tip = BeakP.Add(FVector(25.3f, 0.f, 0.9f), Pal.BeakTip);
	for (int32 r = 0; r + 1 < Rings; ++r)
	{
		for (int32 j = 0; j < Seg; ++j)
		{
			const int32 A = BeakBase + r * Seg + j, B = BeakBase + r * Seg + (j + 1) % Seg;
			BeakP.Quad(A, B, B + Seg, A + Seg);
		}
	}
	for (int32 j = 0; j < Seg; ++j)
	{
		BeakP.T.Append({ BeakBase + (Rings - 1) * Seg + j, BeakBase + (Rings - 1) * Seg + (j + 1) % Seg, Tip });
	}

	// Augen an den Kopfseiten
	for (float Sy : { -1.f, 1.f }) AddEye(BeakP, Head, 18.4f, 3.75f, Sy, Pal);

	// eingezogene Füße unter dem Bauch
	for (float Sy : { -2.2f, 2.2f })
	{
		const int32 A = BeakP.Add(FVector(-6.f, Sy - 0.8f, -6.2f), Pal.Beak);
		const int32 B = BeakP.Add(FVector(-6.f, Sy + 0.8f, -6.2f), Pal.Beak);
		const int32 C = BeakP.Add(FVector(-13.f, Sy + 0.6f, -4.6f), Pal.Beak);
		const int32 D = BeakP.Add(FVector(-13.f, Sy - 0.6f, -4.6f), Pal.Beak);
		BeakP.Quad(A, B, C, D);
	}

	Mesh->ClearAllMeshSections();
	BackP.Emit(Mesh, 0);
	BellyP.Emit(Mesh, 1);
	HoodP.Emit(Mesh, 2);
	ThroatP.Emit(Mesh, 3);
	BeakP.Emit(Mesh, 4);
}

void FarwingBirdModel::BuildWing(UProceduralMeshComponent* Mesh, float Side, const FPalette& Pal)
{
	// Spitzer Falkenflügel: breiter Arm, Handgelenk bei ≈ 35 % nach vorn, lange spitze Handschwingen.
	// Die Hinterkante ist in Federspitzen gezackt, an der Hand tiefer (abgespreizte Handschwingen).
	constexpr float Span = 50.f;
	constexpr int32 NS = 80, NC = 22, Feathers = 20;
	auto Leading = [](float T) { return T < 0.35f ? FMath::Lerp(5.f, 8.f, T / 0.35f) : 8.f - 24.f * FMath::Pow((T - 0.35f) / 0.65f, 1.5f); };
	auto Trailing = [](float T) { return T < 0.35f ? FMath::Lerp(-11.f, -13.f, T / 0.35f) : -13.f - 4.f * FMath::Square((T - 0.35f) / 0.65f); };
	auto Serration = [](float T)
	{
		const float F = FMath::Frac(T * Feathers);
		const float Tooth = FMath::Sqrt(FMath::Max(0.f, 1.f - FMath::Square(2.f * F - 1.f)));   // runde Federspitze
		return Tooth * FMath::Lerp(0.7f, 3.2f, FMath::SmoothStep(0.55f, 0.95f, T)) * (1.f - FMath::SmoothStep(0.97f, 1.f, T));
	};

	auto Point = [&](float T, float U, bool bTop)
	{
		const float Le = Leading(T);
		const float Te = FMath::Min(Trailing(T) - Serration(T), Le - 1.f);
		const float X = FMath::Lerp(Le, Te, U);
		const float Camber = FMath::Sin(UE_PI * FMath::Pow(U, 0.7f)) * (bTop ? 1.6f : 0.35f) * (1.f - 0.75f * T);
		const float Z = T * 2.5f + Camber - (T * T) * 1.5f;   // leichte V-Stellung, Spitze wieder etwas tiefer
		return FVector(X, Side * (2.f + T * Span), Z);
	};
	auto Paint = [&](float T, float U, const FVector& P, bool bTop)
	{
		if (bTop)
		{
			// Oberseite: Federreihen als feine Querbänder, dunkle Hinterkante, fast schwarze Handschwingen
			FLinearColor C = Mix(Pal.Back, Pal.BackDark, 0.4f * Smooth(0.55f, 0.9f, Wave(P.X, 2.8f)));
			C = Mix(C, Pal.BackDark, 0.5f * Smooth(0.72f, 1.f, U));
			return Mix(C, Pal.Hood, 0.88f * Smooth(0.55f, 0.92f, T));
		}
		// Unterseite: dichte Querbänderung, dunklere Flügelspitze und Hinterkante
		const float Bars = Smooth(0.52f, 0.82f, Wave(P.X + FMath::Abs(P.Y) * 0.12f, 2.4f));
		FLinearColor C = Mix(Pal.Belly, Pal.Bars, 0.7f * Bars * Pal.Barring);
		C = Mix(C, Pal.Bars, 0.35f * Smooth(0.8f, 1.f, U));
		return Mix(C, Mix(Pal.Bars, Pal.Hood, 0.5f), 0.6f * Smooth(0.7f, 1.f, T));
	};
	auto Grid = [&](FPart& Part, int32 S0, int32 S1, bool bTop)
	{
		const int32 Base = Part.V.Num();
		for (int32 i = S0; i <= S1; ++i)
		{
			for (int32 j = 0; j <= NC; ++j)
			{
				const float T = static_cast<float>(i) / NS, U = static_cast<float>(j) / NC;
				const FVector P = Point(T, U, bTop);
				Part.Add(P, Paint(T, U, P, bTop));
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
	constexpr int32 TipFrom = NS * 11 / 16;   // äußere Handschwingen (nur für das Grundfarben-Material getrennt)
	FPart Upper, Lower, TipUpper;
	Grid(Upper, 0, TipFrom, true);
	Grid(TipUpper, TipFrom, NS, true);
	Grid(Lower, 0, NS, false);

	Mesh->ClearAllMeshSections();
	Upper.Emit(Mesh, 0);
	Lower.Emit(Mesh, 1);
	TipUpper.Emit(Mesh, 2);
}

void FarwingBirdModel::BuildTail(UProceduralMeshComponent* Mesh, const FPalette& Pal)
{
	// Fächer: 18 cm lang, hinten 13 cm breit, gerundet, Hinterkante in 12 Federspitzen
	constexpr int32 NL = 24, NW = 24, Feathers = 12;
	FPart Upper, Lower;
	for (FPart* Part : { &Upper, &Lower })
	{
		const bool bTop = Part == &Upper;
		const float Z = bTop ? 0.25f : -0.25f;
		const int32 Base = Part->V.Num();
		for (int32 i = 0; i <= NL; ++i)
		{
			const float S = static_cast<float>(i) / NL;
			for (int32 j = 0; j <= NW; ++j)
			{
				const float W = static_cast<float>(j) / NW * 2.f - 1.f;
				const float F = FMath::Frac((W * 0.5f + 0.5f) * Feathers);
				const float Tooth = FMath::Sqrt(FMath::Max(0.f, 1.f - FMath::Square(2.f * F - 1.f))) * 0.9f;
				const float X = -18.f * S - 2.f * (1.f - W * W) * S - Tooth * S * S * S;
				// Schwanzbinden, breite dunkle Endbinde, heller Saum
				const float Band = Smooth(0.55f, 0.85f, Wave(X, 3.2f));
				const float EndBand = Smooth(-14.f, -15.5f, X) * Smooth(-18.6f, -17.4f, X);
				const float Tip = Smooth(-18.4f, -19.4f, X);
				FLinearColor C = bTop ? Mix(Pal.Back, Pal.BackDark, 0.6f * Band) : Mix(Pal.Belly, Pal.Bars, 0.55f * Band * Pal.Barring);
				C = Mix(C, Pal.Hood, 0.85f * EndBand);
				C = Mix(C, Pal.Cheek, 0.7f * Tip);
				Part->Add(FVector(X, W * FMath::Lerp(2.5f, 6.5f, S), Z), C);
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

void FarwingBirdModel::BuildLeg(UProceduralMeshComponent* Mesh, const FPalette& Pal)
{
	// Bein im Hüft-Koordinatensystem: Hüfte im Ursprung, Fuß bei Z = −LegLength.
	// Befiederte „Hosen“, gelber Lauf, drei Zehen nach vorn, eine nach hinten, dunkle Krallen.
	FPart Part;
	auto Tube = [&Part](const FVector& A, const FVector& B, float RA, float RB, const FLinearColor& CA, const FLinearColor& CB, int32 Seg = 8)
	{
		const FVector Dir = (B - A).GetSafeNormal();
		const FVector U = FVector::CrossProduct(Dir, FMath::Abs(Dir.Z) > 0.9f ? FVector::ForwardVector : FVector::UpVector).GetSafeNormal();
		const FVector W = FVector::CrossProduct(Dir, U);
		const int32 Base = Part.V.Num();
		for (int32 r = 0; r < 2; ++r)
		{
			for (int32 j = 0; j <= Seg; ++j)
			{
				const float Q = j * UE_TWO_PI / Seg;
				const FVector Off = (U * FMath::Cos(Q) + W * FMath::Sin(Q)) * (r == 0 ? RA : RB);
				Part.Add((r == 0 ? A : B) + Off, r == 0 ? CA : CB);
			}
		}
		for (int32 j = 0; j < Seg; ++j) Part.Quad(Base + j, Base + Seg + 1 + j, Base + Seg + 2 + j, Base + j + 1);
		// Kappe am Ende
		const int32 Tip = Part.Add(B + Dir * RB * 0.6f, CB);
		for (int32 j = 0; j < Seg; ++j) Part.T.Append({ Base + Seg + 1 + j, Tip, Base + Seg + 2 + j });
	};
	const FLinearColor Yellow(0.80f, 0.62f, 0.12f), YellowDark(0.55f, 0.40f, 0.08f), Claw(0.03f, 0.03f, 0.03f);
	const FLinearColor Thigh = Mix(Pal.Belly, Pal.Bars, 0.35f);
	Tube(FVector(0, 0, 0.5f), FVector(0.3f, 0, -2.8f), 1.7f, 1.0f, Pal.Belly, Thigh, 10);   // befiederter Oberschenkel
	Tube(FVector(0.3f, 0, -2.6f), FVector(0.2f, 0, -LegLength + 0.4f), 0.55f, 0.5f, Yellow, Yellow);
	const FVector Foot(0.2f, 0, -LegLength + 0.35f);
	struct FToe { float YawDeg, Len; };
	const FToe Toes[] = { { -28.f, 2.9f }, { 0.f, 3.6f }, { 26.f, 2.7f }, { 180.f, 1.9f } };
	for (const FToe& T : Toes)
	{
		const FVector D = FRotator(0.f, T.YawDeg, 0.f).Vector();
		const FVector End = Foot + D * T.Len + FVector(0, 0, -0.15f);
		Tube(Foot, End, 0.42f, 0.3f, Yellow, YellowDark, 6);
		Tube(End, End + D * 0.7f + FVector(0, 0, -0.45f), 0.26f, 0.05f, Claw, Claw, 5);   // Kralle
	}
	Mesh->ClearAllMeshSections();
	Part.Emit(Mesh, 0);
}
