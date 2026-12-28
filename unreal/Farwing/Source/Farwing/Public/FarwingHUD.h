#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "FarwingHUD.generated.h"

class AFarwingBirdPawn;
class AFarwingEnvironment;
class UFont;

/**
 * Fluganzeige: Kompassband mit Thermik-Hinweis, Höhe/Tempo/Wind, Variometer, Uhrzeit und Wetter,
 * Statusmeldungen und Tastenhilfe (H).
 */
UCLASS()
class FARWING_API AFarwingHUD : public AHUD
{
	GENERATED_BODY()

public:
	virtual void DrawHUD() override;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Farwing")
	bool bShowFlightData = true;

private:
	void DrawCompass(const AFarwingBirdPawn* Bird);
	void DrawFlightPanel(const AFarwingBirdPawn* Bird);
	void DrawTopInfo(const AFarwingBirdPawn* Bird);
	void DrawStatus(const AFarwingBirdPawn* Bird);
	void DrawHelp();

	void Text(const FString& S, float X, float Y, float Size, const FLinearColor& Color, float AlignX = 0.f, bool bBold = false);
	void Box(float X, float Y, float W, float H, const FLinearColor& Color);

	UPROPERTY(Transient) TObjectPtr<AFarwingEnvironment> Env;
	float U = 1.f;   // Maßstab relativ zu 1080p
	float VarioSmooth = 0.f;
};
