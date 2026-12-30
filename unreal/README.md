# Farwing – Unreal Engine 5

Hier entsteht das eigentliche Spiel.

## Projekt anlegen (einmalig)

1. Im Epic Games Launcher Unreal Engine 5 installieren (aktuelle 5.x-Version).
2. Neues Projekt: **Games → Blank**, Blueprint, Zielplattform Desktop, Qualität „Maximum“, Starter Content aus.
3. Als Speicherort **diesen Ordner** (`farwing/unreal/`) wählen, Projektname **`Farwing`**.
   Ergebnis: `farwing/unreal/Farwing/Farwing.uproject`

Die Ordner `Binaries/`, `Intermediate/`, `Saved/` und `DerivedDataCache/` erzeugt Unreal selbst. Sie werden nicht committet. Binärdateien wie `.uasset` und `.umap` landen automatisch in Git LFS (siehe `/.gitattributes`).

## Geplanter Aufbau

- **Flug**: das Flugmodell aus `prototype/js/flight.js` als Pawn mit eigener Bewegungslogik
- **Steuerung**: Kopf- und Armwerte kommen per UDP vom Programm in `tracker/`. Tastatur und Gamepad laufen über Enhanced Input
- **Welt**: Landscape plus World Partition, PCG für Dünen und Vegetation, Water-Plugin für Flüsse und Seen
- **Himmel und Wetter**: Sky Atmosphere, Volumetric Clouds, Niagara für Sand, Regen und Staubteufel
- **Sound**: MetaSounds für Fahrtwind, Flügel und Umgebung

## Assets

Megascans- und Fab-Assets dürfen nicht als Rohdateien weitergegeben werden. Deshalb ist das Repo privat.

## Wüstenwelt bauen

Die Wüste entsteht aus derselben Mathematik wie im Browser-Prototyp, in zwei Schritten:

1. **Höhenkarte erzeugen** (≈ 15 s, Ausgabe in `SourceArt/Terrain/`, nicht im Repo):

   ```bash
   tracker/.venv/bin/python tools/terrain/generate_heightmap.py
   ```

   Standard: 4033 × 4033 Punkte, 2 m Abstand → 8 km × 8 km. Größer z. B. mit `--size 8129`.
   Das Gebirge wird dabei thermisch erodiert (Spitzen brechen ab, Schutthalden entstehen).

   **Detailtexturen erzeugen** (≈ 5 s, Ausgabe in `SourceArt/Textures/`, eigene Arbeit, nicht im Repo):

   ```bash
   tracker/.venv/bin/python tools/textures/generate_textures.py
   ```

   Sandrippel und Sandkorn, Gesteinsschichten für die Tafelberge, Felsstruktur und Granit fürs Gebirge.

2. **Im Unreal-Editor:** Tools → Execute Python Script… → `unreal/Farwing/Scripts/build_desert.py`

   Legt die Map `/Game/Maps/Desert` an: Landscape mit Material (Sand mit Windrippeln, geschichteter Tafelberg-Fels, Gebirgsgranit, feuchtes Ufer), Sonne, Himmel (Sky Atmosphere), Skylight, Dunst (Height Fog), Volumenwolken, Post-Process-Volume und den Startpunkt des Falken. Kann beliebig oft laufen und ersetzt dabei die Map.

**Dünenwelt (zweite Map):** nur Dünen, vereinzelt kleine Seen, kein Gebirge, keine Tafelberge, keine Pflanzen.

```bash
tracker/.venv/bin/python tools/terrain/generate_heightmap.py --dunes
```

Dann im Editor `unreal/Farwing/Scripts/build_dunes.py` ausführen → Map `/Game/Maps/Dunes`. Die Map `Desert` bleibt dabei unberührt. Öffnen über den Content Browser (Maps → Dunes), dann Play.

**Seen und Flüsse:** Der Generator schreibt zusätzlich `SourceArt/Terrain/water.r16` (Wasserspiegel auf einem 8-m-Raster). Im Spiel baut `AFarwingWater` daraus die Wasserflächen auf; das Material `M_Water` legt das Build-Skript an. Über Wasser misst der Falke seine Höhe zur Wasserfläche.

## Falke aus Blender

Der Spielvogel ist ein in Blender per Skript gebauter Wanderfalke: Federkarten, gemalter Kopf, 17 Knochen, Morph Target `Fold` (Flügel am Boden angelegt), eingebackene Verschattung.

```bash
/Applications/Blender.app/Contents/MacOS/Blender --background --python tools/blender/build_falcon.py -- --render stand
```

Schreibt `SourceArt/Falcon/` (FBX, Texturen, `falcon.blend`, Testbilder `render_*.png`; ohne `--render` nur das Modell, ~5 s). Danach im Editor `unreal/Farwing/Scripts/import_falcon.py` ausführen → `/Game/Farwing/Falcon/SK_Falcon` mit Materialien. Beim nächsten Play nutzt der Falke das Modell; Flügelschlag, Anlegen im Sturzflug, Schwanzfächer, Kopf, Beine und Laufen steuert `AFarwingBirdPawn` über die Knochen. Fehlt `SK_Falcon`, fliegt der prozedurale Falke.

## Jagd

Taubenschwärme (`AFarwingPrey`, legt der Spielmodus an) ziehen 350–900 m um den Falken herum. Am Kompass zeigt ein oranges ▼ den nächsten Schwarm im Umkreis von 600 m, mit Entfernung und Höhenunterschied.

- Kommt der Falke näher als ~50 m (im Sturzflug schon ab ~80 m), fliehen die Tauben: sie werden schneller, gehen tief und schlagen Haken. Auf langer Flucht werden sie müde.
- Wer bis auf ~3,5 m an eine Taube (im schnellen Sturz bis ~5 m) herankommt, hat sie geschlagen. Am meisten bringt der Sturzflug von oben, die Meldung zeigt das Tempo.
- Die Beute hängt in den Fängen, bis der Falke landet. Am Boden frisst er sie in 4 s, das stillt Hunger. Die Hungeranzeige oben links füllt sich in 12 Minuten.

**Springmäuse** hüpfen am Boden umher und flüchten zu ihrem Erdloch (dunkler Fleck), sobald der Falke tief und nah ist. Fangen nur im Tiefflug unter ~3,5 m.

**Fang-Moment:** Federn stieben, die Kamera zuckt, kurz Zeitlupe, dumpfer Schlag und Ruf.

**Raben:** Wer länger als ~7 s mit Beute fliegt, bekommt drei Raben auf den Hals. Sind sie zu lange dicht dran, lässt der Falke die Beute fallen. Mit Flügelschlag ist er schneller als sie.

**Hunger** hat Folgen: Ein hungriger Falke schlägt schwächer (bis −30 % Vortrieb), ein satter etwas kräftiger.

## Horst

Auf der höchsten Stelle 150–450 m um den Start steht eine Felssäule mit Nest und drei Jungen (`AFarwingNest`), am Kompass als ◆ markiert. Mit Beute oben landen füttert sie. Nach acht Fütterungen werden sie flügge und fliegen davon, nach anderthalb Minuten folgt ein neues Gelege. Die Jungen betteln laut, wenn der Falke näher als ~100 m ist.

## Herausforderungen, Ringflug, Fotomodus

- **J** zeigt zehn Herausforderungen (Sturzflug über 200/300 km/h, drei Tauben an einem Tag, Junge großziehen, Raben abschütteln …). Fortschritt und Ringflug-Bestzeit stehen in `Saved/FarwingProgress.ini`.
- **Ringflug:** acht orange Ringe in einer Linie vor dem Start. Der erste Ring startet die Zeit, der nächste pulsiert und steht am Kompass.
- **P** schaltet den Fotomodus: Zeit steht, freie Kamera (Maus/Pfeile drehen, W S Abstand, Q E Höhe), Enter speichert ein Bild nach `Saved/Screenshots`.
- **Kopfsteuerung:** Gestartet wird mit offenem Mund oder, wenn das aus ist, indem man den Kopf 1 s in den Nacken legt.
- Menü **M → Jagd:** Jagdhilfe (aus/dezent/voll), Wendigkeit der Beute, Hunger.

## Im Spiel

Play drücken (Unreal öffnet beim Start die Map `Dunes`; die Wüste mit Bergen liegt unter Maps → Desert). Der Falke startet 150 m über dem Startpunkt.

| Taste | Wirkung |
|---|---|
| Kopf neigen / W S | steigen, sinken |
| Kopf drehen / A D | Kurve fliegen |
| Leertaste | Flügelschlag (am Boden: starten) |
| am Boden: W S / A D | laufen / drehen |
| Shift | Sturzflug |
| Q E | umschauen |
| R | Neustart |
| Tab | Tracker ↔ nur Tastatur |
| [ ] | Uhrzeit eine Stunde zurück / vor |
| T | Zeitraffer |
| G | nächstes Wetter (klar, Dunst, bewölkt, Sandsturm) |
| F | Falkenruf |
| M | Einstellungen (Steuerung, Kamera, Bild, Ton, Welt) |
| H | Hilfe ein/aus |

**Thermik:** Warme Luft steigt in Schläuchen auf, die mit dem Wind treiben und nach einigen Minuten vergehen. Der blaue Pfeil unter dem Kompass zeigt zum nächsten kräftigen Bart. Darin kreisen, bis das Variometer (Balken rechts unten) grün zeigt. Thermik braucht Sonne: Mittags ist sie am stärksten, nachts fast weg, bei Bewölkung und Sandsturm schwach.

**Ton:** Komplett prozedural, ohne Audiodateien (`UFarwingFlightAudio`): Fahrtwind und Dröhnen werden mit dem Tempo lauter und heller, in Kurven wandert der Wind zur Seite, der Wüstenwind folgt dem Wetter (im Sandsturm kräftig). Dazu ein Wusch je Flügelschlag, das Vario piept im Aufwind (abschaltbar im Menü) und F lässt den Falken rufen. Lautstärke im Menü unter Ton.

**Greifvögel:** Einige Bussarde kreisen in der Thermik im Umkreis von knapp 2 km. Wo sie sich hochschrauben, steht ein Bart (`AFarwingSoarers`).

**Tageszeit und Wetter** steuert `AFarwingEnvironment`. Der Spielmodus legt es automatisch an und nutzt Sonne, Nebel, Wolken und Post-Process der Map. Das Spiel beginnt um 17:42 Uhr, kurz vor Sonnenuntergang, mit Blick in die Sonne (auch nach R – Neustart). Ein Spieltag dauert 96 echte Minuten, das Wetter wechselt etwa alle 12 Minuten.

### Automatische Screenshots (ohne Mitspielen)

```bash
"/Users/Shared/Epic Games/UE_5.9/Engine/Binaries/Mac/UnrealEditor" "$PWD/unreal/Farwing/Farwing.uproject" /Game/Maps/Desert -game -RenderOffscreen -ResX=1600 -ResY=900 -FarwingAutoShots
```

Schaltet Tageszeiten und Wetter durch, fotografiert dazu den Falken aus der Nähe, legt die Bilder in `unreal/Farwing/Saved/Screenshots/` ab und beendet sich. Läuft auch bei ausgeschaltetem Bildschirm.
