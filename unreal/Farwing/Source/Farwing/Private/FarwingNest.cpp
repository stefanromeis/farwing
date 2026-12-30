#include "FarwingNest.h"
#include "Farwing.h"
#include "FarwingBirdPawn.h"
#include "FarwingSettings.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/PlayerStart.h"
#include "EngineUtils.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"

AFarwingNest::AFarwingNest()
{
	PrimaryActorTick.bCanEverTick = true;
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
}

void AFarwingNest::BeginPlay()
{
	Super::BeginPlay();
}

void AFarwingNest::Place()
{
	APawn* Pawn = UGameplayStatics::GetPlayerPawn(this, 0);
	if (!Pawn) return;
	FVector Origin = Pawn->GetActorLocation();
	if (TActorIterator<APlayerStart> It(GetWorld()); It) Origin = It->GetActorLocation();

	auto Ground = [this, Pawn](const FVector& At, float& Z)
	{
		FHitResult Hit;
		FCollisionQueryParams Q(SCENE_QUERY_STAT(FarwingNestGround), false, this);
		Q.AddIgnoredActor(Pawn);
		if (!GetWorld()->LineTraceSingleByChannel(Hit, At + FVector(0, 0, 200000), At - FVector(0, 0, 1000000), ECC_Visibility, Q)) return false;
		Z = Hit.ImpactPoint.Z;
		return true;
	};
	// höchste Stelle 150–450 m um den Start: von dort sieht man weit, und der Horst fällt auf
	FRandomStream Rng(4711);
	FVector Best = FVector::ZeroVector;
	float BestZ = -1e9f;
	for (int32 i = 0; i < 240; ++i)
	{
		const float A = Rng.FRandRange(0.f, UE_TWO_PI), R = Rng.FRandRange(15000.f, 45000.f);
		FVector At = Origin + FVector(FMath::Cos(A) * R, FMath::Sin(A) * R, 0.f);
		float Z;
		if (Ground(At, Z) && Z > BestZ) { BestZ = Z; Best = FVector(At.X, At.Y, Z); }
	}
	if (BestZ < -1e8f) return;

	UStaticMesh* Cyl = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	UStaticMesh* Sphere = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	UStaticMesh* Cone = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cone.Cone"));
	UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	if (!Cyl || !Sphere || !Cone || !Base) return;
	auto Mat = [this, Base](const FLinearColor& C)
	{
		UMaterialInstanceDynamic* M = UMaterialInstanceDynamic::Create(Base, this);
		M->SetVectorParameterValue(TEXT("Color"), C);
		return M;
	};
	UMaterialInstanceDynamic* Rock = Mat(FLinearColor(0.20f, 0.13f, 0.08f));
	UMaterialInstanceDynamic* RockDark = Mat(FLinearColor(0.12f, 0.08f, 0.05f));
	UMaterialInstanceDynamic* Stick = Mat(FLinearColor(0.10f, 0.07f, 0.04f));
	UMaterialInstanceDynamic* Beak = Mat(FLinearColor(0.05f, 0.05f, 0.06f));
	ChickMat = Mat(FLinearColor(0.85f, 0.83f, 0.78f));
	auto Part = [this](USceneComponent* Parent, UStaticMesh* Mesh, const FVector& Loc, const FVector& S, const FRotator& R, UMaterialInterface* M, bool bCollide)
	{
		UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this);
		C->SetStaticMesh(Mesh);
		C->SetupAttachment(Parent);
		C->SetRelativeLocationAndRotation(Loc, R);
		C->SetRelativeScale3D(S);
		C->SetMaterial(0, M);
		C->SetCollisionEnabled(bCollide ? ECollisionEnabled::QueryAndPhysics : ECollisionEnabled::NoCollision);
		if (bCollide) C->SetCollisionResponseToAllChannels(ECR_Block);
		C->RegisterComponent();
		Parts.Add(C);
		return C;
	};

	SetActorLocation(Best);
	const float H = PillarHeightM * 100.f;
	// Felssäule aus versetzten Trommeln (oben flach zum Landen, 4 m breit), Geröll am Fuß
	USceneComponent* R = GetRootComponent();
	const int32 Drums = 5;
	for (int32 d = 0; d < Drums; ++d)
	{
		const float Z0 = -200.f + (H + 200.f) * d / Drums, Dh = (H + 200.f) / Drums;
		const float W = FMath::Lerp(5.6f, 4.0f, d / float(Drums - 1)) * (d % 2 ? 0.94f : 1.f);
		Part(R, Cyl, FVector(Rng.FRandRange(-20.f, 20.f), Rng.FRandRange(-20.f, 20.f), Z0 + Dh * 0.5f), FVector(W, W * Rng.FRandRange(0.9f, 1.05f), Dh / 100.f),
			FRotator(0.f, Rng.FRandRange(0.f, 360.f), 0.f), d % 2 ? RockDark : Rock, true);
	}
	for (int32 b = 0; b < 9; ++b)
	{
		const float A = Rng.FRandRange(0.f, UE_TWO_PI), Rr = Rng.FRandRange(300.f, 520.f), S = Rng.FRandRange(0.8f, 2.2f);
		Part(R, Sphere, FVector(FMath::Cos(A) * Rr, FMath::Sin(A) * Rr, S * 25.f), FVector(S, S * 0.8f, S * 0.6f), FRotator(0.f, Rng.FRandRange(0.f, 360.f), 0.f), Rock, false);
	}
	// Nest: Ring aus Zweigen, dunkle Mulde
	NestCm = Best + FVector(0, 0, H);
	for (int32 s = 0; s < 18; ++s)
	{
		const float A = UE_TWO_PI * s / 18.f + Rng.FRandRange(-0.1f, 0.1f);
		const FVector P(FMath::Cos(A) * 38.f, FMath::Sin(A) * 38.f, 6.f + (s % 3) * 3.f);
		Part(R, Cyl, FVector(0, 0, H) + P, FVector(0.035f, 0.035f, Rng.FRandRange(0.5f, 0.75f)),
			FRotator(90.f + Rng.FRandRange(-15.f, 15.f), FMath::RadiansToDegrees(A) + 90.f + Rng.FRandRange(-25.f, 25.f), 0.f), Stick, false);
	}
	Part(R, Sphere, FVector(0, 0, H + 4.f), FVector(0.75f, 0.75f, 0.12f), FRotator::ZeroRotator, Stick, false);

	// drei Junge: Daunenkugel mit Kopf und dunklem Schnabel
	for (int32 c = 0; c < 3; ++c)
	{
		const float A = UE_TWO_PI * c / 3.f + 0.4f;
		USceneComponent* Ch = NewObject<USceneComponent>(this);
		Ch->SetupAttachment(R);
		Ch->SetRelativeLocation(FVector(FMath::Cos(A) * 17.f, FMath::Sin(A) * 17.f, H + 10.f));
		Ch->SetRelativeRotation(FRotator(0.f, FMath::RadiansToDegrees(A) + 180.f + Rng.FRandRange(-30.f, 30.f), 0.f));
		Ch->RegisterComponent();
		Part(Ch, Sphere, FVector(0, 0, 6.f), FVector(0.13f, 0.12f, 0.14f), FRotator::ZeroRotator, ChickMat, false);
		USceneComponent* Head = NewObject<USceneComponent>(this);
		Head->SetupAttachment(Ch);
		Head->SetRelativeLocation(FVector(3.f, 0, 13.f));
		Head->RegisterComponent();
		Part(Head, Sphere, FVector(0, 0, 3.f), FVector(0.075f, 0.07f, 0.075f), FRotator::ZeroRotator, ChickMat, false);
		Part(Head, Cone, FVector(4.5f, 0, 2.5f), FVector(0.02f, 0.02f, 0.03f), FRotator(-90.f, 0, 0), Beak, false);
		Part(Head, Sphere, FVector(3.f, 2.f, 4.5f), FVector(0.012f), FRotator::ZeroRotator, Beak, false);   // Augen
		Part(Head, Sphere, FVector(3.f, -2.f, 4.5f), FVector(0.012f), FRotator::ZeroRotator, Beak, false);
		Chicks.Add(Ch);
		ChickHeads.Add(Head);
	}
	bPlaced = true;
	SetChickLook();
	UE_LOG(LogFarwing, Log, TEXT("Horst auf %s (%.0f m vom Start)"), *NestCm.ToCompactString(), FVector::Dist2D(Best, Origin) / 100.f);
}

void AFarwingNest::SetChickLook()
{
	// mit jeder Fütterung größer und vom weißen Dunenkleid zum braunen Jugendkleid
	const float G = FMath::Clamp(Feedings / float(FeedingsToFledge), 0.f, 1.f);
	for (USceneComponent* C : Chicks) C->SetRelativeScale3D(FVector(FMath::Lerp(0.7f, 1.6f, G)));
	if (ChickMat) ChickMat->SetVectorParameterValue(TEXT("Color"), FMath::Lerp(FLinearColor(0.85f, 0.83f, 0.78f), FLinearColor(0.16f, 0.11f, 0.07f), G * G));
}

bool AFarwingNest::IsAtNest(const FVector& Cm) const
{
	return bPlaced && FVector::Dist2D(Cm, NestCm) < 320.f && FMath::Abs(Cm.Z - NestCm.Z) < 250.f;
}

FString AFarwingNest::Feed(float Value)
{
	if (State != 0) return TEXT("Der Horst ist leer – gefressen");
	ChickHunger = FMath::Max(0.f, ChickHunger - 0.5f * Value);
	++Feedings;
	SetChickLook();
	if (Feedings >= FeedingsToFledge)
	{
		State = 1; StateT = 0.f; ++Fledged;
		return TEXT("Die Jungen sind flügge!");
	}
	return FString::Printf(TEXT("Junge gefüttert  (%d/%d)"), Feedings, FeedingsToFledge);
}

void AFarwingNest::Tick(float Dt)
{
	Super::Tick(Dt);
	if (!bPlaced) { Place(); return; }
	Time += Dt;
	AFarwingBirdPawn* Player = Cast<AFarwingBirdPawn>(UGameplayStatics::GetPlayerPawn(this, 0));
	if (!Player) return;
	const FFarwingSettings& Set = FFarwingSettings::Get();
	const float DistM = FVector::Dist(Player->GetActorLocation(), NestCm) / 100.f;

	if (State == 0)
	{
		if (Set.HungerMinutes > 0.f) ChickHunger = FMath::Min(1.f, ChickHunger + Dt / (Set.HungerMinutes * 1.25f * 60.f));
		// betteln: sieht ein Junges den Altvogel kommen, reckt es den Hals und ruft
		const bool bBeg = DistM < 80.f;
		BegT = FMath::FInterpTo(BegT, bBeg ? 1.f : 0.f, Dt, 3.f);
		for (int32 c = 0; c < ChickHeads.Num(); ++c)
		{
			const float Ph = Time * (8.f + c * 1.7f) + c;
			const float Beg = BegT * (0.5f + 0.5f * FMath::Sin(Ph)) * 25.f;
			const float Doze = (1.f - BegT) * (8.f + FMath::Sin(Time * 0.5f + c * 2.f) * 6.f);   // dösen, Kopf gesenkt
			ChickHeads[c]->SetRelativeRotation(FRotator(-Beg * 0.8f + Doze - 10.f * BegT, FMath::Sin(Time * 0.7f + c) * 20.f * (1.f - BegT), 0.f));
			ChickHeads[c]->SetRelativeLocation(FVector(3.f, 0, 13.f + Beg * 0.15f));
			// Junge drehen sich zum Altvogel
			if (BegT > 0.3f)
			{
				const FVector To = Player->GetActorLocation() - Chicks[c]->GetComponentLocation();
				Chicks[c]->SetWorldRotation(FMath::RInterpTo(Chicks[c]->GetComponentRotation(), FRotator(0.f, To.Rotation().Yaw, 0.f), Dt, 2.f));
			}
		}
		CheepT -= Dt;
		if (CheepT <= 0.f && DistM < 120.f)
		{
			CheepT = FMath::FRandRange(1.2f, 2.5f) * (ChickHunger > 0.7f ? 0.6f : 1.f);
			Player->PlayChicks(FMath::Clamp(1.f - DistM / 120.f, 0.1f, 1.f) * (0.6f + 0.4f * ChickHunger));
		}
	}
	else if (State == 1)
	{
		// Ausfliegen: nacheinander abheben und davonfliegen
		StateT += Dt;
		for (int32 c = 0; c < Chicks.Num(); ++c)
		{
			const float T = StateT - c * 1.2f;
			if (T <= 0.f) continue;
			const FVector Dir = FRotator(0.f, 120.f * c + 30.f, 0.f).Vector();
			Chicks[c]->SetWorldLocation(NestCm + FVector(0, 0, 10.f) + Dir * T * 900.f + FVector(0, 0, T * 250.f));
			Chicks[c]->SetWorldRotation(FRotator(10.f, Dir.Rotation().Yaw, FMath::Sin(T * 3.f) * 15.f));
			if (T > 12.f) Chicks[c]->SetVisibility(false, true);
		}
		if (StateT > 16.f) { State = 2; StateT = 0.f; }
	}
	else
	{
		// nach einer Weile ein neues Gelege
		StateT += Dt;
		if (StateT > 90.f)
		{
			State = 0; Feedings = 0; ChickHunger = 0.4f;
			for (int32 c = 0; c < Chicks.Num(); ++c)
			{
				const float A = UE_TWO_PI * c / 3.f + 0.4f;
				Chicks[c]->SetWorldLocation(NestCm + FVector(FMath::Cos(A) * 17.f, FMath::Sin(A) * 17.f, 10.f));
				Chicks[c]->SetVisibility(true, true);
			}
			SetChickLook();
		}
	}
}
