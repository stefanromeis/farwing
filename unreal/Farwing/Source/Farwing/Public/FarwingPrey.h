#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "FarwingPrey.generated.h"

class USceneComponent;
class UStaticMeshComponent;
class UInstancedStaticMeshComponent;
class UMaterialInterface;
class UMaterialInstanceDynamic;
class AFarwingBirdPawn;
class AFarwingNest;

/** Ein Vogel ohne Flugmodell: Taube oder Rabe. */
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

/** Springmaus: hüpft am Boden, flieht bei Gefahr in ihr Erdloch. */
USTRUCT()
struct FFarwingJerboa
{
	GENERATED_BODY()

	UPROPERTY() TObjectPtr<USceneComponent> Root;
	UPROPERTY() TObjectPtr<USceneComponent> Body;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> Hole;

	FVector PosCm = FVector::ZeroVector, HomeCm = FVector::ZeroVector, TargetCm = FVector::ZeroVector;
	float Yaw = 0.f;
	float HopPhase = 0.f;          // 0…1 innerhalb eines Sprungs
	float RestT = 0.f;
	float ZigT = 0.f, ZigSide = 1.f;
	float RespawnT = 0.f;
	bool bFleeing = false;
	bool bAlive = false;
};

enum class EFarwingPreyKind : uint8 { Dove, Jerboa };

/**
 * Jagd: Taubenschwärme in der Luft und Springmäuse am Boden im Umkreis des Falken.
 * Tauben fliehen, schlagen Haken und werden müde; Springmäuse flüchten zum Erdloch.
 * Geschlagene Beute trägt der Falke in den Fängen, frisst sie nach der Landung oder bringt sie zum Horst.
 * Wer zu lange mit Beute herumfliegt, bekommt Besuch von Raben, die sie ihm abjagen wollen.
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
	UPROPERTY(EditAnywhere, Category = "Jagd", meta = (ClampMin = "0", ClampMax = "32")) int32 Jerboas = 10;
	UPROPERTY(EditAnywhere, Category = "Jagd", meta = (ClampMin = "0", ClampMax = "8")) int32 Ravens = 3;
	/** Fangradius (m) – großzügig, damit es auch mit Kopfsteuerung klappt */
	UPROPERTY(EditAnywhere, Category = "Jagd") float CatchRadiusM = 3.5f;
	/** Ab dieser Entfernung bemerkt ein Schwarm den Falken (m) */
	UPROPERTY(EditAnywhere, Category = "Jagd") float AlertRadiusM = 50.f;

	// für Anzeige und Herausforderungen
	int32 GetCatches() const { return Catches; }
	int32 GetDoveCatches() const { return DoveCatches; }
	int32 GetJerboaCatches() const { return JerboaCatches; }
	int32 GetRavensShaken() const { return RavensShaken; }
	float GetHunger() const { return Hunger; }
	bool IsCarrying() const { return CarriedRoot != nullptr; }
	float GetEatProgress() const { return EatT / EatSeconds; }
	float GetBestCatchKmh() const { return BestKmh; }
	bool IsRavenChase() const { return RavenState == 1; }
	/** Meldung nach einem Fang oder beim Fressen; leer, wenn nichts anliegt */
	FString GetMessage(float& OutAlpha) const;
	/** nächster sichtbarer Schwarm (für den Kompass); false, wenn keiner nah genug ist */
	bool GetNearestFlock(const FVector& FromCm, FVector& OutCm, bool& bOutFleeing) const;
	/** Positionen lebender Beute im Umkreis (für die Zielmarken); Springmäuse nur näher als 200 m */
	void GetVisibleBirds(const FVector& FromCm, float MaxDistM, TArray<FVector>& Out) const;

protected:
	virtual void BeginPlay() override;

private:
	FFarwingPreyBird MakeBird(bool bRaven, float Scale);
	void SpawnFlock(int32 F, const FVector& PlayerCm);
	void UpdateFlock(FFarwingFlock& F, const AFarwingBirdPawn* Player, float Dt);
	void UpdateBird(FFarwingPreyBird& B, const FFarwingFlock& F, const AFarwingBirdPawn* Player, float Dt);
	void SpawnJerboa(FFarwingJerboa& J, const FVector& PlayerCm);
	void UpdateJerboa(FFarwingJerboa& J, const AFarwingBirdPawn* Player, float Dt);
	void Catch(EFarwingPreyKind Kind, int32 Idx, AFarwingBirdPawn* Player);
	void ReleaseCarried();
	void UpdateCarry(AFarwingBirdPawn* Player, float Dt);
	void UpdateRavens(AFarwingBirdPawn* Player, float Dt);
	void BurstFeathers(const FVector& AtCm, const FVector& VelCm);
	void UpdateFeathers(float Dt);
	void Say(const FString& Text, float Seconds);
	float GroundZ(const FVector& AtCm) const;

	UPROPERTY() TArray<FFarwingPreyBird> Birds;
	UPROPERTY() TArray<FFarwingFlock> FlockState;
	UPROPERTY() TArray<FFarwingJerboa> JerboaState;
	UPROPERTY() TArray<FFarwingPreyBird> RavenBirds;
	UPROPERTY(Transient) TArray<TObjectPtr<UMaterialInstanceDynamic>> Mats;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> FurMat;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> HoleMat;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> FeatherMat;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Feathers;
	UPROPERTY(Transient) TObjectPtr<AFarwingNest> Nest;

	// Beute in den Fängen
	UPROPERTY(Transient) TObjectPtr<USceneComponent> CarriedRoot;
	EFarwingPreyKind CarriedKind = EFarwingPreyKind::Dove;
	int32 CarriedIdx = INDEX_NONE;
	float CarryFlightT = 0.f;      // wie lange schon mit Beute in der Luft (lockt Raben an)
	bool bRavensThisCatch = false;

	// Raben: 0 keine, 1 Verfolgung, 2 abziehen
	int32 RavenState = 0;
	float RavenT = 0.f, HarassT = 0.f, CawT = 0.f;
	FVector DropPosCm = FVector::ZeroVector, DropVelCm = FVector::ZeroVector;
	float DropT = -1.f;
	UPROPERTY(Transient) TObjectPtr<USceneComponent> DroppedRoot;

	struct FFeather { FVector Pos, Vel; FRotator Rot, Spin; float Age, Life; };
	TArray<FFeather> FeatherParts;

	int32 Catches = 0, DoveCatches = 0, JerboaCatches = 0, RavensShaken = 0;
	float Hunger = 0.35f;
	float EatT = 0.f;
	static constexpr float EatSeconds = 6.f;
	float BestKmh = 0.f;
	FString Message;
	float MessageT = 0.f;
	double Time = 0.0;
};
