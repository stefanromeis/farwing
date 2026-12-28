#include "FarwingGameMode.h"
#include "FarwingBirdPawn.h"
#include "FarwingEnvironment.h"
#include "FarwingHUD.h"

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

	struct FStep { float At; float Hour; EFarwingWeather Weather; const TCHAR* Name; };
	static const FStep Steps[] = {
		{ 12.f, 10.f, EFarwingWeather::Clear, TEXT("01_vormittag_klar") },
		{ 20.f, 13.f, EFarwingWeather::Cloudy, TEXT("02_mittag_bewoelkt") },
		{ 28.f, 15.f, EFarwingWeather::Sandstorm, TEXT("03_sandsturm") },
		{ 36.f, 17.6f, EFarwingWeather::Hazy, TEXT("04_abend_dunst") },
		{ 44.f, 23.f, EFarwingWeather::Clear, TEXT("05_nacht") },
		{ 52.f, 6.4f, EFarwingWeather::Clear, TEXT("06_sonnenaufgang") },
		{ 60.f, 11.f, EFarwingWeather::Clear, TEXT("07_falke_seite") },
		{ 63.f, 11.f, EFarwingWeather::Clear, TEXT("08_falke_vorn") },
	};
	if (AutoStep == 0) { Bird->SetHelpVisible(false); Env->bAdvanceTime = false; Env->AutoWeatherMinutes = 0.f; }
	const int32 N = UE_ARRAY_COUNT(Steps);
	if (AutoStep < N * 2)
	{
		const FStep& S = Steps[AutoStep / 2];
		const bool bShot = AutoStep % 2 == 1;
		const float At = bShot ? S.At : S.At - 5.f;   // erst einstellen, 5 s warten (Belichtung, Skylight), dann knipsen
		if (AutoTime >= At)
		{
			if (bShot)
			{
				FScreenshotRequest::RequestScreenshot(FString::Printf(TEXT("Farwing_%s.png"), S.Name), true, false);
				const APlayerCameraManager* Cam = UGameplayStatics::GetPlayerCameraManager(this, 0);
				UE_LOG(LogFarwing, Log, TEXT("Bild %s: Vogel %s, Kamera %s"), S.Name, *Bird->GetActorLocation().ToCompactString(),
					Cam ? *Cam->GetCameraLocation().ToCompactString() : TEXT("-"));
			}
			else
			{
				Env->TimeOfDayH = S.Hour; Env->SetWeather(S.Weather, true);
				if (AutoStep / 2 == N - 2) Bird->SetCameraOverride(140.f, 110.f, -15.f);   // Nahaufnahmen des Falken
				if (AutoStep / 2 == N - 1) Bird->SetCameraOverride(150.f, 200.f, -20.f);
			}
			++AutoStep;
		}
	}
	else if (AutoTime > Steps[N - 1].At + 3.f)
	{
		FPlatformMisc::RequestExit(false);
	}
}
