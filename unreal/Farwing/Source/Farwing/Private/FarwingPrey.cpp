#include "FarwingPrey.h"
#include "Farwing.h"
#include "FarwingBirdModel.h"
#include "FarwingBirdPawn.h"

#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "ProceduralMeshComponent.h"

namespace
{
	constexpr float PreyScale = 0.85f;     // etwas größer als echt (Taube ≈ 32 cm), damit man sie sieht
	FVector Flat(float A) { return FVector(FMath::Cos(A), FMath::Sin(A), 0.f); }
}

AFarwingPrey::AFarwingPrey()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PostPhysics;   // nach dem Falken, damit der Fang an seiner aktuellen Position geprüft wird
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
}

void AFarwingPrey::BeginPlay()
{
	Super::BeginPlay();
	using namespace FarwingBirdModel;

	const FPalette Pal = FPalette::Dove();
	UMaterialInterface* VertexMat = LoadVertexMaterial();
	if (!VertexMat)
	{
		if (UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial")))
		{
			for (int32 i = 0; i < SlotCount; ++i)
			{
				UMaterialInstanceDynamic* M = UMaterialInstanceDynamic::Create(Base, this);
				M->SetVectorParameterValue(TEXT("Color"), Pal.Slot(static_cast<ESlot>(i)));
				Mats.Add(M);
			}
		}
	}
	auto MakeProc = [this](USceneComponent* Parent)
	{
		UProceduralMeshComponent* C = NewObject<UProceduralMeshComponent>(this);
		C->SetupAttachment(Parent);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->SetCastShadow(true);
		C->RegisterComponent();
		return C;
	};
	auto Paint = [this, VertexMat](UProceduralMeshComponent* C, const ESlot* Slots, int32 Num)
	{
		for (int32 i = 0; i < Num; ++i)
		{
			if (VertexMat) C->SetMaterial(i, VertexMat);
			else if (Mats.Num() == SlotCount) C->SetMaterial(i, Mats[Slots[i]]);
		}
	};

	FlockState.SetNum(Flocks);
	for (int32 f = 0; f < Flocks; ++f)
	{
		FlockState[f].WanderSeed = FMath::FRandRange(0.f, 100.f);
		for (int32 i = 0; i < BirdsPerFlock; ++i)
		{
			FFarwingPreyBird B;
			B.Flock = f;
			B.Root = NewObject<USceneComponent>(this);
			B.Root->SetupAttachment(GetRootComponent());
			B.Root->RegisterComponent();
			B.Root->SetRelativeScale3D(FVector(PreyScale));
			B.Root->SetVisibility(false, true);
			UProceduralMeshComponent* Body = MakeProc(B.Root);
			BuildBody(Body, Pal); Paint(Body, BodySlots, UE_ARRAY_COUNT(BodySlots));
			UProceduralMeshComponent* Tail = MakeProc(B.Root);
			Tail->SetRelativeLocation(FVector(-19, 0, 0.8));
			BuildTail(Tail, Pal); Paint(Tail, TailSlots, UE_ARRAY_COUNT(TailSlots));
			B.ShoulderL = NewObject<USceneComponent>(this);
			B.ShoulderL->SetupAttachment(B.Root); B.ShoulderL->RegisterComponent();
			B.ShoulderL->SetRelativeLocation(FVector(3, -3, 3));
			B.ShoulderR = NewObject<USceneComponent>(this);
			B.ShoulderR->SetupAttachment(B.Root); B.ShoulderR->RegisterComponent();
			B.ShoulderR->SetRelativeLocation(FVector(3, 3, 3));
			UProceduralMeshComponent* WL = MakeProc(B.ShoulderL);
			BuildWing(WL, -1.f, Pal); Paint(WL, WingSlots, UE_ARRAY_COUNT(WingSlots));
			UProceduralMeshComponent* WR = MakeProc(B.ShoulderR);
			BuildWing(WR, 1.f, Pal); Paint(WR, WingSlots, UE_ARRAY_COUNT(WingSlots));
			B.FlapPhase = FMath::FRandRange(0.f, UE_TWO_PI);
			Birds.Add(B);
		}
	}
}

float AFarwingPrey::GroundZ(const FVector& AtCm) const
{
	FHitResult Hit;
	FCollisionQueryParams Q(SCENE_QUERY_STAT(FarwingPreyGround), false, this);
	if (APawn* P = UGameplayStatics::GetPlayerPawn(this, 0)) Q.AddIgnoredActor(P);
	if (GetWorld()->LineTraceSingleByChannel(Hit, AtCm + FVector(0, 0, 200000), AtCm - FVector(0, 0, 1000000), ECC_Visibility, Q))
	{
		return Hit.ImpactPoint.Z;
	}
	return 0.f;
}

void AFarwingPrey::SpawnFlock(int32 Fi, const FVector& PlayerCm)
{
	FFarwingFlock& F = FlockState[Fi];
	const float A = FMath::FRandRange(0.f, UE_TWO_PI);
	const float R = FMath::FRandRange(350.f, 900.f) * 100.f;
	F.CenterCm = PlayerCm + Flat(A) * R;
	F.AltM = FMath::FRandRange(12.f, 40.f);
	F.CenterCm.Z = GroundZ(F.CenterCm) + F.AltM * 100.f;
	F.Heading = FMath::FRandRange(0.f, UE_TWO_PI);
	F.SpeedMS = 14.f; F.Panic = 0.f; F.CalmT = 0.f; F.Stamina = 1.f;
	F.bActive = true;

	const int32 N = FMath::RandRange(FMath::Max(3, BirdsPerFlock - 3), BirdsPerFlock);
	int32 k = 0;
	for (int32 i = 0; i < Birds.Num(); ++i)
	{
		FFarwingPreyBird& B = Birds[i];
		if (B.Flock != Fi || i == CarriedIdx) continue;
		B.bAlive = k++ < N;
		B.Root->SetVisibility(B.bAlive, true);
		// lockerer Pulk: einige Meter auseinander, leicht gestaffelt
		B.Slot = FVector(FMath::FRandRange(-600.f, 600.f), FMath::FRandRange(-700.f, 700.f), FMath::FRandRange(-250.f, 250.f));
		B.PosCm = F.CenterCm + FRotator(0.f, FMath::RadiansToDegrees(F.Heading), 0.f).RotateVector(B.Slot);
		B.VelCm = Flat(F.Heading) * F.SpeedMS * 100.f;
	}
}

void AFarwingPrey::UpdateFlock(FFarwingFlock& F, const AFarwingBirdPawn* Player, float Dt)
{
	const FVector P = Player->GetActorLocation();
	const FVector ToFlock = F.CenterCm - P;
	const float DistM = ToFlock.Size() / 100.f;

	// bemerkt den Falken: nah, oder im Anflug von oben aus größerer Entfernung (Sturzflug sieht man kommen)
	const bool bThreat = !Player->IsGrounded() && (DistM < AlertRadiusM || (DistM < AlertRadiusM * 1.6f && Player->GetTuck() > 0.4f));
	if (bThreat) { F.Panic = 1.f; F.CalmT = 0.f; }
	else if (F.Panic > 0.f)
	{
		F.CalmT += Dt;
		if (F.CalmT > 5.f) F.Panic = FMath::Max(0.f, F.Panic - Dt * 0.3f);
	}
	F.Stamina = F.Panic > 0.5f ? FMath::Max(0.15f, F.Stamina - Dt / 8.f) : FMath::Min(1.f, F.Stamina + Dt / 30.f);

	float TargetHeading;
	if (F.Panic > 0.5f)
	{
		// weg vom Falken, mit etwas Zickzack
		TargetHeading = FMath::Atan2(ToFlock.Y, ToFlock.X) + FMath::Sin(Time * 0.6f + F.WanderSeed) * 0.35f;
		F.SpeedMS = FMath::Lerp(11.f, 19.f, F.Stamina);
	}
	else
	{
		TargetHeading = F.Heading + FMath::PerlinNoise1D(Time * 0.05f + F.WanderSeed) * 0.8f;
		F.SpeedMS = FMath::FInterpTo(F.SpeedMS, 14.f, Dt, 1.f);
	}
	const float dH = FMath::FindDeltaAngleRadians(F.Heading, TargetHeading);
	F.Heading += FMath::Clamp(dH, -0.8f * Dt, 0.8f * Dt);

	// Höhe: ruhig 12–40 m über Grund, auf der Flucht tief über den Boden
	const float AltTarget = F.Panic > 0.5f ? 8.f : 12.f + 28.f * (0.5f + 0.5f * FMath::PerlinNoise1D(Time * 0.03f + F.WanderSeed * 3.f));
	F.AltM = FMath::FInterpTo(F.AltM, AltTarget, Dt, F.Panic > 0.5f ? 0.6f : 0.2f);
	FVector Next = F.CenterCm + Flat(F.Heading) * F.SpeedMS * 100.f * Dt;
	const float G = GroundZ(Next);
	Next.Z = FMath::FInterpTo(F.CenterCm.Z, G + F.AltM * 100.f, Dt, 1.5f);
	Next.Z = FMath::Max(Next.Z, G + 300.f);
	F.CenterCm = Next;
}

void AFarwingPrey::UpdateBird(FFarwingPreyBird& B, const FFarwingFlock& F, const AFarwingBirdPawn* Player, float Dt)
{
	const FRotator HeadingRot(0.f, FMath::RadiansToDegrees(F.Heading), 0.f);
	// auf der Flucht zieht sich der Pulk auseinander
	FVector Slot = B.Slot * (1.f + F.Panic * 0.8f);
	FVector Target = F.CenterCm + HeadingRot.RotateVector(Slot);

	if (F.Panic > 0.5f)
	{
		// Haken schlagen, vor allem, wenn der Falke dicht dran ist
		B.JinkT -= Dt;
		const float DistM = FVector::Dist(B.PosCm, Player->GetActorLocation()) / 100.f;
		if (B.JinkT <= 0.f)
		{
			B.JinkT = FMath::FRandRange(1.2f, 2.2f);
			B.JinkSide = FMath::RandBool() ? 1.f : -1.f;
		}
		const float Jink = (DistM < 25.f ? 450.f : 150.f) * F.Stamina;
		Target += HeadingRot.RotateVector(FVector(0.f, B.JinkSide * Jink, (B.JinkSide > 0.f ? 1.f : -0.6f) * Jink * 0.3f));
	}

	// zum Platz steuern (gedämpfte Feder), Tempo begrenzen
	const FVector Desired = Flat(F.Heading) * F.SpeedMS * 100.f + (Target - B.PosCm) * 1.2f;
	const FVector OldVel = B.VelCm;
	B.VelCm = FMath::VInterpTo(B.VelCm, Desired, Dt, F.Panic > 0.5f ? 1.6f : 1.8f);
	B.VelCm = B.VelCm.GetClampedToMaxSize((F.SpeedMS + 6.f) * 100.f);
	B.PosCm += B.VelCm * Dt;
	const float G = GroundZ(B.PosCm);
	B.PosCm.Z = FMath::Max(B.PosCm.Z, G + 150.f);

	// Lage aus der Bewegung: Querneigung aus der Seitenbeschleunigung
	const FVector Fwd = B.VelCm.GetSafeNormal();
	const FVector Acc = (B.VelCm - OldVel) / FMath::Max(Dt, 1e-3f);
	const float Side = FVector::DotProduct(Acc, FVector::CrossProduct(FVector::UpVector, Fwd)) / 981.f;
	B.Bank = FMath::FInterpTo(B.Bank, FMath::Clamp(-FMath::RadiansToDegrees(FMath::Atan(Side)), -70.f, 70.f), Dt, 6.f);
	const FRotator R = Fwd.Rotation();
	B.Root->SetWorldLocationAndRotation(B.PosCm, FRotator(R.Pitch * 0.6f, R.Yaw, B.Bank));

	// Tauben schlagen schnell, gleiten nur kurz; auf der Flucht pausenlos
	B.GlideT -= Dt;
	if (B.GlideT < -FMath::FRandRange(2.f, 5.f)) B.GlideT = 0.6f;
	const bool bFlap = F.Panic > 0.5f || B.GlideT <= 0.f;
	B.FlapPhase += Dt * UE_TWO_PI * (bFlap ? (F.Panic > 0.5f ? 9.f : 7.f) : 0.f);
	const float Up = (bFlap ? FMath::Sin(B.FlapPhase) * 45.f : 12.f) + 5.f;
	B.ShoulderR->SetRelativeRotation(FRotator(0.f, 0.f, -Up));
	B.ShoulderL->SetRelativeRotation(FRotator(0.f, 0.f, Up));
}

void AFarwingPrey::Catch(int32 Idx, AFarwingBirdPawn* Player)
{
	FFarwingPreyBird& B = Birds[Idx];
	B.bAlive = false;
	CarriedIdx = Idx;
	++Catches;
	const float Kmh = Player->GetSpeedMS() * 3.6f;
	BestKmh = FMath::Max(BestKmh, Kmh);
	const bool bStoop = Player->GetTuck() > 0.4f;
	Message = FString::Printf(TEXT("Taube geschlagen!  %.0f km/h%s"), Kmh, bStoop ? TEXT(" im Sturzflug") : TEXT(""));
	MessageT = 4.f;
	Player->PlayCry();

	// in den Fängen tragen: unter den Körper, Flügel angelegt
	B.Root->AttachToComponent(Player->GetRootComponent(), FAttachmentTransformRules::KeepRelativeTransform);
	B.Root->SetRelativeLocationAndRotation(FVector(1.f, 0.f, -9.f), FRotator(0.f, 0.f, 0.f));
	B.Root->SetRelativeScale3D(FVector(PreyScale * 0.95f));
	B.ShoulderR->SetRelativeRotation(FRotator(0.f, 95.f, 30.f));
	B.ShoulderL->SetRelativeRotation(FRotator(0.f, -95.f, -30.f));
	UE_LOG(LogFarwing, Log, TEXT("Beute: Taube Nr. %d mit %.0f km/h"), Catches, Kmh);
}

void AFarwingPrey::UpdateCarry(AFarwingBirdPawn* Player, float Dt)
{
	if (CarriedIdx == INDEX_NONE) { EatT = 0.f; Player->SetEating(false); return; }
	FFarwingPreyBird& B = Birds[CarriedIdx];
	if (Player->IsGrounded() && Player->GetSpeedMS() < 0.5f)
	{
		// am Boden: Beute vor die Füße auf den Sand legen und fressen
		if (EatT == 0.f)
		{
			const FVector Fwd = FRotator(0.f, Player->GetActorRotation().Yaw, 0.f).Vector();
			FVector At = Player->GetActorLocation() + Fwd * 11.f;
			At.Z = GroundZ(At) + 2.f;
			B.Root->AttachToComponent(GetRootComponent(), FAttachmentTransformRules::KeepWorldTransform);
			B.Root->SetWorldLocationAndRotation(At, FRotator(0.f, Player->GetActorRotation().Yaw + 70.f, 85.f));
		}
		Player->SetEating(true);
		EatT += Dt;
		if (EatT >= EatSeconds)
		{
			Hunger = FMath::Max(0.f, Hunger - 0.45f);
			Message = Hunger < 0.05f ? TEXT("Satt") : TEXT("Gefressen – Hunger gestillt");
			MessageT = 3.f;
			B.Root->SetRelativeScale3D(FVector(PreyScale));
			B.Root->SetVisibility(false, true);
			CarriedIdx = INDEX_NONE;
			EatT = 0.f;
			Player->SetEating(false);
		}
	}
	else
	{
		if (B.Root->GetAttachParent() != Player->GetRootComponent())
		{
			// beim Auffliegen mitten im Fressen wieder in die Fänge nehmen
			B.Root->AttachToComponent(Player->GetRootComponent(), FAttachmentTransformRules::KeepRelativeTransform);
			B.Root->SetRelativeScale3D(FVector(PreyScale * 0.95f));
		}
		B.Root->SetRelativeLocationAndRotation(FVector(1.f, 0.f, -9.f), FRotator::ZeroRotator);
		EatT = 0.f;
		Player->SetEating(false);
	}
}

void AFarwingPrey::Tick(float Dt)
{
	Super::Tick(Dt);
	AFarwingBirdPawn* Player = Cast<AFarwingBirdPawn>(UGameplayStatics::GetPlayerPawn(this, 0));
	if (!Player) return;
	Time += Dt;
	MessageT -= Dt;
	Hunger = FMath::Min(1.f, Hunger + Dt / (HungerMinutes * 60.f));
	const FVector P = Player->GetActorLocation();

	for (int32 f = 0; f < FlockState.Num(); ++f)
	{
		FFarwingFlock& F = FlockState[f];
		int32 Alive = 0;
		for (const FFarwingPreyBird& B : Birds) Alive += B.Flock == f && B.bAlive;
		// zu weit weg oder aufgerieben: anderswo neu auftauchen (außer Sicht)
		if (!F.bActive || Alive == 0 || FVector::Dist2D(F.CenterCm, P) > 160000.f)
		{
			SpawnFlock(f, P);
			continue;
		}
		UpdateFlock(F, Player, Dt);
	}

	const bool bCanCatch = !Player->IsGrounded() && CarriedIdx == INDEX_NONE;
	// schneller Zugriff verzeiht mehr: im Sturzflug wächst der Fangradius
	const float R2 = FMath::Square((CatchRadiusM + Player->GetSpeedMS() * 0.03f) * 100.f);
	for (int32 i = 0; i < Birds.Num(); ++i)
	{
		FFarwingPreyBird& B = Birds[i];
		if (!B.bAlive) continue;
		UpdateBird(B, FlockState[B.Flock], Player, Dt);
		if (bCanCatch && FVector::DistSquared(B.PosCm, P) < R2)
		{
			Catch(i, Player);
			break;
		}
	}
	UpdateCarry(Player, Dt);
}

FString AFarwingPrey::GetMessage(float& OutAlpha) const
{
	OutAlpha = FMath::Clamp(MessageT, 0.f, 1.f);
	return MessageT > 0.f ? Message : FString();
}

void AFarwingPrey::GetVisibleBirds(const FVector& FromCm, float MaxDistM, TArray<FVector>& Out) const
{
	const float Max2 = FMath::Square(MaxDistM * 100.f);
	for (const FFarwingPreyBird& B : Birds)
	{
		if (B.bAlive && FVector::DistSquared(B.PosCm, FromCm) < Max2) Out.Add(B.PosCm);
	}
}

bool AFarwingPrey::GetNearestFlock(const FVector& FromCm, FVector& OutCm, bool& bOutFleeing) const
{
	float Best = 60000.f;   // Falkenaugen: Schwärme bis 600 m erkennen
	bool bFound = false;
	for (int32 f = 0; f < FlockState.Num(); ++f)
	{
		const FFarwingFlock& F = FlockState[f];
		if (!F.bActive) continue;
		const float D = FVector::Dist(F.CenterCm, FromCm);
		if (D < Best) { Best = D; OutCm = F.CenterCm; bOutFleeing = F.Panic > 0.5f; bFound = true; }
	}
	return bFound;
}
