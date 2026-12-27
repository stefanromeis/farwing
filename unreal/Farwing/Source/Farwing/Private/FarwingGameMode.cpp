#include "FarwingGameMode.h"
#include "FarwingBirdPawn.h"

AFarwingGameMode::AFarwingGameMode()
{
	DefaultPawnClass = AFarwingBirdPawn::StaticClass();
}
