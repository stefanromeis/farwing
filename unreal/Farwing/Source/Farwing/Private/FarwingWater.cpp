#include "FarwingWater.h"
#include "Farwing.h"

#include "EngineUtils.h"
#include "Landscape.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "ProceduralMeshComponent.h"

namespace
{
	constexpr float NoWater = -1e9f;
}

AFarwingWater::AFarwingWater()
{
	PrimaryActorTick.bCanEverTick = false;
	Mesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("WaterMesh"));
	SetRootComponent(Mesh);
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Mesh->SetCastShadow(false);
	Material = TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(TEXT("/Game/Farwing/Landscape/M_Water.M_Water")));
}

void AFarwingWater::BeginPlay()
{
	Super::BeginPlay();
	if (LoadData()) BuildMesh();
}

bool AFarwingWater::LoadData()
{
	const FString Path = FPaths::Combine(FPaths::ProjectDir(), DataFile);
	TArray<uint8> Bytes;
	if (!FFileHelper::LoadFileToArray(Bytes, *Path) || Bytes.Num() < 8)
	{
		UE_LOG(LogFarwing, Log, TEXT("Wasser: %s nicht gefunden – keine Seen"), *Path);
		return false;
	}
	uint32 Header[2];
	FMemory::Memcpy(Header, Bytes.GetData(), 8);
	N = static_cast<int32>(Header[0]);
	const int32 Step = static_cast<int32>(Header[1]);
	if (Bytes.Num() != 8 + N * N * 2)
	{
		UE_LOG(LogFarwing, Warning, TEXT("Wasser: %s hat eine unerwartete Größe"), *Path);
		return false;
	}
	Levels.SetNumUninitialized(N * N);
	FMemory::Memcpy(Levels.GetData(), Bytes.GetData() + 8, N * N * 2);

	// Rasterpunkt (x, y) liegt auf Landscape-Vertex (x·Step, y·Step)
	ALandscape* Land = nullptr;
	if (TActorIterator<ALandscape> It(GetWorld()); It) Land = *It;
	if (!Land)
	{
		UE_LOG(LogFarwing, Warning, TEXT("Wasser: kein Landscape in der Map"));
		return false;
	}
	const FTransform LT = Land->GetActorTransform();
	GridToWorld = FTransform(LT.GetRotation(), LT.GetLocation(), FVector(LT.GetScale3D().X * Step, LT.GetScale3D().Y * Step, 1.0));
	SetActorLocation(FVector::ZeroVector);
	return true;
}

float AFarwingWater::LevelCm(int32 X, int32 Y) const
{
	if (X < 0 || Y < 0 || X >= N || Y >= N) return NoWater;
	const uint16 V = Levels[Y * N + X];
	return V == 0 ? NoWater : (V / 50.f - 500.f) * 100.f;
}

bool AFarwingWater::GetWaterZ(const FVector& WorldCm, float& OutZ) const
{
	if (N == 0) return false;
	const FVector G = GridToWorld.InverseTransformPosition(WorldCm);
	const int32 X0 = FMath::FloorToInt32(G.X), Y0 = FMath::FloorToInt32(G.Y);
	const float Fx = G.X - X0, Fy = G.Y - Y0;
	const float A = LevelCm(X0, Y0), B = LevelCm(X0 + 1, Y0), C = LevelCm(X0, Y0 + 1), D = LevelCm(X0 + 1, Y0 + 1);
	if (A <= NoWater || B <= NoWater || C <= NoWater || D <= NoWater) return false;
	OutZ = FMath::Lerp(FMath::Lerp(A, B, Fx), FMath::Lerp(C, D, Fx), Fy) + GridToWorld.GetLocation().Z;
	return true;
}

void AFarwingWater::ForEachWaterPoint(TFunctionRef<void(const FVector&, float)> Fn) const
{
	const float Z0 = static_cast<float>(GridToWorld.GetLocation().Z);
	for (int32 Y = 0; Y < N; ++Y)
	{
		for (int32 X = 0; X < N; ++X)
		{
			const float L = LevelCm(X, Y);
			if (L > NoWater) Fn(GridToWorld.TransformPosition(FVector(X, Y, 0.0)), L + Z0);
		}
	}
}

FBox AFarwingWater::GetWorldBounds() const
{
	if (N == 0) return FBox(ForceInit);
	FBox B(ForceInit);
	B += GridToWorld.TransformPosition(FVector::ZeroVector);
	B += GridToWorld.TransformPosition(FVector(N - 1, N - 1, 0.0));
	return B;
}

void AFarwingWater::BuildMesh()
{
	UMaterialInterface* Mat = Material.LoadSynchronous();
	if (!Mat)
	{
		if (UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial")))
		{
			UMaterialInstanceDynamic* M = UMaterialInstanceDynamic::Create(Base, this);
			M->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.02f, 0.06f, 0.07f));
			Mat = M;
		}
	}

	int32 Section = 0, Tris = 0;
	const int32 Cells = N - 1;
	for (int32 Ty = 0; Ty < Cells; Ty += TileCells)
	{
		for (int32 Tx = 0; Tx < Cells; Tx += TileCells)
		{
			TArray<FVector> V;
			TArray<int32> T;
			TArray<FVector> Nrm;
			TArray<FVector2D> UV;
			TMap<int32, int32> Index;   // Rasterpunkt → Vertex
			auto Vert = [&](int32 X, int32 Y) -> int32
			{
				const int32 Key = Y * N + X;
				if (const int32* Found = Index.Find(Key)) return *Found;
				const FVector W = GridToWorld.TransformPosition(FVector(X, Y, 0.0));
				const int32 I = V.Add(FVector(W.X, W.Y, LevelCm(X, Y) + GridToWorld.GetLocation().Z));
				Nrm.Add(FVector::UpVector);
				UV.Add(FVector2D(W.X, W.Y) / 400.f);
				Index.Add(Key, I);
				return I;
			};
			for (int32 Y = Ty; Y < FMath::Min(Ty + TileCells, Cells); ++Y)
			{
				for (int32 X = Tx; X < FMath::Min(Tx + TileCells, Cells); ++X)
				{
					if (LevelCm(X, Y) <= NoWater || LevelCm(X + 1, Y) <= NoWater ||
						LevelCm(X, Y + 1) <= NoWater || LevelCm(X + 1, Y + 1) <= NoWater) continue;
					const int32 A = Vert(X, Y), B = Vert(X + 1, Y), C = Vert(X + 1, Y + 1), D = Vert(X, Y + 1);
					// Reihenfolge wie beim Vogelmodell geprüft: sichtbar von oben
					T.Append({ A, C, B, A, D, C });
				}
			}
			if (T.Num() == 0) continue;
			Mesh->CreateMeshSection(Section, V, T, Nrm, UV, TArray<FColor>(), TArray<FProcMeshTangent>(), false);
			if (Mat) Mesh->SetMaterial(Section, Mat);
			Tris += T.Num() / 3;
			++Section;
		}
	}
	UE_LOG(LogFarwing, Log, TEXT("Wasser: %d Kacheln, %d Dreiecke"), Section, Tris);
}
