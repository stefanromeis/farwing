#include "FarwingGameMode.h"
#include "FarwingBirdPawn.h"
#include "FarwingEnvironment.h"
#include "FarwingHUD.h"
#include "FarwingWater.h"
#include "FarwingSoarers.h"
#include "FarwingPrey.h"
#include "FarwingNest.h"
#include "FarwingChallenges.h"
#include "FarwingVegetation.h"
#include "FarwingSettings.h"

#include "Engine/World.h"
#include "Farwing.h"
#include "Camera/PlayerCameraManager.h"
#include "HAL/PlatformMisc.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "UnrealClient.h"
#include "EngineUtils.h"

AFarwingGameMode::AFarwingGameMode()
{
	DefaultPawnClass = AFarwingBirdPawn::StaticClass();
	HUDClass = AFarwingHUD::StaticClass();
	PrimaryActorTick.bCanEverTick = true;
}

void AFarwingGameMode::BeginPlay()
{
	Super::BeginPlay();
	// Tageszeit und Wetter: eine Instanz pro Map, sonst automatisch anlegen
	TActorIterator<AFarwingEnvironment> It(GetWorld());
	if (!It)
	{
		GetWorld()->SpawnActor<AFarwingEnvironment>();
	}
	if (TActorIterator<AFarwingSoarers> B(GetWorld()); !B)
	{
		GetWorld()->SpawnActor<AFarwingSoarers>();
	}
	if (TActorIterator<AFarwingNest> N(GetWorld()); !N)
	{
		GetWorld()->SpawnActor<AFarwingNest>();
	}
	if (TActorIterator<AFarwingChallenges> C(GetWorld()); !C)
	{
		GetWorld()->SpawnActor<AFarwingChallenges>();
	}
	if (TActorIterator<AFarwingPrey> Pr(GetWorld()); !Pr)
	{
		GetWorld()->SpawnActor<AFarwingPrey>();
	}
	// Dünen-Map (build_dunes.py): eigene Wasserdaten, keine Pflanzen
	const bool bDunes = GetWorld()->GetMapName().Contains(TEXT("Dunes"));
	if (TActorIterator<AFarwingWater> W(GetWorld()); !W)
	{
		AFarwingWater* Water = GetWorld()->SpawnActorDeferred<AFarwingWater>(AFarwingWater::StaticClass(), FTransform::Identity);
		if (bDunes) Water->DataFile = TEXT("SourceArt/TerrainDunes/water.r16");
		Water->FinishSpawning(FTransform::Identity);
	}
	if (TActorIterator<AFarwingVegetation> V(GetWorld()); !V && !bDunes)
	{
		GetWorld()->SpawnActor<AFarwingVegetation>();
	}
	if (FFarwingSettings::Get().Quality != 3) FFarwingSettings::Get().ApplyQuality();
	bAutoShots = FParse::Param(FCommandLine::Get(), TEXT("FarwingAutoShots"));
}

void AFarwingGameMode::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!bAutoShots) return;
	AutoTime += DeltaSeconds;

	AFarwingEnvironment* Env = nullptr;
	if (TActorIterator<AFarwingEnvironment> It(GetWorld()); It) Env = *It;
	AFarwingBirdPawn* Bird = Cast<AFarwingBirdPawn>(UGameplayStatics::GetPlayerPawn(this, 0));
	if (!Env || !Bird) return;

	enum class EShot : uint8 { Flight, Side, Front, Below, Oasis, Trails, Menu };
	struct FStep { float At; float Hour; EFarwingWeather Weather; const TCHAR* Name; EShot Shot; };
	static const FStep Steps[] = {
		{ 12.f, 10.f, EFarwingWeather::Clear, TEXT("01_vormittag_klar"), EShot::Flight },
		{ 20.f, 13.f, EFarwingWeather::Cloudy, TEXT("02_mittag_bewoelkt"), EShot::Flight },
		{ 28.f, 15.f, EFarwingWeather::Sandstorm, TEXT("03_sandsturm"), EShot::Flight },
		{ 36.f, 17.6f, EFarwingWeather::Hazy, TEXT("04_abend_dunst"), EShot::Flight },
		{ 44.f, 23.f, EFarwingWeather::Clear, TEXT("05_nacht"), EShot::Flight },
		{ 52.f, 6.4f, EFarwingWeather::Clear, TEXT("06_sonnenaufgang"), EShot::Flight },
		{ 60.f, 11.f, EFarwingWeather::Clear, TEXT("07_falke_seite"), EShot::Side },
		{ 63.f, 11.f, EFarwingWeather::Clear, TEXT("08_falke_vorn"), EShot::Front },
		{ 66.f, 11.f, EFarwingWeather::Clear, TEXT("09_falke_unten"), EShot::Below },
		{ 74.f, 9.5f, EFarwingWeather::Clear, TEXT("10_oase"), EShot::Oasis },
		{ 82.f, 9.5f, EFarwingWeather::Clear, TEXT("11_stroemung"), EShot::Trails },
		{ 87.f, 9.5f, EFarwingWeather::Clear, TEXT("12_menue"), EShot::Menu },
	};
	if (AutoStep == 0) { Bird->SetHelpVisible(false); Env->bAdvanceTime = false; Env->AutoWeatherMinutes = 0.f; }
	const int32 N = UE_ARRAY_COUNT(Steps);
	if (AutoStep < N * 2)
	{
		const FStep& S = Steps[AutoStep / 2];
		const bool bShot = AutoStep % 2 == 1;
		const FStep* Prev = AutoStep >= 2 ? &Steps[AutoStep / 2 - 1] : nullptr;
		// erst einstellen, dann warten (Belichtung, Skylight), dann knipsen; kurze Abstände für Nahaufnahmen
		const float At = bShot ? S.At : FMath::Max(S.At - 5.f, Prev ? Prev->At + 0.5f : 0.f);
		if (AutoTime >= At)
		{
			if (bShot)
			{
				FScreenshotRequest::RequestScreenshot(FString::Printf(TEXT("Farwing_%s.png"), S.Name), true, false);
				const APlayerCameraManager* Cam = UGameplayStatics::GetPlayerCameraManager(this, 0);
				float NearestM = -1.f;
				int32 Soaring = 0;
				if (TActorIterator<AFarwingSoarers> B(GetWorld()); B) Soaring = B->NumActive(Bird->GetActorLocation(), NearestM);
				UE_LOG(LogFarwing, Log, TEXT("Bild %s: Vogel %s, Kamera %s, Tempo %.0f m/s, Greifvögel %d (nächster %.0f m), Thermik hier %+.1f m/s"), S.Name,
					*Bird->GetActorLocation().ToCompactString(), Cam ? *Cam->GetCameraLocation().ToCompactString() : TEXT("-"),
					Bird->GetSpeedMS(), Soaring, NearestM, Bird->GetThermal().LiftMS);
			}
			else
			{
				Env->TimeOfDayH = S.Hour; Env->SetWeather(S.Weather, true);
				switch (S.Shot)
				{
				case EShot::Side: Bird->SetCameraOverride(140.f, 110.f, -15.f); break;   // Nahaufnahmen des Falken
				case EShot::Front: Bird->SetCameraOverride(150.f, 200.f, -20.f); break;
				case EShot::Below: Bird->SetCameraOverride(160.f, 60.f, 40.f); break;     // Unterseite: Bänderung
				case EShot::Oasis:
				{
					FVector Spot;
					AFarwingVegetation* Veg = nullptr;
					if (TActorIterator<AFarwingVegetation> V(GetWorld()); V) Veg = *V;
					if (Veg && Veg->GetShowcaseSpot(Spot))
					{
						Bird->PlaceBird(Spot - FVector(6000.f, 0.f, 0.f), 0.f, 35.f, 14.f);   // 60 m davor, Blick nach Norden auf die Palmen
						Bird->SetCameraOverride(1200.f, 0.f, -12.f);
						UE_LOG(LogFarwing, Log, TEXT("Oase bei %s"), *Spot.ToCompactString());
					}
					break;
				}
				case EShot::Trails:
					Bird->PlaceBird(Bird->GetActorLocation(), 180.f, 220.f, 40.f);
					Bird->SetCameraOverride(380.f, 0.f, -10.f);
					break;
				case EShot::Menu:
					if (AFarwingHUD* Hud = Cast<AFarwingHUD>(UGameplayStatics::GetPlayerController(this, 0)->GetHUD())) Hud->SetMenuOpen(true, false);
					break;
				default: break;
				}
			}
			++AutoStep;
		}
	}
	else if (AutoTime > Steps[N - 1].At + 3.f)
	{
		FPlatformMisc::RequestExit(false);
	}
}
