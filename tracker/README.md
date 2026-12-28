# Farwing – Tracker

Eigenständiges Programm (Python + MediaPipe), das Kopf- und Armbewegungen über die Webcam erkennt und als Steuerwerte per UDP an das Unreal-Spiel schickt. Die Erkennung entspricht dem Browser-Prototyp (`prototype/js/tracking.js`).

## Starten

```bash
tracker/start.sh            # nur Kopf
tracker/start.sh --arms     # Arme + Kopf
```

Beim ersten Start wird die Python-Umgebung (`tracker/.venv`) eingerichtet und die Modelle werden geladen. macOS fragt nach dem Kamerazugriff für das Terminal. Falls nicht: Systemeinstellungen → Datenschutz & Sicherheit → Kamera.

Dann in Unreal auf **Play** – die Anzeige oben links zeigt „Tracker verbunden“. Tracker und Spiel können in beliebiger Reihenfolge gestartet werden.

**Halte den Kopf in den ersten 1,2 Sekunden gerade** – das ist die Neutralstellung. Neu kalibrieren mit **C**.

## Steuerung

| Bewegung | Wirkung |
| --- | --- |
| Kopf zur Seite neigen / drehen | Kurve |
| Kinn heben / senken | steigen / sinken |
| Mund öffnen | Flügelschlag |
| Arme seitlich kippen (mit `--arms`) | Kurve |
| Arme nach unten schlagen | Flügelschlag |
| Arme anlegen | Sturzflug |

## Tasten im Vorschaufenster

| Taste | Funktion |
| --- | --- |
| C | neu kalibrieren |
| + / − | Kopf-Empfindlichkeit |
| , / . | Arm-Empfindlichkeit |
| A | Arme an/aus |
| L | Kopfdrehung lenkt ↔ schaut um |
| M | Mund = Flügelschlag an/aus |
| I | Nicken umkehren |
| Q / Esc | beenden |

Einstellungen werden in `tracker/settings.json` gespeichert.

## Optionen

`--camera N` andere Kamera · `--port 7777` · `--host 127.0.0.1` · `--no-preview` ohne Fenster · `--video datei.mp4` Video statt Kamera

## Protokoll

Pro Kamerabild ein JSON-Paket an `127.0.0.1:7777`:

```json
{ "pitch": 0.1, "turn": -0.3, "look": 0.0, "flap": 0.0, "tuck": 0.0, "head": true, "arms": false }
```

Alle Werte sind normiert (−1…1 bzw. 0…1). Das Spiel weiß nichts über die Kamera – der Tracker lässt sich also später austauschen (z. B. Apple Vision oder iPhone/Live Link).

`send_test.py` schickt Testwerte ohne Kamera.
