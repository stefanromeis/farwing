"""Erzeugt die Wüste des Browser-Prototyps als Höhenkarte für eine Unreal-Landscape.

Gleiche Mathematik wie prototype/js/world.js (Simplex-Rauschen, Dünen, Tafelberge, Flüsse, Seen),
nur vektorisiert mit NumPy. Ausgabe (in unreal/Farwing/SourceArt/Terrain/, nicht im Repo):

  heightmap.png      16-Bit-Graustufen, direkt in Unreal importierbar
  layer_sand.png     Malschicht „Sand“            (8 Bit, 0–255)
  layer_rock.png     Malschicht „Fels“ (Tafelberge)
  layer_wet.png      Malschicht „Ufer“ (feuchter Sand an Flüssen/Seen)
  water_mask.png     Wo Wasser steht (für spätere Seen/Flüsse)
  preview.png        farbige Übersicht
  terrain.json       Maße und Import-Werte für Unreal

Aufruf:  tracker/.venv/bin/python tools/terrain/generate_heightmap.py [--size 4033] [--spacing 2]
"""
from __future__ import annotations

import argparse
import json
import math
import time
from pathlib import Path

import cv2
import numpy as np

ROOT = Path(__file__).resolve().parents[2]
OUT = ROOT / "unreal" / "Farwing" / "SourceArt" / "Terrain"

# ---------------------------------------------------------------- Simplex wie in world.js

def _mulberry(seed: int):
    s = seed & 0xFFFFFFFF

    def rnd() -> float:
        nonlocal s
        s = (s + 0x6D2B79F5) & 0xFFFFFFFF
        t = ((s ^ (s >> 15)) * (1 | s)) & 0xFFFFFFFF
        t = ((t + (((t ^ (t >> 7)) * (61 | t)) & 0xFFFFFFFF)) & 0xFFFFFFFF) ^ t
        return ((t ^ (t >> 14)) & 0xFFFFFFFF) / 4294967296.0
    return rnd


def _make_perm(seed: int) -> np.ndarray:
    rnd = _mulberry(seed)
    p = list(range(256))
    for i in range(255, 0, -1):
        j = math.floor(rnd() * (i + 1))
        p[i], p[j] = p[j], p[i]
    return np.array(p + p, dtype=np.int64)


PERM = _make_perm(1337)
GX = np.array([1, -1, 1, -1, 1, -1, 0, 0], dtype=np.float64)
GY = np.array([1, 1, -1, -1, 0, 0, 1, -1], dtype=np.float64)
F2 = 0.5 * (math.sqrt(3) - 1)
G2 = (3 - math.sqrt(3)) / 6


def noise(x, y):
    x = np.asarray(x, dtype=np.float64)
    y = np.asarray(y, dtype=np.float64)
    s = (x + y) * F2
    i = np.floor(x + s).astype(np.int64)
    j = np.floor(y + s).astype(np.int64)
    t = (i + j) * G2
    x0 = x - (i - t)
    y0 = y - (j - t)
    i1 = (x0 > y0).astype(np.int64)
    j1 = 1 - i1
    x1 = x0 - i1 + G2
    y1 = y0 - j1 + G2
    x2 = x0 - 1 + 2 * G2
    y2 = y0 - 1 + 2 * G2
    ii = i & 255
    jj = j & 255
    n = np.zeros_like(x)
    for (xc, yc, gi) in (
        (x0, y0, PERM[ii + PERM[jj]] & 7),
        (x1, y1, PERM[ii + i1 + PERM[jj + j1]] & 7),
        (x2, y2, PERM[ii + 1 + PERM[jj + 1]] & 7),
    ):
        tc = 0.5 - xc * xc - yc * yc
        m = tc > 0
        tc = np.where(m, tc, 0.0)
        tc *= tc
        n += np.where(m, tc * tc * (GX[gi] * xc + GY[gi] * yc), 0.0)
    return 70 * n


def fbm(x, y, oct: int):
    s = 0.0
    a = 1.0
    f = 1.0
    n = 0.0
    for i in range(oct):
        s = s + a * noise(x * f + i * 17.3, y * f - i * 9.1)
        n += a
        a *= 0.5
        f *= 2.03
    return s / n


def smoothstep(a, b, x):
    t = np.clip((x - a) / (b - a), 0.0, 1.0)
    return t * t * (3 - 2 * t)


def lerp(a, b, t):
    return a + (b - a) * t


# ---------------------------------------------------------------- Gelände wie in world.js

DUNE_ANGLE = 0.55
CA, SA = math.cos(DUNE_ANGLE), math.sin(DUNE_ANGLE)
A2 = DUNE_ANGLE + 0.9
CA2, SA2 = math.cos(A2), math.sin(A2)


def dune(t):
    f = t - np.floor(t)
    up = np.power(np.minimum(f, 0.72) / 0.72, 1.6)
    y = (1 - f) / 0.28
    return np.where(f < 0.72, up, y * y)


def low_base(x, z):
    return fbm(x * 0.00038, z * 0.00038, 3) * 42


def water_mask(x, z):
    wx = x + noise(x * 0.0011, z * 0.0011 + 40) * 120
    wz = z + noise(x * 0.0011 + 40, z * 0.0011) * 120
    r = np.abs(noise(wx * 0.00021 + 300, wz * 0.00021 - 120))
    region = smoothstep(-0.15, 0.15, noise(x * 0.00009 + 9, z * 0.00009 - 4))
    river = (1 - smoothstep(0.012, 0.035, r)) * region
    river_bank = (1 - smoothstep(0.012, 0.085, r)) * region
    ln = noise(wx * 0.0009 - 77, wz * 0.0009 + 31) + noise(x * 0.004, z * 0.004 + 3) * 0.06
    lake = smoothstep(0.6, 0.7, ln)
    lake_bank = smoothstep(0.5, 0.68, ln)
    return np.maximum(river, lake), np.maximum(river_bank, lake_bank)


def height(x, z):
    """Gibt Höhe, Wassermaske, Ufermaske, Tafelbergmaske und Wasserspiegel zurück (Meter)."""
    low = low_base(x, z)
    h = low.copy()
    wet, bank = water_mask(x, z)
    dry = 1 - bank * 0.92
    u = x * CA + z * SA
    v = -x * SA + z * CA
    warp = noise(u * 0.0018 + 4.1, v * 0.0011) * 70 + noise(u * 0.005, v * 0.0035 + 8.2) * 18
    amp = 0.55 + 0.45 * noise(x * 0.0007 + 11.7, z * 0.0007 - 7.3)
    h += dune((u + warp) / 230) * 30 * amp * dry
    u2 = x * CA2 + z * SA2
    h += dune((u2 + warp * 0.4) / 63) * 4.5 * (0.5 + 0.5 * noise(x * 0.0031, z * 0.0031 + 2.2)) * dry
    h = np.where(wet > 0, lerp(h, low - 7, smoothstep(0, 1, wet)), h)

    m = fbm(x * 0.00032 + 71.3, z * 0.00032 - 23.1, 3)
    mesa = smoothstep(0.36, 0.44, m) * (1 - bank)
    steps = np.floor(mesa * 3.999) / 3
    prof = lerp(mesa, steps, 0.5)
    top = 115 + noise(x * 0.0025 + 5, z * 0.0025) * 18
    k = np.minimum(1, mesa * 1.6)
    hm = h * (1 - 0.7 * k) + top * prof + fbm(x * 0.02, z * 0.02, 2) * 4 * k
    h = np.where(mesa > 0, hm, h)
    return h, wet, bank, mesa, low - 4


# ---------------------------------------------------------------- Ausgabe

def find_origin(extent: float) -> tuple[float, float]:
    """Sucht einen Ausschnitt mit Seen, Fluss und Tafelbergen (grobes Raster)."""
    best, best_score = (0.0, 0.0), -1e9
    n = 48
    lin = np.linspace(0, extent, n)
    for oz in range(-24000, 24001, 4000):
        for ox in range(-24000, 24001, 4000):
            X, Z = np.meshgrid(ox + lin, oz + lin)
            h, wet, bank, mesa, wl = height(X, Z)
            water = float(np.mean((wet > 0.5) & (h < wl)))
            rock = float(np.mean(mesa > 0.3))
            # etwas Wasser (2–6 %), ein paar Tafelberge (5–15 %), Rest Dünen
            score = -abs(water - 0.04) * 8 - abs(rock - 0.10) * 4
            if score > best_score:
                best, best_score = (float(ox), float(oz)), score
    return best


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--size", type=int, default=4033, help="Punkte pro Seite (Unreal-Größe, z. B. 2017, 4033, 8129)")
    ap.add_argument("--spacing", type=float, default=2.0, help="Meter zwischen zwei Punkten")
    ap.add_argument("--origin", type=float, nargs=2, help="Weltausschnitt (x z) im Prototyp, sonst automatisch")
    args = ap.parse_args()

    n, sp = args.size, args.spacing
    extent = (n - 1) * sp
    ox, oz = args.origin if args.origin else find_origin(extent)
    print(f"Ausschnitt: x {ox:.0f} … {ox + extent:.0f}, z {oz:.0f} … {oz + extent:.0f}  ({extent / 1000:.1f} km)")

    H = np.empty((n, n), np.float32)
    WET = np.empty((n, n), np.float32)
    BANK = np.empty((n, n), np.float32)
    MESA = np.empty((n, n), np.float32)
    WL = np.empty((n, n), np.float32)
    xs = ox + np.arange(n) * sp
    t0 = time.time()
    chunk = 128
    for r0 in range(0, n, chunk):
        r1 = min(n, r0 + chunk)
        X, Z = np.meshgrid(xs, oz + np.arange(r0, r1) * sp)
        h, wet, bank, mesa, wl = height(X, Z)
        H[r0:r1], WET[r0:r1], BANK[r0:r1], MESA[r0:r1], WL[r0:r1] = h, wet, bank, mesa, wl
        print(f"\r  {r1 / n * 100:5.1f} %", end="", flush=True)
    print(f"  ({time.time() - t0:.0f} s)")

    # Unreal: Höhe(cm) = (Wert − 32768) · ZScale / 128. Mit ZScale 100 → ±256 m, Auflösung 7,8 mm.
    z_scale = 100.0
    h16 = np.clip(np.round(H * 100 * 128 / z_scale + 32768), 0, 65535).astype(np.uint16)
    OUT.mkdir(parents=True, exist_ok=True)
    cv2.imwrite(str(OUT / "heightmap.png"), h16)

    water = ((WET > 0.5) & (H < WL)).astype(np.float32)
    rock = np.clip(MESA * 1.6, 0, 1)
    wet_sand = np.clip(BANK * 1.4, 0, 1) * (1 - rock)
    sand = np.clip(1 - rock - wet_sand, 0, 1)
    to8 = lambda a: np.round(np.clip(a, 0, 1) * 255).astype(np.uint8)
    cv2.imwrite(str(OUT / "layer_sand.png"), to8(sand))
    cv2.imwrite(str(OUT / "layer_rock.png"), to8(rock))
    cv2.imwrite(str(OUT / "layer_wet.png"), to8(wet_sand))
    cv2.imwrite(str(OUT / "water_mask.png"), to8(water))

    # farbige Übersicht (1024 px) mit Schummerung
    small = cv2.resize(H, (1024, 1024), interpolation=cv2.INTER_AREA)
    gy, gx = np.gradient(small, extent / 1024)
    shade = np.clip(0.6 + (gx * -0.7 + gy * -0.7) * 1.5, 0.15, 1.3)[..., None]
    sand_c = np.array([120, 175, 214], np.float32)   # BGR
    rock_c = np.array([70, 100, 150], np.float32)
    wet_c = np.array([80, 120, 150], np.float32)
    water_c = np.array([110, 90, 40], np.float32)
    rs = cv2.resize(rock, (1024, 1024))[..., None]
    ws = cv2.resize(wet_sand, (1024, 1024))[..., None]
    wa = cv2.resize(water, (1024, 1024))[..., None]
    col = sand_c * (1 - rs - ws) + rock_c * rs + wet_c * ws
    col = col * shade
    col = col * (1 - wa) + water_c * wa
    cv2.imwrite(str(OUT / "preview.png"), np.clip(col, 0, 255).astype(np.uint8))

    meta = {
        "size": n, "spacing_m": sp, "extent_m": extent, "origin_prototype_xz": [ox, oz],
        "height_min_m": float(H.min()), "height_max_m": float(H.max()),
        "water_level_mean_m": float(WL[water > 0].mean()) if water.any() else None,
        "water_fraction": float(water.mean()), "rock_fraction": float((rock > 0.5).mean()),
        "unreal_import": {
            "location_cm": [-extent * 50, -extent * 50, 0],
            "scale": [sp * 100, sp * 100, z_scale],
            "section_size": "63x63 quads", "sections_per_component": "2x2",
        },
    }
    (OUT / "terrain.json").write_text(json.dumps(meta, indent=2))
    print(json.dumps(meta, indent=2))


if __name__ == "__main__":
    main()
