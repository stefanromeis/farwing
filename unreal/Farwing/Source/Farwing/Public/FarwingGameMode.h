#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "FarwingGameMode.generated.h"

/** Standard-Spielmodus: der Spieler ist ein Vogel. */
UCLASS()
class FARWING_API AFarwingGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	AFarwingGameMode();

	virtual void Tick(float DeltaSeconds) override;

protected:
	virtual void BeginPlay() override;

private:
	/** Kommandozeile -FarwingAutoShots: schaltet Tageszeiten und Wetter durch, macht Screenshots
	 *  (Saved/Screenshots) und beendet das Spiel – zum Prüfen ohne Mitspielen. */
	bool bAutoShots = false;
	float AutoTime = 0.f;
	int32 AutoStep = 0;
};
