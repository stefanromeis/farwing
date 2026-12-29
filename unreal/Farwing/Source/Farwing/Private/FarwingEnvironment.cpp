#include "FarwingEnvironment.h"
#include "Farwing.h"
#include "FarwingBirdPawn.h"

#include "Components/DirectionalLightComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/VolumetricCloudComponent.h"
#include "Engine/DirectionalLight.h"
#include "Engine/ExponentialHeightFog.h"
#include "FarwingSettings.h"
#include "Engine/SkyLight.h"
#include "Components/SkyLightComponent.h"
#include "Engine/PostProcessVolume.h"
#include "Components/SkyAtmosphereComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Components/LightComponent.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"

FFarwingWeatherParams FFarwingWeatherParams::Lerp(const FFarwingWeatherParams& A, const FFarwingWeatherParams& B, float T)
{
	FFarwingWeatherParams R;
	R.CloudCoverage = FMath::Lerp(A.CloudCoverage, B.CloudCoverage, T);
	R.CloudDensity = FMath::Lerp(A.CloudDensity, B.CloudDensity, T);
	R.FogDensity = FMath::Lerp(A.FogDensity, B.FogDensity, T);
	R.FogFalloff = FMath::Lerp(A.FogFalloff, B.FogFalloff, T);
	R.FogTint = FMath::Lerp(A.FogTint, B.FogTint, T);
	R.SunFactor = FMath::Lerp(A.SunFactor, B.SunFactor, T);
	R.WindFactor = FMath::Lerp(A.WindFactor, B.WindFactor, T);
	R.Gustiness = FMath::Lerp(A.Gustiness, B.Gustiness, T);
	R.ThermalFactor = FMath::Lerp(A.ThermalFactor, B.ThermalFactor, T);
	return R;
}

AFarwingEnvironment::AFarwingEnvironment()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PrePhysics;

	USceneComponent* Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);

	// Mond: zweites Licht für die Atmosphäre, nur nachts an
	Moon = CreateDefaultSubobject<UDirectionalLightComponent>(TEXT("Moon"));
	Moon->SetupAttachment(Root);
	Moon->SetMobility(EComponentMobility::Movable);
	Moon->SetAtmosphereSunLight(true);
	Moon->SetAtmosphereSunLightIndex(1);
	Moon->SetLightColor(FLinearColor(0.55f, 0.65f, 1.0f));
	Moon->SetIntensity(0.f);
	Moon->SetCastShadows(true);
	Moon->SetForwardShadingPriority(0);   // die Sonne hat Vorrang (Nebel, Transluzenz)

	FFarwingWeatherParams Clear;
	// Werte passend zum Engine-Wolkenmaterial (Standard dort: Coverage −0,2, Density 0,01)
	Clear.CloudCoverage = -0.2f; Clear.CloudDensity = 0.01f;
	Clear.FogDensity = 0.0016f; Clear.FogFalloff = 0.03f; Clear.FogTint = FLinearColor(0.75f, 0.78f, 0.85f);

	FFarwingWeatherParams Hazy = Clear;
	Hazy.CloudCoverage = -0.35f; Hazy.FogDensity = 0.022f; Hazy.FogFalloff = 0.02f;
	Hazy.FogTint = FLinearColor(1.1f, 1.0f, 0.85f); Hazy.SunFactor = 0.85f; Hazy.WindFactor = 0.7f; Hazy.Gustiness = 0.2f;
	Hazy.ThermalFactor = 1.1f;

	FFarwingWeatherParams Cloudy = Clear;
	Cloudy.CloudCoverage = 0.15f; Cloudy.CloudDensity = 0.02f; Cloudy.FogDensity = 0.006f;
	Cloudy.SunFactor = 0.5f; Cloudy.WindFactor = 1.6f; Cloudy.Gustiness = 0.55f; Cloudy.ThermalFactor = 0.45f;

	FFarwingWeatherParams Storm = Clear;
	Storm.CloudCoverage = -0.05f; Storm.CloudDensity = 0.012f; Storm.FogDensity = 0.04f; Storm.FogFalloff = 0.012f;
	Storm.FogTint = FLinearColor(1.6f, 1.05f, 0.55f); Storm.SunFactor = 0.45f; Storm.WindFactor = 3.2f;
	Storm.Gustiness = 0.85f; Storm.ThermalFactor = 0.15f;

	Presets.Add(EFarwingWeather::Clear, Clear);
	Presets.Add(EFarwingWeather::Hazy, Hazy);
	Presets.Add(EFarwingWeather::Cloudy, Cloudy);
	Presets.Add(EFarwingWeather::Sandstorm, Storm);
}

void AFarwingEnvironment::BeginPlay()
{
	Super::BeginPlay();
	FindSceneActors();
	SetWeather(Weather, true);
	ApplyTimeOfDay();
}

void AFarwingEnvironment::FindSceneActors()
{
	UWorld* World = GetWorld();
	for (TActorIterator<ADirectionalLight> It(World); It; ++It)   // das Licht, das die Atmosphäre als Sonne nutzt
	{
		const UDirectionalLightComponent* L = Cast<UDirectionalLightComponent>(It->GetLightComponent());
		if (!Sun || (L && L->IsUsedAsAtmosphereSunLight() && L->GetAtmosphereSunLightIndex() == 0)) Sun = *It;
	}
	if (Sun && Sun->GetLightComponent())
	{
		Sun->GetLightComponent()->SetMobility(EComponentMobility::Movable);
		SunBaseIntensity = Sun->GetLightComponent()->Intensity;
		if (UDirectionalLightComponent* L = Cast<UDirectionalLightComponent>(Sun->GetLightComponent()))
		{
			L->SetForwardShadingPriority(1);
			// Lichtstrahlen: Strahlenkranz um die Sonne, Schattenstrahlen hinter Bergen und Wolken
			L->bEnableLightShaftBloom = true;
			L->BloomScale = 0.25f;
			L->BloomThreshold = 0.15f;
			L->BloomMaxBrightness = 6.f;
			L->BloomTint = FColor(255, 226, 180);
			L->bEnableLightShaftOcclusion = true;
			L->OcclusionMaskDarkness = 0.35f;
			L->OcclusionDepthRange = 200000.f;
			L->MarkRenderStateDirty();
		}
	}
	for (TActorIterator<APostProcessVolume> It(World); It; ++It)
	{
		if (It->bUnbound) { Post = *It; break; }
	}
	if (Post)
	{
		// Bildlook: etwas mehr Kontrast und Farbe, leicht warme Lichter, Vignette
		FPostProcessSettings& S = Post->Settings;
		S.bOverride_ColorSaturation = true; S.ColorSaturation = FVector4(1.12f, 1.12f, 1.12f, 1.f);
		S.bOverride_ColorContrast = true;   S.ColorContrast = FVector4(1.15f, 1.15f, 1.15f, 1.f);
		S.bOverride_ColorGainHighlights = true; S.ColorGainHighlights = FVector4(1.04f, 1.0f, 0.95f, 1.f);
		S.bOverride_ColorGainShadows = true;    S.ColorGainShadows = FVector4(0.98f, 0.99f, 1.02f, 1.f);
		S.bOverride_VignetteIntensity = true;   S.VignetteIntensity = 0.35f;
		S.bOverride_AmbientOcclusionIntensity = true; S.AmbientOcclusionIntensity = 0.7f;
		// Sonne: kräftiger Bloom und Linsenreflexe, die nur von sehr hellen Stellen (Sonnenscheibe) kommen
		S.bOverride_BloomIntensity = true;      S.BloomIntensity = 0.9f;
		S.bOverride_BloomThreshold = true;      S.BloomThreshold = -1.f;
		S.bOverride_LensFlareIntensity = true;  S.LensFlareIntensity = 1.4f;
		S.bOverride_LensFlareThreshold = true;  S.LensFlareThreshold = 6.f;
		S.bOverride_LensFlareBokehSize = true;  S.LensFlareBokehSize = 4.f;
		S.bOverride_LensFlareTint = true;       S.LensFlareTint = FLinearColor(1.f, 0.88f, 0.7f);
		// tiefere Schwarztöne gegen den milchigen Eindruck
		S.bOverride_ToneCurveAmount = true;     S.ToneCurveAmount = 1.f;
		S.bOverride_FilmToe = true;             S.FilmToe = 0.62f;
		S.bOverride_FilmBlackClip = true;       S.FilmBlackClip = 0.004f;
	}
	if (TActorIterator<ASkyAtmosphere> It(World); It)
	{
		// weniger Dunst-Streulicht in der Luft, klarerer blauer Himmel, Sonnenhof enger um die Scheibe
		if (USkyAtmosphereComponent* A = It->GetComponent())
		{
			A->SetMieScatteringScale(0.0022f);
			A->SetMieAnisotropy(0.86f);
			A->SetRayleighScatteringScale(0.0362f);
		}
	}
	if (TActorIterator<ASkyLight> It(World); It)
	{
		// weniger Himmelslicht → tiefere Schatten, das Relief kommt heraus
		if (USkyLightComponent* SL = It->GetLightComponent()) SL->SetIntensity(0.7f);
	}
	if (TActorIterator<AExponentialHeightFog> It(World); It) Fog = *It;
	if (Fog)
	{
		FogBaseColor = Fog->GetComponent()->FogInscatteringLuminance;
		if (FogBaseColor.IsAlmostBlack()) FogBaseColor = FLinearColor(0.45f, 0.5f, 0.6f);
	}
	if (TActorIterator<AVolumetricCloud> It(World); It) Clouds = *It;
	if (Clouds)
	{
		if (UVolumetricCloudComponent* C = Clouds->FindComponentByClass<UVolumetricCloudComponent>())
		{
			if (UMaterialInterface* M = C->GetMaterial())
			{
				CloudMat = UMaterialInstanceDynamic::Create(M, this);
				C->SetMaterial(CloudMat);
				float Cov = -1.f, Den = -1.f;
				CloudMat->GetScalarParameterValue(FName(TEXT("Cloud_GlobalCoverage")), Cov);
				CloudMat->GetScalarParameterValue(FName(TEXT("Cloud_GlobalDensity")), Den);
				UE_LOG(LogFarwing, Log, TEXT("Wolkenmaterial: Coverage %.2f, Density %.2f (Standard)"), Cov, Den);
			}
		}
	}
	UE_LOG(LogFarwing, Log, TEXT("Umwelt: Sonne %s, Nebel %s, Wolken %s"), Sun ? TEXT("ja") : TEXT("nein"),
		Fog ? TEXT("ja") : TEXT("nein"), Clouds ? TEXT("ja") : TEXT("nein"));
}

void AFarwingEnvironment::SetWeather(EFarwingWeather NewWeather, bool bInstant)
{
	Weather = NewWeather;
	From = Current;
	BlendT = bInstant ? 1.f : 0.f;
	if (bInstant)
	{
		if (const FFarwingWeatherParams* P = Presets.Find(Weather)) Current = *P;
		ApplyWeather(Current);
	}
	WeatherTimer = 0.f;
}

FText AFarwingEnvironment::GetWeatherName() const
{
	return StaticEnum<EFarwingWeather>()->GetDisplayNameTextByValue(static_cast<int64>(Weather));
}

void AFarwingEnvironment::HandleInput()
{
	APlayerController* PC = UGameplayStatics::GetPlayerController(this, 0);
	if (!PC) return;
	if (PC->WasInputKeyJustPressed(EKeys::RightBracket)) TimeOfDayH += 1.f;
	if (PC->WasInputKeyJustPressed(EKeys::LeftBracket)) TimeOfDayH -= 1.f;
	if (PC->WasInputKeyJustPressed(EKeys::T)) bTimeLapse = !bTimeLapse;
	if (PC->WasInputKeyJustPressed(EKeys::G))
	{
		SetWeather(static_cast<EFarwingWeather>((static_cast<uint8>(Weather) + 1) % static_cast<uint8>(EFarwingWeather::Count)));
	}
}

void AFarwingEnvironment::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	HandleInput();

	const FFarwingSettings& Set = FFarwingSettings::Get();
	const float DayLen = Set.DayLengthMinutes;   // Menü; 0 = Zeit steht (Zeitraffer T läuft trotzdem)
	if (bAdvanceTime && (DayLen > 0.f || bTimeLapse))
	{
		const float Minutes = DayLen > 0.f ? DayLen : 96.f;   // stehende Zeit: Zeitraffer wie bei 96 min
		TimeOfDayH += DeltaSeconds * 24.f / (Minutes * 60.f) * (bTimeLapse ? TimeLapseFactor : 1.f);
	}
	TimeOfDayH = FMath::Fmod(TimeOfDayH + 24.f, 24.f);

	if (Set.bAutoWeather && AutoWeatherMinutes > 0.f && (WeatherTimer += DeltaSeconds) > AutoWeatherMinutes * 60.f)
	{
		// zufälliger Wechsel, Sandsturm seltener
		const float R = FMath::FRand();
		const EFarwingWeather Next = R < 0.4f ? EFarwingWeather::Clear : R < 0.65f ? EFarwingWeather::Hazy
			: R < 0.88f ? EFarwingWeather::Cloudy : EFarwingWeather::Sandstorm;
		SetWeather(Next == Weather ? EFarwingWeather::Clear : Next);
	}

	if (BlendT < 1.f)
	{
		BlendT = FMath::Min(1.f, BlendT + DeltaSeconds / FMath::Max(TransitionSeconds, 0.1f));
		if (const FFarwingWeatherParams* P = Presets.Find(Weather))
		{
			Current = FFarwingWeatherParams::Lerp(From, *P, FMath::SmoothStep(0.f, 1.f, BlendT));
		}
	}
	ApplyTimeOfDay();
	ApplyWeather(Current);
}

void AFarwingEnvironment::ApplyTimeOfDay()
{
	// Einfache Sonnenbahn: Aufgang 6 Uhr im Osten, Mittag im Süden, Untergang 18 Uhr im Westen
	const float DayAngle = (TimeOfDayH - 6.f) / 12.f * UE_PI;   // 0 bei Aufgang, π bei Untergang
	const float S = FMath::Sin(DayAngle);
	SunElevation = S >= 0.f ? S * NoonElevationDeg : S * 30.f;   // nachts höchstens 30° unter dem Horizont
	const float Azimuth = SunAzimuthAt(TimeOfDayH);   // Osten = 90°, Süden = 180°

	const float Day = FMath::SmoothStep(-6.f, 6.f, SunElevation);   // Dämmerung um den Horizont
	DayFactor = Day;
	if (Post)
	{
		// die Belichtungsautomatik würde die Nacht zum trüben Tag aufhellen
		Post->Settings.bOverride_AutoExposureBias = true;
		const FFarwingSettings& Set = FFarwingSettings::Get();
		Post->Settings.AutoExposureBias = FMath::Lerp(-2.5f, 1.f, Day) + Set.Brightness;   // +1 ist der UE5-Standard
		Post->Settings.ColorSaturation = FVector4(Set.Saturation, Set.Saturation, Set.Saturation, 1.f);
	}
	if (Sun && Sun->GetLightComponent())
	{
		// Pitch negativ = Licht fällt nach unten
		Sun->SetActorRotation(FRotator(-SunElevation, Azimuth + 180.f, 0.f));
		Sun->GetLightComponent()->SetIntensity(SunBaseIntensity * Current.SunFactor * FMath::Max(Day, 0.02f));
	}
	if (Moon)
	{
		const float MoonElevation = FMath::Max(15.f, -SunElevation + 25.f);
		Moon->SetWorldRotation(FRotator(-MoonElevation, Azimuth, 0.f));
		Moon->SetIntensity((1.f - Day) * 0.35f);
	}
}

void AFarwingEnvironment::ApplyWeather(const FFarwingWeatherParams& W)
{
	if (Fog)
	{
		UExponentialHeightFogComponent* F = Fog->GetComponent();
		F->SetFogDensity(W.FogDensity);
		F->SetFogHeightFalloff(W.FogFalloff);
		// nachts darf der Dunst nicht leuchten
		F->SetFogInscatteringColor(FogBaseColor * W.FogTint * FMath::Lerp(0.015f, 1.f, DayFactor));
	}
	if (CloudMat)
	{
		CloudMat->SetScalarParameterValue(TEXT("Cloud_GlobalCoverage"), W.CloudCoverage);
		CloudMat->SetScalarParameterValue(TEXT("Cloud_GlobalDensity"), W.CloudDensity);
	}

	// Wind, Böen und Thermik des Vogels; Thermik braucht Sonne
	if (!BirdCache)
	{
		BirdCache = Cast<AFarwingBirdPawn>(UGameplayStatics::GetPlayerPawn(this, 0));
		if (BirdCache)
		{
			BirdBaseWind = BirdCache->WindMS;
			BirdBaseLift = BirdCache->Thermals.MaxLiftMS;
			BirdBaseCoverage = BirdCache->Thermals.Coverage;
		}
	}
	if (BirdCache)
	{
		const float SunHeat = FMath::Clamp(SunElevation / 35.f, 0.f, 1.f);
		BirdCache->WindMS = BirdBaseWind * W.WindFactor;
		BirdCache->Gustiness = W.Gustiness;
		BirdCache->Thermals.MaxLiftMS = BirdBaseLift * W.ThermalFactor * (0.25f + 0.75f * SunHeat);
		BirdCache->Thermals.MinLiftMS = FMath::Min(1.5f, BirdCache->Thermals.MaxLiftMS * 0.4f);
		BirdCache->Thermals.Coverage = BirdBaseCoverage * FMath::Clamp(W.ThermalFactor, 0.f, 1.2f) * (SunHeat > 0.f ? 1.f : 0.3f);
	}
}
