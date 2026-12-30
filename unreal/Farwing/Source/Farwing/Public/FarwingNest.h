#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "FarwingNest.generated.h"

class UStaticMeshComponent;
class UMaterialInstanceDynamic;
class USceneComponent;

/**
 * Horst auf einer Felssäule in der Nähe des Starts, mit drei Jungen. Beute, die der Falke dort landend
 * ablegt, füttert sie; nach acht Fütterungen werden sie flügge und fliegen davon, später folgt ein neues Gelege.
 * Die Jungen betteln laut, wenn der Falke in der Nähe ist. Wird vom Spielmodus automatisch angelegt.
 */
UCLASS()
class FARWING_API AFarwingNest : public AActor
{
	GENERATED_BODY()

public:
	AFarwingNest();
	virtual void Tick(float DeltaSeconds) override;

	/** Fütterungen bis zum Flüggewerden */
	UPROPERTY(EditAnywhere, Category = "Horst") int32 FeedingsToFledge = 8;
	/** Höhe der Felssäule (m) */
	UPROPERTY(EditAnywhere, Category = "Horst") float PillarHeightM = 9.f;

	bool IsReady() const { return bPlaced; }
	/** Steht der Falke im Horst? */
	bool IsAtNest(const FVector& Cm) const;
	/** Beute abgeben (Nährwert 0…1); gibt die Meldung zurück */
	FString Feed(float Value);
	FVector GetNestCm() const { return NestCm; }
	float GetChickHunger() const { return ChickHunger; }
	int32 GetFeedings() const { return Feedings; }
	int32 GetFledgedBroods() const { return Fledged; }
	bool HasChicks() const { return State == 0; }

protected:
	virtual void BeginPlay() override;

private:
	void Place();
	void SetChickLook();

	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Parts;
	UPROPERTY() TArray<TObjectPtr<USceneComponent>> Chicks;
	UPROPERTY() TArray<TObjectPtr<USceneComponent>> ChickHeads;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> ChickMat;

	FVector NestCm = FVector::ZeroVector;
	bool bPlaced = false;
	int32 State = 0;           // 0 Junge im Nest, 1 fliegen aus, 2 leer (wartet auf neues Gelege)
	float StateT = 0.f;
	int32 Feedings = 0, Fledged = 0;
	float ChickHunger = 0.4f;
	float CheepT = 0.f, BegT = 0.f;
	double Time = 0.0;
};
