# Farwing – Tracker

Eigenständiges Programm (Python + MediaPipe), das Kopf- und Armbewegungen über die Webcam erkennt und als Steuerwerte per UDP an das Unreal-Spiel schickt.

## Geplant

- Gleiche Erkennung wie im Browser-Prototyp (`prototype/js/tracking.js`): Face Landmarker für den Kopf, Pose Landmarker für die Arme
- One-Euro-Filter, Kalibrierung, Totzonen, getrennte Empfindlichkeit für Kopf und Arme
- Ausgabe als kleines JSON-Paket pro Kamerabild an `127.0.0.1:7777`:

```json
{ "pitch": 0.1, "turn": -0.3, "look": 0.0, "flap": 0.0, "tuck": 0.0, "head": true, "arms": false }
```

Alle Werte sind normiert (−1…1 bzw. 0…1). Unreal muss also nichts über die Kamera wissen.
