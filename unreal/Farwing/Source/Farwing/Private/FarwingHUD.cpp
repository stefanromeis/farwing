#include "FarwingHUD.h"
#include "FarwingBirdPawn.h"
#include "FarwingEnvironment.h"

#include "CanvasItem.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/Font.h"
#include "EngineUtils.h"

namespace
{
	const FLinearColor Ink(1.f, 0.93f, 0.82f, 0.95f);
	const FLinearColor Dim(1.f, 0.93f, 0.82f, 0.55f);
	const FLinearColor Panel(0.02f, 0.015f, 0.01f, 0.38f);
	const FLinearColor ThermalBlue(0.55f, 0.85f, 1.f, 1.f);
	const FLinearColor Up(0.45f, 0.95f, 0.55f, 0.95f);
	const FLinearColor Down(1.f, 0.55f, 0.35f, 0.95f);

	const TCHAR* CompassLabel(int32 Deg)
	{
		switch ((Deg % 360 + 360) % 360)
		{
		case 0: return TEXT("N"); case 45: return TEXT("NO"); case 90: return TEXT("O"); case 135: return TEXT("SO");
		case 180: return TEXT("S"); case 225: return TEXT("SW"); case 270: return TEXT("W"); case 315: return TEXT("NW");
		default: return nullptr;
		}
	}

	float WrapDeg(float D) { return FMath::Fmod(D + 540.f, 360.f) - 180.f; }
}

void AFarwingHUD::Text(const FString& S, float X, float Y, float Size, const FLinearColor& Color, float AlignX, bool bBold)
{
	UFont* Font = bBold ? GEngine->GetLargeFont() : GEngine->GetMediumFont();
	if (!Font || !Canvas) return;
	const float Scale = Size * U / Font->GetMaxCharHeight();
	float W = 0.f, H = 0.f;
	Canvas->StrLen(Font, S, W, H);
	FCanvasTextItem Item(FVector2D(X - W * Scale * AlignX, Y), FText::FromString(S), Font, Color);
	Item.Scale = FVector2D(Scale, Scale);
	Item.EnableShadow(FLinearColor(0.f, 0.f, 0.f, 0.6f), FVector2D(1.5f * U, 1.5f * U));
	Canvas->DrawItem(Item);
}

void AFarwingHUD::Box(float X, float Y, float W, float H, const FLinearColor& Color)
{
	FCanvasTileItem Tile(FVector2D(X, Y), FVector2D(W, H), Color);
	Tile.BlendMode = SE_BLEND_Translucent;
	Canvas->DrawItem(Tile);
}

void AFarwingHUD::DrawHUD()
{
	Super::DrawHUD();
	if (!Canvas || !GEngine) return;
	U = Canvas->ClipY / 1080.f;
	if (!Env)
	{
		if (TActorIterator<AFarwingEnvironment> It(GetWorld()); It) Env = *It;
	}

	const AFarwingBirdPawn* Bird = Cast<AFarwingBirdPawn>(GetOwningPawn());
	if (!Bird) return;
	if (bShowFlightData)
	{
		DrawCompass(Bird);
		DrawFlightPanel(Bird);
		DrawTopInfo(Bird);
	}
	DrawStatus(Bird);
	if (Bird->IsHelpVisible()) DrawHelp();
}

void AFarwingHUD::DrawCompass(const AFarwingBirdPawn* Bird)
{
	const float Cx = Canvas->ClipX * 0.5f, Y = 34.f * U, HalfW = 300.f * U, Span = 70.f;   // ±70° sichtbar
	const float PxPerDeg = HalfW / Span;
	const float Heading = Bird->GetHeadingDeg();
	Box(Cx - HalfW - 12.f * U, Y - 8.f * U, 2.f * HalfW + 24.f * U, 52.f * U, Panel);

	const int32 First = FMath::FloorToInt32((Heading - Span) / 5.f) * 5;
	for (int32 D = First; D <= Heading + Span; D += 5)
	{
		const float X = Cx + WrapDeg(D - Heading) * PxPerDeg;
		if (FMath::Abs(X - Cx) > HalfW) continue;
		const float Fade = 1.f - FMath::Square((X - Cx) / HalfW);
		const bool bMajor = D % 15 == 0;
		FLinearColor C = Ink; C.A *= Fade;
		Box(X - 0.75f * U, Y, 1.5f * U, (bMajor ? 12.f : 6.f) * U, C);
		if (const TCHAR* L = CompassLabel(D)) Text(L, X, Y + 13.f * U, 20.f, C, 0.5f, true);
		else if (bMajor) { FLinearColor Cd = Dim; Cd.A *= Fade; Text(FString::FromInt(((D % 360) + 360) % 360), X, Y + 16.f * U, 13.f, Cd, 0.5f); }
	}
	Box(Cx - 1.f * U, Y - 8.f * U, 2.f * U, 22.f * U, FLinearColor(1.f, 0.75f, 0.3f, 1.f));   // Kurs-Strich

	// Hinweis auf den nächsten kräftigen Thermikbart
	const FFarwingThermalSample T = Bird->GetThermal();
	if (T.bHasNearest)
	{
		const FVector To = T.NearestCm - Bird->GetActorLocation();
		const float DistM = To.Size2D() / 100.f;
		if (DistM > 25.f)
		{
			const float Bearing = FMath::RadiansToDegrees(FMath::Atan2(To.Y, To.X));
			const float Rel = WrapDeg(Bearing - Heading);
			const float X = Cx + FMath::Clamp(Rel, -Span, Span) * PxPerDeg;
			const FString Mark = FMath::Abs(Rel) > Span ? (Rel < 0.f ? TEXT("◀") : TEXT("▶")) : TEXT("▲");
			Text(Mark, X, Y + 46.f * U, 16.f, ThermalBlue, 0.5f, true);
			Text(FString::Printf(TEXT("Thermik %.0f m"), DistM), X, Y + 66.f * U, 13.f, ThermalBlue, 0.5f);
		}
	}
}

void AFarwingHUD::DrawFlightPanel(const AFarwingBirdPawn* Bird)
{
	const float X = 36.f * U, H = 168.f * U, W = 300.f * U, Y = Canvas->ClipY - H - 36.f * U;
	Box(X, Y, W, H, Panel);

	auto Row = [&](int32 i, const TCHAR* Label, const FString& Value, const TCHAR* Unit)
	{
		const float Ry = Y + 16.f * U + i * 48.f * U;
		Text(Label, X + 18.f * U, Ry + 10.f * U, 13.f, Dim);
		Text(Value, X + 170.f * U, Ry, 30.f, Ink, 1.f, true);
		Text(Unit, X + 178.f * U, Ry + 12.f * U, 14.f, Dim);
	};
	Row(0, TEXT("HÖHE"), FString::Printf(TEXT("%.0f"), Bird->GetHeightAboveGroundM()), TEXT("m"));
	Row(1, TEXT("TEMPO"), FString::Printf(TEXT("%.0f"), Bird->GetSpeedMS() * 3.6f), TEXT("km/h"));
	Row(2, TEXT("WIND"), FString::Printf(TEXT("%.0f"), Bird->GetWindSpeedMS() * 3.6f), TEXT("km/h"));

	// Variometer: senkrechter Balken, ±5 m/s
	VarioSmooth = FMath::FInterpTo(VarioSmooth, Bird->GetClimbRateMS(), GetWorld()->GetDeltaSeconds(), 4.f);
	const float Bx = X + W - 44.f * U, By = Y + 18.f * U, Bh = H - 52.f * U, Mid = By + Bh * 0.5f;
	Box(Bx, By, 12.f * U, Bh, FLinearColor(1.f, 1.f, 1.f, 0.12f));
	const float Fill = FMath::Clamp(VarioSmooth / 5.f, -1.f, 1.f) * Bh * 0.5f;
	Box(Bx, Fill > 0.f ? Mid - Fill : Mid, 12.f * U, FMath::Abs(Fill), Fill > 0.f ? Up : Down);
	Box(Bx - 4.f * U, Mid - 1.f * U, 20.f * U, 2.f * U, Ink);
	Text(FString::Printf(TEXT("%+.1f"), VarioSmooth), Bx + 6.f * U, Y + H - 28.f * U, 14.f, VarioSmooth >= 0.f ? Up : Down, 0.5f, true);
}

void AFarwingHUD::DrawTopInfo(const AFarwingBirdPawn* Bird)
{
	const FString Mode = Bird->ControlMode == EFarwingControlMode::Keyboard ? TEXT("Tastatur / Gamepad")
		: Bird->IsTrackerConnected() ? TEXT("● Kopfsteuerung aktiv") : TEXT("○ Tracker nicht verbunden – Tastatur aktiv");
	Text(Mode, 36.f * U, 30.f * U, 15.f, Bird->IsTrackerConnected() ? Up : Dim);

	if (Env)
	{
		const float Hours = Env->GetTimeOfDayH();
		const int32 H = FMath::FloorToInt32(Hours), M = FMath::FloorToInt32((Hours - H) * 60.f);
		const float Rx = Canvas->ClipX - 36.f * U;
		Text(FString::Printf(TEXT("%02d:%02d%s"), H, M, Env->IsTimeLapse() ? TEXT("  ▶▶") : TEXT("")), Rx, 24.f * U, 26.f, Ink, 1.f, true);
		Text(Env->GetWeatherName().ToString(), Rx, 58.f * U, 15.f, Dim, 1.f);
	}
}

void AFarwingHUD::DrawStatus(const AFarwingBirdPawn* Bird)
{
	FString Msg;
	FLinearColor C = Ink;
	const FFarwingThermalSample T = Bird->GetThermal();
	if (Bird->IsGrounded()) Msg = TEXT("Gelandet – Leertaste zum Starten");
	else if (Bird->GetTuck() > 0.5f) Msg = TEXT("Sturzflug");
	else if (T.LiftMS > 0.8f) { Msg = FString::Printf(TEXT("Thermik  +%.1f m/s – kreisen!"), T.LiftMS); C = ThermalBlue; }
	else if (Bird->GetUpdraftMS() > 0.8f) Msg = TEXT("Hangaufwind");
	else if (Bird->GetSpeedMS() < 8.5f) { Msg = TEXT("Zu langsam – nachdrücken oder schlagen"); C = Down; }
	if (!Msg.IsEmpty()) Text(Msg, Canvas->ClipX * 0.5f, Canvas->ClipY - 90.f * U, 22.f, C, 0.5f, true);
}

void AFarwingHUD::DrawHelp()
{
	static const TCHAR* Lines[] = {
		TEXT("Kopf neigen / W S – steigen und sinken"),
		TEXT("Kopf drehen / A D – Kurve fliegen"),
		TEXT("Leertaste – Flügelschlag     Shift – Sturzflug"),
		TEXT("Q E – umschauen     R – Neustart     Tab – Steuerung"),
		TEXT("[ ] – Uhrzeit     T – Zeitraffer     G – Wetter"),
		TEXT("Thermik (blauer Pfeil) – darin kreisen, um Höhe zu gewinnen"),
		TEXT("H – Hilfe ein/aus"),
	};
	const float W = 560.f * U, LineH = 30.f * U;
	const float H = (UE_ARRAY_COUNT(Lines) + 1) * LineH + 20.f * U;
	const float X = (Canvas->ClipX - W) * 0.5f, Y = Canvas->ClipY * 0.5f - H * 0.5f - 40.f * U;
	Box(X, Y, W, H, Panel);
	Text(TEXT("FARWING"), X + W * 0.5f, Y + 12.f * U, 24.f, Ink, 0.5f, true);
	for (int32 i = 0; i < UE_ARRAY_COUNT(Lines); ++i)
	{
		Text(Lines[i], X + 28.f * U, Y + 20.f * U + (i + 1) * LineH, 16.f, i == 5 ? ThermalBlue : Ink);
	}
}
