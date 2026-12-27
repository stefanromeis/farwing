# Farwing – Roadmap

## Jetzt
- Browser-Prototyp: Steuerung (Kopf, Tastatur/Trackpad, Arme + Kopf), Flugmodell, Wüste mit Wasser, Wetter, Nester, Schwärme ✔
- Unreal-Projekt anlegen, Tracker als Python-Programm bauen
- Erste Welt in UE5: Wüste mit Falke, in hoher Qualität

## Später

### Mehrere Vogelarten
Spielbar, mit eigenem Flugverhalten. Zum Beispiel:
- **Wanderfalke**: schnell, Sturzflug
- **Adler**: großer Segler, nutzt Thermik
- **Albatros**: Dynamic Soaring über dem Meer
- **Schwalbe**: wendig, Schlagflug
- **Eule**: leise, nachts

**So bauen wir es von Anfang an:** Ein Vogel ist ein Datensatz (in Unreal ein `PrimaryDataAsset`, z. B. `BirdDefinition`). Darin stehen Flugwerte wie Gleitzahl, Spannweite, Höchsttempo, Wendigkeit und Schlagkraft, dazu Modell, Animationen und Sounds. Das Flugmodell liest nur diese Werte. Ein neuer Vogel ist dann ein neuer Datensatz, kein neuer Code.

### Verschiedene Welten
Wüste, Alpental, Fjord oder Küste, Regenwald, Steppe mit Vogelzug.

**So bauen wir es:** Jede Welt ist ein eigenes Level mit World Partition und einer eigenen Welt-Beschreibung (Wetterlagen, Tageslauf, heimische Vögel, Ziele). Wetter, Wind und Thermik sind Systeme, die jede Welt nutzt.

### Aufgaben und Ziele
- Nester finden (gibt es im Prototyp schon)
- Landmarken entdecken, Höhenrekorde, Strecken nur mit Thermik
- Einem Schwarm auf der Zugroute folgen
- Beute jagen (optional, ruhig gehalten)

**So bauen wir es:** Aufgaben sind Datensätze mit Bedingungen wie „erreiche Ort X“, „lande bei Y“ oder „halte Höhe Z für N Sekunden“. Ein Aufgaben-System prüft sie, die Welt liefert nur die Orte.

### Fotos und Videos
- **Fotomodus**: Spiel pausieren, freie Kamera, Brennweite, Schärfentiefe und Belichtung einstellen, in hoher Auflösung speichern. Fotoaufgaben wie „fotografiere den Wasserfall bei Sonnenuntergang“ lassen sich mit Aufgaben verbinden.
- **Flug-Aufnahmen**: Jeder Flug wird mitgeschnitten (Position, Lage, Flügelschlag). Danach lässt er sich abspielen, aus anderen Kamerawinkeln ansehen und als Video exportieren, in Unreal mit dem Movie Render Queue.

**So bauen wir es:** Das Flugmodell gibt in jedem Bild einen kleinen, aufzeichenbaren Zustand aus. Damit sind spätere Wiedergaben und Videos ohne Umbau möglich.
