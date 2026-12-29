"""Erzeugt die Wüste des Browser-Prototyps als Höhenkarte für eine Unreal-Landscape.

Gleiche Mathematik wie prototype/js/world.js (Simplex-Rauschen, Dünen, Tafelberge, Flüsse, Seen),
nur vektorisiert mit NumPy. Ausgabe (in unreal/Farwing/SourceArt/Terrain/, nicht im Repo):

  heightmap.png      16-Bit-Graustufen, direkt in Unreal importierbar
  layer_sand.png     Malschicht „Sand“            (8 Bit, 0–255)
  layer_rock.png     Malschicht „Fels“ (Tafelberge)
  layer_wet.png      Malschicht „Ufer“ (feuchter Sand an Flüssen/Seen)
  layer_mountain.png Malschicht „Gebirge“ (Granit, ohne Schichtbänder)
  water_mask.png     Wo Wasser steht (für spätere Seen/Flüsse)
  preview.png        farbige Übersicht
  terrain.json       Maße und Import-Werte für Unreal

Aufruf:  tracker/.venv/bin/python tools/terrain/generate_heightmap.py [--size 4033] [--spacing 2]
Dünen:   … generate_heightmap.py --dunes   → nur Dünenmeer mit wenigen Seen, ohne Gebirge und Tafelberge,
         Ausgabe nach SourceArt/TerrainDunes/ (für Scripts/build_dunes.py)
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
    if PROTOTYPE_EXACT:
        up = np.power(np.minimum(f, 0.72) / 0.72, 1.6)
        y = (1 - f) / 0.28
        return np.where(f < 0.72, up, y * y)
    # Luvseite und Leeseite als zwei Kurven, am Kamm weich ineinander übergeblendet (Soft-Minimum):
    # ein harter Knick zeichnet sich auf dem 2-m-Raster als gezackte Lichtkante ab
    up = np.power(f / 0.72, 1.6)
    down = np.square((1 - f) / 0.28)
    k = 0.12
    hk = np.maximum(k - np.abs(up - down), 0) / k
    return np.minimum(up, down) - hk * hk * k * 0.25


def low_base(x, z):
    return fbm(x * 0.00038, z * 0.00038, 3) * 42


def water_mask(x, z):
    wx = x + noise(x * 0.0011, z * 0.0011 + 40) * 120
    wz = z + noise(x * 0.0011 + 40, z * 0.0011) * 120
    r = np.abs(noise(wx * 0.00021 + 300, wz * 0.00021 - 120))
    region = 0.0 if DUNES else smoothstep(-0.15, 0.15, noise(x * 0.00009 + 9, z * 0.00009 - 4))
    river = (1 - smoothstep(0.012, 0.035, r)) * region
    river_bank = (1 - smoothstep(0.012, 0.085, r)) * region
    ln = noise(wx * 0.0009 - 77, wz * 0.0009 + 31) + noise(x * 0.004, z * 0.004 + 3) * 0.06
    lo = 0.79 if DUNES else 0.6   # Dünen: nur vereinzelte Seen in Senken
    lake = smoothstep(lo, lo + 0.1, ln)
    lake_bank = smoothstep(lo - 0.1, lo + 0.08, ln)
    return np.maximum(river, lake), np.maximum(river_bank, lake_bank)


DUNES = False   # --dunes: nur Dünen, keine Flüsse, wenige Seen, kein Fels
PROTOTYPE_EXACT = False   # True: exakt wie world.js (zum Vergleich mit dem Prototyp)


def relief(x, z):
    """Unreal: großräumiges Relief – Becken und Höhenzüge über mehrere Kilometer (Meter)."""
    return fbm(x * 0.00021 + 31.7, z * 0.00021 - 17.3, 4) * 95


def mountains(x, z, bank):
    """Unreal: Felsgebirge (Jebel), roh (vor der Erosion). Gibt Höhe und Regionsmaske zurück."""
    # Koordinaten verzerren, sonst laufen Grate des Simplex-Rauschens auffällig gerade
    wx = x + fbm(x * 0.0006 + 7.7, z * 0.0006 - 3.1, 3) * 650
    wz = z + fbm(x * 0.0006 - 9.4, z * 0.0006 + 5.2, 3) * 650
    region = smoothstep(0.05, 0.38, fbm(wx * 0.00013 - 50.2, wz * 0.00013 + 20.9, 3)) * (1 - bank)
    ridge = np.zeros_like(x)
    amp, freq, weight = 0.6, 0.0007, 1.0
    for i in range(4):   # geriffeltes fbm: feinere Grate sitzen auf den groben
        r = 1 - np.abs(noise(wx * freq + i * 13.1, wz * freq - i * 7.7))
        r = r ** 1.6 * weight
        ridge += r * amp
        weight = np.clip(r * 1.4, 0, 1)
        amp *= 0.42
        freq *= 2.0
    base = smoothstep(0.0, 1.0, region)
    return ridge * base * 250, region


def thermal_erosion(h: np.ndarray, cell_m: float, talus_deg: np.ndarray, iters: int, rate: float = 0.5) -> np.ndarray:
    """Thermische Erosion: Material rutscht ab, wo der Hang steiler als der Schuttwinkel ist.
    Bricht Nadelspitzen und Sägezahn-Grate ab und bildet Schutthalden am Fuß.
    8 Nachbarn und ein örtlich schwankender Schuttwinkel verhindern gerade, gitterförmige Flanken."""
    h = h.astype(np.float32).copy()
    tan = np.tan(np.radians(talus_deg)).astype(np.float32)
    dirs = [(0, 1, 1.0), (1, 0, 1.0), (1, 1, math.sqrt(2)), (1, -1, math.sqrt(2))]
    k = rate / 8
    for _ in range(iters):
        for dy, dx, dist in dirs:
            nb = np.roll(h, (-dy, -dx), axis=(0, 1))
            d = h - nb
            lim = tan * cell_m * dist
            f = np.sign(d) * np.maximum(np.abs(d) - lim, 0) * k
            h -= f
            h += np.roll(f, (dy, dx), axis=(0, 1))
    return h


def eroded_mountains(ox: float, oz: float, n: int, sp: float, coarse: int = 4):
    """Gebirge für den ganzen Ausschnitt: grob rechnen, erodieren, auf volle Auflösung bringen."""
    nc = (n - 1) // coarse + 1
    csp = sp * coarse
    X, Z = np.meshgrid(ox + np.arange(nc) * csp, oz + np.arange(nc) * csp)
    _, bank = water_mask(X, Z)
    mtn, region = mountains(X, Z, bank)
    before = float(mtn.max())
    talus = 34 + 10 * (fbm(X * 0.004 + 4.4, Z * 0.004 - 8.8, 2) * 0.5 + 0.5)   # 34–44°, örtlich verschieden
    pad = 24   # Rand auffüllen, sonst tauscht die Erosion Material über den Kartenrand hinweg aus
    mtn = thermal_erosion(np.pad(mtn, pad, mode="edge"), csp, np.pad(talus, pad, mode="edge"), iters=120)[pad:-pad, pad:-pad]
    # zurück auf das feine Raster (Eckpunkte deckungsgleich)
    idx = (np.arange(n) / coarse).astype(np.float32)
    mx, my = np.meshgrid(idx, idx)
    # linear + leicht weichzeichnen: kubisch hinterließ ein feines Gittermuster in den Hängen
    up = lambda a: cv2.GaussianBlur(cv2.remap(a.astype(np.float32), mx, my, cv2.INTER_LINEAR,
                                              borderMode=cv2.BORDER_REPLICATE), (0, 0), coarse * 0.6)
    mtn_f, reg_f = up(mtn), np.clip(up(region), 0, 1)
    # feine Felsstruktur zurückgeben, die beim groben Rechnen fehlt
    Xf, Zf = np.meshgrid(ox + np.arange(n) * sp, oz + np.arange(n) * sp)
    detail = fbm(Xf * 0.011 + 3.3, Zf * 0.011 - 1.1, 3) * 2.5   # feinere Struktur liefert die Fels-Normalmap
    mtn_f = np.maximum(mtn_f + detail * smoothstep(5, 40, mtn_f), 0)
    print(f"  Gebirge: höchste Spitze {before:.0f} m → nach Erosion {float(mtn.max()):.0f} m")
    return mtn_f.astype(np.float32), reg_f.astype(np.float32)


def height(x, z, mtn_pre=None):
    """Gibt Höhe, Wassermaske, Ufermaske, Felsmaske, Wasserspiegel und Gebirgsmaske zurück (Meter).
    mtn_pre: vorab erodiertes Gebirge (Höhe, Region) für genau diese Punkte; sonst roh berechnet."""
    low = low_base(x, z)
    rel = 0.0 if PROTOTYPE_EXACT else relief(x, z)
    low = low + rel                     # Wasserspiegel folgt dem Relief, Seen bleiben in Senken
    h = low.copy()
    wet, bank = water_mask(x, z)
    dry = 1 - bank * 0.92
    if PROTOTYPE_EXACT or DUNES:
        mtn, mregion = 0.0, 0.0
    else:
        mtn, mregion = mountains(x, z, bank) if mtn_pre is None else mtn_pre
        dry = dry * (1 - 0.85 * mregion)  # im Gebirge kaum Dünen
    u = x * CA + z * SA
    v = -x * SA + z * CA
    warp = noise(u * 0.0018 + 4.1, v * 0.0011) * 70 + noise(u * 0.005, v * 0.0035 + 8.2) * 18
    amp = 0.55 + 0.45 * noise(x * 0.0007 + 11.7, z * 0.0007 - 7.3)
    h += dune((u + warp) / 230) * 30 * amp * dry
    u2 = x * CA2 + z * SA2
    h += dune((u2 + warp * 0.4) / 63) * 4.5 * (0.5 + 0.5 * noise(x * 0.0031, z * 0.0031 + 2.2)) * dry
    if not PROTOTYPE_EXACT:
        # Riesendünen (Draa): lange Rücken, auf denen die kleinen Dünen sitzen; nur in „Dünenmeeren“
        sea = smoothstep(-0.25, 0.45, noise(x * 0.00028 + 3.1, z * 0.00028 - 6.6))
        if DUNES:   # überall Dünenmeer, Riesendünen nur unterschiedlich hoch
            sea = 0.45 + 0.55 * sea
        h += dune((u + warp * 2.5) / 1350) * 62 * sea * dry
        h += mtn
    h = np.where(wet > 0, lerp(h, low - 7, smoothstep(0, 1, wet)), h)

    if DUNES:
        z0 = np.zeros_like(h)
        return h, wet, bank, z0, low - 4, z0
    m = fbm(x * 0.00032 + 71.3, z * 0.00032 - 23.1, 3)
    mesa = smoothstep(0.36, 0.44, m) * (1 - bank)
    if PROTOTYPE_EXACT:
        mesa_h = mesa
        steps = np.floor(mesa * 3.999) / 3
        detail, keep = 4.0, 0.3
    else:
        mesa = mesa * (1 - mregion)       # keine Tafelberge mitten im Gebirge
        # Unreal: Terrassen als steile, aber stetige Stufen statt Höhensprüngen (sonst senkrechte Streifen
        # an den Wänden), dazu glattere, steinige Plateaus ohne Dünenbuckel.
        t = mesa * 3.0
        steps = (np.floor(t) + smoothstep(0.3, 1.0, t - np.floor(t))) / 3.0
        detail, keep = 1.6, 0.05
    prof = lerp(mesa, steps, 0.5)
    top = 115 + noise(x * 0.0025 + 5, z * 0.0025) * 18
    k = np.minimum(1, mesa * 1.6)
    rough = fbm(x * 0.02, z * 0.02, 2) * detail + (0 if PROTOTYPE_EXACT else noise(x * 0.09, z * 0.09) * 0.35)
    # Plateau-Oberkante sitzt auf dem Relief (rel = 0 im Prototyp-Modus)
    hm = h * (1 - (1 - keep) * k) + (top + rel) * prof + rel * k * (1 - prof) + rough * k
    h = np.where(mesa > 0, hm, h)
    if not PROTOTYPE_EXACT:
        # Schuttfuß: flacher Hang aus Geröll rund um die Wände
        foot = smoothstep(0.30, 0.40, m) * (1 - bank) * (1 - mregion)
        h = h + top * 0.11 * foot * (1 - k)
        mesa = np.maximum(mesa, foot * 0.35)
        # Fels im Gebirge, an Graten mehr als in den Tälern
    mount = np.zeros_like(h) if PROTOTYPE_EXACT else smoothstep(4, 30, mtn) * smoothstep(0.2, 0.6, mregion)   # Gebirgsfels
    return h, wet, bank, mesa, low - 4, mount


# ---------------------------------------------------------------- Ausgabe

def find_origin(extent: float) -> tuple[float, float]:
    """Sucht einen Ausschnitt mit Seen, Fels und viel Relief (grobes Raster)."""
    best, best_score = (0.0, 0.0), -1e9
    n = 48
    lin = np.linspace(0, extent, n)
    for oz in range(-24000, 24001, 4000):
        for ox in range(-24000, 24001, 4000):
            X, Z = np.meshgrid(ox + lin, oz + lin)
            h, wet, bank, mesa, wl, mount = height(X, Z)
            water = float(np.mean((wet > 0.5) & (h < wl)))
            rock = float(np.mean(np.maximum(mesa, mount) > 0.3))
            span = float(np.percentile(h, 98) - np.percentile(h, 2))
            # etwas Wasser (≈4 %), Fels (≈15 %), viel Höhenunterschied
            if DUNES:   # wenig Wasser (≈1 %), hohe Dünen
                score = -abs(water - 0.006) * 30 + min(span, 200) / 200
            else:
                score = -abs(water - 0.04) * 8 - abs(rock - 0.15) * 4 + min(span, 300) / 300
            if score > best_score:
                best, best_score = (float(ox), float(oz)), score
    return best


WATER_STEP = 4   # Wasserraster: jeder 4. Höhenpunkt (8 m)


def write_water_levels(water: np.ndarray, wl: np.ndarray, h: np.ndarray) -> None:
    """water.r16 für AFarwingWater: Kopf (uint32 Punkte pro Seite, uint32 Schritt in Höhenpunkten),
    dann uint16 je Punkt: 0 = kein Wasser, sonst (Wasserspiegel_m + 500) · 50.
    Die Fläche wird zwei Rasterzellen über das Ufer hinaus gezogen, damit sie unter dem Ufer verschwindet."""
    s = WATER_STEP
    wc = water[::s, ::s] > 0.5
    # auch Wasser zwischen den Rasterpunkten erfassen
    pooled = cv2.dilate(water.astype(np.uint8), np.ones((s, s), np.uint8))[::s, ::s] > 0
    near = cv2.dilate((wc | pooled).astype(np.uint8), np.ones((5, 5), np.uint8)) > 0
    lvl = wl[::s, ::s]
    # an den Rändern den Spiegel der Nachbarn fortsetzen, aber nie über dem Gelände der eigentlichen Seefläche
    out = np.where(near, np.round((lvl + 500) * 50), 0)
    out = np.clip(out, 0, 65535).astype(np.uint16)
    with open(OUT / "water.r16", "wb") as f:
        f.write(np.array([out.shape[0], s], np.uint32).tobytes())
        f.write(out.tobytes())
    print(f"  Wasser: {wc.mean() * 100:.1f} % der Fläche, Raster {out.shape[0]}², {near.sum()} Punkte")


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--size", type=int, default=4033, help="Punkte pro Seite (Unreal-Größe, z. B. 2017, 4033, 8129)")
    ap.add_argument("--spacing", type=float, default=2.0, help="Meter zwischen zwei Punkten")
    ap.add_argument("--origin", type=float, nargs=2, help="Weltausschnitt (x z) im Prototyp, sonst automatisch")
    ap.add_argument("--dunes", action="store_true", help="nur Dünen mit wenigen Seen, Ausgabe nach SourceArt/TerrainDunes")
    args = ap.parse_args()
    global DUNES, OUT
    if args.dunes:
        DUNES = True
        OUT = OUT.parent / "TerrainDunes"

    n, sp = args.size, args.spacing
    extent = (n - 1) * sp
    ox, oz = args.origin if args.origin else find_origin(extent)
    print(f"Ausschnitt: x {ox:.0f} … {ox + extent:.0f}, z {oz:.0f} … {oz + extent:.0f}  ({extent / 1000:.1f} km)")

    H = np.empty((n, n), np.float32)
    WET = np.empty((n, n), np.float32)
    BANK = np.empty((n, n), np.float32)
    MESA = np.empty((n, n), np.float32)
    WL = np.empty((n, n), np.float32)
    MOUNT = np.empty((n, n), np.float32)
    xs = ox + np.arange(n) * sp
    t0 = time.time()
    chunk = 128
    if DUNES:
        MTN = REG = np.zeros((n, n), np.float32)
    else:
        MTN, REG = eroded_mountains(ox, oz, n, sp)
    for r0 in range(0, n, chunk):
        r1 = min(n, r0 + chunk)
        X, Z = np.meshgrid(xs, oz + np.arange(r0, r1) * sp)
        h, wet, bank, mesa, wl, mount = height(X, Z, (MTN[r0:r1], REG[r0:r1]))
        H[r0:r1], WET[r0:r1], BANK[r0:r1], MESA[r0:r1], WL[r0:r1], MOUNT[r0:r1] = h, wet, bank, mesa, wl, mount
        print(f"\r  {r1 / n * 100:5.1f} %", end="", flush=True)
    print(f"  ({time.time() - t0:.0f} s)")

    # Unreal: Höhe(cm) = (Wert − 32768) · ZScale / 128. Mit ZScale 100 → ±256 m, Auflösung 7,8 mm.
    # Z-Skalierung so wählen, dass der Höhenbereich hineinpasst (in 50er-Schritten)
    need = max(abs(float(H.min())), abs(float(H.max()))) * 1.05
    z_scale = max(100.0, math.ceil(need / 2.56 / 50) * 50)
    h16 = np.clip(np.round(H * 100 * 128 / z_scale + 32768), 0, 65535).astype(np.uint16)
    OUT.mkdir(parents=True, exist_ok=True)
    cv2.imwrite(str(OUT / "heightmap.png"), h16)

    water = ((WET > 0.5) & (H < WL)).astype(np.float32)
    mountain = np.clip(MOUNT * 1.3, 0, 1)
    rock = np.clip(MESA * 1.6, 0, 1) * (1 - mountain)
    wet_sand = np.clip(BANK * 1.4, 0, 1) * np.clip(1 - rock - mountain, 0, 1)
    sand = np.clip(1 - rock - mountain - wet_sand, 0, 1)
    to8 = lambda a: np.round(np.clip(a, 0, 1) * 255).astype(np.uint8)
    cv2.imwrite(str(OUT / "layer_sand.png"), to8(sand))
    cv2.imwrite(str(OUT / "layer_rock.png"), to8(rock))
    cv2.imwrite(str(OUT / "layer_wet.png"), to8(wet_sand))
    cv2.imwrite(str(OUT / "layer_mountain.png"), to8(mountain))
    cv2.imwrite(str(OUT / "water_mask.png"), to8(water))
    write_water_levels(water, WL, H)

    # farbige Übersicht (1024 px) mit Schummerung
    small = cv2.resize(H, (1024, 1024), interpolation=cv2.INTER_AREA)
    gy, gx = np.gradient(small, extent / 1024)
    shade = np.clip(0.6 + (gx * -0.7 + gy * -0.7) * 1.5, 0.15, 1.3)[..., None]
    sand_c = np.array([120, 175, 214], np.float32)   # BGR
    rock_c = np.array([70, 100, 150], np.float32)
    wet_c = np.array([80, 120, 150], np.float32)
    water_c = np.array([110, 90, 40], np.float32)
    rs = cv2.resize(np.maximum(rock, mountain), (1024, 1024))[..., None]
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
        "water_fraction": float(water.mean()), "rock_fraction": float((rock > 0.5).mean()), "mountain_fraction": float((mountain > 0.5).mean()),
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
