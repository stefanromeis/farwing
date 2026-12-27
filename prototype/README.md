# Farwing – Steuerungs-Prototyp

Browser-Prototyp, um Kopf-, Arm- und Tastatursteuerung für einen Falken über der Wüste zu testen, bevor es in Unreal Engine 5 weitergeht.

## Starten

```bash
python3 -m http.server 8080 --directory prototype
```

Dann **http://localhost:8080** in Chrome oder Safari öffnen (Kamerazugriff braucht `localhost`).

## Steuerung

| Modus | Bedienung |
|---|---|
| **Kopf** | neigen/drehen = Kurve · nicken = sinken/steigen · Mund öffnen = Flügelschlag |
| **Tastatur / Trackpad** | W/S nicken · A/D rollen · Leertaste schlagen · Shift Sturzflug · Zeiger lenkt, Klick schlägt (M an/aus) |
| **Arme + Kopf** | Arme ausbreiten = gleiten · kippen = Kurve · schlagen = Auftrieb · anlegen = Sturzflug · Kopf = steigen/sinken |

Weitere Tasten: `1/2/3` Modus · `O` Einstellungen · `+/−` Kopf-Empfindlichkeit · `,/.` Arm-Empfindlichkeit · `C` kalibrieren · `Q/E` umschauen · `P` Wetter wechseln · `T` Tageszeit · `V` Vario · `F` Falkenruf · `R` Reset · `H` HUD · `Esc` Menü

Das Einstellungs-Panel (`O` oder ⚙︎) lässt sich jederzeit öffnen, auch während du fliegst. Die Einstellungen werden im Browser gespeichert. Unter „Kopf drehen“ wählst du, ob Drehen mitlenkt oder du dich damit umschaust.

## Was drin ist

- Endlose prozedurale Wüste: Querdünen (Form folgt der Windrichtung), Tafelberge mit Gesteinsschichten, Sandrippel
- Flüsse und Oasen-Seen mit Ufergrün, Palmen und spiegelndem Wasser
- Ziel: Falkennester auf Tafelbergen finden (goldener Lichtschein und Kompass) und dort landen
- Vogelschwärme, die Wasserstellen anfliegen. Wer mitfliegt, bekommt etwas Auftrieb
- Wetterlagen: Klar, Quellwolken, Bewölkt, Regenschauer, Gewitter (Blitz und Donner), Sandsturm. Sie wechseln automatisch oder per Taste
- Quellwolken bilden sich über Thermik, Wolkenschatten ziehen über den Boden, und in Wolken wird die Sicht weiß
- Energiebasiertes Flugmodell: Gleitzahl ~11, Strömungsabriss, Sturzflug bis ~400 km/h. Thermik hängt von Sonne und Bewölkung ab
- Prozeduraler Sound: Fahrtwind, Wüstenwind, Regen, Donner, Flügelschläge, Wasser, Vario
- MediaPipe Face und Pose Landmarker, lokal im Browser, mit One-Euro-Filter und Kalibrierung

## Dateien

`js/world.js` Höhenfeld, Wind, Thermik · `js/terrain.js` Kachel-Terrain · `js/environment.js` Himmel, Licht, Nebel, Staub · `js/flight.js` Flugmodell · `js/falcon.js` Falkenmodell · `js/tracking.js` Kamera-Tracking · `js/input.js` Eingaben zusammenführen · `js/audio.js` Sound · `js/weather.js` Wetter, Wolken, Regen · `js/nests.js` Nester · `js/flocks.js` Vogelschwärme
