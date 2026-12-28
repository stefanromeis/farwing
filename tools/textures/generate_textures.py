"""Erzeugt kachelbare Detailtexturen für das Wüsten-Material (eigene Arbeit, frei verwendbar).

Ausgabe in unreal/Farwing/SourceArt/Textures/ (nicht im Repo, wird bei Bedarf neu erzeugt):

  T_SandRipple_N.png   Normalmap: Windrippel quer zur Hauptwindrichtung, Kachel = 4 m
  T_SandGrain.png      Graustufen: Sandkorn und feine Fleckung, Kachel = 1,2 m
  T_Strata.png         Farbfolge der Gesteinsschichten (senkrecht), Kachel = 120 m Höhe
  T_Rock_N.png         Normalmap: rauer Fels, Kachel = 6 m
  T_Granite.png        Graustufen: Fleckung für Gebirgsfels, Kachel = 10 m
  T_Water_N.png        Normalmap: Windwellen für Seen, Kachel = 8 m

Aufruf:  tracker/.venv/bin/python tools/textures/generate_textures.py
"""
from __future__ import annotations

import math
from pathlib import Path

import cv2
import numpy as np

ROOT = Path(__file__).resolve().parents[2]
OUT = ROOT / "unreal" / "Farwing" / "SourceArt" / "Textures"
RNG = np.random.default_rng(20261228)
DUNE_ANGLE = 0.55   # wie im Gelände: Rippel stehen quer zum Hauptwind


def periodic_noise(n: int, beta: float, fmin: float = 1.0, fmax: float | None = None) -> np.ndarray:
    """Kachelbares Rauschen über das Frequenzspektrum (Potenzgesetz 1/f^beta), Wertebereich etwa −1…1."""
    fx = np.fft.fftfreq(n) * n
    fy = np.fft.rfftfreq(n) * n
    f = np.sqrt(fx[:, None] ** 2 + fy[None, :] ** 2)
    amp = np.where(f >= fmin, 1.0 / np.maximum(f, 1e-6) ** beta, 0.0)
    if fmax:
        amp *= np.exp(-(f / fmax) ** 2)
    spec = amp * (RNG.normal(size=amp.shape) + 1j * RNG.normal(size=amp.shape))
    img = np.fft.irfft2(spec, s=(n, n))
    return img / (np.abs(img).max() + 1e-9)


def blur_wrap(img: np.ndarray, sigma: float) -> np.ndarray:
    """Gauß-Weichzeichner mit Umlauf an den Rändern (bleibt kachelbar)."""
    p = int(math.ceil(sigma * 4))
    big = np.pad(img, [(p, p), (p, p)] + [(0, 0)] * (img.ndim - 2), mode="wrap")
    return cv2.GaussianBlur(big.astype(np.float32), (0, 0), sigma)[p:-p, p:-p]


def height_to_normal(h: np.ndarray, strength: float) -> np.ndarray:
    """Höhenfeld (kachelbar) → Normalmap als 8-Bit-BGR."""
    dx = (np.roll(h, -1, axis=1) - np.roll(h, 1, axis=1)) * 0.5 * strength
    dy = (np.roll(h, -1, axis=0) - np.roll(h, 1, axis=0)) * 0.5 * strength
    n = np.dstack([-dx, -dy, np.ones_like(h)])
    n /= np.linalg.norm(n, axis=2, keepdims=True)
    rgb = np.round((n * 0.5 + 0.5) * 255).astype(np.uint8)
    return rgb[..., ::-1]   # RGB → BGR für OpenCV


def ripple_profile(t: np.ndarray) -> np.ndarray:
    """Asymmetrisches Rippelprofil: flache Luv-, steilere Leeseite."""
    f = t - np.floor(t)
    up = (np.minimum(f, 0.7) / 0.7) ** 1.3
    down = ((1 - f) / 0.3) ** 1.6
    return np.where(f < 0.7, up, down)


def sand_ripples(n: int = 1024) -> np.ndarray:
    u, v = np.meshgrid(np.arange(n) / n, np.arange(n) / n)
    # ganzzahlige Wellenvektoren → kachelbar; Richtung ≈ Wind (32°), ≈ 19 Rippel pro 4 m ≈ 21 cm
    k1 = (16, 10)
    k2 = (13, 11)
    warp = periodic_noise(n, 2.2, 1, 12) * 0.9 + periodic_noise(n, 1.6, 4, 40) * 0.25
    t1 = k1[0] * u + k1[1] * v + warp
    t2 = k2[0] * u + k2[1] * v + warp * 1.3 + 0.37
    breakup = np.clip(0.65 + periodic_noise(n, 1.8, 2, 30) * 0.6, 0.15, 1.0)
    h = ripple_profile(t1) * breakup + ripple_profile(t2) * (1 - breakup) * 0.5
    h += periodic_noise(n, 1.0, 40, 400) * 0.05   # Körnigkeit
    return height_to_normal(h, strength=2.4)


def sand_grain(n: int = 1024) -> np.ndarray:
    g = periodic_noise(n, 0.6, 60, 500) * 0.35 + periodic_noise(n, 1.4, 4, 60) * 0.25
    speck = RNG.random((n, n))
    g += np.where(speck > 0.985, 0.6, 0.0) - np.where(speck < 0.012, 0.7, 0.0)   # helle Quarz-, dunkle Körner
    g = blur_wrap(g, 0.7)
    g = 0.5 + g * 0.5
    return np.round(np.clip(g, 0, 1) * 255).astype(np.uint8)


def strata(height_px: int = 1024, width: int = 64) -> np.ndarray:
    """Unregelmäßige Schichtfolge: dicke und dünne Bänder in Rot, Ocker, Creme und Braun."""
    palette = np.array([  # sRGB 0–1
        (0.56, 0.30, 0.19), (0.66, 0.40, 0.25), (0.72, 0.52, 0.34), (0.80, 0.66, 0.48),
        (0.48, 0.26, 0.17), (0.62, 0.36, 0.22), (0.86, 0.74, 0.58), (0.40, 0.22, 0.15),
    ])
    col = np.zeros((height_px, 3))
    y = 0
    prev = -1
    while y < height_px:
        thick = int(RNG.choice([2, 3, 4, 6, 9, 14, 22, 35], p=[.14, .16, .16, .16, .14, .12, .08, .04]))
        idx = int(RNG.integers(len(palette)))
        if idx == prev:
            idx = (idx + 3) % len(palette)
        prev = idx
        base = palette[idx] * (0.93 + RNG.random() * 0.14)
        col[y:y + thick] = base
        y += thick
    col = blur_wrap(np.repeat(col[:, None, :], 8, axis=1), 1.2)[:, 0, :]
    img = np.repeat(col[:, None, :], width, axis=1)
    img *= (0.94 + 0.12 * (periodic_noise(height_px, 1.2, 2, 80)[:, :1, None] * 0.5 + 0.5))   # nur senkrecht, bleibt kachelbar
    return np.round(np.clip(img[..., ::-1], 0, 1) * 255).astype(np.uint8)


def rock_normal(n: int = 1024) -> np.ndarray:
    h = periodic_noise(n, 1.9, 2, 300)
    h = np.abs(h) * 0.7 + periodic_noise(n, 1.2, 20, 400) * 0.3
    return height_to_normal(h, strength=6.0)


def granite(n: int = 1024) -> np.ndarray:
    g = periodic_noise(n, 1.5, 2, 100) * 0.4 + periodic_noise(n, 0.8, 30, 400) * 0.35
    g = 0.5 + g * 0.5
    return np.round(np.clip(g, 0, 1) * 255).astype(np.uint8)


def water_waves(n: int = 1024) -> np.ndarray:
    """Windwellen auf einem See: einige gerichtete Wellenzüge (ganzzahlig → kachelbar) plus Kräuselung."""
    u, v = np.meshgrid(np.arange(n) / n, np.arange(n) / n)
    h = np.zeros((n, n))
    for kx, ky, amp in ((5, 3, 1.0), (7, 2, 0.6), (4, 5, 0.5), (11, 6, 0.3), (9, -4, 0.25)):
        h += amp * np.sin(2 * np.pi * (kx * u + ky * v) + RNG.random() * 6.28 + periodic_noise(n, 2.0, 1, 8) * 1.5)
    h += periodic_noise(n, 1.3, 10, 200) * 0.8
    return height_to_normal(h / 3.0, strength=1.8)


def main() -> None:
    OUT.mkdir(parents=True, exist_ok=True)
    for name, fn in (("T_SandRipple_N", sand_ripples), ("T_SandGrain", sand_grain), ("T_Strata", strata),
                     ("T_Rock_N", rock_normal), ("T_Granite", granite), ("T_Water_N", water_waves)):
        img = fn()
        if img.ndim == 2:   # als RGB speichern: Unreal importiert es dann als normale (lineare) Farbtextur
            img = cv2.cvtColor(img, cv2.COLOR_GRAY2BGR)
        cv2.imwrite(str(OUT / f"{name}.png"), img)
        print(f"{name}.png  {img.shape[1]}×{img.shape[0]}")


if __name__ == "__main__":
    main()
