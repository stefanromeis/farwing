#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "FarwingEnvironment.generated.h"

class ADirectionalLight;
class AExponentialHeightFog;
class AVolumetricCloud;
class APostProcessVolume;
class UDirectionalLightComponent;
class UMaterialInstanceDynamic;
class AFarwingBirdPawn;

UENUM(BlueprintType)
enum class EFarwingWeather : uint8
{
	Clear     UMETA(DisplayName = "Klar"),
	Hazy      UMETA(DisplayName = "Dunst"),
	Cloudy    UMETA(DisplayName = "Bewölkt"),
	Sandstorm UMETA(DisplayName = "Sandsturm"),
	Count     UMETA(Hidden),
};

/** Werte eines Wetterzustands; zwischen zwei Zuständen wird weich übergeblendet. */
USTRUCT(BlueprintType)
struct FFarwingWeatherParams
{
	GENERATED_BODY()

	/** Parameter Cloud_GlobalCoverage des Engine-Wolkenmaterials (−1 … 1, Standard −0,2) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wetter") float CloudCoverage = -0.2f;
	/** Parameter Cloud_GlobalDensity (Standard 0,01) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wetter") float CloudDensity = 0.01f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wetter") float FogDensity = 0.006f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wetter") float FogFalloff = 0.035f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wetter") FLinearColor FogTint = FLinearColor::White;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wetter") float SunFactor = 1.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wetter") float WindFactor = 1.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wetter") float Gustiness = 0.35f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wetter") float ThermalFactor = 1.f;

	static FFarwingWeatherParams Lerp(const FFarwingWeatherParams& A, const FFarwingWeatherParams& B, float T);
};

/**
 * Tageszeit und Wetter. Sucht beim Start Sonne, Nebel und Wolken der Map und steuert sie:
 * Sonnenbahn, Mondlicht in der Nacht, Wolkendecke, Dunst/Sandsturm, Wind, Böen und Thermikstärke.
 * Wird vom Spielmodus automatisch angelegt, falls die Map keine eigene Instanz hat.
 *
 * Tasten: [ / ] eine Stunde zurück/vor · T Zeitraffer · G nächstes Wetter
 */
UCLASS()
class FARWING_API AFarwingEnvironment : public AActor
{
	GENERATED_BODY()

public:
	AFarwingEnvironment();
	virtual void Tick(float DeltaSeconds) override;

	/** Uhrzeit beim Start (Stunden, 0–24) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tageszeit", meta = (ClampMin = "0", ClampMax = "24"))
	float TimeOfDayH = 17.7f;   // kurz vor Sonnenuntergang: Sonne knapp 5° über dem Horizont im Westen

	// Tageslänge steht in den Spieler-Einstellungen (FFarwingSettings::DayLengthMinutes, Menü M)

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tageszeit")
	bool bAdvanceTime = true;

	/** Faktor im Zeitraffer (Taste T) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tageszeit")
	float TimeLapseFactor = 40.f;

	/** Höchster Sonnenstand am Mittag (Grad) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tageszeit")
	float NoonElevationDeg = 58.f;   // nicht zu steil, sonst wird das Relief mittags flach

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wetter")
	EFarwingWeather Weather = EFarwingWeather::Clear;

	/** Wetter wechselt von selbst (Minuten, 0 = nie) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wetter")
	float AutoWeatherMinutes = 12.f;

	/** Dauer eines Wetterübergangs (s) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wetter")
	float TransitionSeconds = 25.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wetter")
	TMap<EFarwingWeather, FFarwingWeatherParams> Presets;

	UFUNCTION(BlueprintCallable, Category = "Wetter")
	void SetWeather(EFarwingWeather NewWeather, bool bInstant = false);

	UFUNCTION(BlueprintPure, Category = "Tageszeit") float GetTimeOfDayH() const { return TimeOfDayH; }

	/** Kompassrichtung der Sonne in Grad (Osten 90, Süden 180, Westen 270) zur Uhrzeit H */
	static float SunAzimuthAt(float H) { return 90.f + (H - 6.f) * 15.f; }
	UFUNCTION(BlueprintPure, Category = "Tageszeit") float GetSunElevationDeg() const { return SunElevation; }
	UFUNCTION(BlueprintPure, Category = "Tageszeit") bool IsTimeLapse() const { return bTimeLapse; }
	UFUNCTION(BlueprintPure, Category = "Wetter") EFarwingWeather GetWeather() const { return Weather; }
	UFUNCTION(BlueprintPure, Category = "Wetter") FText GetWeatherName() const;

protected:
	virtual void BeginPlay() override;

private:
	void FindSceneActors();
	void HandleInput();
	void ApplyTimeOfDay();
	void ApplyWeather(const FFarwingWeatherParams& W);

	UPROPERTY(VisibleAnywhere, Category = "Komponenten") TObjectPtr<UDirectionalLightComponent> Moon;

	UPROPERTY(Transient) TObjectPtr<ADirectionalLight> Sun;
	UPROPERTY(Transient) TObjectPtr<AExponentialHeightFog> Fog;
	UPROPERTY(Transient) TObjectPtr<AVolumetricCloud> Clouds;
	UPROPERTY(Transient) TObjectPtr<APostProcessVolume> Post;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> CloudMat;
	UPROPERTY(Transient) TObjectPtr<AFarwingBirdPawn> BirdCache;

	FFarwingWeatherParams From, Current;
	float BlendT = 1.f;
	float SunBaseIntensity = 10.f;
	FLinearColor FogBaseColor = FLinearColor(0.45f, 0.5f, 0.6f);
	FVector BirdBaseWind = FVector::ZeroVector;
	float BirdBaseLift = 4.5f, BirdBaseCoverage = 0.55f;
	bool bTimeLapse = false;
	float SunElevation = 0.f;
	float DayFactor = 1.f;
	float WeatherTimer = 0.f;
};
