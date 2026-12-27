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
};
