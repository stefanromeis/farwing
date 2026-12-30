#include "FarwingSettings.h"
#include "Farwing.h"

#include "GameFramework/GameUserSettings.h"
#include "Engine/Engine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

namespace
{
	FString SettingsFile() { return FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("FarwingSettings.ini")); }
}

FFarwingSettings& FFarwingSettings::Get()
{
	static FFarwingSettings Instance;
	static bool bLoaded = false;
	if (!bLoaded)
	{
		bLoaded = true;
		Instance.Load();
	}
	return Instance;
}

void FFarwingSettings::Save() const
{
	TArray<FString> Lines;
	auto F = [&Lines](const TCHAR* K, float V) { Lines.Add(FString::Printf(TEXT("%s=%g"), K, V)); };
	F(TEXT("SteerSensitivity"), SteerSensitivity);
	F(TEXT("InvertPitch"), bInvertPitch ? 1.f : 0.f);
	F(TEXT("CameraDistance"), CameraDistance);
	F(TEXT("FieldOfView"), FieldOfView);
	F(TEXT("CameraSmoothing"), CameraSmoothing);
	F(TEXT("ShowHud"), bShowHud ? 1.f : 0.f);
	F(TEXT("WingTrails"), bWingTrails ? 1.f : 0.f);
	F(TEXT("Vegetation"), bVegetation ? 1.f : 0.f);
	F(TEXT("Saturation"), Saturation);
	F(TEXT("Brightness"), Brightness);
	F(TEXT("Quality"), static_cast<float>(Quality));
	F(TEXT("DayLengthMinutes"), DayLengthMinutes);
	F(TEXT("AutoWeather"), bAutoWeather ? 1.f : 0.f);
	F(TEXT("Volume"), Volume);
	F(TEXT("Vario"), bVario ? 1.f : 0.f);
	F(TEXT("HuntAssist"), static_cast<float>(HuntAssist));
	F(TEXT("PreyAgility"), PreyAgility);
	F(TEXT("HungerMinutes"), HungerMinutes);
	FFileHelper::SaveStringArrayToFile(Lines, *SettingsFile());
}

void FFarwingSettings::Load()
{
	TArray<FString> Lines;
	if (!FFileHelper::LoadFileToStringArray(Lines, *SettingsFile())) return;
	TMap<FString, float> V;
	for (const FString& L : Lines)
	{
		FString K, Val;
		if (L.Split(TEXT("="), &K, &Val)) V.Add(K.TrimStartAndEnd(), FCString::Atof(*Val));
	}
	auto F = [&V](const TCHAR* K, float& Out) { if (const float* P = V.Find(K)) Out = *P; };
	auto B = [&V](const TCHAR* K, bool& Out) { if (const float* P = V.Find(K)) Out = *P > 0.5f; };
	F(TEXT("SteerSensitivity"), SteerSensitivity);
	B(TEXT("InvertPitch"), bInvertPitch);
	F(TEXT("CameraDistance"), CameraDistance);
	F(TEXT("FieldOfView"), FieldOfView);
	F(TEXT("CameraSmoothing"), CameraSmoothing);
	B(TEXT("ShowHud"), bShowHud);
	B(TEXT("WingTrails"), bWingTrails);
	B(TEXT("Vegetation"), bVegetation);
	F(TEXT("Volume"), Volume);
	B(TEXT("Vario"), bVario);
	F(TEXT("Saturation"), Saturation);
	F(TEXT("Brightness"), Brightness);
	float Q = static_cast<float>(Quality);
	F(TEXT("Quality"), Q);
	Quality = FMath::Clamp(FMath::RoundToInt32(Q), 0, 3);
	F(TEXT("DayLengthMinutes"), DayLengthMinutes);
	B(TEXT("AutoWeather"), bAutoWeather);
	float HA = static_cast<float>(HuntAssist);
	F(TEXT("HuntAssist"), HA);
	HuntAssist = FMath::Clamp(FMath::RoundToInt32(HA), 0, 2);
	F(TEXT("PreyAgility"), PreyAgility);
	F(TEXT("HungerMinutes"), HungerMinutes);
	UE_LOG(LogFarwing, Log, TEXT("Einstellungen aus %s geladen"), *SettingsFile());
}

void FFarwingSettings::ApplyQuality() const
{
	if (GEngine)
	{
		if (UGameUserSettings* S = GEngine->GetGameUserSettings())
		{
			S->SetOverallScalabilityLevel(Quality);
			S->ApplySettings(false);
		}
	}
}
