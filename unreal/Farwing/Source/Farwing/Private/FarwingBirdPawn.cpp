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

#include "Camera/CameraComponent.h"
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

	CameraBoom = CreateDefaultSubobject<USpringArmComponent>(TEXT("CameraBoom"));
	CameraBoom->SetupAttachment(Root);
	CameraBoom->TargetArmLength = 450.f;
	CameraBoom->SocketOffset = FVector(0, 0, 60);
	CameraBoom->bDoCollisionTest = true;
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
	}

	StartCm = GetActorLocation();
	FaceSun();
	ResetFlight();
}

void AFarwingBirdPawn::FaceSun()
{
	// Start mit Blick in die Sonne (Gierwinkel = Kompassrichtung)
	float H = GetDefault<AFarwingEnvironment>()->GetTimeOfDayH();
	if (TActorIterator<AFarwingEnvironment> It(GetWorld()); It) H = It->GetTimeOfDayH();
	SetActorRotation(FRotator(0.f, AFarwingEnvironment::SunAzimuthAt(FMath::Fmod(H + 24.f, 24.f)), 0.f));
}

void AFarwingBirdPawn::BuildProceduralBird()
{
	using namespace FarwingBirdModel;
	const FPalette Pal = FPalette::Falcon();
	BuildBody(BodyProc, Pal);
	BuildTail(TailProc, Pal);
	BuildWing(WingR, 1.f, Pal);
	BuildWing(WingL, -1.f, Pal);

	BirdMats.Reset();
	if (UMaterialInterface* VertexMat = LoadVertexMaterial())
	{
		// Gefiederzeichnung aus den Vertexfarben
		for (UProceduralMeshComponent* C : { BodyProc.Get(), TailProc.Get(), WingL.Get(), WingR.Get() })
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
	bGrounded = false;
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
	TrailPoints[0].Reset(); TrailPoints[1].Reset();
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
	}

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
		Speed = 0.f;
		Roll = Approach(Roll, 0.f, 4.f, Dt);
		Pitch = Approach(Pitch, 0.15f, 3.f, Dt);
		Yaw += In.Roll * 1.5f * Dt;
		FlapAmt = Approach(FlapAmt, In.Flap, 6.f, Dt);
		if (In.Flap > 0.4f || In.Pitch > 0.6f)
		{
			bGrounded = false; Speed = 11.f; Pitch = 0.5f; PosCm.Z += 80.f; FlapAmt = 1.f;
		}
		else
		{
			PosCm.Z = GroundZ(PosCm) + 50.f;
			AGL = 0.5f; Climb = 0.f; Updraft = 0.f;
			AdvancePhase(Dt);
			return;
		}
	}

	Tuck = Approach(Tuck, In.Tuck, 3.f, Dt);
	const float FlapTarget = In.Flap * (1.f - 0.8f * Tuck);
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
	if (Tuck > 0.25f) PitchTarget = FMath::Min(PitchTarget, -Tuck * Dive01);
	if (Speed < P.StallSpeed) PitchTarget = FMath::Min(PitchTarget, -0.05f - 0.6f * (P.StallSpeed - Speed) / P.StallSpeed);
	Pitch = Approach(Pitch, PitchTarget, P.PitchResponse, Dt) + TurbPitch * Dt * 2.f;

	// Koordinierte Kurve: Querneigung → Drehrate
	Yaw += G * FMath::Tan(Roll) / FMath::Max(Speed, 7.f) * Dt;

	const float Drag = P.DragSpread * (1.f - Tuck) + P.DragTucked * Tuck + 0.0008f * FMath::Abs(Roll);
	const float Thrust = FlapAmt * P.FlapThrust * FMath::Max(0.f, 1.f - Speed / P.FlapSpeedLimit);
	Speed += (-G * FMath::Sin(Pitch) - Drag * Speed * Speed + Thrust) * Dt;
	Speed = FMath::Clamp(Speed, 0.f, P.MaxSpeed);

	// Hangaufwind: Wind, der den Hang hinaufgedrückt wird
	const float E = 400.f; // 4 m
	const float Hx = (GroundZ(PosCm + FVector(E, 0, 0)) - GroundZ(PosCm - FVector(E, 0, 0))) / (2.f * E);
	const float Hy = (GroundZ(PosCm + FVector(0, E, 0)) - GroundZ(PosCm - FVector(0, E, 0))) / (2.f * E);
	const float Ridge = FMath::Max(-2.5f, static_cast<float>(Wind.X * Hx + Wind.Y * Hy)) * FMath::Exp(-FMath::Max(0.f, AGL) / 70.f);
	Thermal = bThermals ? Thermals.Sample(PosCm, AGL, SimTime, Wind) : FFarwingThermalSample();
	Updraft = Ridge + Thermal.LiftMS + ExternalLiftMS;

	const float SlowSink = FMath::Max(0.f, 12.f - Speed) * 0.35f * (1.f - FlapAmt * 0.7f);
	const FVector Forward = FRotator(FMath::RadiansToDegrees(Pitch), FMath::RadiansToDegrees(Yaw), 0.f).Vector();
	FVector Vel = Forward * Speed;
	Vel.X += Wind.X; Vel.Y += Wind.Y;          // der Vogel treibt mit der Luftmasse
	Vel.Z += Updraft + FlapAmt * P.FlapLift - SlowSink;
	PosCm += Vel * (M2CM * Dt);

	const float Ground = GroundZ(PosCm);
	AGL = (PosCm.Z - Ground) / M2CM;
	if (AGL < 0.5f)
	{
		PosCm.Z = Ground + 50.f; AGL = 0.5f;
		if (Pitch < 0.f) Pitch *= 0.3f;
		Speed *= FMath::Exp(-Dt * (Speed < 12.f ? 3.f : 0.8f));
		if (Speed < 8.f && In.Flap < 0.3f) bGrounded = true;
	}
	Climb = Approach(Climb, static_cast<float>(Vel.Z), 2.f, Dt);
	AdvancePhase(Dt);
}

void AFarwingBirdPawn::UpdateVisuals(float Dt, float LookInput)
{
	SetActorLocationAndRotation(PosCm, FRotator(FMath::RadiansToDegrees(Pitch) * 0.9f, FMath::RadiansToDegrees(Yaw), FMath::RadiansToDegrees(Roll)));

	// Flügelschlag und Anlegen
	const float TuckV = bGrounded ? 1.f : Tuck;
	const float S = FMath::Sin(FlapPhase) * FlapAmt;
	const float UpDeg = FMath::RadiansToDegrees(0.12f - TuckV * 0.12f + S * 0.85f);
	const float SweepDeg = FMath::RadiansToDegrees(TuckV * 0.9f);
	ShoulderR->SetRelativeRotation(FRotator(0.f, -SweepDeg, -UpDeg));
	ShoulderL->SetRelativeRotation(FRotator(0.f, SweepDeg, UpDeg));
	const float Spread = FMath::Clamp(1.15f - TuckV * 0.6f - FMath::Clamp((Speed - 15.f) / 40.f, 0.f, 0.4f), 0.5f, 1.15f);
	TailProc->SetRelativeScale3D(FVector(1.f, Spread, 1.f));
	TailProc->SetRelativeRotation(FRotator(FMath::RadiansToDegrees(Pitch) * -0.3f, 0.f, 0.f));

	// Kamera: Abstand und Bildwinkel wachsen mit dem Tempo, leichte Schräglage, Umschauen
	LookSmoothed = Approach(LookSmoothed, LookInput, 4.f, Dt);
	const FFarwingSettings& Set = FFarwingSettings::Get();
	CameraBoom->CameraLagSpeed = 6.f / FMath::Max(Set.CameraSmoothing, 0.1f);
	CameraBoom->CameraRotationLagSpeed = 4.f / FMath::Max(Set.CameraSmoothing, 0.1f);
	CameraBoom->bEnableCameraLag = CamOverrideArm <= 0.f;   // feste Kamera ohne Nachziehen, sonst rutscht der Vogel aus dem Bild
	CameraBoom->bEnableCameraRotationLag = CamOverrideArm <= 0.f;
	if (CamOverrideArm > 0.f)
	{
		CameraBoom->TargetArmLength = CamOverrideArm;
		CameraBoom->SocketOffset = FVector::ZeroVector;
		CameraBoom->SetRelativeRotation(FRotator(CamOverridePitch, CamOverrideYaw, 0.f));
	}
	else
	{
		CameraBoom->TargetArmLength = (420.f + Speed * 3.5f) * Set.CameraDistance;
		CameraBoom->SocketOffset = FVector(0, 0, 60);
		CameraBoom->SetRelativeRotation(FRotator(-8.f, LookSmoothed * 100.f, 0.f));
	}
	Camera->SetRelativeRotation(FRotator(0.f, 0.f, FMath::RadiansToDegrees(Roll) * 0.3f * (1.f - FMath::Abs(LookSmoothed))));
	const float TargetFov = Set.FieldOfView + FMath::Clamp((Speed - 18.f) * 0.4f, 0.f, 30.f);
	Camera->SetFieldOfView(Approach(Camera->FieldOfView, TargetFov, 2.f, Dt));
}

void AFarwingBirdPawn::UpdateTrails(float Dt)
{
	// Randwirbel an den Flügelspitzen: sichtbar bei hohem Tempo und unter Last (enge Kurve, Abfangen)
	const float Load = 1.f / FMath::Max(FMath::Cos(Roll), 0.3f) + FMath::Max(0.f, Climb) * 0.03f;
	const float Strength = FFarwingSettings::Get().bWingTrails && TrailMat && !bGrounded
		? FMath::Clamp(FMath::Max((Speed - 22.f) / 16.f, (Load - 1.3f) / 0.8f), 0.f, 1.f) * (1.f - Tuck * 0.3f) : 0.f;
	TrailStrength = Approach(TrailStrength, Strength, 3.f, Dt);
	TrailClock += Dt;

	constexpr float Life = 0.9f;   // Sekunden
	constexpr float SampleEvery = 0.02f;
	const bool bSample = TrailClock - LastTrailSample >= SampleEvery;
	if (bSample) LastTrailSample = TrailClock;

	USceneComponent* Shoulders[2] = { ShoulderL.Get(), ShoulderR.Get() };
	UProceduralMeshComponent* Wings[2] = { WingL.Get(), WingR.Get() };
	for (int32 s = 0; s < 2; ++s)
	{
		TArray<FTrailPoint>& Pts = TrailPoints[s];
		UProceduralMeshComponent* Mesh = Trails[s];
		if (!Mesh || !Wings[s]) continue;
		const float Side = s == 0 ? -1.f : 1.f;
		const FTransform WT = Wings[s]->GetComponentTransform();
		const FVector Tip = WT.TransformPosition(FarwingBirdModel::WingTip(Side));
		const FVector Span = Shoulders[s]->GetRightVector() * Side;
		if (bSample) Pts.Insert({ Tip, Span, TrailClock, TrailStrength }, 0);
		else if (Pts.Num() > 0) { Pts[0].Pos = Tip; Pts[0].Span = Span; }   // neuester Punkt klebt an der Spitze
		while (Pts.Num() > 0 && TrailClock - Pts.Last().Born > Life) Pts.Pop();

		bool bVisible = false;
		for (const FTrailPoint& P : Pts) bVisible |= P.Strength > 0.01f;
		if (!bVisible || Pts.Num() < 2)
		{
			if (Mesh->GetNumSections() > 0) Mesh->ClearAllMeshSections();
			continue;
		}
		TArray<FVector> V; TArray<int32> T; TArray<FVector> N; TArray<FColor> C;
		for (int32 k = 0; k < Pts.Num(); ++k)
		{
			const FTrailPoint& P = Pts[k];
			const float Age = FMath::Clamp((TrailClock - P.Born) / Life, 0.f, 1.f);
			const float HalfW = 0.6f + Age * 5.f;                      // Wirbel weitet sich auf
			const float Alpha = P.Strength * FMath::Square(1.f - Age) * FMath::Min(1.f, k * 0.5f);
			const FColor Col(255, 255, 255, static_cast<uint8>(FMath::Clamp(Alpha, 0.f, 1.f) * 255.f));
			V.Add(P.Pos - P.Span * HalfW); V.Add(P.Pos + P.Span * HalfW);
			const FVector Up = FVector::CrossProduct(P.Span, (k + 1 < Pts.Num() ? Pts[k + 1].Pos : P.Pos) - P.Pos).GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
			N.Add(Up); N.Add(Up);
			C.Add(Col); C.Add(Col);
			if (k > 0)
			{
				const int32 A = (k - 1) * 2;
				T.Append({ A, A + 1, A + 3, A, A + 3, A + 2 });
			}
		}
		TArray<FVector2D> UV; UV.Init(FVector2D::ZeroVector, V.Num());
		Mesh->CreateMeshSection(0, V, T, N, UV, C, TArray<FProcMeshTangent>(), false);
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
	const FFarwingFlightInput In = GatherInput(Dt);
	StepFlight(Dt, In);
	UpdateVisuals(Dt, In.Look);
	UpdateTrails(DeltaSeconds);
	UpdateAudio();
	DrawHud(In);
}

void AFarwingBirdPawn::UpdateAudio()
{
	if (!Audio) return;
	const FFarwingSettings& Set = FFarwingSettings::Get();
	Audio->SetFlightState(Speed, Roll, Climb, WindSpeed, Gustiness, bGrounded, Set.Volume, Set.bVario);
	// ein Wusch je Flügelschlag
	const int32 Cycle = FMath::FloorToInt32(FlapPhase / UE_TWO_PI);
	if (Cycle != LastFlapCycle && FlapAmt > 0.15f && !bGrounded) Audio->Flap(FlapAmt);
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
