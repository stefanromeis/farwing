# Farwing – Dokumentation

## Repo-Aufbau

| Ordner | Inhalt |
|---|---|
| `prototype/` | Browser-Prototyp (Three.js) zum Testen von Steuerung und Flugmodell |
| `tracker/` | Webcam-Tracking (Python + MediaPipe), sendet Steuerwerte per UDP |
| `unreal/` | Das Spiel in Unreal Engine 5 |
| `docs/` | Design, Steuerung, Entscheidungen |

Ausblick und Ideen stehen in [ROADMAP.md](ROADMAP.md).

## Entscheidungen

- **Ein Repo für alles.** Tracker und Flugmodell werden von Prototyp und Spiel gemeinsam genutzt.
- **Repo privat**, sobald Unreal-Assets dazukommen, weil die Fab- und Megascans-Lizenz keine Weitergabe der Rohdateien erlaubt.
- **Git LFS** für alle Binärdateien (`.uasset`, `.umap`, Texturen, Audio, 3D-Modelle).
- **Erste Welt: Wüste** mit Falke, später eventuell ein Alpental.
- **Steuerung, nach Priorität:** 1) Kopf, 2) Tastatur/Trackpad, 3) Arme + Kopf. Die Empfindlichkeit ist jederzeit im Spiel einstellbar.
