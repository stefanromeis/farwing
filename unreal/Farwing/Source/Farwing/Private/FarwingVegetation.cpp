#include "FarwingVegetation.h"
#include "Farwing.h"
#include "FarwingSettings.h"
#include "FarwingWater.h"

#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Landscape.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "MeshDescription.h"
#include "MeshDescriptionBuilder.h"
#include "StaticMeshAttributes.h"

/** Einfaches Dreiecksnetz mit Normalen und Vertexfarben (Alpha = wie stark der Wind den Punkt bewegt) */
struct FVegMesh
{
	TArray<FVector> V, N;
	TArray<FLinearColor> C;
	TArray<int32> T;

	int32 Add(const FVector& P, const FVector& Nrm, const FLinearColor& Col, float Sway)
	{
		N.Add(Nrm.GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector));
		C.Add(FLinearColor(Col.R, Col.G, Col.B, FMath::Clamp(Sway, 0.f, 1.f)));
		return V.Add(P);
	}
	void Tri(int32 A, int32 B, int32 Cc) { T.Append({ A, B, Cc }); }
	void Quad(int32 A, int32 B, int32 Cc, int32 D) { T.Append({ A, B, Cc, A, Cc, D }); }

	/** Röhre entlang eines Pfads (Stamm, Ast) */
	void Tube(const TArray<FVector>& Path, const TArray<float>& Radius, int32 Around,
		TFunctionRef<FLinearColor(int32 Ring)> Color, TFunctionRef<float(int32 Ring)> Sway)
	{
		const int32 Base = V.Num();
		for (int32 i = 0; i < Path.Num(); ++i)
		{
			const FVector Tan = (Path[FMath::Min(i + 1, Path.Num() - 1)] - Path[FMath::Max(i - 1, 0)]).GetSafeNormal();
			const FVector A = FVector::CrossProduct(Tan, FMath::Abs(Tan.Z) > 0.9f ? FVector::XAxisVector : FVector::UpVector).GetSafeNormal();
			const FVector B = FVector::CrossProduct(Tan, A);
			for (int32 j = 0; j <= Around; ++j)
			{
				const float Ang = UE_TWO_PI * j / Around;
				const FVector Dir = A * FMath::Cos(Ang) + B * FMath::Sin(Ang);
				Add(Path[i] + Dir * Radius[i], Dir, Color(i), Sway(i));
			}
		}
		for (int32 i = 0; i + 1 < Path.Num(); ++i)
		{
			for (int32 j = 0; j < Around; ++j)
			{
				const int32 P = Base + i * (Around + 1) + j;
				Quad(P, P + Around + 1, P + Around + 2, P + 1);
			}
		}
	}

	/** unregelmäßiges Ellipsoid (Baumkrone, Busch); oben heller, unten dunkler */
	void Blob(const FVector& Center, const FVector& R, const FLinearColor& Top, const FLinearColor& Bottom, float Sway, FRandomStream& Rng)
	{
		constexpr int32 Rings = 6, Segs = 10;
		const int32 Base = V.Num();
		for (int32 r = 0; r <= Rings; ++r)
		{
			const float Lat = -UE_HALF_PI + UE_PI * r / Rings;
			for (int32 s = 0; s <= Segs; ++s)
			{
				const float Lon = UE_TWO_PI * s / Segs;
				const FVector Dir(FMath::Cos(Lat) * FMath::Cos(Lon), FMath::Cos(Lat) * FMath::Sin(Lon), FMath::Sin(Lat));
				const float J = (s == Segs || r == 0 || r == Rings) ? 1.f : 1.f + Rng.FRandRange(-0.18f, 0.18f);
				const FVector P = Center + FVector(Dir.X * R.X, Dir.Y * R.Y, Dir.Z * R.Z) * J;
				const float Light = FMath::Clamp(Dir.Z * 0.5f + 0.5f + Rng.FRandRange(-0.12f, 0.12f), 0.f, 1.f);
				Add(P, FVector(Dir.X / R.X, Dir.Y / R.Y, Dir.Z / R.Z), FMath::Lerp(Bottom, Top, Light), Sway);
			}
		}
		// Naht schließen: letzter Längengrad nimmt die Position des ersten
		for (int32 r = 0; r <= Rings; ++r) V[Base + r * (Segs + 1) + Segs] = V[Base + r * (Segs + 1)];
		for (int32 r = 0; r < Rings; ++r)
		{
			for (int32 s = 0; s < Segs; ++s)
			{
				const int32 P = Base + r * (Segs + 1) + s;
				Quad(P, P + 1, P + Segs + 2, P + Segs + 1);
			}
		}
	}
};

namespace
{
	FLinearColor Vary(const FLinearColor& C, FRandomStream& Rng, float Amount)
	{
		const float K = 1.f + Rng.FRandRange(-Amount, Amount);
		return FLinearColor(C.R * K, C.G * K * (1.f + Rng.FRandRange(-0.05f, 0.05f)), C.B * K, 1.f);
	}

	/** Schirmakazie: kurzer, geneigter Stamm, Äste fächern auf, breite, flache Krone (≈ 6 m hoch, 9 m breit) */
	FVegMesh Acacia(FRandomStream& Rng)
	{
		FVegMesh M;
		const FLinearColor Bark(0.10f, 0.075f, 0.055f);
		const FLinearColor Leaf(0.105f, 0.15f, 0.035f), LeafDark(0.03f, 0.05f, 0.015f);
		const FVector Fork(35.f, 10.f, 250.f);
		M.Tube({ FVector::ZeroVector, FVector(12.f, 2.f, 130.f), Fork }, { 24.f, 18.f, 15.f }, 7,
			[&](int32) { return Bark; }, [](int32 i) { return i * 0.05f; });
		constexpr int32 Branches = 4;
		TArray<FVector> Ends;
		for (int32 b = 0; b < Branches; ++b)
		{
			const float A = UE_TWO_PI * (b + Rng.FRandRange(-0.2f, 0.2f)) / Branches;
			const float Reach = Rng.FRandRange(150.f, 230.f);
			const FVector End = Fork + FVector(FMath::Cos(A) * Reach, FMath::Sin(A) * Reach, Rng.FRandRange(220.f, 280.f));
			const FVector Mid = FMath::Lerp(Fork, End, 0.5f) + FVector(0, 0, -20.f);
			M.Tube({ Fork, Mid, End }, { 12.f, 8.f, 5.f }, 5, [&](int32) { return Bark; }, [](int32 i) { return 0.1f + i * 0.1f; });
			Ends.Add(End);
		}
		// Krone: mehrere flache Polster über den Astenden und in der Mitte
		M.Blob(FVector(Fork.X, Fork.Y, 540.f), FVector(200.f, 190.f, 60.f), Leaf, LeafDark, 0.6f, Rng);
		for (const FVector& E : Ends)
		{
			const FVector C = E + FVector(0, 0, Rng.FRandRange(10.f, 40.f));
			M.Blob(C, FVector(Rng.FRandRange(140.f, 190.f), Rng.FRandRange(140.f, 190.f), Rng.FRandRange(45.f, 65.f)), Vary(Leaf, Rng, 0.15f), LeafDark, 0.7f, Rng);
		}
		return M;
	}

	/** Dattelpalme: schlanker, leicht gebogener Stamm mit Ringen, Krone aus überhängenden Wedeln (≈ 9 m) */
	FVegMesh Palm(FRandomStream& Rng)
	{
		FVegMesh M;
		const float H = 900.f;
		TArray<FVector> Path; TArray<float> Rad;
		constexpr int32 Rings = 18;
		for (int32 i = 0; i <= Rings; ++i)
		{
			const float T = static_cast<float>(i) / Rings;
			Path.Add(FVector(70.f * T * T, 0.f, H * T));
			Rad.Add(FMath::Lerp(30.f, 19.f, T) * (i % 2 ? 1.08f : 1.f));   // Blattnarben-Ringe
		}
		const FLinearColor Trunk(0.14f, 0.10f, 0.065f), TrunkDark(0.08f, 0.058f, 0.04f);
		M.Tube(Path, Rad, 8, [&](int32 i) { return i % 2 ? Trunk : TrunkDark; }, [](int32 i) { return i * 0.01f; });

		const FVector Top = Path.Last() + FVector(0, 0, 20.f);
		const FLinearColor Frond(0.055f, 0.10f, 0.025f), FrondTip(0.20f, 0.18f, 0.06f);
		constexpr int32 Fronds = 16, Seg = 8;
		for (int32 f = 0; f < Fronds; ++f)
		{
			const float A = UE_TWO_PI * (f + Rng.FRandRange(-0.3f, 0.3f)) / Fronds;
			const FVector Dir(FMath::Cos(A), FMath::Sin(A), 0.f);
			const FVector Side(-Dir.Y, Dir.X, 0.f);
			const float L = Rng.FRandRange(360.f, 460.f);
			const float Rise = Rng.FRandRange(0.3f, 0.9f);   // junge Wedel stehen steiler
			const int32 Base = M.V.Num();
			for (int32 s = 0; s <= Seg; ++s)
			{
				const float T = static_cast<float>(s) / Seg;
				const FVector Spine = Top + Dir * (L * T) + FVector(0, 0, L * (Rise * T - 0.95f * T * T));
				const float W = 58.f * FMath::Pow(FMath::Sin(UE_PI * FMath::Min(T * 1.1f + 0.05f, 1.f)), 0.6f) + 4.f;
				const FLinearColor Col = FMath::Lerp(Frond, FrondTip, T * T);
				const FVector Up = FVector::CrossProduct(Side, Dir);
				M.Add(Spine + Side * W - Up * W * 0.3f, Up, Col, T);
				M.Add(Spine, Up, Col, T);
				M.Add(Spine - Side * W - Up * W * 0.3f, Up, Col, T);
			}
			for (int32 s = 0; s < Seg; ++s)
			{
				const int32 P = Base + s * 3;
				M.Quad(P, P + 3, P + 4, P + 1);
				M.Quad(P + 1, P + 4, P + 5, P + 2);
			}
		}
		return M;
	}

	/** Busch: drei bis vier verwachsene Polster, staubiges Olivgrün (≈ 1,5 m) */
	FVegMesh Bush(FRandomStream& Rng)
	{
		FVegMesh M;
		const FLinearColor Top(0.12f, 0.13f, 0.045f), Bottom(0.04f, 0.045f, 0.018f);
		const int32 N = Rng.RandRange(3, 4);
		for (int32 i = 0; i < N; ++i)
		{
			const float A = Rng.FRandRange(0.f, UE_TWO_PI), D = i == 0 ? 0.f : Rng.FRandRange(40.f, 80.f);
			const float R = Rng.FRandRange(55.f, 95.f);
			M.Blob(FVector(FMath::Cos(A) * D, FMath::Sin(A) * D, R * 0.7f), FVector(R, R * Rng.FRandRange(0.8f, 1.1f), R * 0.75f),
				Vary(Top, Rng, 0.2f), Bottom, 0.35f, Rng);
		}
		return M;
	}

	/** Schilfbüschel: schmale, überhängende Halme, unten grün, oben strohfarben (≈ 2 m) */
	FVegMesh Reeds(FRandomStream& Rng)
	{
		FVegMesh M;
		const FLinearColor Base(0.06f, 0.11f, 0.025f), Tip(0.32f, 0.28f, 0.11f);
		constexpr int32 Blades = 18, Seg = 5;
		for (int32 b = 0; b < Blades; ++b)
		{
			const float A = Rng.FRandRange(0.f, UE_TWO_PI), D = Rng.FRandRange(0.f, 35.f);
			const FVector Root(FMath::Cos(A) * D, FMath::Sin(A) * D, -5.f);
			const float LeanA = A + Rng.FRandRange(-0.6f, 0.6f);
			const FVector Lean(FMath::Cos(LeanA), FMath::Sin(LeanA), 0.f);
			const FVector Side(-Lean.Y, Lean.X, 0.f);
			const float H = Rng.FRandRange(140.f, 240.f), Bend = Rng.FRandRange(0.15f, 0.4f);
			const int32 First = M.V.Num();
			for (int32 s = 0; s <= Seg; ++s)
			{
				const float T = static_cast<float>(s) / Seg;
				const FVector P = Root + FVector(0, 0, H * T) + Lean * (H * Bend * T * T);
				const float W = 4.5f * (1.f - T) + 0.4f;
				const FLinearColor Col = FMath::Lerp(Base, Tip, FMath::Pow(T, 1.5f));
				M.Add(P - Side * W, -Lean, Col, T * T);
				M.Add(P + Side * W, -Lean, Col, T * T);
			}
			for (int32 s = 0; s < Seg; ++s)
			{
				const int32 P = First + s * 2;
				M.Quad(P, P + 2, P + 3, P + 1);
			}
		}
		return M;
	}
}

AFarwingVegetation::AFarwingVegetation()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickInterval = 0.25f;
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
}

void AFarwingVegetation::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!bBuilt)
	{
		bBuilt = true;   // erst im ersten Tick: dann hat das Wasser seine Daten geladen
		Build();
	}
	const bool bWant = FFarwingSettings::Get().bVegetation;
	if (bWant != bShown)
	{
		bShown = bWant;
		for (UHierarchicalInstancedStaticMeshComponent* S : Sets) if (S) S->SetVisibility(bShown);
	}
}

UStaticMesh* AFarwingVegetation::MakeMesh(const FVegMesh& M, UMaterialInterface* Mat, const TCHAR* Name)
{
	FMeshDescription MD;
	FStaticMeshAttributes Attributes(MD);
	Attributes.Register();
	FMeshDescriptionBuilder B;
	B.SetMeshDescription(&MD);
	B.EnablePolyGroups();
	B.SetNumUVLayers(1);
	const FPolygonGroupID Group = B.AppendPolygonGroup(TEXT("Vegetation"));
	TArray<FVertexInstanceID> Inst;
	Inst.Reserve(M.V.Num());
	for (int32 i = 0; i < M.V.Num(); ++i)
	{
		const FVertexInstanceID I = B.AppendInstance(B.AppendVertex(M.V[i]));
		B.SetInstanceNormal(I, M.N[i]);
		B.SetInstanceColor(I, FVector4f(M.C[i].R, M.C[i].G, M.C[i].B, M.C[i].A));
		B.SetInstanceUV(I, FVector2D::ZeroVector, 0);
		Inst.Add(I);
	}
	for (int32 i = 0; i + 2 < M.T.Num(); i += 3)
	{
		B.AppendTriangle(Inst[M.T[i]], Inst[M.T[i + 1]], Inst[M.T[i + 2]], Group);
	}

	UStaticMesh* SM = NewObject<UStaticMesh>(this, FName(Name));
	SM->GetStaticMaterials().Add(FStaticMaterial(Mat, TEXT("Vegetation"), TEXT("Vegetation")));
	UStaticMesh::FBuildMeshDescriptionsParams P;
	P.bMarkPackageDirty = false;
	P.bBuildSimpleCollision = false;
	P.bFastBuild = true;
	SM->BuildFromMeshDescriptions({ &MD }, P);
	return SM;
}

UHierarchicalInstancedStaticMeshComponent* AFarwingVegetation::MakeInstances(UStaticMesh* Mesh, bool bShadow, float CullEndCm)
{
	UHierarchicalInstancedStaticMeshComponent* C = NewObject<UHierarchicalInstancedStaticMeshComponent>(this);
	C->SetupAttachment(GetRootComponent());
	C->SetStaticMesh(Mesh);
	C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	C->SetCastShadow(bShadow);
	C->SetCullDistances(static_cast<int32>(CullEndCm * 0.8f), static_cast<int32>(CullEndCm));
	C->RegisterComponent();
	Sets.Add(C);
	return C;
}

bool AFarwingVegetation::GetShowcaseSpot(FVector& OutWorldCm) const
{
	int32 Best = -1, BestCount = -1;
	for (int32 i = 0; i < PalmSpots.Num(); ++i)
	{
		int32 Count = 0;
		for (const FVector& O : PalmSpots) Count += FVector::DistSquared2D(O, PalmSpots[i]) < FMath::Square(6000.f) ? 1 : 0;
		if (Count > BestCount) { BestCount = Count; Best = i; }
	}
	if (Best < 0) return false;
	OutWorldCm = PalmSpots[Best];
	return true;
}

bool AFarwingVegetation::TraceGround(const FVector2D& XY, float& OutZ, float& OutNormalZ) const
{
	FHitResult Hit;
	FCollisionQueryParams Q(SCENE_QUERY_STAT(FarwingVegetation), false, this);
	if (!GetWorld()->LineTraceSingleByChannel(Hit, FVector(XY, 200000.0), FVector(XY, -200000.0), ECC_Visibility, Q)) return false;
	OutZ = static_cast<float>(Hit.ImpactPoint.Z);
	OutNormalZ = static_cast<float>(Hit.ImpactNormal.Z);
	return true;
}

void AFarwingVegetation::Build()
{
	SetActorLocation(FVector::ZeroVector);
	UMaterialInterface* Mat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Farwing/Vegetation/M_Vegetation.M_Vegetation"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	if (!Mat)
	{
		UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
		if (!Base) return;
		UMaterialInstanceDynamic* M = UMaterialInstanceDynamic::Create(Base, this);
		M->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.06f, 0.09f, 0.025f));
		Mat = M;
		UE_LOG(LogFarwing, Warning, TEXT("Vegetation: M_Vegetation fehlt – build_desert.py ausführen; Pflanzen einfarbig"));
	}

	FRandomStream Rng(Seed);
	// je Art zwei, drei Varianten, damit nicht jeder Baum gleich aussieht
	TArray<UHierarchicalInstancedStaticMeshComponent*> PalmSets, BushSets, ReedSets, AcaciaSets;
	for (int32 v = 0; v < 3; ++v)
	{
		PalmSets.Add(MakeInstances(MakeMesh(Palm(Rng), Mat, *FString::Printf(TEXT("SM_Palm%d"), v)), true, 0.f));
		AcaciaSets.Add(MakeInstances(MakeMesh(Acacia(Rng), Mat, *FString::Printf(TEXT("SM_Acacia%d"), v)), true, 0.f));
		BushSets.Add(MakeInstances(MakeMesh(Bush(Rng), Mat, *FString::Printf(TEXT("SM_Bush%d"), v)), true, 250000.f));
	}
	for (int32 v = 0; v < 2; ++v)
	{
		ReedSets.Add(MakeInstances(MakeMesh(Reeds(Rng), Mat, *FString::Printf(TEXT("SM_Reeds%d"), v)), false, 90000.f));
	}
	for (UHierarchicalInstancedStaticMeshComponent* S : PalmSets) S->SetCullDistances(0, 0);
	for (UHierarchicalInstancedStaticMeshComponent* S : AcaciaSets) S->SetCullDistances(0, 0);

	TMap<UHierarchicalInstancedStaticMeshComponent*, TArray<FTransform>> Pending;   // am Ende in einem Rutsch einfügen
	auto Place = [&Rng, &Pending](const TArray<UHierarchicalInstancedStaticMeshComponent*>& Variants, const FVector& At, float MinScale, float MaxScale, float Tilt = 0.f)
	{
		const float S = Rng.FRandRange(MinScale, MaxScale);
		const FRotator R(Rng.FRandRange(-Tilt, Tilt), Rng.FRandRange(0.f, 360.f), Rng.FRandRange(-Tilt, Tilt));
		Pending.FindOrAdd(Variants[Rng.RandRange(0, Variants.Num() - 1)]).Add(FTransform(R, At, FVector(S)));
	};

	int32 NPalms = 0, NBushes = 0, NReeds = 0, NTrees = 0;
	AFarwingWater* Water = nullptr;
	if (TActorIterator<AFarwingWater> It(GetWorld()); It) Water = *It;
	FBox Bounds(ForceInit);
	if (Water)
	{
		Bounds = Water->GetWorldBounds();
		const float Cell = Water->GetCellSizeCm();
		// Ufer: Rasterpunkte mit Wasserspiegel, an denen das Gelände knapp über dem Wasser liegt
		Water->ForEachWaterPoint([&](const FVector& XY, float Level)
		{
			const FVector2D P(XY.X + Rng.FRandRange(-0.5f, 0.5f) * Cell, XY.Y + Rng.FRandRange(-0.5f, 0.5f) * Cell);
			float Z, Nz;
			if (!TraceGround(P, Z, Nz) || Nz < 0.8f) return;
			const float Above = Z - Level;
			if (Above > -20.f && Above < 120.f && NReeds < MaxReeds && Rng.FRand() < 0.55f)
			{
				Place(ReedSets, FVector(P, Z), 0.7f, 1.3f, 6.f); ++NReeds;
			}
			else if (Above > 60.f && Above < 700.f)
			{
				const float R = Rng.FRand();
				if (R < 0.07f && NPalms < MaxPalms) { Place(PalmSets, FVector(P, Z - 20.f), 0.75f, 1.25f, 4.f); PalmSpots.Add(FVector(P, Z)); ++NPalms; }
				else if (R < 0.22f && NBushes < MaxBushes) { Place(BushSets, FVector(P, Z - 15.f), 0.6f, 1.4f); ++NBushes; }
			}
		});
	}
	if (!Bounds.IsValid)
	{
		if (TActorIterator<ALandscape> It(GetWorld()); It) Bounds = It->GetComponentsBoundingBox();
	}
	// einsame Akazien auf flachem Sand, manche in kleinen Gruppen
	if (Bounds.IsValid)
	{
		for (int32 Try = 0; Try < LoneTrees * 20 && NTrees < LoneTrees; ++Try)
		{
			const FVector2D P(Rng.FRandRange(Bounds.Min.X, Bounds.Max.X), Rng.FRandRange(Bounds.Min.Y, Bounds.Max.Y));
			float Z, Nz, WaterZ;
			if (!TraceGround(P, Z, Nz) || Nz < 0.96f) continue;
			if (Water && Water->GetWaterZ(FVector(P, Z), WaterZ) && WaterZ > Z - 50.f) continue;
			Place(AcaciaSets, FVector(P, Z - 20.f), 0.7f, 1.2f, 3.f); ++NTrees;
			if (Rng.FRand() < 0.25f)   // Grüppchen mit ein paar Büschen
			{
				for (int32 k = 0; k < Rng.RandRange(1, 4); ++k)
				{
					const FVector2D Q = P + FVector2D(Rng.FRandRange(-2500.f, 2500.f), Rng.FRandRange(-2500.f, 2500.f));
					float Zq, Nq;
					if (!TraceGround(Q, Zq, Nq) || Nq < 0.93f) continue;
					if (Rng.FRand() < 0.4f) { Place(AcaciaSets, FVector(Q, Zq - 20.f), 0.5f, 0.9f, 3.f); ++NTrees; }
					else { Place(BushSets, FVector(Q, Zq - 15.f), 0.5f, 1.f); ++NBushes; }
				}
			}
		}
	}
	for (TPair<UHierarchicalInstancedStaticMeshComponent*, TArray<FTransform>>& P : Pending)
	{
		P.Key->AddInstances(P.Value, false, true);
	}
	UE_LOG(LogFarwing, Log, TEXT("Vegetation: %d Palmen, %d Büsche, %d Schilfbüschel, %d Akazien"), NPalms, NBushes, NReeds, NTrees);
}
