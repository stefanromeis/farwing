#include "FarwingChallenges.h"
#include "Farwing.h"
#include "FarwingBirdModel.h"
#include "FarwingBirdPawn.h"
#include "FarwingEnvironment.h"
#include "FarwingNest.h"
#include "FarwingPrey.h"

#include "EngineUtils.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "ProceduralMeshComponent.h"

namespace
{
	enum EChallenge { Stoop200, FirstDove, Jerboa, ThreeDoves, FeedChicks, Fledge, RingCourse, Ravens, HighSoar, Stoop300, Count };
	FString ProgressFile() { return FPaths::ProjectSavedDir() / TEXT("FarwingProgress.ini"); }
	constexpr int32 NumRings = 8;
}

AFarwingChallenges::AFarwingChallenges()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PostPhysics;
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
	Entries = {
		{ TEXT("Sturzflug über 200 km/h"), TEXT("hoch steigen, Shift: Flügel anlegen"), false },
		{ TEXT("Erste Taube geschlagen"), TEXT("Schwarm am Kompass suchen, von oben zustoßen"), false },
		{ TEXT("Springmaus gefangen"), TEXT("tief anfliegen, bevor sie ihr Erdloch erreicht"), false },
		{ TEXT("Drei Tauben an einem Tag"), TEXT("zwischen Sonnenaufgang und -untergang"), false },
		{ TEXT("Junge gefüttert"), TEXT("Beute zum Horst bringen und dort landen"), false },
		{ TEXT("Junge flügge"), TEXT("ein Gelege großziehen (8 Fütterungen)"), false },
		{ TEXT("Ringflug geschafft"), TEXT("alle 8 Ringe der Reihe nach durchfliegen"), false },
		{ TEXT("Raben abgeschüttelt"), TEXT("mit Beute den Raben davonfliegen"), false },
		{ TEXT("300 m über Grund"), TEXT("in der Thermik kreisen"), false },
		{ TEXT("Sturzflug über 300 km/h"), TEXT("wie ein echter Wanderfalke"), false },
	};
}

void AFarwingChallenges::BeginPlay()
{
	Super::BeginPlay();
	Load();
}

float AFarwingChallenges::GroundZ(const FVector& AtCm) const
{
	FHitResult Hit;
	FCollisionQueryParams Q(SCENE_QUERY_STAT(FarwingRingGround), false, this);
	if (APawn* P = UGameplayStatics::GetPlayerPawn(this, 0)) Q.AddIgnoredActor(P);
	if (GetWorld()->LineTraceSingleByChannel(Hit, AtCm + FVector(0, 0, 200000), AtCm - FVector(0, 0, 1000000), ECC_Visibility, Q)) return Hit.ImpactPoint.Z;
	return 0.f;
}

void AFarwingChallenges::BuildCourse(const AFarwingBirdPawn* Player)
{
	// Ringe in einer geschwungenen Linie vor dem Start, 25–55 m über den Dünen
	FRandomStream Rng(1234);
	FVector P = Player->GetActorLocation();
	float Yaw = FMath::DegreesToRadians(Player->GetActorRotation().Yaw + 40.f);
	P += FVector(FMath::Cos(Yaw), FMath::Sin(Yaw), 0.f) * 25000.f;
	for (int32 i = 0; i < NumRings; ++i)
	{
		const FVector Dir(FMath::Cos(Yaw), FMath::Sin(Yaw), 0.f);
		FVector C = P;
		C.Z = GroundZ(C) + Rng.FRandRange(25.f, 55.f) * 100.f;
		Rings.Add({ C, Dir, 650.f });
		Yaw += Rng.FRandRange(-0.6f, 0.6f);
		P += FVector(FMath::Cos(Yaw), FMath::Sin(Yaw), 0.f) * Rng.FRandRange(16000.f, 22000.f);
	}
	// Torus als Prozedural-Mesh, orange über Vertexfarben
	UMaterialInterface* VertexMat = FarwingBirdModel::LoadVertexMaterial();
	for (const FRing& R : Rings)
	{
		UProceduralMeshComponent* M = NewObject<UProceduralMeshComponent>(this);
		M->SetupAttachment(GetRootComponent());
		M->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		M->RegisterComponent();
		TArray<FVector> V; TArray<int32> T; TArray<FVector> N; TArray<FVector2D> UV; TArray<FColor> Col; TArray<FProcMeshTangent> Tan;
		const int32 Seg = 48, Tube = 10;
		const float Rt = 35.f;
		for (int32 s = 0; s <= Seg; ++s)
		{
			const float A = UE_TWO_PI * s / Seg;
			const FVector Ring(0.f, FMath::Cos(A), FMath::Sin(A));
			for (int32 t = 0; t <= Tube; ++t)
			{
				const float B = UE_TWO_PI * t / Tube;
				const FVector Nn = Ring * FMath::Cos(B) + FVector(FMath::Sin(B), 0.f, 0.f);
				V.Add(Ring * R.RadiusCm + Nn * Rt);
				N.Add(Nn);
				UV.Add(FVector2D(s / float(Seg), t / float(Tube)));
				Col.Add(((s / 4) % 2) ? FColor(255, 140, 30) : FColor(255, 210, 120));
			}
		}
		for (int32 s = 0; s < Seg; ++s)
			for (int32 t = 0; t < Tube; ++t)
			{
				const int32 a = s * (Tube + 1) + t, b = a + Tube + 1;
				T.Append({ a, b, a + 1, a + 1, b, b + 1 });
			}
		M->CreateMeshSection(0, V, T, N, UV, Col, Tan, false);
		if (VertexMat) M->SetMaterial(0, VertexMat);
		M->SetWorldLocationAndRotation(R.Center, R.Normal.Rotation());
		RingMeshes.Add(M);
	}
	bBuilt = true;
}

bool AFarwingChallenges::GetNextRingCm(FVector& Out) const
{
	if (!Rings.IsValidIndex(NextRing)) return false;
	Out = Rings[NextRing].Center;
	return true;
}

int32 AFarwingChallenges::NumDone() const
{
	int32 N = 0;
	for (const FEntry& E : Entries) N += E.bDone;
	return N;
}

void AFarwingChallenges::Complete(int32 Index)
{
	if (!Entries.IsValidIndex(Index) || Entries[Index].bDone) return;
	Entries[Index].bDone = true;
	Toast = FString::Printf(TEXT("Herausforderung geschafft: %s  (%d/%d)"), Entries[Index].Title, NumDone(), Entries.Num());
	ToastT = 5.f;
	Save();
	UE_LOG(LogFarwing, Log, TEXT("%s"), *Toast);
}

FString AFarwingChallenges::GetToast(float& OutAlpha) const
{
	OutAlpha = FMath::Clamp(ToastT, 0.f, 1.f);
	return ToastT > 0.f ? Toast : FString();
}

void AFarwingChallenges::Load()
{
	TArray<FString> Lines;
	if (!FFileHelper::LoadFileToStringArray(Lines, *ProgressFile())) return;
	for (const FString& L : Lines)
	{
		FString K, V;
		if (!L.Split(TEXT("="), &K, &V)) continue;
		if (K == TEXT("BestRingTime")) BestTime = FCString::Atof(*V);
		else if (K.StartsWith(TEXT("Done")))
		{
			const int32 I = FCString::Atoi(*K.RightChop(4));
			if (Entries.IsValidIndex(I)) Entries[I].bDone = FCString::Atoi(*V) != 0;
		}
	}
}

void AFarwingChallenges::Save() const
{
	TArray<FString> Lines;
	for (int32 i = 0; i < Entries.Num(); ++i) Lines.Add(FString::Printf(TEXT("Done%d=%d"), i, Entries[i].bDone ? 1 : 0));
	Lines.Add(FString::Printf(TEXT("BestRingTime=%.2f"), BestTime));
	FFileHelper::SaveStringArrayToFile(Lines, *ProgressFile());
}

void AFarwingChallenges::Tick(float Dt)
{
	Super::Tick(Dt);
	ToastT -= Dt;
	AFarwingBirdPawn* Player = Cast<AFarwingBirdPawn>(UGameplayStatics::GetPlayerPawn(this, 0));
	if (!Player) return;
	if (!bBuilt) { BuildCourse(Player); LastPlayerCm = Player->GetActorLocation(); return; }

	const float Kmh = Player->GetSpeedMS() * 3.6f;
	if (Player->GetTuck() > 0.4f && Kmh > 200.f) Complete(Stoop200);
	if (Player->GetTuck() > 0.4f && Kmh > 300.f) Complete(Stoop300);
	if (Player->GetHeightAboveGroundM() > 300.f) Complete(HighSoar);

	if (TActorIterator<AFarwingPrey> It(GetWorld()); It)
	{
		const AFarwingPrey* Prey = *It;
		if (Prey->GetDoveCatches() > 0) Complete(FirstDove);
		if (Prey->GetJerboaCatches() > 0) Complete(Jerboa);
		if (Prey->GetRavensShaken() > 0) Complete(Ravens);
		// Tauben eines Tages zählen: neuer Tag bei Sonnenaufgang
		float Hour = 12.f;
		if (TActorIterator<AFarwingEnvironment> E(GetWorld()); E) Hour = E->GetTimeOfDayH();
		if (LastHour >= 0.f && LastHour < 6.f && Hour >= 6.f) DoveCatchesToday = 0;
		LastHour = Hour;
		if (Prey->GetDoveCatches() > LastDoveCatches && Hour > 6.f && Hour < 19.5f) DoveCatchesToday += Prey->GetDoveCatches() - LastDoveCatches;
		LastDoveCatches = Prey->GetDoveCatches();
		if (DoveCatchesToday >= 3) Complete(ThreeDoves);
	}
	if (TActorIterator<AFarwingNest> It(GetWorld()); It)
	{
		if (It->GetFeedings() > 0 || It->GetFledgedBroods() > 0) Complete(FeedChicks);
		if (It->GetFledgedBroods() > 0) Complete(Fledge);
	}

	// Ringflug: Ebene des nächsten Rings durchstoßen, innerhalb des Radius
	const FVector P = Player->GetActorLocation();
	if (Rings.IsValidIndex(NextRing))
	{
		const FRing& R = Rings[NextRing];
		const float D0 = FVector::DotProduct(LastPlayerCm - R.Center, R.Normal), D1 = FVector::DotProduct(P - R.Center, R.Normal);
		if ((D0 < 0.f) != (D1 < 0.f))   // aus beiden Richtungen
		{
			const FVector Hit = FMath::Lerp(LastPlayerCm, P, D0 / (D0 - D1));
			if (FVector::Dist(Hit, R.Center) < R.RadiusCm)
			{
				RingMeshes[NextRing]->SetVisibility(false);
				Player->PlayCry();
				++NextRing;
				SinceRing = 0.f;
				if (NextRing == Rings.Num())
				{
					const bool bBest = BestTime <= 0.f || CourseT < BestTime;
					if (bBest) BestTime = CourseT;
					Toast = FString::Printf(TEXT("Ringflug: %.1f s%s"), CourseT, bBest ? TEXT("  – neue Bestzeit!") : TEXT(""));
					ToastT = 5.f;
					Complete(RingCourse);
					Save();
				}
			}
		}
	}
	if (IsCourseRunning())
	{
		CourseT += Dt;
		SinceRing += Dt;
		// zu lange kein Ring: Kurs zurücksetzen
		if (SinceRing > 45.f) { NextRing = 0; CourseT = 0.f; for (UProceduralMeshComponent* M : RingMeshes) M->SetVisibility(true); }
	}
	else if (NextRing >= Rings.Num() && SinceRing > 20.f)
	{
		// nach dem Ziel nach einer Weile wieder aufbauen
		NextRing = 0; CourseT = 0.f;
		for (UProceduralMeshComponent* M : RingMeshes) M->SetVisibility(true);
	}
	else if (NextRing >= Rings.Num()) SinceRing += Dt;
	if (NextRing == 0) CourseT = 0.f;
	// nächster Ring pulsiert
	for (int32 i = 0; i < RingMeshes.Num(); ++i)
	{
		const float S = i == NextRing ? 1.f + 0.06f * FMath::Sin(GetWorld()->GetTimeSeconds() * 5.f) : 0.9f;
		RingMeshes[i]->SetRelativeScale3D(FVector(S));
	}
	LastPlayerCm = P;
}
