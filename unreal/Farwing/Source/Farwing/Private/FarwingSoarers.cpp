#include "FarwingSoarers.h"
#include "Farwing.h"
#include "FarwingBirdModel.h"
#include "FarwingBirdPawn.h"

#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "ProceduralMeshComponent.h"

AFarwingSoarers::AFarwingSoarers()
{
	PrimaryActorTick.bCanEverTick = true;
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
}

void AFarwingSoarers::BeginPlay()
{
	Super::BeginPlay();
	using namespace FarwingBirdModel;

	const FPalette Pal = FPalette::Buzzard();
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

	for (int32 i = 0; i < Count; ++i)
	{
		FFarwingSoarer S;
		S.Root = NewObject<USceneComponent>(this);
		S.Root->SetupAttachment(GetRootComponent());
		S.Root->RegisterComponent();
		S.Root->SetRelativeScale3D(FVector(Scale));
		S.Root->SetVisibility(false, true);

		UProceduralMeshComponent* Body = MakeProc(S.Root);
		BuildBody(Body, Pal); Paint(Body, BodySlots, UE_ARRAY_COUNT(BodySlots));
		UProceduralMeshComponent* Tail = MakeProc(S.Root);
		Tail->SetRelativeLocation(FVector(-19, 0, 0.8));
		Tail->SetRelativeScale3D(FVector(1.f, 1.3f, 1.f));   // beim Kreisen gefächert
		BuildTail(Tail, Pal); Paint(Tail, TailSlots, UE_ARRAY_COUNT(TailSlots));

		S.ShoulderL = NewObject<USceneComponent>(this);
		S.ShoulderL->SetupAttachment(S.Root); S.ShoulderL->RegisterComponent();
		S.ShoulderL->SetRelativeLocation(FVector(3, -3, 3));
		S.ShoulderR = NewObject<USceneComponent>(this);
		S.ShoulderR->SetupAttachment(S.Root); S.ShoulderR->RegisterComponent();
		S.ShoulderR->SetRelativeLocation(FVector(3, 3, 3));
		UProceduralMeshComponent* WL = MakeProc(S.ShoulderL);
		BuildWing(WL, -1.f, Pal); Paint(WL, WingSlots, UE_ARRAY_COUNT(WingSlots));
		UProceduralMeshComponent* WR = MakeProc(S.ShoulderR);
		BuildWing(WR, 1.f, Pal); Paint(WR, WingSlots, UE_ARRAY_COUNT(WingSlots));

		S.Retarget = FMath::FRandRange(0.f, 2.f);   // nicht alle im selben Bild suchen
		Birds.Add(S);
	}
}

float AFarwingSoarers::GroundZ(const FVector& AtCm) const
{
	FHitResult Hit;
	FCollisionQueryParams Q(SCENE_QUERY_STAT(FarwingSoarerGround), false, this);
	if (GetWorld()->LineTraceSingleByChannel(Hit, AtCm + FVector(0, 0, 200000), AtCm - FVector(0, 0, 1000000), ECC_Visibility, Q))
	{
		return Hit.ImpactPoint.Z;
	}
	return 0.f;
}

bool AFarwingSoarers::PickThermal(FFarwingSoarer& S, const AFarwingBirdPawn* Player)
{
	// zufälliger Punkt im Umkreis, dort nach dem nächsten kräftigen Bart fragen
	const FVector P = Player->GetActorLocation();
	const float A = FMath::FRandRange(0.f, UE_TWO_PI);
	const float R = FMath::FRandRange(300.f, SearchRadiusM) * 100.f;
	const FVector Probe = P + FVector(FMath::Cos(A) * R, FMath::Sin(A) * R, 0.f);
	const FFarwingThermalSample T = Player->Thermals.Sample(Probe, 200.f, Player->GetSimTime(), Player->GetWindVectorMS());
	if (!T.bHasNearest) return false;

	// nicht zwei Vögel genau in denselben Bart, höchstens zwei
	int32 Same = 0;
	for (const FFarwingSoarer& O : Birds)
	{
		if (&O != &S && O.bActive && FVector::Dist2D(O.CenterCm, T.NearestCm) < 5000.f) ++Same;
	}
	if (Same >= 2) return false;

	const float Ground = GroundZ(T.NearestCm);
	S.CenterCm = T.NearestCm;
	S.RadiusCm = FMath::FRandRange(3000.f, 5500.f);
	S.Dir = FMath::RandBool() ? 1.f : -1.f;
	S.Angle = FMath::FRandRange(0.f, UE_TWO_PI);
	S.ZCm = Ground + FMath::FRandRange(80.f, 350.f) * 100.f;
	S.TopCm = Ground + FMath::FRandRange(600.f, 1000.f) * 100.f;
	S.LiftMS = T.NearestStrengthMS;
	S.bActive = true;
	S.Root->SetVisibility(true, true);
	return true;
}

void AFarwingSoarers::Tick(float Dt)
{
	Super::Tick(Dt);
	const AFarwingBirdPawn* Player = Cast<AFarwingBirdPawn>(UGameplayStatics::GetPlayerPawn(this, 0));
	if (!Player) return;
	const FVector P = Player->GetActorLocation();
	constexpr float SpeedMS = 11.f;

	for (FFarwingSoarer& S : Birds)
	{
		S.Retarget -= Dt;
		if (S.Retarget <= 0.f)
		{
			S.Retarget = 1.f;
			bool bNeedNew = !S.bActive || FVector::Dist2D(S.CenterCm, P) > SearchRadiusM * 140.f || S.ZCm > S.TopCm;
			if (S.bActive && !bNeedNew)
			{
				// dem treibenden Bart folgen; ist er vergangen, weitersuchen
				const FFarwingThermalSample T = Player->Thermals.Sample(S.CenterCm, 300.f, Player->GetSimTime(), Player->GetWindVectorMS());
				if (T.bHasNearest && FVector::Dist2D(T.NearestCm, S.CenterCm) < 15000.f)
				{
					S.CenterCm = FMath::Lerp(S.CenterCm, T.NearestCm, 0.3f);
					S.LiftMS = T.NearestStrengthMS;
				}
				else bNeedNew = true;
			}
			if (bNeedNew && !PickThermal(S, Player) && S.bActive && FVector::Dist2D(S.CenterCm, P) > SearchRadiusM * 140.f)
			{
				S.bActive = false;
				S.Root->SetVisibility(false, true);
			}
		}
		if (!S.bActive) continue;

		// Kreisen: Winkelgeschwindigkeit aus Tempo und Radius, Querneigung aus der Kurvenphysik
		S.Angle += S.Dir * SpeedMS * 100.f / S.RadiusCm * Dt;
		S.ZCm += (S.LiftMS * 0.6f - 0.8f) * 100.f * Dt;
		const FVector Pos = S.CenterCm + FVector(FMath::Cos(S.Angle), FMath::Sin(S.Angle), 0.f) * S.RadiusCm;
		const float Yaw = FMath::RadiansToDegrees(S.Angle) + S.Dir * 90.f;
		const float Bank = FMath::RadiansToDegrees(FMath::Atan(SpeedMS * SpeedMS / (9.81f * S.RadiusCm / 100.f))) * S.Dir;
		S.Root->SetWorldLocationAndRotation(FVector(Pos.X, Pos.Y, S.ZCm), FRotator(-2.f, Yaw, Bank));

		// meist segeln, ab und zu ein paar Schläge
		S.FlapTimer -= Dt;
		if (S.FlapTimer < -FMath::FRandRange(6.f, 14.f)) S.FlapTimer = 1.2f;
		const float Flap = S.FlapTimer > 0.f ? 1.f : 0.f;
		S.FlapPhase += Dt * UE_TWO_PI * 3.f * Flap;
		const float Up = 6.f + FMath::Sin(S.FlapPhase) * 30.f * Flap;
		S.ShoulderR->SetRelativeRotation(FRotator(0.f, 0.f, -Up));
		S.ShoulderL->SetRelativeRotation(FRotator(0.f, 0.f, Up));
	}
}

int32 AFarwingSoarers::NumActive(const FVector& FromCm, float& OutNearestM) const
{
	int32 N = 0;
	OutNearestM = -1.f;
	for (const FFarwingSoarer& S : Birds)
	{
		if (!S.bActive) continue;
		++N;
		const float D = FVector::Dist(S.Root->GetComponentLocation(), FromCm) / 100.f;
		if (OutNearestM < 0.f || D < OutNearestM) OutNearestM = D;
	}
	return N;
}
