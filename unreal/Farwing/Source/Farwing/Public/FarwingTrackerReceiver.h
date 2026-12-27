#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "FarwingTrackerReceiver.generated.h"

class FSocket;

/** Steuerwerte vom Webcam-Tracker (tracker/), normiert auf −1…1 bzw. 0…1. */
USTRUCT(BlueprintType)
struct FFarwingTrackerInput
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Tracker") float Pitch = 0.f;
	UPROPERTY(BlueprintReadOnly, Category = "Tracker") float Turn = 0.f;
	UPROPERTY(BlueprintReadOnly, Category = "Tracker") float Look = 0.f;
	UPROPERTY(BlueprintReadOnly, Category = "Tracker") float Flap = 0.f;
	UPROPERTY(BlueprintReadOnly, Category = "Tracker") float Tuck = 0.f;
	UPROPERTY(BlueprintReadOnly, Category = "Tracker") bool bHead = false;
	UPROPERTY(BlueprintReadOnly, Category = "Tracker") bool bArms = false;
};

/**
 * Empfängt JSON-Pakete per UDP, z. B. {"pitch":0.1,"turn":-0.3,"look":0,"flap":0,"tuck":0,"head":true,"arms":false}.
 * Läuft ohne eigenen Thread: Pakete werden in jedem Tick abgeholt, das letzte gilt.
 */
UCLASS(ClassGroup = (Farwing), meta = (BlueprintSpawnableComponent))
class FARWING_API UFarwingTrackerReceiver : public UActorComponent
{
	GENERATED_BODY()

public:
	UFarwingTrackerReceiver();

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tracker")
	int32 Port = 7777;

	/** Nach so vielen Sekunden ohne Paket gilt der Tracker als getrennt */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tracker")
	float TimeoutSeconds = 0.5f;

	UFUNCTION(BlueprintPure, Category = "Tracker")
	bool IsConnected() const;

	UFUNCTION(BlueprintPure, Category = "Tracker")
	const FFarwingTrackerInput& GetInput() const { return Latest; }

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	bool ParsePacket(const uint8* Data, int32 Size);

	FSocket* Socket = nullptr;
	FFarwingTrackerInput Latest;
	double LastPacketTime = -1.0;
};
