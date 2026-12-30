#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "FarwingHUD.generated.h"

class AFarwingBirdPawn;
class AFarwingEnvironment;
class AFarwingPrey;
class AFarwingNest;
class AFarwingChallenges;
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

	/** Einstellungsmenü (Taste M); hält das Spiel an, solange es offen ist */
	UFUNCTION(BlueprintCallable, Category = "Farwing") void SetMenuOpen(bool bOpen, bool bPause = true);
	UFUNCTION(BlueprintPure, Category = "Farwing") bool IsMenuOpen() const { return bMenuOpen; }

private:
	void DrawCompass(const AFarwingBirdPawn* Bird);
	void DrawFlightPanel(const AFarwingBirdPawn* Bird);
	void DrawTopInfo(const AFarwingBirdPawn* Bird);
	void DrawStatus(const AFarwingBirdPawn* Bird);
	void DrawHunt(const AFarwingBirdPawn* Bird);
	void DrawChallenges();
	void CompassMark(const AFarwingBirdPawn* Bird, const FVector& At, const FString& Label, const FLinearColor& C, bool bAbove);
	void DrawHelp();
	void DrawMenu();
	void HandleMenuInput();

	void Text(const FString& S, float X, float Y, float Size, const FLinearColor& Color, float AlignX = 0.f, bool bBold = false);
	void Box(float X, float Y, float W, float H, const FLinearColor& Color);
	void Bracket(float X, float Y, float R, const FLinearColor& Color);

	UPROPERTY(Transient) TObjectPtr<AFarwingEnvironment> Env;
	UPROPERTY(Transient) TObjectPtr<AFarwingPrey> Prey;
	UPROPERTY(Transient) TObjectPtr<AFarwingNest> Nest;
	UPROPERTY(Transient) TObjectPtr<AFarwingChallenges> Challenges;
	bool bShowChallenges = false;
	float U = 1.f;   // Maßstab relativ zu 1080p
	float VarioSmooth = 0.f;
	bool bMenuOpen = false;
	int32 MenuIndex = 0;
};
