"""Farwing-Tracker: Kopf- und Armsteuerung per Webcam für das Unreal-Spiel.

Erkennt Kopf (Face Landmarker) und auf Wunsch Arme (Pose Landmarker) und schickt pro Kamerabild
ein JSON-Paket per UDP an das Spiel (Standard 127.0.0.1:7777). Die Erkennung entspricht dem
Browser-Prototyp (prototype/js/tracking.js).

Start:   tracker/.venv/bin/python tracker/farwing_tracker.py            (nur Kopf)
         tracker/.venv/bin/python tracker/farwing_tracker.py --arms     (Arme + Kopf)

Tasten im Vorschaufenster:
  C kalibrieren · A Arme an/aus · L Kopfdrehung lenkt/schaut · M Mund = Flügelschlag · I Nicken umkehren
  + / − Kopf-Empfindlichkeit · , / . Arm-Empfindlichkeit · Q oder Esc beenden
"""
from __future__ import annotations

import argparse
import json
import math
import os
import socket
import sys
import time
import urllib.request
from dataclasses import dataclass, asdict, field
from pathlib import Path

os.environ.setdefault("GLOG_minloglevel", "2")   # MediaPipe-Logs leiser
os.environ.setdefault("TF_CPP_MIN_LOG_LEVEL", "2")

import cv2
import mediapipe as mp
import numpy as np
from mediapipe.tasks.python import BaseOptions, vision

HERE = Path(__file__).resolve().parent
MODELS = HERE / "models"
SETTINGS_FILE = HERE / "settings.json"
MODEL_URLS = {
    "face_landmarker.task": "https://storage.googleapis.com/mediapipe-models/face_landmarker/face_landmarker/float16/1/face_landmarker.task",
    "pose_landmarker_lite.task": "https://storage.googleapis.com/mediapipe-models/pose_landmarker/pose_landmarker_lite/float16/1/pose_landmarker_lite.task",
}


# ---------------------------------------------------------------- Hilfsfunktionen

def clamp(x: float, a: float = -1.0, b: float = 1.0) -> float:
    return min(b, max(a, x))


def shape(x: float, dz: float = 0.08) -> float:
    """Totzone + Expo-Kurve: kleine Bewegungen ruhig, große präzise."""
    a = max(0.0, abs(x) - dz) / (1.0 - dz)
    return math.copysign(min(1.0, a ** 1.35), x) if a > 0 else 0.0


class OneEuro:
    """One-Euro-Filter: glättet stark bei Ruhe, reagiert schnell bei schneller Bewegung."""

    def __init__(self, min_cutoff: float = 1.2, beta: float = 0.4, d_cutoff: float = 1.0):
        self.min_cutoff, self.beta, self.d_cutoff = min_cutoff, beta, d_cutoff
        self.x: float | None = None
        self.dx = 0.0

    @staticmethod
    def _alpha(dt: float, cutoff: float) -> float:
        tau = 1.0 / (2 * math.pi * cutoff)
        return 1.0 / (1.0 + tau / dt)

    def __call__(self, x: float, dt: float) -> float:
        if self.x is None:
            self.x = x
            return x
        dx = (x - self.x) / dt
        self.dx += self._alpha(dt, self.d_cutoff) * (dx - self.dx)
        cutoff = self.min_cutoff + self.beta * abs(self.dx)
        self.x += self._alpha(dt, cutoff) * (x - self.x)
        return self.x


# ---------------------------------------------------------------- Einstellungen

@dataclass
class Settings:
    head_sens: float = 1.0
    arm_sens: float = 0.75
    head_turn: str = "steer"      # "steer": Drehen + Neigen lenken · "look": Drehen = umschauen
    mouth_flap: bool = True
    invert_pitch: bool = False
    arms: bool = False

    @classmethod
    def load(cls) -> "Settings":
        try:
            data = json.loads(SETTINGS_FILE.read_text())
            return cls(**{k: v for k, v in data.items() if k in cls.__dataclass_fields__})
        except (OSError, ValueError, TypeError):
            return cls()

    def save(self) -> None:
        SETTINGS_FILE.write_text(json.dumps(asdict(self), indent=2))


# ---------------------------------------------------------------- Tracker

@dataclass
class Head:
    valid: bool = False
    pitch: float = 0.0
    turn: float = 0.0
    look: float = 0.0
    mouth: float = 0.0


@dataclass
class Arms:
    valid: bool = False
    roll: float = 0.0
    flap: float = 0.0
    tuck: float = 0.0


@dataclass
class Tracker:
    settings: Settings
    head: Head = field(default_factory=Head)
    arms: Arms = field(default_factory=Arms)
    neutral: dict | None = None
    calib_left: float = 0.0
    calib_acc: list = field(default_factory=list)
    face_lost: float = 0.0
    arms_lost: float = 0.0
    prev_wy: float | None = None
    flap_level: float = 0.0
    face_lm: list | None = None
    pose_lm: list | None = None

    def __post_init__(self):
        self.f_pitch, self.f_turn = OneEuro(), OneEuro()
        self.f_look, self.f_arm = OneEuro(1.0, 0.3), OneEuro(1.2, 0.35)
        self.calibrate()

    def calibrate(self) -> None:
        self.calib_left = 1.2
        self.calib_acc = []
        self.head.valid = False

    @property
    def calibrating(self) -> bool:
        return self.calib_left > 0

    @staticmethod
    def _head_raw(lm, asp: float) -> dict:
        P = lambda i: (lm[i].x * asp, lm[i].y)
        ax, ay = P(33)                     # rechtes Auge (Bild links)
        bx, by = P(263)                    # linkes Auge
        nose, cl, cr, top, chin = P(1), P(234), P(454), P(10), P(152)
        roll = -math.atan2(by - ay, bx - ax)                       # + = Kopf nach rechts geneigt
        w = abs(cr[0] - cl[0]) or 1e-3
        yaw = -(nose[0] - (cl[0] + cr[0]) / 2) / w                 # + = nach rechts gedreht
        pitch = (nose[1] - top[1]) / ((chin[1] - top[1]) or 1e-3)  # größer = nach unten genickt
        return {"roll": roll, "yaw": yaw, "pitch": pitch}

    def update_head(self, result, asp: float, dt: float) -> None:
        st, h = self.settings, self.head
        if result.face_landmarks:
            lm = self.face_lm = result.face_landmarks[0]
            raw = self._head_raw(lm, asp)
            self.face_lost = 0.0
            if self.calibrating:
                self.calib_acc.append(raw)
                self.calib_left -= dt
                if not self.calibrating:
                    n = len(self.calib_acc)
                    self.neutral = {k: sum(r[k] for r in self.calib_acc) / n for k in raw}
            if self.neutral and not self.calibrating:
                s = st.head_sens
                roll_n = (raw["roll"] - self.neutral["roll"]) / 0.3 * s
                yaw_n = (raw["yaw"] - self.neutral["yaw"]) / 0.22 * s
                pitch_n = -(raw["pitch"] - self.neutral["pitch"]) / 0.07 * s * (-1 if st.invert_pitch else 1)
                if st.head_turn == "look":
                    h.turn = self.f_turn(shape(clamp(roll_n)), dt)
                    h.look = self.f_look(shape(clamp(yaw_n / s * 0.9), 0.12), dt)
                else:
                    h.turn = self.f_turn(shape(clamp(roll_n * 0.7 + yaw_n * 0.5)), dt)
                    h.look = 0.0
                h.pitch = self.f_pitch(shape(clamp(pitch_n)), dt)
                jaw = 0.0
                if result.face_blendshapes:
                    jaw = next((c.score for c in result.face_blendshapes[0] if c.category_name == "jawOpen"), 0.0)
                h.mouth = clamp((jaw - 0.3) / 0.3, 0.0, 1.0) if st.mouth_flap else 0.0
                h.valid = True
        else:
            self.face_lm = None
            self.face_lost += dt
            if self.face_lost > 0.5:
                h.valid = False
                h.turn *= 0.9; h.pitch *= 0.9; h.look *= 0.9; h.mouth = 0.0

    def update_arms(self, result, asp: float, dt: float) -> None:
        a = self.arms
        lm = result.pose_landmarks[0] if result and result.pose_landmarks else None
        ok = lm is not None and all((lm[i].visibility or 0) > 0.5 for i in (11, 12, 15, 16))
        if ok:
            self.pose_lm = lm
            P = lambda i: (lm[i].x * asp, lm[i].y)
            ls, rs, lw, rw = P(11), P(12), P(15), P(16)
            sw = math.hypot(ls[0] - rs[0], ls[1] - rs[1]) or 1e-3
            ang = math.atan2(lw[1] - rw[1], lw[0] - rw[0])
            a.roll = self.f_arm(shape(clamp(-ang / 0.75 * self.settings.arm_sens), 0.1), dt)
            spread = math.hypot(lw[0] - rw[0], lw[1] - rw[1]) / sw
            a.tuck = clamp((1.7 - spread) / 0.7, 0.0, 1.0)
            wy = ((lw[1] + rw[1]) / 2 - (ls[1] + rs[1]) / 2) / sw      # + = Hände unter den Schultern
            if self.prev_wy is not None and spread > 1.3:
                vel = (wy - self.prev_wy) / dt                          # + = Abschlag
                if vel > 0.6:
                    self.flap_level = min(1.0, self.flap_level + (vel - 0.6) * dt * 2.5)
            self.prev_wy = wy
            self.arms_lost = 0.0
            a.valid = True
        else:
            self.pose_lm = None
            self.arms_lost += dt
            if self.arms_lost > 0.5:
                a.valid = False
                self.prev_wy = None
        self.flap_level *= math.exp(-dt * 2.5)
        a.flap = self.flap_level

    def output(self) -> dict:
        """Kombiniert Kopf und Arme wie im Prototyp (input.js)."""
        h, a = self.head, self.arms
        pitch = turn = look = flap = tuck = 0.0
        if h.valid:
            pitch, turn, look, flap = h.pitch, h.turn, h.look, h.mouth
        use_arms = self.settings.arms and a.valid
        if use_arms:
            turn = clamp(a.roll * 0.85 + turn * 0.3)
            flap = max(flap, a.flap)
            tuck = a.tuck
        r = lambda v: round(float(v), 4)
        return {"pitch": r(pitch), "turn": r(turn), "look": r(look), "flap": r(flap), "tuck": r(tuck),
                "head": h.valid, "arms": use_arms}


# ---------------------------------------------------------------- MediaPipe

def ensure_model(name: str) -> Path:
    path = MODELS / name
    if not path.exists():
        MODELS.mkdir(exist_ok=True)
        print(f"Lade Modell {name} …")
        urllib.request.urlretrieve(MODEL_URLS[name], path)
    return path


class quiet_native_stderr:
    """Blendet die Startmeldungen der nativen MediaPipe/LiteRT-Bibliothek aus (schreiben direkt auf fd 2)."""

    def __enter__(self):
        sys.stderr.flush()
        self.saved = os.dup(2)
        devnull = os.open(os.devnull, os.O_WRONLY)
        os.dup2(devnull, 2)
        os.close(devnull)

    def __exit__(self, *exc):
        sys.stderr.flush()
        os.dup2(self.saved, 2)
        os.close(self.saved)
        return False


def make_landmarker(kind: str):
    """Versucht die GPU, fällt sonst auf die CPU zurück."""
    if kind == "face":
        model = ensure_model("face_landmarker.task")
        make_opts = lambda base: vision.FaceLandmarkerOptions(
            base_options=base, running_mode=vision.RunningMode.VIDEO, num_faces=1, output_face_blendshapes=True)
        cls = vision.FaceLandmarker
    else:
        model = ensure_model("pose_landmarker_lite.task")
        make_opts = lambda base: vision.PoseLandmarkerOptions(
            base_options=base, running_mode=vision.RunningMode.VIDEO, num_poses=1)
        cls = vision.PoseLandmarker
    for delegate in (BaseOptions.Delegate.GPU, BaseOptions.Delegate.CPU):
        try:
            with quiet_native_stderr():
                lm = cls.create_from_options(make_opts(BaseOptions(model_asset_path=str(model), delegate=delegate)))
            return lm, delegate.name
        except Exception as e:  # noqa: BLE001 – GPU nicht verfügbar o. ä.
            last = e
    raise RuntimeError(f"Konnte {kind}-Modell nicht laden: {last}")


# ---------------------------------------------------------------- Vorschau

GOLD = (122, 210, 255)   # BGR
BLUE = (255, 208, 122)
GREY = (140, 140, 140)
PREVIEW_W = 800          # Vorschau immer in dieser Breite, damit macOS sie nicht unsauber skaliert

try:
    from PIL import Image, ImageDraw, ImageFont
    _FONTS = {}

    def _font(size: int):
        if size not in _FONTS:
            for path in ("/System/Library/Fonts/SFNS.ttf", "/System/Library/Fonts/Helvetica.ttc"):
                try:
                    _FONTS[size] = ImageFont.truetype(path, size)
                    break
                except OSError:
                    continue
            else:
                _FONTS[size] = ImageFont.load_default()
        return _FONTS[size]
except ImportError:   # ohne Pillow: einfache OpenCV-Schrift
    Image = None


def draw_text_panel(frame, lines: list[tuple[str, tuple]], size: int = 17):
    """Halbtransparentes Feld oben links mit sauberer Systemschrift (inkl. Umlauten)."""
    pad, gap = 10, int(size * 1.45)
    if Image is None:
        for i, (text, _) in enumerate(lines):
            cv2.putText(frame, text, (pad, pad + 16 + i * 22), cv2.FONT_HERSHEY_SIMPLEX, 0.55, (235, 235, 235), 1, cv2.LINE_AA)
        return frame
    font = _font(size)
    width = max(int(font.getlength(t)) for t, _ in lines) + 2 * pad
    height = gap * len(lines) + pad
    overlay = frame.copy()
    cv2.rectangle(overlay, (0, 0), (width, height), (0, 0, 0), -1)
    frame = cv2.addWeighted(overlay, 0.5, frame, 0.5, 0)
    img = Image.fromarray(cv2.cvtColor(frame, cv2.COLOR_BGR2RGB))
    d = ImageDraw.Draw(img)
    for i, (text, rgb) in enumerate(lines):
        d.text((pad, pad * 0.6 + i * gap), text, font=font, fill=rgb)
    return cv2.cvtColor(np.asarray(img), cv2.COLOR_RGB2BGR)


def draw_preview(frame, tr: Tracker, out: dict, fps: float, info: str):
    h0, w0 = frame.shape[:2]
    frame = cv2.resize(frame, (PREVIEW_W, int(PREVIEW_W * h0 / w0)), interpolation=cv2.INTER_AREA)
    h, w = frame.shape[:2]
    if tr.face_lm:
        for i in (1, 33, 263, 234, 454, 10, 152):
            cv2.circle(frame, (int(tr.face_lm[i].x * w), int(tr.face_lm[i].y * h)), 3, GOLD, -1, cv2.LINE_AA)
    if tr.pose_lm and tr.settings.arms:
        for a, b in ((15, 13), (13, 11), (11, 12), (12, 14), (14, 16)):
            pa, pb = tr.pose_lm[a], tr.pose_lm[b]
            cv2.line(frame, (int(pa.x * w), int(pa.y * h)), (int(pb.x * w), int(pb.y * h)), BLUE, 3, cv2.LINE_AA)
    frame = cv2.flip(frame, 1)   # Spiegelbild

    # Steueranzeige unten rechts
    cx, cy, r = w - 56, h - 56, 42
    overlay = frame.copy()
    cv2.circle(overlay, (cx, cy), r, (0, 0, 0), -1)
    frame = cv2.addWeighted(overlay, 0.45, frame, 0.55, 0)
    cv2.circle(frame, (cx, cy), r, (200, 200, 200), 1, cv2.LINE_AA)
    cv2.line(frame, (cx - r, cy), (cx + r, cy), (90, 90, 90), 1, cv2.LINE_AA)
    cv2.line(frame, (cx, cy - r), (cx, cy + r), (90, 90, 90), 1, cv2.LINE_AA)
    dot = (int(cx + out["turn"] * r), int(cy - out["pitch"] * r))
    cv2.circle(frame, dot, 7, GOLD if out["head"] else GREY, -1, cv2.LINE_AA)
    if out["flap"] > 0.1:
        cv2.circle(frame, (cx, cy), r + 4, GOLD, 2, cv2.LINE_AA)

    st = tr.settings
    gold, white, dim = (255, 210, 122), (235, 235, 235), (175, 175, 175)
    if tr.calibrating:
        status, col = "Kopf gerade halten – kalibriere …", gold
    elif tr.head.valid:
        status, col = "Kopf erkannt", (140, 225, 140)
    else:
        status, col = "Kein Gesicht erkannt", (255, 140, 120)
    if st.arms:
        status += " · Arme erkannt" if tr.arms.valid else " · Arme nicht sichtbar"
    if out["flap"] > 0.1:
        status += " · Flügelschlag"
    lines = [
        (status, col),
        (f"Kopf {st.head_sens:.2f} (+/−)   Arme {st.arm_sens:.2f} (, / .)   {fps:3.0f} fps", white),
        (f"Drehen: {'umschauen' if st.head_turn == 'look' else 'lenken'} (L)   Mund: {'an' if st.mouth_flap else 'aus'} (M)   "
         f"Nicken: {'umgekehrt' if st.invert_pitch else 'normal'} (I)   Arme: {'an' if st.arms else 'aus'} (A)", white),
        (f"C kalibrieren   Q beenden   {info}", dim),
    ]
    return draw_text_panel(frame, lines)


def handle_key(key: int, tr: Tracker) -> bool:
    """Gibt False zurück, wenn beendet werden soll."""
    st = tr.settings
    if key in (ord("q"), 27):
        return False
    changed = True
    if key == ord("c"):
        tr.calibrate(); changed = False
    elif key == ord("a"):
        st.arms = not st.arms
    elif key == ord("l"):
        st.head_turn = "look" if st.head_turn == "steer" else "steer"
    elif key == ord("m"):
        st.mouth_flap = not st.mouth_flap
    elif key == ord("i"):
        st.invert_pitch = not st.invert_pitch
    elif key in (ord("+"), ord("=")):
        st.head_sens = round(min(3.0, st.head_sens + 0.1), 2)
    elif key in (ord("-"), ord("_")):
        st.head_sens = round(max(0.3, st.head_sens - 0.1), 2)
    elif key == ord("."):
        st.arm_sens = round(min(3.0, st.arm_sens + 0.05), 2)
    elif key == ord(","):
        st.arm_sens = round(max(0.2, st.arm_sens - 0.05), 2)
    else:
        changed = False
    if changed:
        st.save()
    return True


# ---------------------------------------------------------------- Hauptschleife

def main() -> int:
    ap = argparse.ArgumentParser(description="Farwing Webcam-Tracker")
    ap.add_argument("--arms", action="store_true", help="Armsteuerung einschalten (bleibt gespeichert)")
    ap.add_argument("--head-only", action="store_true", help="Armsteuerung ausschalten")
    ap.add_argument("--camera", type=int, default=0, help="Kameranummer (Standard 0)")
    ap.add_argument("--video", help="Videodatei statt Kamera (zum Testen)")
    ap.add_argument("--host", default="127.0.0.1")
    ap.add_argument("--port", type=int, default=7777)
    ap.add_argument("--no-preview", action="store_true", help="ohne Vorschaufenster")
    ap.add_argument("--frames", type=int, default=0, help="nach N Bildern beenden (Test)")
    args = ap.parse_args()

    settings = Settings.load()
    if args.arms:
        settings.arms = True
    if args.head_only:
        settings.arms = False

    face, face_dev = make_landmarker("face")
    pose, pose_dev = (None, "")
    if settings.arms:
        pose, pose_dev = make_landmarker("pose")

    with quiet_native_stderr():
        cap = cv2.VideoCapture(args.video if args.video else args.camera)
    if not args.video:
        cap.set(cv2.CAP_PROP_FRAME_WIDTH, 640)
        cap.set(cv2.CAP_PROP_FRAME_HEIGHT, 480)
    if not cap.isOpened():
        print("\nKamera nicht verfügbar – meist fehlt die Kamera-Freigabe.\n"
              "  1. Starte den Tracker im macOS-Programm »Terminal« (nicht im Terminal einer anderen App).\n"
              "     macOS fragt dann nach dem Kamerazugriff → »Erlauben«.\n"
              "  2. Kommt keine Frage: Systemeinstellungen → Datenschutz & Sicherheit → Kamera → »Terminal« einschalten,\n"
              "     dann Terminal neu starten.\n"
              "  Andere Kamera wählen: --camera 1", file=sys.stderr)
        with quiet_native_stderr():
            face.close()
            if pose:
                pose.close()
            del face, pose
        os._exit(1)   # ohne Aufräum-Meldungen der nativen Bibliothek

    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    target = (args.host, args.port)
    tr = Tracker(settings)
    print(f"Farwing-Tracker läuft: sende an {args.host}:{args.port} · Kopf auf {face_dev}"
          + (f" · Arme auf {pose_dev}" if pose else "") + " · Q zum Beenden")

    t_last = time.monotonic()
    ts_ms = 0
    fps = 0.0
    frames = 0
    try:
        while True:
            ok, frame = cap.read()
            if not ok:
                if args.video:
                    break
                time.sleep(0.01)
                continue
            now = time.monotonic()
            dt = min(0.1, max(0.008, now - t_last))
            t_last = now
            fps = fps * 0.9 + (1.0 / dt) * 0.1
            ts_ms = max(ts_ms + 1, int(now * 1000))   # MediaPipe braucht streng steigende Zeitstempel

            h, w = frame.shape[:2]
            asp = w / h
            image = mp.Image(image_format=mp.ImageFormat.SRGB, data=cv2.cvtColor(frame, cv2.COLOR_BGR2RGB))

            tr.update_head(face.detect_for_video(image, ts_ms), asp, dt)
            if settings.arms:
                if pose is None:
                    pose, pose_dev = make_landmarker("pose")
                tr.update_arms(pose.detect_for_video(image, ts_ms), asp, dt)
            else:
                tr.arms.valid = False

            out = tr.output()
            sock.sendto(json.dumps(out).encode(), target)

            frames += 1
            if args.frames and frames >= args.frames:
                print("letztes Paket:", json.dumps(out))
                break
            if not args.no_preview:
                cv2.imshow("Farwing Tracker", draw_preview(frame, tr, out, fps, f"→ {args.host}:{args.port}"))
                key = cv2.waitKey(1) & 0xFF
                if key != 255 and not handle_key(key, tr):
                    break
    except KeyboardInterrupt:
        pass
    finally:
        # neutral melden, damit der Vogel nicht in der letzten Lage hängen bleibt
        sock.sendto(json.dumps({"pitch": 0, "turn": 0, "look": 0, "flap": 0, "tuck": 0,
                                "head": False, "arms": False}).encode(), target)
        cap.release()
        cv2.destroyAllWindows()
        with quiet_native_stderr():
            face.close()
            if pose:
                pose.close()
    return 0


if __name__ == "__main__":
    sys.exit(main())
