#include "FarwingPrey.h"
#include "Farwing.h"
#include "FarwingBirdModel.h"
#include "FarwingBirdPawn.h"
#include "FarwingNest.h"
#include "FarwingSettings.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "ProceduralMeshComponent.h"

namespace
{
	constexpr float PreyScale = 0.85f;     // etwas größer als echt (Taube ≈ 32 cm), damit man sie sieht
	constexpr float JerboaScale = 1.7f;    // Springmaus, ebenfalls vergrößert
	FVector Flat(float A) { return FVector(FMath::Cos(A), FMath::Sin(A), 0.f); }
	float Agility() { return FFarwingSettings::Get().PreyAgility; }
}

AFarwingPrey::AFarwingPrey()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PostPhysics;   // nach dem Falken, damit der Fang an seiner aktuellen Position geprüft wird
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
}

FFarwingPreyBird AFarwingPrey::MakeBird(bool bRaven, float Scale)
{
	using namespace FarwingBirdModel;
	const FPalette Pal = bRaven ? FPalette::Raven() : FPalette::Dove();
	UMaterialInterface* VertexMat = LoadVertexMaterial();
	auto MakeProc = [this](USceneComponent* Parent)
	{
		UProceduralMeshComponent* C = NewObject<UProceduralMeshComponent>(this);
		C->SetupAttachment(Parent);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->SetCastShadow(true);
		C->RegisterComponent();
		return C;
	};
	auto Paint = [this, VertexMat, &Pal](UProceduralMeshComponent* C, const ESlot* Slots, int32 Num)
	{
		for (int32 i = 0; i < Num; ++i)
		{
			if (VertexMat) { C->SetMaterial(i, VertexMat); continue; }
			if (UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial")))
			{
				UMaterialInstanceDynamic* M = UMaterialInstanceDynamic::Create(Base, this);
				M->SetVectorParameterValue(TEXT("Color"), Pal.Slot(Slots[i]));
				C->SetMaterial(i, M);
			}
		}
	};
	FFarwingPreyBird B;
	B.Root = NewObject<USceneComponent>(this);
	B.Root->SetupAttachment(GetRootComponent());
	B.Root->RegisterComponent();
	B.Root->SetRelativeScale3D(FVector(Scale));
	B.Root->SetVisibility(false, true);
	UProceduralMeshComponent* Body = MakeProc(B.Root);
	BuildBody(Body, Pal); Paint(Body, BodySlots, UE_ARRAY_COUNT(BodySlots));
	UProceduralMeshComponent* Tail = MakeProc(B.Root);
	Tail->SetRelativeLocation(FVector(-19, 0, 0.8));
	if (bRaven) Tail->SetRelativeScale3D(FVector(1.1f, 1.2f, 1.f));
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
	return B;
}

void AFarwingPrey::BeginPlay()
{
	Super::BeginPlay();

	FlockState.SetNum(Flocks);
	for (int32 f = 0; f < Flocks; ++f)
	{
		FlockState[f].WanderSeed = FMath::FRandRange(0.f, 100.f);
		for (int32 i = 0; i < BirdsPerFlock; ++i)
		{
			FFarwingPreyBird B = MakeBird(false, PreyScale);
			B.Flock = f;
			Birds.Add(B);
		}
	}
	for (int32 i = 0; i < Ravens; ++i) RavenBirds.Add(MakeBird(true, 1.2f));

	// Springmäuse aus Grundformen: Körper, Kopf, Ohren, langer Schwanz mit Quaste; daneben das Erdloch
	UStaticMesh* Sphere = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	UStaticMesh* Cyl = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	if (Base)
	{
		FurMat = UMaterialInstanceDynamic::Create(Base, this);
		FurMat->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.42f, 0.28f, 0.14f));
		HoleMat = UMaterialInstanceDynamic::Create(Base, this);
		HoleMat->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.03f, 0.02f, 0.012f));
		FeatherMat = UMaterialInstanceDynamic::Create(Base, this);
		FeatherMat->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.55f, 0.56f, 0.6f));
	}
	auto Part = [this](USceneComponent* Parent, UStaticMesh* Mesh, const FVector& Loc, const FVector& ScaleV, const FRotator& Rot, UMaterialInterface* Mat)
	{
		UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this);
		C->SetStaticMesh(Mesh);
		C->SetupAttachment(Parent);
		C->SetRelativeLocationAndRotation(Loc, Rot);
		C->SetRelativeScale3D(ScaleV);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		if (Mat) C->SetMaterial(0, Mat);
		C->RegisterComponent();
		return C;
	};
	if (Sphere && Cyl && Cube)
	{
		for (int32 i = 0; i < Jerboas; ++i)
		{
			FFarwingJerboa J;
			J.Root = NewObject<USceneComponent>(this);
			J.Root->SetupAttachment(GetRootComponent());
			J.Root->RegisterComponent();
			J.Root->SetRelativeScale3D(FVector(JerboaScale));
			J.Body = NewObject<USceneComponent>(this);
			J.Body->SetupAttachment(J.Root);
			J.Body->RegisterComponent();
			Part(J.Body, Sphere, FVector(0, 0, 3.5f), FVector(0.08f, 0.055f, 0.06f), FRotator(-20.f, 0, 0), FurMat);       // Körper
			Part(J.Body, Sphere, FVector(4.5f, 0, 6.f), FVector(0.045f, 0.04f, 0.04f), FRotator::ZeroRotator, FurMat);   // Kopf
			Part(J.Body, Cube, FVector(4.f, 1.3f, 8.5f), FVector(0.012f, 0.004f, 0.03f), FRotator(0, 0, 15.f), FurMat);  // Ohren
			Part(J.Body, Cube, FVector(4.f, -1.3f, 8.5f), FVector(0.012f, 0.004f, 0.03f), FRotator(0, 0, -15.f), FurMat);
			Part(J.Body, Cyl, FVector(-8.f, 0, 2.5f), FVector(0.006f, 0.006f, 0.13f), FRotator(80.f, 0, 0), FurMat);    // Schwanz
			Part(J.Body, Sphere, FVector(-14.5f, 0, 1.5f), FVector(0.02f, 0.02f, 0.02f), FRotator::ZeroRotator, HoleMat); // Quaste
			J.Hole = Part(GetRootComponent(), Sphere, FVector::ZeroVector, FVector(0.22f, 0.22f, 0.03f), FRotator::ZeroRotator, HoleMat);
			J.Root->SetVisibility(false, true);
			J.Hole->SetVisibility(false);
			J.RespawnT = FMath::FRandRange(0.f, 3.f);
			JerboaState.Add(J);
		}
	}

	// Federn beim Fang: kleine helle Plättchen, die trudelnd zu Boden schweben
	Feathers = NewObject<UInstancedStaticMeshComponent>(this);
	Feathers->SetupAttachment(GetRootComponent());
	Feathers->SetStaticMesh(Cube);
	Feathers->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Feathers->SetCastShadow(false);
	if (FeatherMat) Feathers->SetMaterial(0, FeatherMat);
	Feathers->RegisterComponent();

	if (TActorIterator<AFarwingNest> It(GetWorld()); It) Nest = *It;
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

void AFarwingPrey::Say(const FString& Text, float Seconds)
{
	Message = Text;
	MessageT = Seconds;
}

// ------------------------------------------------------------------ Tauben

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
		if (B.Flock != Fi || (CarriedKind == EFarwingPreyKind::Dove && i == CarriedIdx) || B.Root == DroppedRoot) continue;
		B.bAlive = k++ < N;
		B.Root->SetVisibility(B.bAlive, true);
		B.Slot = FVector(FMath::FRandRange(-600.f, 600.f), FMath::FRandRange(-700.f, 700.f), FMath::FRandRange(-250.f, 250.f));
		B.PosCm = F.CenterCm + FRotator(0.f, FMath::RadiansToDegrees(F.Heading), 0.f).RotateVector(B.Slot);
		B.VelCm = Flat(F.Heading) * F.SpeedMS * 100.f;
	}
}

void AFarwingPrey::UpdateFlock(FFarwingFlock& F, const AFarwingBirdPawn* Player, float Dt)
{
	const float Ag = Agility();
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
	F.Stamina = F.Panic > 0.5f ? FMath::Max(0.15f, F.Stamina - Dt / (8.f * Ag)) : FMath::Min(1.f, F.Stamina + Dt / 30.f);

	float TargetHeading;
	if (F.Panic > 0.5f)
	{
		TargetHeading = FMath::Atan2(ToFlock.Y, ToFlock.X) + FMath::Sin(Time * 0.6f + F.WanderSeed) * 0.35f * Ag;
		F.SpeedMS = FMath::Lerp(11.f, 11.f + 8.f * Ag, F.Stamina);
	}
	else
	{
		TargetHeading = F.Heading + FMath::PerlinNoise1D(Time * 0.05f + F.WanderSeed) * 0.8f;
		F.SpeedMS = FMath::FInterpTo(F.SpeedMS, 14.f, Dt, 1.f);
	}
	const float dH = FMath::FindDeltaAngleRadians(F.Heading, TargetHeading);
	const float TurnRate = 0.8f * Ag;
	F.Heading += FMath::Clamp(dH, -TurnRate * Dt, TurnRate * Dt);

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
	const float Ag = Agility();
	const FRotator HeadingRot(0.f, FMath::RadiansToDegrees(F.Heading), 0.f);
	FVector Slot = B.Slot * (1.f + F.Panic * 0.8f);
	FVector Target = F.CenterCm + HeadingRot.RotateVector(Slot);

	if (F.Panic > 0.5f)
	{
		B.JinkT -= Dt;
		const float DistM = FVector::Dist(B.PosCm, Player->GetActorLocation()) / 100.f;
		if (B.JinkT <= 0.f)
		{
			B.JinkT = FMath::FRandRange(1.2f, 2.2f) / Ag;
			B.JinkSide = FMath::RandBool() ? 1.f : -1.f;
		}
		const float Jink = (DistM < 25.f ? 450.f : 150.f) * F.Stamina * Ag;
		Target += HeadingRot.RotateVector(FVector(0.f, B.JinkSide * Jink, (B.JinkSide > 0.f ? 1.f : -0.6f) * Jink * 0.3f));
	}

	const FVector Desired = Flat(F.Heading) * F.SpeedMS * 100.f + (Target - B.PosCm) * 1.2f;
	const FVector OldVel = B.VelCm;
	B.VelCm = FMath::VInterpTo(B.VelCm, Desired, Dt, F.Panic > 0.5f ? 1.6f * Ag : 1.8f);
	B.VelCm = B.VelCm.GetClampedToMaxSize((F.SpeedMS + 6.f) * 100.f);
	B.PosCm += B.VelCm * Dt;
	B.PosCm.Z = FMath::Max(B.PosCm.Z, GroundZ(B.PosCm) + 150.f);

	const FVector Fwd = B.VelCm.GetSafeNormal();
	const FVector Acc = (B.VelCm - OldVel) / FMath::Max(Dt, 1e-3f);
	const float Side = FVector::DotProduct(Acc, FVector::CrossProduct(FVector::UpVector, Fwd)) / 981.f;
	B.Bank = FMath::FInterpTo(B.Bank, FMath::Clamp(-FMath::RadiansToDegrees(FMath::Atan(Side)), -70.f, 70.f), Dt, 6.f);
	const FRotator R = Fwd.Rotation();
	B.Root->SetWorldLocationAndRotation(B.PosCm, FRotator(R.Pitch * 0.6f, R.Yaw, B.Bank));

	B.GlideT -= Dt;
	if (B.GlideT < -FMath::FRandRange(2.f, 5.f)) B.GlideT = 0.6f;
	const bool bFlap = F.Panic > 0.5f || B.GlideT <= 0.f;
	B.FlapPhase += Dt * UE_TWO_PI * (bFlap ? (F.Panic > 0.5f ? 9.f : 7.f) : 0.f);
	const float Up = (bFlap ? FMath::Sin(B.FlapPhase) * 45.f : 12.f) + 5.f;
	B.ShoulderR->SetRelativeRotation(FRotator(0.f, 0.f, -Up));
	B.ShoulderL->SetRelativeRotation(FRotator(0.f, 0.f, Up));
}

// ------------------------------------------------------------------ Springmäuse

void AFarwingPrey::SpawnJerboa(FFarwingJerboa& J, const FVector& PlayerCm)
{
	const float A = FMath::FRandRange(0.f, UE_TWO_PI);
	const float R = FMath::FRandRange(150.f, 500.f) * 100.f;
	J.PosCm = PlayerCm + Flat(A) * R;
	J.PosCm.Z = GroundZ(J.PosCm);
	J.HomeCm = J.PosCm + Flat(FMath::FRandRange(0.f, UE_TWO_PI)) * FMath::FRandRange(1000.f, 2200.f);
	J.HomeCm.Z = GroundZ(J.HomeCm) + 0.5f;
	J.TargetCm = J.PosCm;
	J.Yaw = FMath::FRandRange(0.f, 360.f);
	J.HopPhase = 0.f; J.RestT = FMath::FRandRange(0.5f, 3.f);
	J.bFleeing = false; J.bAlive = true;
	J.Root->SetVisibility(true, true);
	J.Hole->SetWorldLocation(J.HomeCm);
	J.Hole->SetVisibility(true);
}

void AFarwingPrey::UpdateJerboa(FFarwingJerboa& J, const AFarwingBirdPawn* Player, float Dt)
{
	const FVector P = Player->GetActorLocation();
	const FVector To = J.PosCm - P;
	// Gefahr: Falke nah und tief, oder im Sturz auf sie zu
	if (!J.bFleeing && !Player->IsGrounded() && To.Size2D() < 4500.f && (P.Z - J.PosCm.Z) < 4000.f)
	{
		J.bFleeing = true; J.RestT = 0.f; J.ZigT = 0.f;
	}
	const float Ag = Agility();
	const float Speed = J.bFleeing ? 420.f * Ag : 120.f;      // cm/s
	if (J.bFleeing)
	{
		J.ZigT -= Dt;
		if (J.ZigT <= 0.f) { J.ZigT = FMath::FRandRange(0.3f, 0.7f) / Ag; J.ZigSide = -J.ZigSide; }
		const FVector Dir = (J.HomeCm - J.PosCm).GetSafeNormal2D();
		J.TargetCm = J.PosCm + (Dir + FVector::CrossProduct(FVector::UpVector, Dir) * J.ZigSide * 0.6f * Ag) * 300.f;
		if (FVector::Dist2D(J.PosCm, J.HomeCm) < 60.f)
		{
			// im Bau verschwunden
			J.bAlive = false; J.RespawnT = 25.f;
			J.Root->SetVisibility(false, true);
			return;
		}
	}
	else if (J.RestT > 0.f)
	{
		J.RestT -= Dt;
		if (J.RestT <= 0.f)
		{
			J.TargetCm = J.PosCm + Flat(FMath::FRandRange(0.f, UE_TWO_PI)) * FMath::FRandRange(50.f, 250.f);
		}
	}
	const FVector Delta = (J.TargetCm - J.PosCm) * FVector(1, 1, 0);
	const bool bMoving = J.RestT <= 0.f && Delta.Size() > 10.f;
	if (bMoving)
	{
		const FVector Step = Delta.GetSafeNormal() * FMath::Min(Speed * Dt, static_cast<float>(Delta.Size()));
		J.PosCm += Step;
		J.Yaw = FMath::FixedTurn(J.Yaw, Step.Rotation().Yaw, 720.f * Dt);
		J.HopPhase = FMath::Fmod(J.HopPhase + Dt * (J.bFleeing ? 4.5f : 3.f), 1.f);
	}
	else
	{
		J.HopPhase = 0.f;
		if (!J.bFleeing && J.RestT <= 0.f) J.RestT = FMath::FRandRange(1.f, 4.f);
	}
	J.PosCm.Z = GroundZ(J.PosCm);
	const float Hop = bMoving ? FMath::Sin(J.HopPhase * UE_PI) * (J.bFleeing ? 18.f : 8.f) : 0.f;
	J.Root->SetWorldLocationAndRotation(J.PosCm + FVector(0, 0, Hop), FRotator(0.f, J.Yaw, 0.f));
	// im Sprung gestreckt, sitzend aufgerichtet und mit dem Kopf witternd
	const float Look = bMoving ? 0.f : FMath::Sin(Time * 2.f + J.Yaw) * 15.f;
	J.Body->SetRelativeRotation(FRotator(bMoving ? -15.f + 30.f * J.HopPhase : 10.f, Look, 0.f));
}

// ------------------------------------------------------------------ Fang, Tragen, Fressen

void AFarwingPrey::BurstFeathers(const FVector& AtCm, const FVector& VelCm)
{
	for (int32 i = 0; i < 30; ++i)
	{
		FFeather F;
		F.Pos = AtCm + FMath::VRand() * 15.f;
		F.Vel = VelCm * 0.25f + FMath::VRand() * FMath::FRandRange(200.f, 650.f);
		F.Rot = FRotator(FMath::FRandRange(0.f, 360.f), FMath::FRandRange(0.f, 360.f), FMath::FRandRange(0.f, 360.f));
		F.Spin = FRotator(FMath::FRandRange(-400.f, 400.f), FMath::FRandRange(-400.f, 400.f), FMath::FRandRange(-400.f, 400.f));
		F.Age = 0.f;
		F.Life = FMath::FRandRange(2.f, 4.f);
		FeatherParts.Add(F);
	}
}

void AFarwingPrey::UpdateFeathers(float Dt)
{
	if (!Feathers) return;
	Feathers->ClearInstances();
	for (int32 i = FeatherParts.Num() - 1; i >= 0; --i)
	{
		FFeather& F = FeatherParts[i];
		F.Age += Dt;
		if (F.Age > F.Life) { FeatherParts.RemoveAtSwap(i); continue; }
		F.Vel *= FMath::Exp(-Dt * 2.5f);                        // Federn bremsen stark
		F.Vel.Z -= 150.f * Dt;                                 // und sinken langsam
		F.Vel += FVector(FMath::PerlinNoise1D(F.Age * 3.f + i) * 60.f, FMath::PerlinNoise1D(F.Age * 3.f + i + 50.f) * 60.f, 0.f) * Dt;
		F.Pos += F.Vel * Dt;
		F.Rot += F.Spin * Dt;
		const float S = FMath::Clamp((F.Life - F.Age) / 0.6f, 0.f, 1.f);
		Feathers->AddInstance(FTransform(F.Rot, F.Pos, FVector(0.05f, 0.016f, 0.002f) * S), true);
	}
}

void AFarwingPrey::Catch(EFarwingPreyKind Kind, int32 Idx, AFarwingBirdPawn* Player)
{
	USceneComponent* Root = nullptr;
	const float Kmh = Player->GetSpeedMS() * 3.6f;
	const bool bStoop = Player->GetTuck() > 0.4f;
	if (Kind == EFarwingPreyKind::Dove)
	{
		FFarwingPreyBird& B = Birds[Idx];
		B.bAlive = false;
		Root = B.Root;
		B.ShoulderR->SetRelativeRotation(FRotator(0.f, 95.f, 30.f));
		B.ShoulderL->SetRelativeRotation(FRotator(0.f, -95.f, -30.f));
		BurstFeathers(B.PosCm, Player->GetFlightVelocityCm());
		++DoveCatches;
		Say(FString::Printf(TEXT("Taube geschlagen!  %.0f km/h%s"), Kmh, bStoop ? TEXT(" im Sturzflug") : TEXT("")), 4.f);
	}
	else
	{
		FFarwingJerboa& J = JerboaState[Idx];
		J.bAlive = false; J.RespawnT = 30.f;
		J.Hole->SetVisibility(false);
		Root = J.Root;
		++JerboaCatches;
		Say(TEXT("Springmaus gefangen!"), 4.f);
	}
	++Catches;
	BestKmh = FMath::Max(BestKmh, Kmh);
	CarriedRoot = Root; CarriedKind = Kind; CarriedIdx = Idx;
	CarryFlightT = 0.f; bRavensThisCatch = false;
	Player->OnCatch();

	// in den Fängen tragen
	Root->AttachToComponent(Player->GetRootComponent(), FAttachmentTransformRules::KeepRelativeTransform);
	Root->SetRelativeLocationAndRotation(FVector(1.f, 0.f, -9.f), FRotator::ZeroRotator);
	UE_LOG(LogFarwing, Log, TEXT("Beute Nr. %d (%s) mit %.0f km/h"), Catches, Kind == EFarwingPreyKind::Dove ? TEXT("Taube") : TEXT("Springmaus"), Kmh);
}

void AFarwingPrey::ReleaseCarried()
{
	if (!CarriedRoot) return;
	CarriedRoot->AttachToComponent(GetRootComponent(), FAttachmentTransformRules::KeepWorldTransform);
	CarriedRoot->SetRelativeScale3D(FVector(CarriedKind == EFarwingPreyKind::Dove ? PreyScale : JerboaScale));
	CarriedRoot->SetVisibility(false, true);
	CarriedRoot = nullptr;
	CarriedIdx = INDEX_NONE;
	EatT = 0.f;
}

void AFarwingPrey::UpdateCarry(AFarwingBirdPawn* Player, float Dt)
{
	if (!CarriedRoot) { EatT = 0.f; Player->SetEating(false); return; }
	const float HoldZ = CarriedKind == EFarwingPreyKind::Dove ? -9.f : -10.f;
	if (Player->IsGrounded() && Player->GetSpeedMS() < 0.5f)
	{
		// am Horst: den Jungen bringen statt selbst fressen
		if (Nest && Nest->HasChicks() && Nest->IsAtNest(Player->GetActorLocation()))
		{
			Say(Nest->Feed(CarriedKind == EFarwingPreyKind::Dove ? 1.f : 0.7f), 4.f);
			ReleaseCarried();
			Player->SetEating(false);
			return;
		}
		// sonst: Beute vor die Füße auf den Sand legen und fressen
		if (EatT == 0.f)
		{
			const FVector Fwd = FRotator(0.f, Player->GetActorRotation().Yaw, 0.f).Vector();
			FVector At = Player->GetActorLocation() + Fwd * 11.f;
			At.Z = GroundZ(At) + 2.f;
			CarriedRoot->AttachToComponent(GetRootComponent(), FAttachmentTransformRules::KeepWorldTransform);
			CarriedRoot->SetWorldLocationAndRotation(At, FRotator(0.f, Player->GetActorRotation().Yaw + 70.f, CarriedKind == EFarwingPreyKind::Dove ? 85.f : 0.f));
		}
		Player->SetEating(true);
		EatT += Dt;
		if (EatT >= EatSeconds)
		{
			Hunger = FMath::Max(0.f, Hunger - (CarriedKind == EFarwingPreyKind::Dove ? 0.45f : 0.3f));
			Say(Hunger < 0.05f ? TEXT("Satt") : TEXT("Gefressen – Hunger gestillt"), 3.f);
			ReleaseCarried();
			Player->SetEating(false);
		}
	}
	else
	{
		if (CarriedRoot->GetAttachParent() != Player->GetRootComponent())
		{
			// beim Auffliegen mitten im Fressen wieder in die Fänge nehmen
			CarriedRoot->AttachToComponent(Player->GetRootComponent(), FAttachmentTransformRules::KeepWorldTransform);
			CarriedRoot->SetRelativeScale3D(FVector((CarriedKind == EFarwingPreyKind::Dove ? PreyScale : JerboaScale) * 0.95f));
		}
		CarriedRoot->SetRelativeLocationAndRotation(FVector(1.f, 0.f, HoldZ), FRotator::ZeroRotator);
		EatT = 0.f;
		Player->SetEating(false);
		if (!Player->IsGrounded()) CarryFlightT += Dt;
	}
}

// ------------------------------------------------------------------ Raben

void AFarwingPrey::UpdateRavens(AFarwingBirdPawn* Player, float Dt)
{
	const FVector P = Player->GetActorLocation();
	// wer lange mit Beute fliegt, lockt Raben an
	if (RavenState == 0 && CarriedRoot && !bRavensThisCatch && CarryFlightT > 7.f && RavenBirds.Num() > 0)
	{
		bRavensThisCatch = true;
		RavenState = 1; RavenT = 0.f; HarassT = 0.f; CawT = 0.5f;
		const FVector Back = -Player->GetActorForwardVector().GetSafeNormal2D();
		for (int32 i = 0; i < RavenBirds.Num(); ++i)
		{
			FFarwingPreyBird& R = RavenBirds[i];
			R.PosCm = P + Back * FMath::FRandRange(9000.f, 13000.f) + FVector(FMath::FRandRange(-3000.f, 3000.f), FMath::FRandRange(-3000.f, 3000.f), FMath::FRandRange(-500.f, 1500.f));
			R.VelCm = -Back * 1500.f;
			R.Slot = FVector(FMath::FRandRange(-250.f, 50.f), (i - 1) * 220.f, FMath::FRandRange(-80.f, 120.f));
			R.bAlive = true;
			R.Root->SetVisibility(true, true);
		}
		Say(TEXT("Raben! Schüttel sie ab – schneller fliegen"), 3.5f);
	}

	// fallen gelassene Beute: stürzt zu Boden, die Raben holen sie
	if (DropT >= 0.f && DroppedRoot)
	{
		DropT += Dt;
		DropVelCm.Z -= 981.f * Dt;
		DropPosCm += DropVelCm * Dt;
		const float G = GroundZ(DropPosCm);
		if (DropPosCm.Z < G + 3.f) { DropPosCm.Z = G + 3.f; DropVelCm = FVector::ZeroVector; }
		DroppedRoot->SetWorldLocation(DropPosCm);
		if (DropT > 4.f)
		{
			DroppedRoot->SetVisibility(false, true);
			DroppedRoot = nullptr; DropT = -1.f;
		}
	}

	if (RavenState == 0) return;
	RavenT += Dt;
	const FVector FalconVel = Player->GetFlightVelocityCm();
	int32 Near = 0;
	float NearestM = 1e6f;
	for (FFarwingPreyBird& R : RavenBirds)
	{
		if (!R.bAlive) continue;
		FVector Target;
		float MaxSpeed;
		if (RavenState == 1)
		{
			// dicht hinter den Falken, jeder auf seinem Platz; Raben sind langsamer als ein schlagender Falke
			Target = P + FRotator(0.f, Player->GetActorRotation().Yaw, 0.f).RotateVector(R.Slot) + FalconVel * 0.15f;
			MaxSpeed = 1900.f;
			if (DropT >= 0.f && DroppedRoot) Target = DropPosCm + R.Slot * 0.3f;
		}
		else
		{
			Target = R.PosCm + (R.PosCm - P).GetSafeNormal2D() * 5000.f + FVector(0, 0, 1500.f);
			MaxSpeed = 1600.f;
		}
		const FVector Desired = ((Target - R.PosCm) * 1.5f).GetClampedToMaxSize(MaxSpeed);
		const FVector OldVel = R.VelCm;
		R.VelCm = FMath::VInterpTo(R.VelCm, Desired, Dt, 1.8f);
		R.PosCm += R.VelCm * Dt;
		R.PosCm.Z = FMath::Max(R.PosCm.Z, GroundZ(R.PosCm) + 200.f);
		const FVector Fwd = R.VelCm.GetSafeNormal();
		const float Side = FVector::DotProduct((R.VelCm - OldVel) / FMath::Max(Dt, 1e-3f), FVector::CrossProduct(FVector::UpVector, Fwd)) / 981.f;
		R.Bank = FMath::FInterpTo(R.Bank, FMath::Clamp(-FMath::RadiansToDegrees(FMath::Atan(Side)), -60.f, 60.f), Dt, 5.f);
		R.Root->SetWorldLocationAndRotation(R.PosCm, FRotator(Fwd.Rotation().Pitch * 0.5f, Fwd.Rotation().Yaw, R.Bank));
		R.FlapPhase += Dt * UE_TWO_PI * 4.5f;
		const float Up = FMath::Sin(R.FlapPhase) * 38.f + 6.f;
		R.ShoulderR->SetRelativeRotation(FRotator(0.f, 0.f, -Up));
		R.ShoulderL->SetRelativeRotation(FRotator(0.f, 0.f, Up));
		const float D = FVector::Dist(R.PosCm, P) / 100.f;
		NearestM = FMath::Min(NearestM, D);
		if (D < 3.5f) ++Near;
		if (RavenState == 2 && D > 350.f) { R.bAlive = false; R.Root->SetVisibility(false, true); }
	}

	CawT -= Dt;
	if (CawT <= 0.f && NearestM < 250.f)
	{
		CawT = FMath::FRandRange(0.9f, 2.f);
		Player->PlayRaven(FMath::Clamp(1.f - NearestM / 250.f, 0.15f, 1.f));
	}

	if (RavenState == 1)
	{
		HarassT = Near > 0 && CarriedRoot ? HarassT + Dt * Near : FMath::Max(0.f, HarassT - Dt * 0.5f);
		if (HarassT > 3.f && CarriedRoot)
		{
			// Beute fallen gelassen
			DroppedRoot = CarriedRoot;
			DroppedRoot->AttachToComponent(GetRootComponent(), FAttachmentTransformRules::KeepWorldTransform);
			DropPosCm = DroppedRoot->GetComponentLocation();
			DropVelCm = FalconVel * 0.5f;
			DropT = 0.f;
			CarriedRoot = nullptr; CarriedIdx = INDEX_NONE;
			Say(TEXT("Die Raben haben dir die Beute abgejagt"), 4.f);
		}
		const bool bShaken = NearestM > 160.f && RavenT > 4.f;
		if (bShaken || RavenT > 35.f || Player->IsGrounded() || (!CarriedRoot && DropT < 0.f))
		{
			if (bShaken && CarriedRoot) { ++RavensShaken; Say(TEXT("Raben abgeschüttelt!"), 3.f); }
			RavenState = 2;
		}
	}
	else
	{
		bool bAny = false;
		for (const FFarwingPreyBird& R : RavenBirds) bAny |= R.bAlive;
		if (!bAny) RavenState = 0;
	}
}

// ------------------------------------------------------------------ Tick

void AFarwingPrey::Tick(float Dt)
{
	Super::Tick(Dt);
	AFarwingBirdPawn* Player = Cast<AFarwingBirdPawn>(UGameplayStatics::GetPlayerPawn(this, 0));
	if (!Player) return;
	if (!Nest) { if (TActorIterator<AFarwingNest> It(GetWorld()); It) Nest = *It; }
	Time += Dt;
	MessageT -= Dt;
	const FFarwingSettings& Set = FFarwingSettings::Get();
	Hunger = Set.HungerMinutes > 0.f ? FMath::Min(1.f, Hunger + Dt / (Set.HungerMinutes * 60.f)) : 0.f;
	// Hunger schwächt, satt beflügelt
	Player->SetVigor(Hunger > 0.8f ? FMath::Lerp(1.f, 0.7f, (Hunger - 0.8f) / 0.2f) : Hunger < 0.2f && Set.HungerMinutes > 0.f ? 1.08f : 1.f);
	const FVector P = Player->GetActorLocation();

	for (int32 f = 0; f < FlockState.Num(); ++f)
	{
		FFarwingFlock& F = FlockState[f];
		int32 Alive = 0;
		for (const FFarwingPreyBird& B : Birds) Alive += B.Flock == f && B.bAlive;
		if (!F.bActive || Alive == 0 || FVector::Dist2D(F.CenterCm, P) > 160000.f)
		{
			SpawnFlock(f, P);
			continue;
		}
		UpdateFlock(F, Player, Dt);
	}

	const bool bCanCatch = !CarriedRoot && DropT < 0.f;
	const float Radius = (CatchRadiusM + Player->GetSpeedMS() * 0.03f) * 100.f;   // schneller Zugriff verzeiht mehr
	bool bCaught = false;
	for (int32 i = 0; i < Birds.Num(); ++i)
	{
		FFarwingPreyBird& B = Birds[i];
		if (!B.bAlive) continue;
		UpdateBird(B, FlockState[B.Flock], Player, Dt);
		if (!bCaught && bCanCatch && !Player->IsGrounded() && FVector::DistSquared(B.PosCm, P) < Radius * Radius)
		{
			Catch(EFarwingPreyKind::Dove, i, Player);
			bCaught = true;
		}
	}
	for (int32 i = 0; i < JerboaState.Num(); ++i)
	{
		FFarwingJerboa& J = JerboaState[i];
		if (!J.bAlive)
		{
			if (J.Root != CarriedRoot && J.Root != DroppedRoot && (J.RespawnT -= Dt) <= 0.f) SpawnJerboa(J, P);
			continue;
		}
		if (FVector::Dist2D(J.PosCm, P) > 90000.f) { J.bAlive = false; J.RespawnT = 0.f; J.Root->SetVisibility(false, true); J.Hole->SetVisibility(false); continue; }
		UpdateJerboa(J, Player, Dt);
		if (J.bAlive && !bCaught && bCanCatch && Player->GetHeightAboveGroundM() < 3.5f
			&& FVector::DistSquared(J.PosCm, P) < FMath::Square(Radius * 0.8f + 100.f))
		{
			Catch(EFarwingPreyKind::Jerboa, i, Player);
			bCaught = true;
		}
	}
	UpdateCarry(Player, Dt);
	UpdateRavens(Player, Dt);
	UpdateFeathers(Dt);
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
	const float J2 = FMath::Square(FMath::Min(MaxDistM, 200.f) * 100.f);
	for (const FFarwingJerboa& J : JerboaState)
	{
		if (J.bAlive && FVector::DistSquared(J.PosCm, FromCm) < J2) Out.Add(J.PosCm + FVector(0, 0, 10.f));
	}
}

bool AFarwingPrey::GetNearestFlock(const FVector& FromCm, FVector& OutCm, bool& bOutFleeing) const
{
	float Best = 60000.f;   // Falkenaugen: Schwärme bis 600 m erkennen
	bool bFound = false;
	for (const FFarwingFlock& F : FlockState)
	{
		if (!F.bActive) continue;
		const float D = FVector::Dist(F.CenterCm, FromCm);
		if (D < Best) { Best = D; OutCm = F.CenterCm; bOutFleeing = F.Panic > 0.5f; bFound = true; }
	}
	return bFound;
}
