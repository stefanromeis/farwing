#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "FarwingChallenges.generated.h"

class UProceduralMeshComponent;
class AFarwingBirdPawn;

/**
 * Herausforderungen (Liste mit J) und ein Ringflug über die Dünen. Erfüllte Aufgaben und die
 * Bestzeit werden in Saved/FarwingProgress.ini gespeichert. Wird vom Spielmodus automatisch angelegt.
 */
UCLASS()
class FARWING_API AFarwingChallenges : public AActor
{
	GENERATED_BODY()

public:
	AFarwingChallenges();
	virtual void Tick(float DeltaSeconds) override;

	struct FEntry { const TCHAR* Title; const TCHAR* Hint; bool bDone; };
	const TArray<FEntry>& GetEntries() const { return Entries; }
	int32 NumDone() const;
	/** Meldung nach einer erfüllten Aufgabe; leer, wenn nichts anliegt */
	FString GetToast(float& OutAlpha) const;

	// Ringflug
	bool IsCourseRunning() const { return NextRing > 0 && NextRing < Rings.Num(); }
	int32 GetNextRing() const { return NextRing; }
	int32 GetRingCount() const { return Rings.Num(); }
	float GetCourseTime() const { return CourseT; }
	float GetBestTime() const { return BestTime; }
	bool GetNextRingCm(FVector& Out) const;

protected:
	virtual void BeginPlay() override;

private:
	void BuildCourse(const AFarwingBirdPawn* Player);
	void Complete(int32 Index);
	void Load();
	void Save() const;
	float GroundZ(const FVector& AtCm) const;

	struct FRing { FVector Center, Normal; float RadiusCm; };
	TArray<FRing> Rings;
	UPROPERTY() TArray<TObjectPtr<UProceduralMeshComponent>> RingMeshes;
	TArray<FEntry> Entries;
	int32 NextRing = 0;
	float CourseT = 0.f, SinceRing = 0.f, BestTime = 0.f;
	FVector LastPlayerCm = FVector::ZeroVector;
	FString Toast;
	float ToastT = 0.f;
	int32 DoveCatchesToday = 0, LastDoveCatches = 0;
	float LastHour = -1.f;
	float StartAGL = -1.f;
	bool bBuilt = false;
};
