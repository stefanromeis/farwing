#pragma once

#include "CoreMinimal.h"

/**
 * Spieler-Einstellungen (Menü auf M). Werden in Saved/FarwingSettings.ini gespeichert und von Vogel,
 * Kamera, Umwelt, HUD und Vegetation jeden Frame gelesen, Änderungen wirken also sofort.
 */
struct FARWING_API FFarwingSettings
{
	// Steuerung
	float SteerSensitivity = 1.f;   // 0,5 … 2
	bool bInvertPitch = false;

	// Kamera
	float CameraDistance = 1.f;     // Faktor 0,6 … 1,8
	float FieldOfView = 70.f;       // Grad
	float CameraSmoothing = 1.f;    // 0,3 (straff) … 2 (weich)

	// Anzeige
	bool bShowHud = true;
	bool bWingTrails = true;
	bool bVegetation = true;
	float Saturation = 1.2f;        // 0,8 … 1,6
	float Brightness = 0.f;         // Belichtung in Blendenstufen, −1 … +1
	int32 Quality = 3;              // 0 Niedrig … 3 Episch

	// Ton
	float Volume = 0.8f;            // 0 … 1
	bool bVario = true;             // Piepen im Aufwind

	// Jagd
	int32 HuntAssist = 2;           // 0 aus, 1 dezent (nur Kompass), 2 voll (Zielmarken)
	float PreyAgility = 1.f;        // 0,5 (träge) … 1,5 (sehr wendig)
	float HungerMinutes = 12.f;     // 0 = kein Hunger

	// Welt
	float DayLengthMinutes = 96.f;  // 0 = Zeit steht
	bool bAutoWeather = true;

	static FFarwingSettings& Get();
	void Save() const;
	void Load();

	/** Grafikstufe an die Engine geben */
	void ApplyQuality() const;
};
