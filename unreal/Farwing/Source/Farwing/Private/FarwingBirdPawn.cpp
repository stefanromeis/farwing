#include "FarwingBirdPawn.h"
#include "FarwingFlightAudio.h"
#include "FarwingEnvironment.h"
#include "Farwing.h"
#include "FarwingTrackerReceiver.h"
#include "FarwingBirdModel.h"
#include "FarwingWater.h"
#include "FarwingSettings.h"
#include "EngineUtils.h"
#include "ProceduralMeshComponent.h"
#include "Animation/MorphTarget.h"
#include "Components/PoseableMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Misc/App.h"
#include "Kismet/GameplayStatics.h"
#include "UnrealClient.h"

#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/SpringArmComponent.h"
#include "InputCoreTypes.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	constexpr float G = 9.81f;
	constexpr float M2CM = 100.f;

	float Approach(float Current, float Target, float Rate, float Dt)
	{
		return Current + (Target - Current) * FMath::Min(1.f, Dt * Rate);
	}
}

AFarwingBirdPawn::AFarwingBirdPawn()
{
	PrimaryActorTick.bCanEverTick = true;
	AutoPossessPlayer = EAutoReceiveInput::Player0;

	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);

	// Körper als statisches Mesh nur für eigene Vogelmodelle (UFarwingBirdDefinition::Mesh)
	BodyMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Body"));
	BodyMesh->SetupAttachment(Root);
	BodyMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	BodyMesh->SetVisibility(false);

	// Prozeduraler Wanderfalke (FarwingBirdModel), bis ein echtes Modell kommt
	auto MakeProc = [this](const TCHAR* Name, USceneComponent* Parent)
	{
		UProceduralMeshComponent* C = CreateDefaultSubobject<UProceduralMeshComponent>(Name);
		C->SetupAttachment(Parent);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->SetCastShadow(true);
		C->bUseAsyncCooking = true;
		return C;
	};
	BodyProc = MakeProc(TEXT("BodyProc"), Root);
	TailProc = MakeProc(TEXT("TailProc"), Root);
	TailProc->SetRelativeLocation(FVector(-19, 0, 0.8));

	ShoulderL = CreateDefaultSubobject<USceneComponent>(TEXT("ShoulderL"));
	ShoulderL->SetupAttachment(Root);
	ShoulderL->SetRelativeLocation(FVector(3, -3, 3));
	ShoulderR = CreateDefaultSubobject<USceneComponent>(TEXT("ShoulderR"));
	ShoulderR->SetupAttachment(Root);
	ShoulderR->SetRelativeLocation(FVector(3, 3, 3));
	WingL = MakeProc(TEXT("WingL"), ShoulderL);
	WingR = MakeProc(TEXT("WingR"), ShoulderR);

	// Beine: nur am Boden sichtbar, Hüftgelenk dreht beim Laufen
	HipL = CreateDefaultSubobject<USceneComponent>(TEXT("HipL"));
	HipL->SetupAttachment(Root);
	HipL->SetRelativeLocation(FVector(HipX, -2.6, HipZ));
	HipR = CreateDefaultSubobject<USceneComponent>(TEXT("HipR"));
	HipR->SetupAttachment(Root);
	HipR->SetRelativeLocation(FVector(HipX, 2.6, HipZ));
	LegL = MakeProc(TEXT("LegL"), HipL);
	LegR = MakeProc(TEXT("LegR"), HipR);
	LegL->SetVisibility(false);
	LegR->SetVisibility(false);

	// Strömungslinien hinter den Flügelspitzen, Punkte in Weltkoordinaten
	for (int32 i = 0; i < 2; ++i)
	{
		UProceduralMeshComponent* T = MakeProc(i == 0 ? TEXT("TrailL") : TEXT("TrailR"), Root);
		T->SetCastShadow(false);
		T->SetUsingAbsoluteLocation(true);
		T->SetUsingAbsoluteRotation(true);
		T->SetUsingAbsoluteScale(true);
		Trails[i] = T;
	}

	FalconMesh = CreateDefaultSubobject<UPoseableMeshComponent>(TEXT("FalconMesh"));
	FalconMesh->SetupAttachment(Root);
	FalconMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	FalconMesh->SetCastShadow(true);

	CameraBoom = CreateDefaultSubobject<USpringArmComponent>(TEXT("CameraBoom"));
	CameraBoom->SetupAttachment(Root);
	CameraBoom->TargetArmLength = 450.f;
	CameraBoom->SocketOffset = FVector(0, 0, 60);
	CameraBoom->bDoCollisionTest = true;
	CameraBoom->ProbeSize = 6.f;
	CameraBoom->bUsePawnControlRotation = false;
	CameraBoom->bInheritPitch = true;
	CameraBoom->bInheritYaw = true;
	CameraBoom->bInheritRoll = false;
	CameraBoom->bEnableCameraLag = true;
	CameraBoom->CameraLagSpeed = 6.f;
	CameraBoom->bEnableCameraRotationLag = true;
	CameraBoom->CameraRotationLagSpeed = 4.f;

	Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
	Camera->SetupAttachment(CameraBoom, USpringArmComponent::SocketName);
	Camera->SetFieldOfView(70.f);

	Tracker = CreateDefaultSubobject<UFarwingTrackerReceiver>(TEXT("Tracker"));

	Audio = CreateDefaultSubobject<UFarwingFlightAudio>(TEXT("FlightAudio"));
	Audio->SetupAttachment(Root);
}

const FFarwingFlightParams& AFarwingBirdPawn::Params() const
{
	return Bird ? Bird->Flight : DefaultFlight;
}

void AFarwingBirdPawn::BeginPlay()
{
	Super::BeginPlay();

	if (Bird && Bird->Mesh)
	{
		BodyMesh->SetStaticMesh(Bird->Mesh);
		BodyMesh->SetVisibility(true);
		for (UProceduralMeshComponent* C : { BodyProc.Get(), TailProc.Get(), WingL.Get(), WingR.Get() }) C->SetVisibility(false);
	}
	else
	{
		BuildProceduralBird();
		if (SetupFalconMesh())
		{
			// prozedurale Teile unsichtbar, aber weiter bewegt (Flügelspitzen für die Randwirbel)
			for (UProceduralMeshComponent* C : { BodyProc.Get(), TailProc.Get(), WingL.Get(), WingR.Get(), LegL.Get(), LegR.Get() })
			{
				C->SetVisibility(false);
			}
		}
	}

	StartCm = GetActorLocation();
	FaceSun();
	ResetFlight();
}

float AFarwingBirdPawn::StandHeightCm() const
{
	// Ursprung über dem Boden, so dass die Füße bei der aktuellen Körperneigung aufsetzen
	const float A = Pitch * 0.9f;
	const float HipWorldZ = HipX * FMath::Sin(A) + HipZ * FMath::Cos(A);
	return -HipWorldZ + FarwingBirdModel::LegLength + 0.6f;
}

void AFarwingBirdPawn::FaceSun()
{
	// Start mit Blick in die Sonne (Gierwinkel = Kompassrichtung)
	float H = GetDefault<AFarwingEnvironment>()->GetTimeOfDayH();
	if (TActorIterator<AFarwingEnvironment> It(GetWorld()); It) H = It->GetTimeOfDayH();
	SetActorRotation(FRotator(0.f, AFarwingEnvironment::SunAzimuthAt(FMath::Fmod(H + 24.f, 24.f)), 0.f));
}

namespace
{
	// Knochen des Blender-Falken in Eltern-vor-Kind-Reihenfolge
	const TCHAR* const FalconBones[][2] = {
		{ TEXT("pelvis"), nullptr }, { TEXT("chest"), TEXT("pelvis") }, { TEXT("neck"), TEXT("chest") }, { TEXT("head"), TEXT("neck") },
		{ TEXT("tail"), TEXT("pelvis") }, { TEXT("tail_L"), TEXT("tail") }, { TEXT("tail_R"), TEXT("tail") },
		{ TEXT("upperarm_L"), TEXT("chest") }, { TEXT("forearm_L"), TEXT("upperarm_L") }, { TEXT("hand_L"), TEXT("forearm_L") },
		{ TEXT("upperarm_R"), TEXT("chest") }, { TEXT("forearm_R"), TEXT("upperarm_R") }, { TEXT("hand_R"), TEXT("forearm_R") },
		{ TEXT("thigh_L"), TEXT("pelvis") }, { TEXT("foot_L"), TEXT("thigh_L") },
		{ TEXT("thigh_R"), TEXT("pelvis") }, { TEXT("foot_R"), TEXT("thigh_R") },
	};
}

bool AFarwingBirdPawn::SetupFalconMesh()
{
	USkeletalMesh* Mesh = LoadObject<USkeletalMesh>(nullptr, TEXT("/Game/Farwing/Falcon/SK_Falcon.SK_Falcon"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	if (!Mesh)
	{
		UE_LOG(LogFarwing, Log, TEXT("SK_Falcon nicht gefunden – prozeduraler Falke (Scripts/import_falcon.py importiert das Blender-Modell)"));
		return false;
	}
	if (!Mesh->GetSkeleton())
	{
		UE_LOG(LogFarwing, Warning, TEXT("SK_Falcon ohne Skelett – Scripts/import_falcon.py erneut ausführen; prozeduraler Falke"));
		return false;
	}
	// Ruhelage im Komponentenraum aus dem Referenzskelett
	const FReferenceSkeleton& RS = Mesh->GetRefSkeleton();
	TArray<FTransform> CS;
	CS.SetNum(RS.GetNum());
	for (int32 i = 0; i < RS.GetNum(); ++i)
	{
		const int32 P = RS.GetParentIndex(i);
		CS[i] = P == INDEX_NONE ? RS.GetRefBonePose()[i] : RS.GetRefBonePose()[i] * CS[P];
	}
	auto Pos = [&](const TCHAR* Name)
	{
		const int32 I = RS.FindBoneIndex(FName(Name));
		return I == INDEX_NONE ? FVector::ZeroVector : CS[I].GetLocation();
	};
	for (const auto& B : FalconBones)
	{
		const int32 I = RS.FindBoneIndex(FName(B[0]));
		if (I == INDEX_NONE)
		{
			UE_LOG(LogFarwing, Warning, TEXT("SK_Falcon: Knochen %s fehlt – prozeduraler Falke"), B[0]);
			return false;
		}
		FalconRefCS.Add(FName(B[0]), CS[I].GetRotation());
	}

	// Ausrichtung aus dem Skelett selbst ableiten (Kopf vorn, rechter Flügel rechts), unabhängig von FBX-Achsen
	FVector Fwd = Pos(TEXT("head")) - Pos(TEXT("pelvis"));
	FVector Right = Pos(TEXT("upperarm_R")) - Pos(TEXT("upperarm_L"));
	const float BodyLen = Fwd.Size();
	if (BodyLen < UE_KINDA_SMALL_NUMBER || Right.IsNearlyZero())
	{
		return false;
	}
	Fwd /= BodyLen;
	Right = (Right - Fwd * FVector::DotProduct(Right, Fwd)).GetSafeNormal();
	const FVector Up = FVector::CrossProduct(Fwd, Right);
	if (FVector::DotProduct(Pos(TEXT("foot_L")) - Pos(TEXT("pelvis")), Up) > 0.f)
	{
		UE_LOG(LogFarwing, Warning, TEXT("SK_Falcon scheint gespiegelt importiert (Füße oben) – FBX-Export prüfen"));
	}
	FalconFix = FQuat(FMatrix(Fwd, Right, Up, FVector::ZeroVector)).Inverse();
	const float Scale = 19.f / BodyLen;          // Becken → Kopf ist im Blender-Modell 19 cm
	FalconMesh->SetSkinnedAssetAndUpdate(Mesh);
	FalconMesh->SetRelativeRotation(FalconFix);
	FalconMesh->SetRelativeScale3D(FVector(Scale));
	FalconMesh->SetRelativeLocation(FVector(-5.f, 0.f, 0.f) - FalconFix.RotateVector(Pos(TEXT("pelvis"))) * Scale);

	// Faltform (Flügel am Boden angelegt) als Morph Target; die Posen-Komponente rechnet Morphs nicht selbst
	FoldMorph = Mesh->FindMorphTargetAndIndex(TEXT("Fold"), FoldMorphIdx);
	FalconMesh->MorphTargetWeights.SetNumZeroed(Mesh->GetMorphTargets().Num());
	if (!FoldMorph)
	{
		UE_LOG(LogFarwing, Warning, TEXT("SK_Falcon: Morph Target Fold fehlt"));
	}
	bFalconMesh = true;
	UE_LOG(LogFarwing, Log, TEXT("Blender-Falke geladen (Maßstab %.2f)"), Scale);
	return true;
}

void AFarwingBirdPawn::UpdateFalconPose(float Dt, float VisPitchDeg, float Swing, float Spread)
{
	// Alle Drehungen erst im Vogelraum (X vorn, Y rechts, Z oben; FRotator: Nicken, Gieren, Rollen),
	// dann in den Komponentenraum des Meshes umgerechnet und entlang der Knochenkette aufmultipliziert.
	const float GB = GroundBlend;
	LandBlend = Approach(LandBlend, bGrounded ? 1.f : FMath::Clamp(1.f - AGL / 4.f, 0.f, 1.f), 4.f, Dt);
	const float S = FMath::Sin(FlapPhase) * FlapAmt;
	const float SLag = FMath::Sin(FlapPhase - 0.7f) * FlapAmt;    // Hand schwingt nach
	const float UpDeg = FMath::RadiansToDegrees(0.12f - Tuck * 0.12f + S * 0.85f) + Flare * 12.f;
	const float FlareFwd = -Flare * 22.f;              // Flügel beim Abfangen nach vorn
	const float RollDeg = FMath::RadiansToDegrees(Roll);
	auto Rot = [](float P, float Y, float R) { return FRotator(P, Y, R).Quaternion(); };
	auto Fly = [GB](const FQuat& Q) { return FQuat::Slerp(Q, FQuat::Identity, GB); };   // am Boden: Ruhelage + Faltform

	TMap<FName, FQuat> Own;
	for (int32 i = 0; i < 2; ++i)
	{
		const float s = i == 0 ? 1.f : -1.f;             // +1 rechts (+Y): Gieren + = nach hinten, Rollen − = hoch
		const TCHAR* Sfx = i == 0 ? TEXT("_R") : TEXT("_L");
		// beim Fressen „manteln“: Flügel leicht geöffnet und gesenkt über die Beute
		Own.Add(FName(FString(TEXT("upperarm")) + Sfx), Fly(Rot(0.f, s * (Tuck * 28.f + FlareFwd), -s * UpDeg)) * Rot(0.f, -s * 10.f * EatBlend, s * 14.f * EatBlend));
		Own.Add(FName(FString(TEXT("forearm")) + Sfx), Fly(Rot(0.f, s * Tuck * 16.f, -s * FMath::RadiansToDegrees(S * 0.18f))));
		Own.Add(FName(FString(TEXT("hand")) + Sfx), Fly(Rot(0.f, s * Tuck * 26.f, -s * FMath::RadiansToDegrees(SLag * 0.35f))));
		// Beine: im Flug nach hinten unter den Schwanz gelegt, zur Landung nach vorn, am Boden senkrecht
		const float Leg = FMath::Max(GB, LandBlend * 0.85f);
		const float Stand = -VisPitchDeg + (i == 0 ? -Swing : Swing);
		Own.Add(FName(FString(TEXT("thigh")) + Sfx), Rot(FMath::Lerp(-75.f, Stand, Leg), 0.f, 0.f));
	}
	// Schwanz: fächert langsam auf, am Boden leicht angehoben
	Own.Add(TEXT("tail"), Rot(FMath::Lerp(FMath::RadiansToDegrees(Pitch) * -0.3f + Flare * 20.f, -14.f, GB), 0.f, 0.f));
	const float SpreadDeg = (Spread - 0.85f) * 45.f;
	Own.Add(TEXT("tail_L"), Rot(0.f, SpreadDeg + 10.f * EatBlend, 0.f));
	Own.Add(TEXT("tail_R"), Rot(0.f, -SpreadDeg - 10.f * EatBlend, 0.f));
	// Kopf bleibt waagerecht (gegen Rollen und Nicken) und schaut in Blickrichtung
	// --- am Boden: Ruhe (umschauen, atmen, schütteln) und Fressen ---
	PoseTime += Dt;
	const bool bWalking = FMath::Abs(WalkSpeed) > 5.f || LandingT > 0.f || TakeoffHops >= 0;
	RestBlend = Approach(RestBlend, bGrounded && !bWalking ? 1.f : 0.f, 3.f, Dt);
	EatBlend = Approach(EatBlend, bEating ? 1.f : 0.f, 3.f, Dt);
	const float Idle = RestBlend * (1.f - EatBlend);
	// Greifvögel bewegen den Kopf ruckartig: halten, schnell umblicken, halten
	LookT -= Dt;
	if (LookT <= 0.f)
	{
		LookT = FMath::FRandRange(0.7f, 3.2f);
		LookYawT = FMath::RandBool() ? FMath::FRandRange(-75.f, 75.f) : FMath::FRandRange(-20.f, 20.f);
		LookPitchT = FMath::FRandRange(-18.f, 14.f);   // auch mal zum Himmel
	}
	LookYaw = Approach(LookYaw, LookYawT, 14.f, Dt);
	LookPitch = Approach(LookPitch, LookPitchT, 14.f, Dt);
	// Schütteln: alle 12–30 s das Gefieder aufplustern und schütteln (0,8 s)
	RouseT -= Dt * Idle;
	if (RouseT <= 0.f) { RouseT = FMath::FRandRange(12.f, 30.f); RouseAge = 0.f; }
	RouseAge += Dt;
	const float RouseEnv = RouseAge < 0.8f ? FMath::Sin(UE_PI * RouseAge / 0.8f) : 0.f;
	const float Shake = FMath::Sin(RouseAge * 34.f) * RouseEnv;
	// Fressen: Kopf runter, zupfen, ruckartig hochreißen, schlucken
	const float EatCycle = FMath::Fmod(PoseTime, 1.6f) / 1.6f;
	const float EatTarget = EatCycle < 0.5f ? -55.f + FMath::Sin(EatCycle * 40.f) * 5.f : EatCycle < 0.62f ? -12.f : -40.f;
	EatHead = Approach(EatHead, EatTarget, EatCycle < 0.62f && EatCycle >= 0.5f ? 22.f : 9.f, Dt);
	const float EatYaw = EatCycle >= 0.5f && EatCycle < 0.7f ? 18.f * FMath::Sin((EatCycle - 0.5f) * 5.f * UE_TWO_PI) : 0.f;
	const float Breath = FMath::Sin(PoseTime * 2.8f) * 1.2f * RestBlend;

	const FQuat Neck = Rot(-VisPitchDeg * 0.25f + EatHead * 0.4f * EatBlend, LookSmoothed * 25.f + LookYaw * 0.35f * Idle, -RollDeg * 0.35f + Shake * 10.f * Idle);
	const FQuat Head = Rot(-VisPitchDeg * 0.25f + LookPitch * Idle + EatHead * 0.6f * EatBlend, LookSmoothed * 25.f + LookYaw * 0.65f * Idle + EatYaw * EatBlend,
		-RollDeg * 0.35f - Shake * 14.f * Idle);
	Own.Add(TEXT("neck"), Neck);
	Own.Add(TEXT("head"), Head);
	Own.Add(TEXT("chest"), Rot(Breath, 0.f, Shake * 6.f * Idle));
	*Own.Find(TEXT("tail")) = Own.FindRef(TEXT("tail")) * Rot(0.f, Shake * 14.f * Idle + FMath::Sin(PoseTime * 0.7f) * 3.f * Idle, 0.f);

	TMap<FName, FQuat> Total;
	const FQuat FixInv = FalconFix.Inverse();
	for (const auto& B : FalconBones)
	{
		const FName Name(B[0]);
		const FQuat* Df = Own.Find(Name);
		const FQuat Dc = Df ? FixInv * *Df * FalconFix : FQuat::Identity;
		const FQuat Parent = B[1] ? Total.FindRef(FName(B[1])) : FQuat::Identity;
		const FQuat T = Parent * Dc;
		Total.Add(Name, T);
		FalconMesh->SetBoneRotationByName(Name, (T * FalconRefCS.FindRef(Name)).Rotator(), EBoneSpaces::ComponentSpace);
	}

	if (FoldMorph && FalconMesh->MorphTargetWeights.IsValidIndex(FoldMorphIdx))
	{
		FalconMesh->MorphTargetWeights[FoldMorphIdx] = GB * (1.f - 0.45f * EatBlend - 0.25f * RouseEnv * Idle);   // beim Manteln/Schütteln etwas geöffnet
		if (GB > 0.001f) FalconMesh->ActiveMorphTargets.Add(FoldMorph, FoldMorphIdx);
		else FalconMesh->ActiveMorphTargets.Remove(FoldMorph);
		FalconMesh->MarkRenderDynamicDataDirty();
	}
}

void AFarwingBirdPawn::BuildProceduralBird()
{
	using namespace FarwingBirdModel;
	const FPalette Pal = FPalette::Falcon();
	BuildBody(BodyProc, Pal);
	BuildTail(TailProc, Pal);
	BuildWing(WingR, 1.f, Pal);
	BuildWing(WingL, -1.f, Pal);
	BuildLeg(LegL, Pal);
	BuildLeg(LegR, Pal);

	BirdMats.Reset();
	if (UMaterialInterface* VertexMat = LoadVertexMaterial())
	{
		// Gefiederzeichnung aus den Vertexfarben
		for (UProceduralMeshComponent* C : { BodyProc.Get(), TailProc.Get(), WingL.Get(), WingR.Get(), LegL.Get(), LegR.Get() })
		{
			for (int32 i = 0; i < C->GetNumSections(); ++i) C->SetMaterial(i, VertexMat);
		}
	}
	else if (UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial")))
	{
		// ohne build_desert.py: eine Grundfarbe je Mesh-Section
		for (int32 i = 0; i < SlotCount; ++i)
		{
			UMaterialInstanceDynamic* M = UMaterialInstanceDynamic::Create(Base, this);
			M->SetVectorParameterValue(TEXT("Color"), Pal.Slot(static_cast<ESlot>(i)));
			BirdMats.Add(M);
		}
		auto Apply = [this](UProceduralMeshComponent* Mesh, const ESlot* Slots, int32 Num)
		{
			for (int32 i = 0; i < Num; ++i) Mesh->SetMaterial(i, BirdMats[Slots[i]]);
		};
		Apply(BodyProc, BodySlots, UE_ARRAY_COUNT(BodySlots));
		Apply(TailProc, TailSlots, UE_ARRAY_COUNT(TailSlots));
		Apply(WingL, WingSlots, UE_ARRAY_COUNT(WingSlots));
		Apply(WingR, WingSlots, UE_ARRAY_COUNT(WingSlots));
		LegL->SetMaterial(0, BirdMats[Beak]);
		LegR->SetMaterial(0, BirdMats[Beak]);
	}
	TrailMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Farwing/Birds/M_WingTrail.M_WingTrail"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	for (UProceduralMeshComponent* T : Trails) if (T && TrailMat) T->SetMaterial(0, TrailMat);
}

float AFarwingBirdPawn::GetHeadingDeg() const
{
	return FMath::Fmod(FMath::RadiansToDegrees(Yaw) + 3600.f, 360.f);
}

bool AFarwingBirdPawn::IsTrackerConnected() const
{
	return Tracker && Tracker->IsConnected();
}

void AFarwingBirdPawn::ResetFlight()
{
	float GroundCm = 0.f;
	const bool bHit = TraceGround(StartCm, GroundCm);
	FallbackGroundZ = bHit ? GroundCm : StartCm.Z;
	PosCm = FVector(StartCm.X, StartCm.Y, FallbackGroundZ + StartHeightM * M2CM);
	Yaw = FMath::DegreesToRadians(GetActorRotation().Yaw);
	Pitch = -0.05f; Roll = 0.f;
	Speed = StartSpeedMS; Tuck = 0.f; FlapAmt = 0.f; FlapPhase = 0.f;
	Climb = 0.f; AGL = StartHeightM; Updraft = 0.f;
	bGrounded = false; WalkSpeed = 0.f; GroundBlend = 0.f;
	TakeoffHops = -1; HopZ = HopVz = Crouch = CrouchT = HopSpeed = 0.f; LiftOffAssist = 0.f;
	Flare = 0.f; LandingT = 0.f; RollSpeed = 0.f;
	SetActorLocationAndRotation(PosCm, FRotator(FMath::RadiansToDegrees(Pitch), FMath::RadiansToDegrees(Yaw), 0.f));
}

void AFarwingBirdPawn::PlaceBird(FVector WorldCm, float YawDeg, float HeightM, float SpeedMS)
{
	const float KeepHeight = StartHeightM;
	StartCm = WorldCm;
	StartHeightM = HeightM;
	SetActorRotation(FRotator(0.f, YawDeg, 0.f));
	ResetFlight();
	StartHeightM = KeepHeight;
	Speed = SpeedMS;
	TrailParticles[0].Reset(); TrailParticles[1].Reset(); LastTip[0] = LastTip[1] = FVector::ZeroVector;
}

bool AFarwingBirdPawn::TraceGround(const FVector& AtCm, float& OutGroundZCm) const
{
	const UWorld* World = GetWorld();
	if (!World) return false;
	FCollisionQueryParams Q(SCENE_QUERY_STAT(FarwingGround), false, this);
	FHitResult Hit;
	const FVector From(AtCm.X, AtCm.Y, AtCm.Z + 100000.f);   // 1 km darüber
	const FVector To(AtCm.X, AtCm.Y, AtCm.Z - 1000000.f);    // 10 km darunter
	if (World->LineTraceSingleByChannel(Hit, From, To, ECC_Visibility, Q))
	{
		OutGroundZCm = Hit.ImpactPoint.Z;
		return true;
	}
	return false;
}

float AFarwingBirdPawn::GroundZ(const FVector& AtCm) const
{
	float Z = 0.f;
	if (!TraceGround(AtCm, Z)) Z = FallbackGroundZ;   // ohne Boden: unsichtbarer Boden auf Starthöhe
	if (!Water)
	{
		if (TActorIterator<AFarwingWater> It(GetWorld()); It) Water = *It;
	}
	float WaterZ = 0.f;
	if (Water && Water->GetWaterZ(AtCm, WaterZ) && WaterZ > Z) Z = WaterZ;   // über Seen zählt die Wasserfläche
	return Z;
}

FFarwingFlightInput AFarwingBirdPawn::GatherInput(float Dt)
{
	FFarwingFlightInput In;
	APlayerController* PC = Cast<APlayerController>(GetController());
	auto Down = [PC](const FKey& K) { return PC && PC->IsInputKeyDown(K); };
	auto Axis = [PC](const FKey& K) { return PC ? PC->GetInputAnalogKeyState(K) : 0.f; };

	if (PC)
	{
		if (PC->WasInputKeyJustPressed(EKeys::R)) { FaceSun(); ResetFlight(); }
		if (PC->WasInputKeyJustPressed(EKeys::H)) { bShowHelp = !bShowHelp; HelpTimer = -1.f; }
		if (PC->WasInputKeyJustPressed(EKeys::F) && Audio) Audio->Cry();
		if (PC->WasInputKeyJustPressed(EKeys::P))
		{
			bPhoto = !bPhoto;
			PhotoHintT = bPhoto ? 4.f : 0.f;
			PhotoYaw = 160.f; PhotoPitch = -10.f; PhotoArm = 260.f;
			UGameplayStatics::SetGlobalTimeDilation(this, bPhoto ? 0.0001f : 1.f);
		}
		if (bPhoto) return In;   // im Fotomodus steuern die Tasten die Kamera
		if (PC->WasInputKeyJustPressed(EKeys::Tab))
		{
			ControlMode = ControlMode == EFarwingControlMode::Tracker ? EFarwingControlMode::Keyboard : EFarwingControlMode::Tracker;
		}
	}

	// Tastatur, weich angefahren wie im Prototyp
	const float Kp = (Down(EKeys::W) || Down(EKeys::Up) ? 1.f : 0.f) - (Down(EKeys::S) || Down(EKeys::Down) ? 1.f : 0.f);
	const float Kr = (Down(EKeys::D) || Down(EKeys::Right) ? 1.f : 0.f) - (Down(EKeys::A) || Down(EKeys::Left) ? 1.f : 0.f);
	const float Kl = (Down(EKeys::E) ? 1.f : 0.f) - (Down(EKeys::Q) ? 1.f : 0.f);
	const FFarwingSettings& Set = FFarwingSettings::Get();
	KbPitch = Approach(KbPitch, Kp, Kp != 0.f ? 3.f : 5.f, Dt);
	KbRoll = Approach(KbRoll, Kr, Kr != 0.f ? 3.f : 5.f, Dt);
	KbLook = Approach(KbLook, Kl, 3.f, Dt);

	// Tracker
	if (ControlMode == EFarwingControlMode::Tracker && Tracker && Tracker->IsConnected())
	{
		const FFarwingTrackerInput& T = Tracker->GetInput();
		In.Pitch = T.Pitch; In.Roll = T.Turn; In.Look = T.Look; In.Flap = T.Flap; In.Tuck = T.Tuck;
		// Startgeste ohne Mund: am Boden den Kopf 1 s in den Nacken legen
		GestureT = bGrounded && TakeoffHops < 0 && T.Pitch < -0.55f ? GestureT + Dt : 0.f;
		if (GestureT > 1.f) In.Flap = 1.f;
	}
	else GestureT = 0.f;

	// Gamepad und Tastatur kommen immer dazu; Empfindlichkeit und Umkehr aus den Einstellungen
	const float PitchSign = Set.bInvertPitch ? -1.f : 1.f;
	In.Pitch = FMath::Clamp((In.Pitch + KbPitch + Axis(EKeys::Gamepad_LeftY)) * PitchSign * Set.SteerSensitivity, -1.f, 1.f);
	In.Roll = FMath::Clamp((In.Roll + KbRoll + Axis(EKeys::Gamepad_LeftX)) * Set.SteerSensitivity, -1.f, 1.f);
	In.Look = FMath::Clamp(In.Look + KbLook + Axis(EKeys::Gamepad_RightX), -1.f, 1.f);
	In.Flap = FMath::Max3(In.Flap, Down(EKeys::SpaceBar) ? 1.f : 0.f, Axis(EKeys::Gamepad_RightTriggerAxis));
	In.Tuck = FMath::Max3(In.Tuck, Down(EKeys::LeftShift) || Down(EKeys::RightShift) ? 1.f : 0.f, Axis(EKeys::Gamepad_LeftTriggerAxis));
	if (In.Pitch < -0.8f) In.Tuck = FMath::Max(In.Tuck, (-In.Pitch - 0.8f) * 5.f);
	In.Tuck = FMath::Clamp(In.Tuck, 0.f, 1.f);
	In.Flap = FMath::Clamp(In.Flap, 0.f, 1.f);
	return In;
}

void AFarwingBirdPawn::StepFlight(float Dt, const FFarwingFlightInput& In)
{
	const FFarwingFlightParams& P = Params();
	SimTime += Dt;

	// Wind mit Böen
	const float Gust = 1.f + Gustiness * (FMath::PerlinNoise1D(SimTime * 0.11f) * 1.2f + FMath::PerlinNoise1D(SimTime * 0.9f + 17.f) * 0.4f);
	const FVector Wind = WindMS * FMath::Max(0.f, Gust);
	WindSpeed = Wind.Size2D();
	CurrentWind = Wind;

	auto AdvancePhase = [this, &P](float DtLocal)
	{
		if (FlapAmt > 0.03f) FlapPhase += DtLocal * UE_TWO_PI * (P.FlapFrequency * 0.85f + FlapAmt * 1.2f);
	};

	if (bGrounded)
	{
		// am Boden: aufrecht stehen, mit W/S laufen, mit A/D drehen, Flügelschlag startet
		Speed = 0.f;
		Flare = Approach(Flare, 0.f, 4.f, Dt);          // Abfang-Haltung klingt nach dem Aufsetzen aus
		Roll = Approach(Roll, 0.f, 4.f, Dt);
		Pitch = Approach(Pitch, StandPitch - (bEating ? 0.55f : 0.f), 3.f, Dt);   // zum Fressen weit vorgebeugt
		if (TakeoffHops < 0 && In.Flap > 0.4f && LandingT < 0.5f)
		{
			LandingT = 0.f; RollSpeed = 0.f;
			TakeoffHops = 0; CrouchT = 0.22f; HopZ = HopVz = 0.f; HopSpeed = 0.f; WalkSpeed = 0.f;
		}
		if (TakeoffHops >= 0)
		{
			// Absprung wie ein echter Falke: ducken, abstoßen, schlagen, aufsetzen, noch einmal kräftiger – dann trägt die Luft
			const bool bInAir = HopZ > 0.f || HopVz > 0.f;
			if (!bInAir)
			{
				Crouch = Approach(Crouch, 1.f, 14.f, Dt);
				FlapAmt = Approach(FlapAmt, 0.35f, 6.f, Dt);           // Flügel öffnen sich schon im Ducken
				CrouchT -= Dt;
				if (CrouchT <= 0.f)
				{
					++TakeoffHops;
					HopVz = TakeoffHops == 1 ? 1.7f : 2.6f;           // m/s nach oben
					HopSpeed = FMath::Max(HopSpeed, TakeoffHops == 1 ? 2.5f : 5.5f);
				}
			}
			else
			{
				Crouch = Approach(Crouch, 0.f, 18.f, Dt);
				FlapAmt = Approach(FlapAmt, TakeoffHops == 1 ? 0.75f : 1.f, 8.f, Dt);
				HopVz -= G * (0.55f - 0.15f * FlapAmt) * Dt;          // Flügelschläge tragen einen Teil
				HopZ += HopVz * Dt;
				HopSpeed = Approach(HopSpeed, TakeoffHops == 1 ? 3.f : 7.f, 1.5f, Dt);
				if (TakeoffHops >= 2 && HopVz < 0.4f)
				{
					// oben am zweiten Hüpfer: frei fliegen
					bGrounded = false; TakeoffHops = -1; Speed = HopSpeed; LiftOffAssist = 1.f; Pitch = 0.3f; FlapAmt = 1.f;
					PosCm.Z = GroundZ(PosCm) + StandHeightCm() + HopZ * M2CM;
					AGL = HopZ; HopZ = HopVz = 0.f; Crouch = 0.f;
					AdvancePhase(Dt);
					return;
				}
				if (HopZ <= 0.f)
				{
					HopZ = 0.f; HopVz = 0.f; CrouchT = 0.12f;            // aufgesetzt, kurz federn
				}
			}
			Pitch = Approach(Pitch, bInAir ? 0.15f : StandPitch + 0.15f * Crouch, 5.f, Dt);
			PosCm += FVector(FMath::Cos(Yaw), FMath::Sin(Yaw), 0.f) * HopSpeed * M2CM * Dt;
			Speed = HopSpeed;
			PosCm.Z = GroundZ(PosCm) + StandHeightCm() - Crouch * 3.f + HopZ * M2CM;
			AGL = HopZ; Climb = HopVz; Updraft = 0.f;
			AdvancePhase(Dt);
			return;
		}
		if (LandingT > 0.f)
		{
			// Aufsetzen: in die Beine federn, ein paar Trippelschritte auslaufen, mit zwei, drei Schlägen ausbalancieren
			LandingT -= Dt;
			RollSpeed = Approach(RollSpeed, 0.f, 3.5f, Dt);
			Crouch = Approach(Crouch, LandingT > 0.75f ? 1.f : 0.f, LandingT > 0.75f ? 16.f : 4.f, Dt);
			FlapAmt = Approach(FlapAmt, LandingT > 0.45f ? 0.45f : 0.f, 5.f, Dt);
			Pitch = Approach(Pitch, StandPitch + 0.2f * Crouch, 4.f, Dt);
			PosCm += FVector(FMath::Cos(Yaw), FMath::Sin(Yaw), 0.f) * RollSpeed * M2CM * Dt;
			WalkSpeed = FMath::Min(RollSpeed * M2CM, WalkMaxCmS);
			WalkPhase += WalkSpeed / 9.f * UE_PI * Dt;
			const float Target = GroundZ(PosCm) + StandHeightCm() - Crouch * 3.f;
			PosCm.Z = PosCm.Z < Target ? Target : Approach(PosCm.Z, Target, 10.f, Dt);
			Speed = RollSpeed; AGL = 0.f; Climb = 0.f; Updraft = 0.f;
			if (LandingT <= 0.f) { WalkSpeed = 0.f; RollSpeed = 0.f; }
			AdvancePhase(Dt);
			return;
		}
		FlapAmt = Approach(FlapAmt, In.Flap, 6.f, Dt);
		Crouch = 0.f;
		
		{
			const float WalkTarget = (In.Pitch > 0.f ? In.Pitch : In.Pitch * 0.4f) * WalkMaxCmS;
			WalkSpeed = Approach(WalkSpeed, WalkTarget, 5.f, Dt);
			const float Turn = In.Roll * 1.8f;
			Yaw += Turn * Dt;
			PosCm += FVector(FMath::Cos(Yaw), FMath::Sin(Yaw), 0.f) * WalkSpeed * Dt;
			// Schrittfolge: eine halbe Periode je Schritt (≈ 9 cm), Drehen auf der Stelle trippelt auch
			WalkPhase += (FMath::Abs(WalkSpeed) / 9.f + FMath::Abs(Turn) * 0.7f) * UE_PI * Dt;
			const float Target = GroundZ(PosCm) + StandHeightCm();
			PosCm.Z = PosCm.Z < Target ? Target : Approach(PosCm.Z, Target, 8.f, Dt);   // nach der Landung weich absetzen
			AGL = 0.f; Climb = 0.f; Updraft = 0.f;
			AdvancePhase(Dt);
			return;
		}
	}

	LiftOffAssist = Approach(LiftOffAssist, 0.f, 0.6f, Dt);
	const float Stall = P.StallSpeed * (1.f - 0.6f * LiftOffAssist);
	Tuck = Approach(Tuck, In.Tuck, 3.f, Dt);
	// Abfangen: unter ~5 m, nicht zu schnell, nicht im Sturzflug, sinkend
	const float FlareTarget = (Tuck < 0.3f && Speed < 22.f && Climb < 1.5f && In.Flap < 0.3f) ? FMath::Clamp((5.f - AGL) / 4.f, 0.f, 1.f) : 0.f;
	Flare = Approach(Flare, FlareTarget, 3.f, Dt);
	const float FlapTarget = FMath::Max(In.Flap * (1.f - 0.8f * Tuck), Speed > 5.f ? 0.6f * Flare : 0.f);   // Bremsschläge
	FlapAmt = Approach(FlapAmt, FlapTarget, FlapTarget > FlapAmt ? 7.f : 2.5f, Dt);

	// Turbulenz: Wind, Aufwind, Bodennähe
	const float Turb = 0.15f + WindSpeed * 0.025f + FMath::Abs(Updraft) * 0.04f + (AGL < 40.f ? 0.15f : 0.f);
	const float TurbRoll = FMath::PerlinNoise1D(SimTime * 1.9f + 3.7f) * Turb;
	const float TurbPitch = FMath::PerlinNoise1D(SimTime * 1.6f + 8.1f) * Turb * 0.5f;

	const float MaxRoll = FMath::DegreesToRadians(P.MaxRollDeg) * (1.f - 0.45f * Tuck);
	Roll = Approach(Roll, In.Roll * MaxRoll, P.RollResponse, Dt) + TurbRoll * Dt * 2.f;

	const float Climb01 = FMath::DegreesToRadians(P.MaxClimbDeg);
	const float Dive01 = FMath::DegreesToRadians(P.MaxDiveDeg);
	float PitchTarget = In.Pitch >= 0.f ? In.Pitch * Climb01 : In.Pitch * FMath::Lerp(Climb01, Dive01, Tuck);
	PitchTarget -= 0.05f * (1.f - FlapAmt);   // ohne Schlagen leicht abwärts gleiten, so bleibt Fahrt erhalten
	if (Tuck > 0.25f) PitchTarget = FMath::Min(PitchTarget, -Tuck * Dive01);
	if (Speed < Stall) PitchTarget = FMath::Min(PitchTarget, -0.05f - 0.6f * (Stall - Speed) / Stall);
	Pitch = Approach(Pitch, PitchTarget, P.PitchResponse, Dt) + TurbPitch * Dt * 2.f;

	// Koordinierte Kurve: Querneigung → Drehrate
	Yaw += G * FMath::Tan(Roll) / FMath::Max(Speed, 7.f) * Dt;

	const float Drag = P.DragSpread * (1.f - Tuck) + P.DragTucked * Tuck + 0.0008f * FMath::Abs(Roll) + 0.006f * Flare;
	const float Thrust = FMath::Max(0.f, FlapAmt - 0.6f * Flare) * P.FlapThrust * Vigor * FMath::Max(0.f, 1.f - Speed / P.FlapSpeedLimit);
	Speed += (-G * FMath::Sin(Pitch) - Drag * Speed * Speed + Thrust) * Dt;
	Speed = FMath::Clamp(Speed, 0.f, P.MaxSpeed);

	// Hangaufwind: Wind, der den Hang hinaufgedrückt wird
	const float E = 400.f; // 4 m
	const float Hx = (GroundZ(PosCm + FVector(E, 0, 0)) - GroundZ(PosCm - FVector(E, 0, 0))) / (2.f * E);
	const float Hy = (GroundZ(PosCm + FVector(0, E, 0)) - GroundZ(PosCm - FVector(0, E, 0))) / (2.f * E);
	const float Ridge = FMath::Max(-2.5f, static_cast<float>(Wind.X * Hx + Wind.Y * Hy)) * FMath::Exp(-FMath::Max(0.f, AGL) / 70.f);
	Thermal = bThermals ? Thermals.Sample(PosCm, AGL, SimTime, Wind) : FFarwingThermalSample();
	Updraft = Ridge + Thermal.LiftMS + ExternalLiftMS;

	const float SlowSink = FMath::Max(0.f, 12.f - Speed) * 0.35f * (1.f - FlapAmt * 0.7f) * (1.f - 0.8f * LiftOffAssist);
	const FVector Forward = FRotator(FMath::RadiansToDegrees(Pitch), FMath::RadiansToDegrees(Yaw), 0.f).Vector();
	FVector Vel = Forward * Speed;
	Vel.X += Wind.X; Vel.Y += Wind.Y;          // der Vogel treibt mit der Luftmasse
	Vel.Z += Updraft + FlapAmt * P.FlapLift * Vigor - SlowSink;
	Vel.Z = FMath::Lerp(Vel.Z, FMath::Max(Vel.Z, -1.2), Flare);     // weich herunterschweben statt aufschlagen
	PosCm += Vel * (M2CM * Dt);

	const float Ground = GroundZ(PosCm);
	AGL = (PosCm.Z - Ground) / M2CM;
	if (AGL < 0.5f)
	{
		PosCm.Z = Ground + 50.f; AGL = 0.5f;
		if (Pitch < 0.f) Pitch *= 0.3f;
		Speed *= FMath::Exp(-Dt * (Speed < 12.f ? 3.f : 0.8f));
		if (Speed < 14.f && In.Flap < 0.3f)
		{
			bGrounded = true; LandingT = 1.f; RollSpeed = FMath::Min(Speed, 4.f); Crouch = 0.f; Tuck = 0.f;
		}
	}
	Climb = Approach(Climb, static_cast<float>(Vel.Z), 2.f, Dt);
	AdvancePhase(Dt);
}

void AFarwingBirdPawn::UpdateVisuals(float Dt, float LookInput)
{
	// am Boden: Watscheln beim Laufen (leichtes Wiegen und Wippen)
	const bool bFolded = bGrounded && TakeoffHops < 0 && LandingT < 0.35f;
	GroundBlend = Approach(GroundBlend, bFolded ? 1.f : 0.f, bFolded ? 5.f : 9.f, Dt);
	CamGroundBlend = Approach(CamGroundBlend, bGrounded && TakeoffHops < 0 ? 1.f : 0.f, 0.8f, Dt);   // zum Start öffnen sich die Flügel schnell
	const float WalkAmt = FMath::Clamp(FMath::Abs(WalkSpeed) / WalkMaxCmS + (bGrounded ? 0.f : -1.f), 0.f, 1.f);
	const float StepS = FMath::Sin(WalkPhase);
	const float VisPitchDeg = FMath::RadiansToDegrees(Pitch) * 0.9f + Flare * 35.f;   // beim Abfangen Brust nach vorn, Nase hoch
	const FVector Bob(0.f, 0.f, FMath::Abs(StepS) * 0.9f * WalkAmt * GroundBlend);
	SetActorLocationAndRotation(PosCm + Bob, FRotator(VisPitchDeg, FMath::RadiansToDegrees(Yaw),
		FMath::RadiansToDegrees(Roll) + StepS * 5.f * WalkAmt * GroundBlend));

	// Flügelschlag und Anlegen. Gierwinkel +: rechter Flügel (+Y) schwenkt nach hinten
	const float S = FMath::Sin(FlapPhase) * FlapAmt;
	const float UpDeg = FMath::RadiansToDegrees(0.12f - Tuck * 0.12f + S * 0.85f);
	const float SweepDeg = FMath::RadiansToDegrees(Tuck * 0.9f) - Flare * 18.f;
	const FQuat FlyR = FRotator(0.f, SweepDeg, -UpDeg).Quaternion();
	const FQuat FlyL = FRotator(0.f, -SweepDeg, UpDeg).Quaternion();
	// am Boden zusammengelegt: erst nach hinten an den Rumpf schwenken, dann über die Flanke hängen
	const FQuat FoldR = FRotator(0.f, 0.f, 35.f).Quaternion() * FRotator(0.f, 95.f, 0.f).Quaternion();
	const FQuat FoldL = FRotator(0.f, 0.f, -35.f).Quaternion() * FRotator(0.f, -95.f, 0.f).Quaternion();
	ShoulderR->SetRelativeRotation(FQuat::Slerp(FlyR, FoldR, GroundBlend));
	ShoulderL->SetRelativeRotation(FQuat::Slerp(FlyL, FoldL, GroundBlend));
	ShoulderR->SetRelativeLocation(FMath::Lerp(FVector(3, 3, 3), FVector(1, 4.4, 5.4), GroundBlend));
	ShoulderL->SetRelativeLocation(FMath::Lerp(FVector(3, -3, 3), FVector(1, -4.4, 5.4), GroundBlend));
	const FVector WingScale(1.f, FMath::Lerp(1.f, 0.68f, GroundBlend), 1.f);   // Handgelenk eingeknickt
	WingR->SetRelativeScale3D(WingScale);
	WingL->SetRelativeScale3D(WingScale);
	const float TuckV = FMath::Max(Tuck, GroundBlend);
	const float Spread = FMath::Max(FMath::Clamp(1.15f - TuckV * 0.6f - FMath::Clamp((Speed - 15.f) / 40.f, 0.f, 0.4f), 0.5f, 1.15f), FMath::Lerp(0.f, 1.3f, Flare));
	TailProc->SetRelativeScale3D(FVector(1.f, Spread, 1.f));
	TailProc->SetRelativeRotation(FRotator(FMath::Lerp(FMath::RadiansToDegrees(Pitch) * -0.3f + Flare * 20.f, -14.f, GroundBlend), 0.f, 0.f));

	// Beine senkrecht unter dem Körper halten, beim Laufen abwechselnd vor und zurück
	const bool bLegs = GroundBlend > 0.4f && !bFalconMesh;
	LegL->SetVisibility(bLegs);
	LegR->SetVisibility(bLegs);
	const float Swing = StepS * 26.f * FMath::Clamp(FMath::Abs(WalkSpeed) / WalkMaxCmS * 1.5f + (bGrounded ? 0.f : -1.f), 0.f, 1.f);
	const float Lift = FMath::Max(0.f, StepS) * 1.2f, LiftR = FMath::Max(0.f, -StepS) * 1.2f;
	HipL->SetRelativeRotation(FRotator(-VisPitchDeg + Swing, 0.f, 0.f));
	HipR->SetRelativeRotation(FRotator(-VisPitchDeg - Swing, 0.f, 0.f));
	HipL->SetRelativeLocation(FVector(HipX, -2.6, HipZ + Lift * WalkAmt));
	HipR->SetRelativeLocation(FVector(HipX, 2.6, HipZ + LiftR * WalkAmt));
	if (bFalconMesh)
	{
		UpdateFalconPose(Dt, VisPitchDeg, Swing, Spread);
	}

	// Kamera: Abstand und Bildwinkel wachsen mit dem Tempo, leichte Schräglage, Umschauen
	LookSmoothed = Approach(LookSmoothed, LookInput, 4.f, Dt);
	const FFarwingSettings& Set = FFarwingSettings::Get();
	CameraBoom->CameraLagSpeed = 6.f / FMath::Max(Set.CameraSmoothing, 0.1f);
	CameraBoom->CameraRotationLagSpeed = 4.f / FMath::Max(Set.CameraSmoothing, 0.1f);
	CameraBoom->bDoCollisionTest = true;
	CameraBoom->bEnableCameraLag = CamOverrideArm <= 0.f;   // feste Kamera ohne Nachziehen, sonst rutscht der Vogel aus dem Bild
	CameraBoom->bEnableCameraRotationLag = CamOverrideArm <= 0.f;
	if (CamOverrideArm > 0.f)
	{
		CameraBoom->TargetArmLength = CamOverrideArm;
		CameraBoom->SocketOffset = FVector::ZeroVector;
		CameraBoom->SetRelativeLocation(FVector::ZeroVector);
		CameraBoom->SetRelativeRotation(FRotator(CamOverridePitch, CamOverrideYaw, 0.f));
	}
	else
	{
		// am Boden: näher heran, Drehpunkt über dem Rücken und Blick schräg von oben – der aufgerichtete Körper
		// würde den Arm sonst in den Sand neigen, und die Kollision zöge die Kamera in den Vogel hinein
		const float CB = CamGroundBlend;
		CameraBoom->TargetArmLength = FMath::Lerp(420.f + Speed * 3.5f, 240.f, CB) * Set.CameraDistance;
		CameraBoom->SocketOffset = FVector(0, 0, FMath::Lerp(60.f, 20.f, CB));
		CameraBoom->SetRelativeLocation(FVector(0.f, 0.f, 25.f * CB));
		CameraBoom->SetRelativeRotation(FRotator(-8.f - CB * (VisPitchDeg + 10.f), LookSmoothed * 100.f, 0.f));
	}
	// Sturzflug-Gefühl: ab ~150 km/h Vignette, Farbsäume, leichtes Schütteln; nach dem Fang ein kurzes Zucken
	const float Rush = FMath::Clamp((Speed - 40.f) / 45.f, 0.f, 1.f);
	const float T = GetWorld()->GetRealTimeSeconds();
	const float Kick = KickT / 0.45f;
	const FRotator Jitter(
		(FMath::PerlinNoise1D(T * 23.f) * 0.5f * Rush * Rush + FMath::Sin(T * 60.f) * 2.5f * Kick * Kick),
		FMath::PerlinNoise1D(T * 19.f + 5.f) * 0.4f * Rush * Rush,
		FMath::Sin(T * 47.f) * 1.5f * Kick * Kick);
	Camera->SetRelativeRotation(FRotator(0.f, 0.f, FMath::RadiansToDegrees(Roll) * 0.3f * (1.f - FMath::Abs(LookSmoothed))) + Jitter);
	FPostProcessSettings& PP = Camera->PostProcessSettings;
	PP.bOverride_VignetteIntensity = true;
	PP.VignetteIntensity = 0.4f + 0.55f * Rush + 0.3f * Kick;
	PP.bOverride_SceneFringeIntensity = true;
	PP.SceneFringeIntensity = 3.f * Rush;
	PP.bOverride_MotionBlurAmount = true;
	PP.MotionBlurAmount = 0.35f + 0.5f * Rush;
	const float TargetFov = Set.FieldOfView + FMath::Clamp((Speed - 18.f) * 0.4f, 0.f, 30.f) + Rush * 8.f;
	Camera->SetFieldOfView(Approach(Camera->FieldOfView, TargetFov, 2.f, Dt));
}

void AFarwingBirdPawn::UpdateTrails(float Dt)
{
	// Randwirbel an den Flügelspitzen als feine Partikel: sichtbar bei hohem Tempo und unter Last
	// (enge Kurve, Abfangen). Jedes Teilchen bleibt in der Luft stehen, dreht sich um die Wirbelachse,
	// wird größer und blasser; gezeichnet als weiche Scheibe (Mitte deckend, Rand durchsichtig).
	const float Load = 1.f / FMath::Max(FMath::Cos(Roll), 0.3f) + FMath::Max(0.f, Climb) * 0.03f;
	const float Strength = FFarwingSettings::Get().bWingTrails && TrailMat && !bGrounded
		? FMath::Clamp(FMath::Max((Speed - 22.f) / 16.f, (Load - 1.3f) / 0.8f), 0.f, 1.f) * (1.f - Tuck * 0.3f) : 0.f;
	TrailStrength = Approach(TrailStrength, Strength, 3.f, Dt);
	TrailClock += Dt;

	FVector CamPos = Camera->GetComponentLocation();
	if (const APlayerController* PC = Cast<APlayerController>(GetController()); PC && PC->PlayerCameraManager)
	{
		CamPos = PC->PlayerCameraManager->GetCameraLocation();
	}
	const FVector Fwd = GetActorForwardVector();

	USceneComponent* Shoulders[2] = { ShoulderL.Get(), ShoulderR.Get() };
	UProceduralMeshComponent* Wings[2] = { WingL.Get(), WingR.Get() };
	for (int32 s = 0; s < 2; ++s)
	{
		TArray<FTrailParticle>& Ps = TrailParticles[s];
		UProceduralMeshComponent* Mesh = Trails[s];
		if (!Mesh || !Wings[s]) continue;
		const float Side = s == 0 ? -1.f : 1.f;
		const FVector Tip = Wings[s]->GetComponentTransform().TransformPosition(FarwingBirdModel::WingTip(Side));

		// neue Teilchen entlang der Strecke seit dem letzten Frame verteilen, sonst entstehen Lücken
		const FVector PrevTip = LastTip[s].IsNearlyZero() ? Tip : LastTip[s];
		LastTip[s] = Tip;
		TrailSpawnAcc[s] += Dt * 320.f * TrailStrength;
		const int32 NewCount = FMath::Min(FMath::FloorToInt32(TrailSpawnAcc[s]), 40);
		TrailSpawnAcc[s] -= NewCount;
		for (int32 k = 0; k < NewCount; ++k)
		{
			const float T = (k + FMath::FRand()) / FMath::Max(NewCount, 1);
			FTrailParticle P;
			P.Origin = FMath::Lerp(PrevTip, Tip, T) + FMath::VRand() * 0.8f;
			P.Axis = Fwd;
			P.Phase = FMath::FRand() * UE_TWO_PI;
			P.Born = TrailClock - (1.f - T) * Dt;
			P.Life = FMath::FRandRange(0.45f, 1.0f);
			P.Size = FMath::FRandRange(0.6f, 1.6f);
			P.Radius = FMath::FRandRange(0.5f, 3.f);
			P.Alpha = TrailStrength * FMath::FRandRange(0.5f, 1.f);
			P.Spin = Side * FMath::FRandRange(4.f, 9.f);
			Ps.Add(P);
		}
		Ps.RemoveAll([this](const FTrailParticle& P) { return TrailClock - P.Born > P.Life; });
		if (Ps.Num() > 900) Ps.RemoveAt(0, Ps.Num() - 900);

		if (Ps.Num() == 0)
		{
			if (Mesh->GetNumSections() > 0) Mesh->ClearAllMeshSections();
			continue;
		}
		constexpr int32 Rim = 6;
		TArray<FVector> V; TArray<int32> Tr; TArray<FVector> N; TArray<FColor> C;
		V.Reserve(Ps.Num() * (Rim + 1)); C.Reserve(V.Max()); N.Reserve(V.Max()); Tr.Reserve(Ps.Num() * Rim * 3);
		for (const FTrailParticle& P : Ps)
		{
			const float Age = (TrailClock - P.Born) / P.Life;
			// Spirale um die Wirbelachse, Radius wächst mit dem Alter
			const FVector Perp = FVector::CrossProduct(P.Axis, FVector::UpVector).GetSafeNormal(UE_SMALL_NUMBER, FVector::RightVector);
			const FVector Up = FVector::CrossProduct(Perp, P.Axis);
			const float Ang = P.Phase + Age * P.Spin;
			const FVector Pos = P.Origin + (Perp * FMath::Cos(Ang) + Up * FMath::Sin(Ang)) * (P.Radius + Age * 9.f)
				+ FVector(0, 0, -Age * 6.f);   // Wirbel sinken leicht ab
			const float Size = P.Size * (1.f + Age * 4.f);
			const float A = P.Alpha * FMath::Min(1.f, Age * 12.f) * FMath::Pow(1.f - Age, 1.6f);
			const uint8 A8 = static_cast<uint8>(FMath::Clamp(A, 0.f, 1.f) * 255.f);
			if (A8 < 2) continue;

			const FVector ToCam = (CamPos - Pos).GetSafeNormal();
			const FVector Rx = FVector::CrossProduct(ToCam, FVector::UpVector).GetSafeNormal(UE_SMALL_NUMBER, FVector::RightVector);
			const FVector Ry = FVector::CrossProduct(Rx, ToCam);
			const int32 Base = V.Add(Pos);
			C.Add(FColor(255, 252, 245, A8)); N.Add(ToCam);
			for (int32 r = 0; r < Rim; ++r)
			{
				const float Q = r * UE_TWO_PI / Rim;
				V.Add(Pos + (Rx * FMath::Cos(Q) + Ry * FMath::Sin(Q)) * Size);
				C.Add(FColor(255, 252, 245, 0)); N.Add(ToCam);
				Tr.Append({ Base, Base + 1 + r, Base + 1 + (r + 1) % Rim });
			}
		}
		if (V.Num() == 0)
		{
			if (Mesh->GetNumSections() > 0) Mesh->ClearAllMeshSections();
			continue;
		}
		TArray<FVector2D> UV; UV.Init(FVector2D::ZeroVector, V.Num());
		Mesh->CreateMeshSection(0, V, Tr, N, UV, C, TArray<FProcMeshTangent>(), false);
		Mesh->SetMaterial(0, TrailMat);
	}
}

void AFarwingBirdPawn::DrawHud(const FFarwingFlightInput& In) const
{
	if (!bShowDebugHud || !GEngine) return;
	const bool bTracker = Tracker && Tracker->IsConnected();
	const FString Mode = ControlMode == EFarwingControlMode::Keyboard ? TEXT("Tastatur/Gamepad")
		: bTracker ? TEXT("Tracker verbunden") : TEXT("Tracker – warte auf Verbindung (Tastatur aktiv)");
	const FString State = bGrounded ? TEXT("gelandet – Leertaste zum Starten") : Tuck > 0.5f ? TEXT("Sturzflug") : Updraft > 0.8f ? TEXT("Aufwind") : TEXT("");
	const FString Text = FString::Printf(TEXT("Farwing  |  %s\nHöhe %4.0f m  ·  Tempo %3.0f km/h  ·  Vario %+4.1f m/s  ·  Wind %3.0f km/h\n%s"),
		*Mode, AGL, Speed * 3.6f, Climb, WindSpeed * 3.6f, *State);
	GEngine->AddOnScreenDebugMessage(4200, 0.f, FColor(255, 230, 190), Text);
}

void AFarwingBirdPawn::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const float Dt = FMath::Min(DeltaSeconds, 0.05f);
	if (HelpTimer > 0.f && (HelpTimer -= DeltaSeconds) <= 0.f) bShowHelp = false;
	const float RealDt = FMath::Min(static_cast<float>(FApp::GetDeltaTime()), 0.1f);
	// Zeitlupe nach dem Fang läuft in Echtzeit ab
	if (SlowMoUntil > 0.0 && GetWorld()->GetRealTimeSeconds() > SlowMoUntil && !bPhoto)
	{
		SlowMoUntil = 0.0;
		UGameplayStatics::SetGlobalTimeDilation(this, 1.f);
	}
	KickT = FMath::Max(0.f, KickT - RealDt);
	const FFarwingFlightInput In = GatherInput(Dt);
	if (bPhoto)
	{
		UpdatePhotoMode(RealDt);
		UpdateAudio();
		return;
	}
	StepFlight(Dt, In);
	UpdateVisuals(Dt, In.Look);
	UpdateTrails(DeltaSeconds);
	UpdateAudio();
	DrawHud(In);
}

void AFarwingBirdPawn::PlayCry()
{
	if (Audio) Audio->Cry();
}

void AFarwingBirdPawn::PlayRaven(float Gain)
{
	if (Audio) Audio->Raven(Gain);
}

void AFarwingBirdPawn::PlayChicks(float Gain)
{
	if (Audio) Audio->Chicks(Gain);
}

void AFarwingBirdPawn::OnCatch()
{
	KickT = 0.45f;
	if (Audio) { Audio->Impact(); Audio->Cry(); }
	UGameplayStatics::SetGlobalTimeDilation(this, 0.3f);
	SlowMoUntil = GetWorld()->GetRealTimeSeconds() + 0.4;
}

void AFarwingBirdPawn::UpdatePhotoMode(float RealDt)
{
	// freie Kamera um den Falken: Maus oder Pfeiltasten drehen, W/S Abstand, Q/E höher/tiefer
	APlayerController* PC = Cast<APlayerController>(GetController());
	if (!PC) return;
	PhotoHintT -= RealDt;
	float Mx = 0.f, My = 0.f;
	PC->GetInputMouseDelta(Mx, My);
	auto Down = [PC](const FKey& K) { return PC->IsInputKeyDown(K) ? 1.f : 0.f; };
	PhotoYaw += Mx * 0.6f + (Down(EKeys::Right) + Down(EKeys::D) - Down(EKeys::Left) - Down(EKeys::A)) * 90.f * RealDt;
	PhotoPitch = FMath::Clamp(PhotoPitch + My * 0.6f + (Down(EKeys::Up) - Down(EKeys::Down)) * 60.f * RealDt
		+ (Down(EKeys::E) - Down(EKeys::Q)) * -40.f * RealDt, -80.f, 60.f);
	PhotoArm = FMath::Clamp(PhotoArm * FMath::Exp((Down(EKeys::S) - Down(EKeys::W)) * 1.2f * RealDt), 60.f, 3000.f);
	CameraBoom->bEnableCameraLag = false;
	CameraBoom->bEnableCameraRotationLag = false;
	CameraBoom->bDoCollisionTest = false;
	CameraBoom->TargetArmLength = PhotoArm;
	CameraBoom->SocketOffset = FVector::ZeroVector;
	CameraBoom->SetRelativeLocation(FVector::ZeroVector);
	CameraBoom->SetWorldRotation(FRotator(PhotoPitch, GetActorRotation().Yaw + PhotoYaw, 0.f));
	Camera->SetRelativeRotation(FRotator::ZeroRotator);
	Camera->PostProcessSettings.bOverride_VignetteIntensity = false;
	Camera->PostProcessSettings.bOverride_SceneFringeIntensity = false;
	if (PC->WasInputKeyJustPressed(EKeys::Enter) || PC->WasInputKeyJustPressed(EKeys::SpaceBar))
	{
		PhotoHintT = FMath::Min(PhotoHintT, 0.f);
		FScreenshotRequest::RequestScreenshot(FString(), false, true);
		UE_LOG(LogFarwing, Log, TEXT("Fotomodus: Bild gespeichert (Saved/Screenshots)"));
	}
}

void AFarwingBirdPawn::UpdateAudio()
{
	if (!Audio) return;
	const FFarwingSettings& Set = FFarwingSettings::Get();
	Audio->SetFlightState(Speed, Roll, Climb, WindSpeed, Gustiness, bGrounded, Set.Volume, Set.bVario);
	// ein Wusch je Flügelschlag
	const int32 Cycle = FMath::FloorToInt32(FlapPhase / UE_TWO_PI);
	if (Cycle != LastFlapCycle && FlapAmt > 0.15f && (!bGrounded || TakeoffHops >= 0 || LandingT > 0.f)) Audio->Flap(FlapAmt);
	LastFlapCycle = Cycle;
}

FFarwingFlightState AFarwingBirdPawn::GetFlightState() const
{
	FFarwingFlightState S;
	S.Time = SimTime;
	S.Location = GetActorLocation();
	S.Rotation = GetActorRotation();
	S.SpeedMS = Speed;
	S.FlapPhase = FlapPhase;
	S.FlapAmount = FlapAmt;
	S.Tuck = Tuck;
	S.bGrounded = bGrounded;
	return S;
}
