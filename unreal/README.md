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
