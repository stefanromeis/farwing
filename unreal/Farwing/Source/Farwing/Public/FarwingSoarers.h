#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "FarwingSoarers.generated.h"

class UProceduralMeshComponent;
class USceneComponent;
class UMaterialInstanceDynamic;
class AFarwingBirdPawn;

/** Ein kreisender Greifvogel (nur Darstellung, kein Flugmodell). */
USTRUCT()
struct FFarwingSoarer
{
	GENERATED_BODY()

	UPROPERTY() TObjectPtr<USceneComponent> Root;
	UPROPERTY() TObjectPtr<USceneComponent> ShoulderL;
	UPROPERTY() TObjectPtr<USceneComponent> ShoulderR;

	FVector CenterCm = FVector::ZeroVector;   // Mitte des Barts
	float Angle = 0.f, RadiusCm = 4000.f, Dir = 1.f;
	float ZCm = 0.f, TopCm = 0.f;
	float LiftMS = 0.f;
	float FlapTimer = 0.f, FlapPhase = 0.f;
	float Retarget = 0.f;
	bool bActive = false;
};

/**
 * Greifvögel, die in der Thermik kreisen – wie in echt der beste Hinweis auf einen Bart.
 * Sie suchen sich Bärte im Umkreis des Spielers, schrauben sich hoch, gleiten oben ab und suchen den nächsten.
 * Wird vom Spielmodus automatisch angelegt.
 */
UCLASS()
class FARWING_API AFarwingSoarers : public AActor
{
	GENERATED_BODY()

public:
	AFarwingSoarers();
	virtual void Tick(float DeltaSeconds) override;

	/** Wie viele kreisen gerade, und wie weit ist der nächste (m)? */
	int32 NumActive(const FVector& FromCm, float& OutNearestM) const;

	UPROPERTY(EditAnywhere, Category = "Greifvögel", meta = (ClampMin = "0", ClampMax = "32"))
	int32 Count = 7;

	/** Umkreis um den Spieler, in dem Bärte gesucht werden (m) */
	UPROPERTY(EditAnywhere, Category = "Greifvögel")
	float SearchRadiusM = 1800.f;

	/** Größe relativ zum Falken (Bussard/Milan ≈ 1,3) */
	UPROPERTY(EditAnywhere, Category = "Greifvögel")
	float Scale = 1.3f;

protected:
	virtual void BeginPlay() override;

private:
	bool PickThermal(FFarwingSoarer& S, const AFarwingBirdPawn* Player);
	float GroundZ(const FVector& AtCm) const;

	UPROPERTY() TArray<FFarwingSoarer> Birds;
	UPROPERTY(Transient) TArray<TObjectPtr<UMaterialInstanceDynamic>> Mats;
};
