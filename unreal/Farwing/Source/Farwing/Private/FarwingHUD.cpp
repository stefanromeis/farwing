#include "FarwingHUD.h"
#include "FarwingPrey.h"
#include "FarwingNest.h"
#include "FarwingChallenges.h"
#include "FarwingBirdPawn.h"
#include "FarwingEnvironment.h"
#include "FarwingSettings.h"

#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"
#include "Kismet/GameplayStatics.h"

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
	if (!Prey)
	{
		if (TActorIterator<AFarwingPrey> It(GetWorld()); It) Prey = *It;
	}
	if (!Nest)
	{
		if (TActorIterator<AFarwingNest> It(GetWorld()); It) Nest = *It;
	}
	if (!Challenges)
	{
		if (TActorIterator<AFarwingChallenges> It(GetWorld()); It) Challenges = *It;
	}

	HandleMenuInput();
	const AFarwingBirdPawn* Bird = Cast<AFarwingBirdPawn>(GetOwningPawn());
	if (!Bird) return;
	if (Bird->IsPhotoMode())
	{
		// Fotomodus: Bild frei, nur anfangs ein Hinweis
		FLinearColor C = Ink; C.A = Bird->GetPhotoHintAlpha();
		if (C.A > 0.f) Text(TEXT("Fotomodus – Maus/Pfeile drehen, W S Abstand, Q E Höhe, Enter Foto, P zurück"), Canvas->ClipX * 0.5f, Canvas->ClipY - 60.f * U, 18.f, C, 0.5f, true);
		return;
	}
	if (PlayerOwner && PlayerOwner->WasInputKeyJustPressed(EKeys::J)) bShowChallenges = !bShowChallenges;
	if (bMenuOpen)
	{
		DrawMenu();
		return;
	}
	if (bShowFlightData && FFarwingSettings::Get().bShowHud)
	{
		DrawCompass(Bird);
		DrawFlightPanel(Bird);
		DrawTopInfo(Bird);
	}
	DrawHunt(Bird);
	DrawStatus(Bird);
	if (Bird->IsHelpVisible()) DrawHelp();
	if (bShowChallenges) DrawChallenges();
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

void AFarwingHUD::Bracket(float X, float Y, float R, const FLinearColor& Color)
{
	// vier Eckwinkel um einen Punkt
	const float L = R * 0.45f, T = FMath::Max(1.5f * U, 1.f);
	for (int32 sx = -1; sx <= 1; sx += 2)
		for (int32 sy = -1; sy <= 1; sy += 2)
		{
			const float Cx = X + sx * R, Cy = Y + sy * R;
			Box(sx < 0 ? Cx : Cx - L, Cy - T * 0.5f, L, T, Color);
			Box(Cx - T * 0.5f, sy < 0 ? Cy : Cy - L, T, L, Color);
		}
}

void AFarwingHUD::DrawHunt(const AFarwingBirdPawn* Bird)
{
	if (!Prey) return;
	const FLinearColor Warm(1.f, 0.62f, 0.25f, 1.f);
	// Zielmarken im Bild: Falkenaugen sehen Tauben auf große Entfernung – hier hilft ein Punkt je Taube,
	// die nächste bekommt einen Rahmen, der sich beim Näherkommen zusammenzieht
	const int32 Assist = FFarwingSettings::Get().HuntAssist;
	if (FFarwingSettings::Get().bShowHud && Assist >= 2 && !Prey->IsCarrying() && !Bird->IsGrounded())
	{
		TArray<FVector> Pts;
		Prey->GetVisibleBirds(Bird->GetActorLocation(), 600.f, Pts);
		int32 Nearest = INDEX_NONE; float NearD = 1e12f;
		for (int32 i = 0; i < Pts.Num(); ++i)
		{
			const float D = FVector::DistSquared(Pts[i], Bird->GetActorLocation());
			if (D < NearD) { NearD = D; Nearest = i; }
		}
		for (int32 i = 0; i < Pts.Num(); ++i)
		{
			const FVector S = Project(Pts[i]);
			if (S.Z <= 0.f || S.X < 0.f || S.Y < 0.f || S.X > Canvas->ClipX || S.Y > Canvas->ClipY) continue;
			const float DM = FMath::Sqrt(FVector::DistSquared(Pts[i], Bird->GetActorLocation())) / 100.f;
			FLinearColor C = Warm; C.A = FMath::GetMappedRangeValueClamped(FVector2D(600.f, 150.f), FVector2D(0.45f, 0.9f), DM);
			if (DM > 12.f) Box(S.X - 2.f * U, S.Y - 2.f * U, 4.f * U, 4.f * U, C);
			if (i == Nearest && DM < 250.f)
			{
				const float R = FMath::GetMappedRangeValueClamped(FVector2D(250.f, 5.f), FVector2D(34.f, 14.f), DM) * U;
				FLinearColor Cb = Warm; Cb.A = DM < 30.f ? 1.f : 0.75f;
				Bracket(S.X, S.Y, R, Cb);
				Text(FString::Printf(TEXT("%.0f m"), DM), S.X, S.Y + R + 4.f * U, 12.f, Cb, 0.5f);
			}
		}
	}
	// Hunger und Beute oben links, unter dem Steuerungsmodus
	if (bShowFlightData && FFarwingSettings::Get().bShowHud)
	{
		const float X = 36.f * U, Y = 58.f * U, W = 140.f * U;
		const float Hu = Prey->GetHunger();
		Text(TEXT("HUNGER"), X, Y, 13.f, Dim);
		Box(X + 70.f * U, Y + 4.f * U, W, 8.f * U, FLinearColor(1.f, 1.f, 1.f, 0.12f));
		Box(X + 70.f * U, Y + 4.f * U, W * Hu, 8.f * U, Hu > 0.8f ? Down : Warm);
		Text(FString::Printf(TEXT("BEUTE  %d"), Prey->GetCatches()), X, Y + 20.f * U, 13.f, Dim);
		if (Nest && Nest->IsReady())
		{
			if (Nest->HasChicks())
			{
				const float Ch = Nest->GetChickHunger();
				Text(TEXT("JUNGE"), X, Y + 40.f * U, 13.f, Dim);
				Box(X + 70.f * U, Y + 44.f * U, W, 8.f * U, FLinearColor(1.f, 1.f, 1.f, 0.12f));
				Box(X + 70.f * U, Y + 44.f * U, W * Ch, 8.f * U, Ch > 0.8f ? Down : FLinearColor(0.95f, 0.9f, 0.75f, 1.f));
				Text(FString::Printf(TEXT("%d/%d"), Nest->GetFeedings(), Nest->FeedingsToFledge), X + 78.f * U + W, Y + 40.f * U, 13.f, Dim);
			}
			else Text(TEXT("HORST  leer – neues Gelege folgt"), X, Y + 40.f * U, 13.f, Dim);
			// Horst am Kompass (im Kompassband oben, hell)
			const float DistM = FVector::Dist(Nest->GetNestCm(), Bird->GetActorLocation()) / 100.f;
			if (Assist >= 1 && DistM > 30.f)
			{
				CompassMark(Bird, Nest->GetNestCm(), FString::Printf(TEXT("Horst %.0f m"), DistM), FLinearColor(0.95f, 0.92f, 0.8f, 1.f), false);
			}
		}
		if (Challenges)
		{
			FVector R;
			if (Challenges->GetNextRingCm(R))
			{
				const float DistM = FVector::Dist(R, Bird->GetActorLocation()) / 100.f;
				if (Challenges->IsCourseRunning() || DistM < 1200.f)
				{
					CompassMark(Bird, R, FString::Printf(TEXT("Ring %d/%d  %.0f m"), Challenges->GetNextRing() + 1, Challenges->GetRingCount(), DistM), FLinearColor(1.f, 0.85f, 0.3f, 1.f), false);
				}
			}
			if (Challenges->IsCourseRunning())
			{
				const float T = Challenges->GetCourseTime();
				Text(FString::Printf(TEXT("Ringflug  %d/%d   %d:%04.1f%s"), Challenges->GetNextRing(), Challenges->GetRingCount(), FMath::FloorToInt32(T / 60.f), FMath::Fmod(T, 60.f),
					Challenges->GetBestTime() > 0.f ? *FString::Printf(TEXT("   Bestzeit %.1f s"), Challenges->GetBestTime()) : TEXT("")),
					Canvas->ClipX * 0.5f, 150.f * U, 20.f, FLinearColor(1.f, 0.85f, 0.3f, 1.f), 0.5f, true);
			}
		}

		// Schwarm-Hinweis am Kompass
		FVector At; bool bFlee = false;
		if (Assist >= 1 && Prey->GetNearestFlock(Bird->GetActorLocation(), At, bFlee) && !Prey->IsCarrying())
		{
			const float Cx = Canvas->ClipX * 0.5f, Cy = 34.f * U, HalfW = 300.f * U, Span = 70.f;
			const FVector To = At - Bird->GetActorLocation();
			const float Rel = WrapDeg(FMath::RadiansToDegrees(FMath::Atan2(To.Y, To.X)) - Bird->GetHeadingDeg());
			const float Mx = Cx + FMath::Clamp(Rel, -Span, Span) * HalfW / Span;
			const float DzM = To.Z / 100.f;
			const FString Mark = FMath::Abs(Rel) > Span ? (Rel < 0.f ? TEXT("◀") : TEXT("▶")) : TEXT("▼");
			Text(Mark, Mx, Cy - 26.f * U, 16.f, Warm, 0.5f, true);
			Text(FString::Printf(TEXT("%s %.0f m, %.0f m %s"), bFlee ? TEXT("Tauben fliehen") : TEXT("Tauben"), To.Size() / 100.f,
				FMath::Abs(DzM), DzM >= 0.f ? TEXT("höher") : TEXT("tiefer")), Mx, Cy - 44.f * U, 13.f, Warm, 0.5f);
		}
	}
	// Fang- und Fressmeldung groß in der Mitte
	float A = 0.f;
	const FString M = Prey->GetMessage(A);
	if (!M.IsEmpty())
	{
		FLinearColor C = Warm; C.A = A;
		Text(M, Canvas->ClipX * 0.5f, Canvas->ClipY * 0.3f, 34.f, C, 0.5f, true);
	}
	if (Challenges)
	{
		const FString Tst = Challenges->GetToast(A);
		if (!Tst.IsEmpty())
		{
			FLinearColor C(1.f, 0.85f, 0.3f, A);
			Text(Tst, Canvas->ClipX * 0.5f, Canvas->ClipY * 0.22f, 24.f, C, 0.5f, true);
		}
	}
}

void AFarwingHUD::CompassMark(const AFarwingBirdPawn* Bird, const FVector& At, const FString& Label, const FLinearColor& C, bool bAbove)
{
	const float Cx = Canvas->ClipX * 0.5f, Cy = 34.f * U, HalfW = 300.f * U, Span = 70.f;
	const FVector To = At - Bird->GetActorLocation();
	const float Rel = WrapDeg(FMath::RadiansToDegrees(FMath::Atan2(To.Y, To.X)) - Bird->GetHeadingDeg());
	const float Mx = Cx + FMath::Clamp(Rel, -Span, Span) * HalfW / Span;
	const FString Mark = FMath::Abs(Rel) > Span ? (Rel < 0.f ? TEXT("◀") : TEXT("▶")) : TEXT("◆");
	Text(Mark, Mx, Cy + 2.f * U, 12.f, C, 0.5f, true);
	Text(Label, Mx, Cy + 86.f * U, 12.f, C, 0.5f);
}

void AFarwingHUD::DrawChallenges()
{
	if (!Challenges) return;
	const TArray<AFarwingChallenges::FEntry>& E = Challenges->GetEntries();
	const float W = 620.f * U, LineH = 34.f * U;
	const float H = (E.Num() + 1) * LineH + 40.f * U;
	const float X = (Canvas->ClipX - W) * 0.5f, Y = Canvas->ClipY * 0.5f - H * 0.5f;
	Box(X, Y, W, H, Panel);
	Text(FString::Printf(TEXT("HERAUSFORDERUNGEN  %d/%d"), Challenges->NumDone(), E.Num()), X + W * 0.5f, Y + 14.f * U, 22.f, Ink, 0.5f, true);
	for (int32 i = 0; i < E.Num(); ++i)
	{
		const float Ly = Y + 30.f * U + (i + 1) * LineH;
		const FLinearColor C = E[i].bDone ? Up : Ink;
		Text(E[i].bDone ? TEXT("●") : TEXT("○"), X + 24.f * U, Ly, 18.f, C, 0.f, true);
		Text(E[i].Title, X + 54.f * U, Ly, 17.f, C, 0.f, E[i].bDone);
		Text(E[i].Hint, X + W - 24.f * U, Ly + 3.f * U, 13.f, Dim, 1.f);
	}
}

void AFarwingHUD::DrawStatus(const AFarwingBirdPawn* Bird)
{
	FString Msg;
	FLinearColor C = Ink;
	const FFarwingThermalSample T = Bird->GetThermal();
	if (Prey && Prey->IsRavenChase()) { Msg = TEXT("Raben! Schneller fliegen, um sie abzuschütteln"); C = Down; }
	else if (Prey && Prey->IsCarrying())
	{
		if (Bird->IsGrounded()) Msg = FString::Printf(TEXT("Fressen … %.0f %%"), Prey->GetEatProgress() * 100.f);
		else if (Nest && Nest->HasChicks()) Msg = TEXT("Beute in den Fängen – zum Horst bringen oder landen und fressen");
		else Msg = TEXT("Beute in den Fängen – lande zum Fressen");
		C = FLinearColor(1.f, 0.62f, 0.25f, 1.f);
	}
	else if (Bird->IsGrounded() && Bird->GetTakeoffGesture() > 0.f) Msg = FString::Printf(TEXT("Startgeste … %.0f %%"), FMath::Min(Bird->GetTakeoffGesture(), 1.f) * 100.f);
	else if (Prey && Prey->GetHunger() > 0.85f && !Bird->IsGrounded()) { Msg = TEXT("Hungrig – such Tauben"); C = Down; }
	else if (Bird->IsGrounded()) Msg = Bird->IsTrackerConnected()
		? TEXT("Gelandet – Mund öffnen oder Kopf 1 s in den Nacken legen zum Starten")
		: TEXT("Gelandet – W S laufen, A D drehen, Leertaste zum Starten");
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
		TEXT("Jagd: Tauben (orange) schlagen, Beute zum Horst (◆) bringen"),
		TEXT("F – Falkenruf     M – Einstellungen     H – Hilfe ein/aus"),
		TEXT("J – Herausforderungen     P – Fotomodus"),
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

// ---------------------------------------------------------------- Einstellungsmenü

namespace
{
	/** Ein Menüeintrag: Name, Wert als Text, Änderung um ±1 Schritt */
	struct FMenuItem
	{
		const TCHAR* Section;
		const TCHAR* Label;
		TFunction<FString()> Value;
		TFunction<void(int32)> Change;
	};

	void Step(float& V, int32 Dir, float StepSize, float Min, float Max)
	{
		V = FMath::Clamp(FMath::RoundToFloat((V + Dir * StepSize) / StepSize) * StepSize, Min, Max);
	}

	TArray<FMenuItem> MenuItems()
	{
		FFarwingSettings& S = FFarwingSettings::Get();
		auto OnOff = [](bool b) { return FString(b ? TEXT("an") : TEXT("aus")); };
		auto Pct = [](float v) { return FString::Printf(TEXT("%.0f %%"), v * 100.f); };
		static const TCHAR* QualityNames[] = { TEXT("Niedrig"), TEXT("Mittel"), TEXT("Hoch"), TEXT("Episch") };
		static const float DayLengths[] = { 0.f, 24.f, 48.f, 96.f, 192.f };
		static const TCHAR* AssistNames[] = { TEXT("aus"), TEXT("dezent"), TEXT("voll") };
		static const float HungerSteps[] = { 0.f, 6.f, 12.f, 24.f };
		return {
			{ TEXT("Steuerung"), TEXT("Empfindlichkeit"), [&S, Pct] { return Pct(S.SteerSensitivity); }, [&S](int32 d) { Step(S.SteerSensitivity, d, 0.1f, 0.5f, 2.f); } },
			{ nullptr, TEXT("Höhenruder umkehren"), [&S, OnOff] { return OnOff(S.bInvertPitch); }, [&S](int32) { S.bInvertPitch = !S.bInvertPitch; } },
			{ TEXT("Kamera"), TEXT("Abstand"), [&S, Pct] { return Pct(S.CameraDistance); }, [&S](int32 d) { Step(S.CameraDistance, d, 0.1f, 0.6f, 1.8f); } },
			{ nullptr, TEXT("Bildwinkel"), [&S] { return FString::Printf(TEXT("%.0f°"), S.FieldOfView); }, [&S](int32 d) { Step(S.FieldOfView, d, 5.f, 55.f, 100.f); } },
			{ nullptr, TEXT("Nachziehen"), [&S, Pct] { return Pct(S.CameraSmoothing); }, [&S](int32 d) { Step(S.CameraSmoothing, d, 0.1f, 0.3f, 2.f); } },
			{ TEXT("Bild"), TEXT("Farbsättigung"), [&S, Pct] { return Pct(S.Saturation); }, [&S](int32 d) { Step(S.Saturation, d, 0.05f, 0.6f, 1.8f); } },
			{ nullptr, TEXT("Helligkeit"), [&S] { return FString::Printf(TEXT("%+.2f"), S.Brightness); }, [&S](int32 d) { Step(S.Brightness, d, 0.25f, -1.5f, 1.5f); } },
			{ nullptr, TEXT("Grafikqualität"), [&S] { return FString(QualityNames[S.Quality]); }, [&S](int32 d) { S.Quality = FMath::Clamp(S.Quality + d, 0, 3); S.ApplyQuality(); } },
			{ nullptr, TEXT("Fluganzeige"), [&S, OnOff] { return OnOff(S.bShowHud); }, [&S](int32) { S.bShowHud = !S.bShowHud; } },
			{ nullptr, TEXT("Strömungslinien"), [&S, OnOff] { return OnOff(S.bWingTrails); }, [&S](int32) { S.bWingTrails = !S.bWingTrails; } },
			{ nullptr, TEXT("Pflanzen"), [&S, OnOff] { return OnOff(S.bVegetation); }, [&S](int32) { S.bVegetation = !S.bVegetation; } },
			{ TEXT("Ton"), TEXT("Lautstärke"), [&S, Pct] { return Pct(S.Volume); }, [&S](int32 d) { Step(S.Volume, d, 0.1f, 0.f, 1.f); } },
			{ nullptr, TEXT("Vario-Piepen"), [&S, OnOff] { return OnOff(S.bVario); }, [&S](int32) { S.bVario = !S.bVario; } },
			{ TEXT("Jagd"), TEXT("Jagdhilfe"), [&S] { return FString(AssistNames[S.HuntAssist]); }, [&S](int32 d) { S.HuntAssist = FMath::Clamp(S.HuntAssist + d, 0, 2); } },
			{ nullptr, TEXT("Wendigkeit der Beute"), [&S, Pct] { return Pct(S.PreyAgility); }, [&S](int32 d) { Step(S.PreyAgility, d, 0.1f, 0.5f, 1.5f); } },
			{ nullptr, TEXT("Hunger"), [&S] { return S.HungerMinutes <= 0.f ? FString(TEXT("aus")) : FString::Printf(TEXT("satt für %.0f min"), S.HungerMinutes); },
				[&S](int32 d)
				{
					int32 i = 0;
					while (i < 3 && HungerSteps[i] < S.HungerMinutes - 0.5f) ++i;
					S.HungerMinutes = HungerSteps[FMath::Clamp(i + d, 0, 3)];
				} },
			{ TEXT("Welt"), TEXT("Tageslänge"), [&S] { return S.DayLengthMinutes <= 0.f ? FString(TEXT("Zeit steht")) : FString::Printf(TEXT("%.0f min"), S.DayLengthMinutes); },
				[&S](int32 d)
				{
					int32 i = 0;
					while (i < 4 && DayLengths[i] < S.DayLengthMinutes - 0.5f) ++i;
					S.DayLengthMinutes = DayLengths[FMath::Clamp(i + d, 0, 4)];
				} },
			{ nullptr, TEXT("Wetterwechsel"), [&S, OnOff] { return OnOff(S.bAutoWeather); }, [&S](int32) { S.bAutoWeather = !S.bAutoWeather; } },
		};
	}
}

void AFarwingHUD::SetMenuOpen(bool bOpen, bool bPause)
{
	if (bMenuOpen == bOpen) return;
	bMenuOpen = bOpen;
	if (bPause || !bOpen) UGameplayStatics::SetGamePaused(this, bOpen && bPause);
	if (!bOpen) FFarwingSettings::Get().Save();
}

void AFarwingHUD::HandleMenuInput()
{
	APlayerController* PC = PlayerOwner;
	if (!PC) return;
	if (PC->WasInputKeyJustPressed(EKeys::M)) SetMenuOpen(!bMenuOpen);
	if (!bMenuOpen) return;
	const int32 Num = MenuItems().Num();
	auto Pressed = [PC](const FKey& A, const FKey& B) { return PC->WasInputKeyJustPressed(A) || PC->WasInputKeyJustPressed(B); };
	if (Pressed(EKeys::Up, EKeys::W) || PC->WasInputKeyJustPressed(EKeys::Gamepad_DPad_Up)) MenuIndex = (MenuIndex + Num - 1) % Num;
	if (Pressed(EKeys::Down, EKeys::S) || PC->WasInputKeyJustPressed(EKeys::Gamepad_DPad_Down)) MenuIndex = (MenuIndex + 1) % Num;
	int32 Dir = 0;
	if (Pressed(EKeys::Left, EKeys::A) || PC->WasInputKeyJustPressed(EKeys::Gamepad_DPad_Left)) Dir = -1;
	if (Pressed(EKeys::Right, EKeys::D) || Pressed(EKeys::Enter, EKeys::SpaceBar) || PC->WasInputKeyJustPressed(EKeys::Gamepad_DPad_Right)) Dir = 1;
	if (Dir != 0) MenuItems()[MenuIndex].Change(Dir);
	if (PC->WasInputKeyJustPressed(EKeys::BackSpace) || PC->WasInputKeyJustPressed(EKeys::Gamepad_FaceButton_Right)) SetMenuOpen(false);
}

void AFarwingHUD::DrawMenu()
{
	const TArray<FMenuItem> Items = MenuItems();
	int32 Sections = 0;
	for (const FMenuItem& I : Items) Sections += I.Section ? 1 : 0;
	const float W = 620.f * U, RowH = 34.f * U, SecH = 40.f * U;
	const float H = 100.f * U + Items.Num() * RowH + Sections * SecH + 50.f * U;
	const float X = (Canvas->ClipX - W) * 0.5f, Y = (Canvas->ClipY - H) * 0.5f;
	Box(0.f, 0.f, Canvas->ClipX, Canvas->ClipY, FLinearColor(0.f, 0.f, 0.f, 0.25f));
	Box(X, Y, W, H, FLinearColor(0.02f, 0.015f, 0.01f, 0.72f));
	Text(TEXT("EINSTELLUNGEN"), X + W * 0.5f, Y + 22.f * U, 26.f, Ink, 0.5f, true);

	float Ry = Y + 70.f * U;
	for (int32 i = 0; i < Items.Num(); ++i)
	{
		const FMenuItem& I = Items[i];
		if (I.Section)
		{
			Ry += 10.f * U;
			Text(FString(I.Section).ToUpper(), X + 36.f * U, Ry + 6.f * U, 13.f, ThermalBlue, 0.f, true);
			Ry += SecH - 10.f * U;
		}
		const bool bSel = i == MenuIndex;
		if (bSel) Box(X + 20.f * U, Ry - 2.f * U, W - 40.f * U, RowH, FLinearColor(1.f, 0.9f, 0.7f, 0.14f));
		Text(I.Label, X + 48.f * U, Ry + 4.f * U, 17.f, bSel ? Ink : Dim);
		const FString V = bSel ? FString::Printf(TEXT("◀  %s  ▶"), *I.Value()) : I.Value();
		Text(V, X + W - 48.f * U, Ry + 4.f * U, 17.f, bSel ? Ink : Dim, 1.f, bSel);
		Ry += RowH;
	}
	Text(TEXT("↑ ↓ auswählen     ← → ändern     M schließen"), X + W * 0.5f, Y + H - 40.f * U, 14.f, Dim, 0.5f);
}
