#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "FarwingPrey.generated.h"

class USceneComponent;
class UMaterialInstanceDynamic;
class AFarwingBirdPawn;

/** Eine Taube (nur Darstellung und einfache Steuerung, kein Flugmodell). */
USTRUCT()
struct FFarwingPreyBird
{
	GENERATED_BODY()

	UPROPERTY() TObjectPtr<USceneComponent> Root;
	UPROPERTY() TObjectPtr<USceneComponent> ShoulderL;
	UPROPERTY() TObjectPtr<USceneComponent> ShoulderR;

	FVector PosCm = FVector::ZeroVector, VelCm = FVector::ZeroVector;
	FVector Slot = FVector::ZeroVector;     // Platz im Schwarm (vorn, rechts, oben), cm
	float FlapPhase = 0.f, GlideT = 0.f;
	float JinkT = 0.f, JinkSide = 1.f;      // Haken schlagen auf der Flucht
	float Bank = 0.f;
	int32 Flock = 0;
	bool bAlive = false;
};

USTRUCT()
struct FFarwingFlock
{
	GENERATED_BODY()

	FVector CenterCm = FVector::ZeroVector;
	float Heading = 0.f;           // rad
	float SpeedMS = 14.f;
	float AltM = 25.f;
	float Panic = 0.f;             // 0 ruhig … 1 Flucht
	float CalmT = 0.f;             // wie lange der Falke schon weit weg ist
	float Stamina = 1.f;           // sinkt auf der Flucht – lange Verfolgungen lohnen sich
	float WanderSeed = 0.f;
	bool bActive = false;
};

/**
 * Jagd: Taubenschwärme ziehen im Umkreis des Falken über die Wüste. Nähert er sich, fliehen sie,
 * schlagen Haken und werden mit der Zeit müde. Berührt der Falke eine Taube, hat er sie geschlagen,
 * trägt sie in den Fängen und frisst sie nach der Landung (stillt Hunger).
 * Wird vom Spielmodus automatisch angelegt.
 */
UCLASS()
class FARWING_API AFarwingPrey : public AActor
{
	GENERATED_BODY()

public:
	AFarwingPrey();
	virtual void Tick(float DeltaSeconds) override;

	UPROPERTY(EditAnywhere, Category = "Jagd", meta = (ClampMin = "0", ClampMax = "12")) int32 Flocks = 4;
	UPROPERTY(EditAnywhere, Category = "Jagd", meta = (ClampMin = "1", ClampMax = "16")) int32 BirdsPerFlock = 7;
	/** Fangradius (m) – großzügig, damit es auch mit Kopfsteuerung klappt */
	UPROPERTY(EditAnywhere, Category = "Jagd") float CatchRadiusM = 3.5f;
	/** Ab dieser Entfernung bemerkt ein Schwarm den Falken (m) */
	UPROPERTY(EditAnywhere, Category = "Jagd") float AlertRadiusM = 50.f;
	/** Minuten von satt bis hungrig */
	UPROPERTY(EditAnywhere, Category = "Jagd") float HungerMinutes = 12.f;

	// für die Anzeige
	int32 GetCatches() const { return Catches; }
	float GetHunger() const { return Hunger; }
	bool IsCarrying() const { return CarriedIdx != INDEX_NONE; }
	float GetEatProgress() const { return EatT / EatSeconds; }
	float GetBestCatchKmh() const { return BestKmh; }
	/** Meldung nach einem Fang oder beim Fressen; leer, wenn nichts anliegt */
	FString GetMessage(float& OutAlpha) const;
	/** nächster sichtbarer Schwarm (für den Kompass); false, wenn keiner nah genug ist */
	bool GetNearestFlock(const FVector& FromCm, FVector& OutCm, bool& bOutFleeing) const;
	/** Positionen aller lebenden Tauben im Umkreis (für die Zielmarken) */
	void GetVisibleBirds(const FVector& FromCm, float MaxDistM, TArray<FVector>& Out) const;

protected:
	virtual void BeginPlay() override;

private:
	void SpawnFlock(int32 F, const FVector& PlayerCm);
	void UpdateFlock(FFarwingFlock& F, const AFarwingBirdPawn* Player, float Dt);
	void UpdateBird(FFarwingPreyBird& B, const FFarwingFlock& F, const AFarwingBirdPawn* Player, float Dt);
	void Catch(int32 Idx, AFarwingBirdPawn* Player);
	void UpdateCarry(AFarwingBirdPawn* Player, float Dt);
	float GroundZ(const FVector& AtCm) const;

	UPROPERTY() TArray<FFarwingPreyBird> Birds;
	UPROPERTY() TArray<FFarwingFlock> FlockState;
	UPROPERTY(Transient) TArray<TObjectPtr<UMaterialInstanceDynamic>> Mats;

	int32 CarriedIdx = INDEX_NONE;
	int32 Catches = 0;
	float Hunger = 0.35f;
	float EatT = 0.f;
	static constexpr float EatSeconds = 4.f;
	float BestKmh = 0.f;
	FString Message;
	float MessageT = 0.f;
	double Time = 0.0;
};
