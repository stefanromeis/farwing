"""Baut einen Wanderfalken in Blender, komplett per Skript: Körper mit gemalter Textur, Federkarten
(Schwungfedern, Deckfedern, Schwanz, Konturfedern) mit Feder-Atlas, Kopf mit Schnabel und Augen, Beine,
Skelett mit Gewichten. Export als FBX für Unreal, dazu Testbilder.

Aufruf:
  /Applications/Blender.app/Contents/MacOS/Blender --background --python tools/blender/build_falcon.py -- [--render] [--pose stand]

Ausgabe in unreal/Farwing/SourceArt/Falcon/ (nicht im Repo, wird hieraus erzeugt):
  falcon.fbx, T_FalconFeathers.png (Feder-Atlas, Alpha = Maske), T_FalconBody.png, falcon.blend, render_*.png

Koordinaten in Blender: X vorn, Y links, Z oben, Meter. Seite s = +1 links, −1 rechts.
Farben als lineare Vertexfarben; die Texturen tragen Helligkeit und Muster, die Vertexfarbe den Farbton.
"""
import math
import os
import sys

import bmesh
import bpy
import numpy as np
from mathutils import Matrix, Quaternion, Vector

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
OUT = os.path.join(ROOT, "unreal", "Farwing", "SourceArt", "Falcon")
ARGS = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
RNG = np.random.default_rng(7)


def smoothstep(a, b, x):
    t = np.clip((x - a) / (b - a), 0.0, 1.0)
    return t * t * (3 - 2 * t)


def lin(r, g, b):
    """sRGB 0–255 → linear"""
    f = lambda c: (c / 255.0) ** 2.2
    return (f(r), f(g), f(b), 1.0)


# ------------------------------------------------------------------ Farben (Wanderfalke, adult)
SLATE = lin(88, 98, 114)          # Rücken, Oberflügel
SLATE_DARK = lin(56, 60, 70)      # Handschwingen oben
SLATE_LIGHT = lin(112, 122, 136)  # Bürzel
CREAM = lin(234, 226, 208)        # Bauch, Unterflügel
CREAM_WARM = lin(222, 200, 170)
HOOD = lin(22, 22, 26)
YELLOW = lin(232, 186, 40)
BEAK = lin(70, 78, 92)
BLACK = lin(14, 12, 12)
WHITE = (1.0, 1.0, 1.0, 1.0)

# ------------------------------------------------------------------ Feder-Atlas
# 4 × 2 Zellen à 512 × 1024 px, Feder senkrecht (Ansatz unten, Spitze oben). Helligkeit × Vertexfarbe.
CELL = {"primary": (0, 0), "secondary": (1, 0), "tail": (2, 0), "covert": (3, 0),
        "contour": (0, 1), "primary_bar": (1, 1), "secondary_bar": (2, 1), "covert_bar": (3, 1),
        "belly": (0, 2), "breast": (1, 2), "back": (2, 2)}
ROWS = 3
CW, CH = 512, 1024


def paint_feather(kind):
    ys, xs = np.mgrid[0:CH, 0:CW]
    t = (ys + 0.5) / CH                       # 0 Ansatz … 1 Spitze
    w = (xs + 0.5) / CW * 2 - 1               # −1 … 1 quer
    base = kind.split("_")[0]
    barred = kind.endswith("_bar")
    # Feder biegt sich zur Spitze hin zur Hinterkante (w > 0): Schaft und Umriss geschwungen
    w = w - {"primary": 0.22, "secondary": 0.1, "tail": 0.06, "covert": 0.1}.get(base, 0.0) * t ** 2
    if base == "primary":                     # schmal, spitz, Außenfahne (w < 0) schmaler
        hw = 0.95 * np.sqrt(np.clip(1 - t ** 3, 0, 1)) * smoothstep(0.0, 0.12, t) * (1 - t) ** 0.3
        hw = np.where(w < 0, hw * 0.55 * (1 - 0.25 * smoothstep(0.52, 0.64, t)),   # Einkerbung der Außenfahne
                      hw * (1 - 0.08 * smoothstep(0.6, 0.72, t)))
    elif base == "secondary":                 # breit, abgerundet, leicht eingekerbt
        hw = 0.95 * np.sqrt(np.clip(1 - t ** 5, 0, 1)) * smoothstep(0.0, 0.1, t)
        hw = np.where(w < 0, hw * 0.62, hw)
    elif base == "tail":
        tip = np.sqrt(np.clip(1 - ((t - 0.8) / 0.2) ** 2, 0, 1))
        hw = 0.92 * np.where(t > 0.8, tip, 1.0) * smoothstep(0.0, 0.06, t)
    elif base == "covert":
        hw = 0.97 * np.sqrt(np.clip(1 - t ** 2.2, 0, 1)) * smoothstep(0.0, 0.15, t)
    else:                                     # contour: rund, unten flaumig
        hw = 0.98 * np.sqrt(np.clip(1 - t ** 2, 0, 1)) * smoothstep(0.0, 0.25, t)

    aw = np.abs(w)
    b = t - aw * 0.35                         # Äste laufen schräg zur Spitze
    band = np.floor(b * 70).astype(np.int64)
    rnd = (np.sin(band * 12.9898 + (w > 0) * 78.233) * 43758.5453) % 1.0
    # Zerfransung: einzelne Äste weichen am Rand zurück
    fray = np.where(rnd < (0.02 if base == "primary" else 0.08), 0.88 + 0.1 * rnd, 1.0)
    edge = hw * np.where(aw / np.maximum(hw, 1e-3) > 0.6, fray, 1.0)
    alpha = smoothstep(0.0, 0.08 if base in ("contour", "belly", "breast", "back") else 0.025, edge - aw)
    if base in ("contour", "belly", "breast", "back"):   # Flaum am Ansatz
        fluff = (np.sin(xs * 0.9 + np.sin(ys * 0.05) * 5) * 0.5 + 0.5) * smoothstep(0.32, 0.05, t)
        alpha *= np.where(t < 0.3, 1 - fluff * 0.7, 1.0)

    lum = np.full(t.shape, 0.82)
    lum *= (0.98 + 0.02 * np.sin(b * 900)) if base in ("contour", "belly", "breast", "back") else (0.94 + 0.06 * np.sin(b * 900))
    lum *= (0.95 + 0.05 * smoothstep(0.0, 0.5, t)) if base in ("contour", "belly", "breast", "back") else (0.74 + 0.26 * smoothstep(0.0, 0.5, t))
    rel = aw / np.maximum(hw, 1e-3)
    if base in ("covert", "contour"):         # heller Saum (Schuppenmuster auf Rücken und Flügeln)
        lum *= 1 + (0.0 if base == "contour" else 0.1) * smoothstep(0.55, 0.95, np.sqrt(rel ** 2 + (smoothstep(0.55, 1.0, t)) ** 2))
    if base == "covert" and not barred:       # Oberflügeldecken: schwache dunkle Binde vor dem Saum
        lum *= 1 - 0.16 * smoothstep(0.06, 0.02, np.abs(t + 0.25 * w ** 2 - 0.66))
    if base in ("primary", "secondary") and not barred:   # Oberseite: schwache Bänder
        lum *= 1 - 0.12 * smoothstep(0.3, 0.9, np.sin(t * 2 * math.pi * 6) * 0.5 + 0.5)
    if barred:
        # Unterseite: feine Querbänderung aus Flecken je Fahne (wie beim Wanderfalken),
        # Innen- und Außenfahne gegeneinander versetzt, leicht wellig, zum Schaft und Rand hin auslaufend
        freq = {"primary": 13, "secondary": 12, "covert": 7}.get(base, 9)
        vane = np.where(w > 0, 0.0, 0.5)
        wob = 0.035 * np.sin(aw * 9 + band * 0.7) + 0.02 * np.sin(t * 37)
        ph = (t * freq + vane + wob) % 1.0
        spot = smoothstep(0.42, 0.18, np.abs(ph - 0.5))
        across = np.sin(np.clip(rel, 0, 1) * math.pi) ** 0.6           # Fleckmitte zwischen Schaft und Rand
        strength = 0.42 if base == "covert" else 0.36
        if base == "covert":                  # Decken: herzförmige Tropfen, zur Spitze kräftiger
            strength *= 0.6 + 0.6 * t
        lum *= 1 - strength * spot * (0.35 + 0.65 * across) * smoothstep(0.05, 0.2, t)
        if base == "primary":                 # dunklere Spitzen der Handschwingen
            lum *= 1 - 0.25 * smoothstep(0.72, 0.95, t)
    if base == "tail":                        # Bänder, dunkle Endbinde, heller Spitzensaum
        lum *= 1 - 0.45 * smoothstep(0.3, 0.8, np.sin(t * 2 * math.pi * 7) * 0.5 + 0.5) * (t < 0.82)
        lum *= np.where((t > 0.82) & (t < 0.94), 0.35, 1.0)
        lum = np.where(t > 0.94, np.minimum(lum * 1.6, 1.0), lum)
    if base == "covert" and barred:           # Unterflügeldecken: Tropfenflecken statt Bänder
        pass
    if base == "belly":                       # Bauch/Flanken: zwei feine dunkle Querbinden, dem Federrand folgend
        tb = t + 0.22 * w ** 2
        lum *= 1 - 0.62 * (smoothstep(0.035, 0.012, np.abs(tb - 0.64)) + smoothstep(0.03, 0.01, np.abs(tb - 0.84)))
        lum *= 0.92 + 0.08 * smoothstep(0.3, 0.9, t)
    if base == "back":                        # Rücken: dunkler Schaftstrich und zwei schwache Querbinden (Altvogel)
        tb = t + 0.2 * w ** 2
        lum *= 1 - 0.2 * (smoothstep(0.05, 0.015, np.abs(tb - 0.58)) + smoothstep(0.045, 0.012, np.abs(tb - 0.8)))
        lum *= 1 - 0.18 * smoothstep(0.1, 0.02, aw) * smoothstep(0.3, 0.6, t) * smoothstep(0.95, 0.8, t)
    if base == "breast":                      # Brust: schmaler Tropfenfleck am Schaft
        e = ((t - 0.76) / 0.085) ** 2 + (w / 0.09) ** 2
        lum *= 1 - 0.5 * smoothstep(1.0, 0.55, e)
    rachis = smoothstep(0.035 * (1 - t * 0.8), 0.0, aw) * smoothstep(0.98, 0.7, t)
    if base in ("contour", "belly", "breast", "back"):
        rachis *= 0.25                        # Körperfedern: Schaft kaum sichtbar
    lum = lum * (1 - rachis) + rachis * 0.97  # heller Schaft
    lum = np.clip(lum, 0, 1)
    return np.dstack([lum, lum, lum, alpha])


def build_atlas(path):
    img = np.zeros((CH * ROWS, CW * 4, 4), np.float32)
    for kind, (c, r) in CELL.items():
        y0 = (ROWS - 1 - r) * CH                     # Zeile 0 oben im Bild = obere Hälfte (Blender: Zeilen von unten)
        img[y0:y0 + CH, c * CW:(c + 1) * CW] = paint_feather(kind)
    img[..., :3] = np.where(img[..., 3:4] > 0.01, img[..., :3], 0.5)   # Farbe hinter der Maske, gegen dunkle Säume
    save_image("T_FalconFeathers", img, path)


def atlas_rect(kind):
    c, r = CELL[kind]
    return c / 4, 1 - (r + 1) / ROWS, (c + 1) / 4, 1 - r / ROWS   # u0, v0, u1, v1


def save_image(name, rgba, path):
    h, w = rgba.shape[:2]
    if name in bpy.data.images:
        bpy.data.images.remove(bpy.data.images[name])
    im = bpy.data.images.new(name, w, h, alpha=True)
    im.pixels.foreach_set(rgba.astype(np.float32).ravel())
    im.filepath_raw = path
    im.file_format = "PNG"
    im.save()
    return im


# ------------------------------------------------------------------ Körper
TORSO = [(-21, 2.2, 1.6, 0.5), (-16, 4.2, 3.4, 0.2), (-9, 6.2, 5.6, 0.0), (-2, 7.0, 6.6, 0.0), (4, 6.6, 6.4, 0.4),
         (9, 5.0, 5.0, 1.2), (12, 4.0, 4.0, 2.0), (15, 4.15, 3.95, 2.7), (18, 3.85, 3.55, 2.95), (20.2, 2.75, 2.65, 2.9),
         (21.2, 1.9, 1.9, 2.85), (21.8, 0.5, 0.6, 2.85)]
X0, X1 = -0.21, 0.218


def station(x):
    """Halbbreite, Halbhöhe, Mittel-Z (m) bei x (m), weich interpoliert"""
    xs = [s[0] / 100 for s in TORSO]
    x = min(max(x, xs[0]), xs[-1])
    for i in range(len(xs) - 1):
        if xs[i] <= x <= xs[i + 1]:
            t = (x - xs[i]) / (xs[i + 1] - xs[i])
            t = t * t * (3 - 2 * t)
            a, b = TORSO[i], TORSO[i + 1]
            return tuple((a[k] + (b[k] - a[k]) * t) / 100 for k in (1, 2, 3))
    return TORSO[-1][1] / 100, TORSO[-1][2] / 100, TORSO[-1][3] / 100


def ring_point(x, ang):
    """Punkt auf dem Rumpf: ang = 0 oben, π unten, π/2 links (+Y)"""
    hw, hh, zc = station(x)
    c, s = math.cos(ang), math.sin(ang)
    e = 2.4                                   # Superellipse: etwas kantiger als ein Oval
    sc = math.copysign(abs(c) ** (2 / e), c)
    ss = math.copysign(abs(s) ** (2 / e), s)
    belly = 1.0 + 0.08 * max(0.0, -c)         # Brust etwas voller
    return Vector((x, hw * ss * belly, zc + hh * sc * belly))


EYE_X, EYE_Z = 0.186, 0.036


def paint_rgb(x, ang):
    """Gefiederfarbe (linear RGB) des Rumpfes, vektorisiert: x (m), ang (0 oben, π unten).
    Kopf: dunkle Kappe und Nacken, Bartstreif unter dem Auge, weiße Wange und Kehle.
    Rumpf: schiefergrauer Rücken mit Federsäumen, cremefarbene Unterseite mit Tropfen und Querbändern."""
    x = np.asarray(x, np.float64)
    ang = np.asarray(ang, np.float64)
    d = np.cos(ang)
    side = np.abs(np.sin(ang))
    col = lambda c: np.array(c[:3]).reshape((1,) * x.ndim + (3,))
    # Rumpf
    back = col(SLATE) * (1 - smoothstep(-0.1, -0.2, x)[..., None]) + col(SLATE_LIGHT) * smoothstep(-0.1, -0.2, x)[..., None]
    under = col(CREAM) * smoothstep(-0.02, 0.04, x)[..., None] + col(CREAM_WARM) * (1 - smoothstep(-0.02, 0.04, x))[..., None]
    sx, sa = x * 260, ang * 9
    scal = (np.sin(sx + np.floor(sa) * 1.7) * 0.5 + 0.5) * (np.sin(sa * math.pi) * 0.5 + 0.5)
    back = back * (1 - 0.16 * smoothstep(0.55, 0.9, scal))[..., None]
    back = back * (1 - 0.16 * smoothstep(-0.03, 0.05, x) * smoothstep(0.13, 0.09, x))[..., None]   # Mantel dunkler
    back = back * (1 + 0.1 * smoothstep(-0.09, -0.16, x))[..., None]                                  # Bürzel heller
    bars = smoothstep(0.5, 0.8, np.sin(x * 2 * math.pi * 38 + np.sin(ang * 5) * 0.8) * 0.5 + 0.5)
    spots = smoothstep(0.55, 0.85, (np.sin(x * 330 + 1.3) * np.sin(ang * 22)) * 0.5 + 0.5)
    breast = smoothstep(0.1, 0.05, x) * smoothstep(-0.03, 0.03, x)
    pattern = np.where(x < 0.02, bars * 0.55, spots * 0.45 * breast)
    under = under * (1 - pattern * smoothstep(0.12, 0.09, x))[..., None]
    t = smoothstep(-0.25, 0.1, d)[..., None]
    body = under * (1 - t) + back * t
    # Kopf
    hood_c, white_c = col(HOOD), col(lin(238, 232, 218))
    head = smoothstep(0.118, 0.135, x)
    hood = smoothstep(0.1, 0.19, d)                                    # Kappe oben, klare Kante
    xm = 0.178 + (d - 0.1) * 0.035                                      # Bartstreif, nach unten leicht zurück
    mw = 0.009 + 0.007 * smoothstep(0.1, -0.55, d)                    # unten breiter, tropfenförmig
    malar = smoothstep(mw, mw - 0.0025, np.abs(x - xm)) * smoothstep(-0.62, -0.45, d) * smoothstep(0.3, 0.15, d)
    lores = smoothstep(0.19, 0.196, x) * smoothstep(-0.3, -0.2, d)    # vor dem Auge dunkel
    nape = smoothstep(0.15, 0.13, x) * smoothstep(-0.2, 0.1, d)        # Nacken dunkel
    dark = np.clip(hood + malar + lores + nape, 0, 1)
    face = white_c * (1 - dark[..., None]) + hood_c * dark[..., None]
    return body * (1 - head[..., None]) + face * head[..., None]


def body_paint(x, ang):
    c = paint_rgb(np.array([x]), np.array([ang]))[0]
    return (float(c[0]), float(c[1]), float(c[2]), 1.0)


def build_body_texture(path, nu=1024, nv=2048):
    """Farbtextur des Rumpfes in UV (u = Winkel, v = Länge)"""
    v, u = np.mgrid[0:nv, 0:nu]
    x = X0 + np.minimum((v + 0.5) / nv / VMAX, 1.0) * (X1 - X0)
    ang = (u + 0.5) / nu * 2 * math.pi
    rgb = paint_rgb(x, ang)
    lum = 0.95 + 0.05 * np.sin(x * 900 + np.sin(ang * 30) * 2) * np.sin(ang * 60)   # leichte Federstruktur ohne Moiré
    rgb = rgb * lum[..., None]
    rgb = rgb ** (1 / 2.2)                    # Textur ist sRGB, Vertexfarbe des Rumpfes weiß
    img = np.dstack([rgb, np.ones_like(x)]).astype(np.float32)
    img[int(nv * 0.975):, :] = 1.0             # weißes Feld für Schnabel, Augen, Beine, Flughaut
    save_image("T_FalconBody", img, path)


WHITE_UV = (0.99, 0.99)
VMAX = 0.96                                   # Rumpf belegt v 0 … 0,96, darüber liegt das weiße Feld


# ------------------------------------------------------------------ Mesh-Sammler
class MeshBuild:
    def __init__(self):
        self.v, self.f, self.uv, self.col, self.mat, self.groups, self.alt = [], [], [], [], [], [], []
        self.part, self.cur_part = [], 0      # Teil-ID je Fläche (eine Feder = ein Teil), für die Verschattung

    def vert(self, p, groups, alt=None):
        """alt: Lage in der Faltform (Morph Target „Fold“, Flügel am Boden angelegt); sonst wie p"""
        self.v.append(tuple(p))
        self.alt.append(tuple(alt) if alt is not None else tuple(p))
        self.groups.append(groups)
        return len(self.v) - 1

    def face(self, idx, uvs, cols, mat):
        self.f.append(tuple(idx))
        self.part.append(self.cur_part)
        self.uv.extend(uvs)
        self.col.extend(cols)
        self.mat.append(mat)


MB = MeshBuild()
MAT_BODY, MAT_FEATHER = 0, 1


def x_bone_weights(x):
    """Rumpf-Gewichte entlang der Längsachse"""
    keys = [(-0.20, "tail"), (-0.09, "tail"), (-0.02, "pelvis"), (0.06, "chest"), (0.115, "neck"), (0.15, "head")]
    if x <= keys[0][0]:
        return [(keys[0][1], 1.0)]
    for i in range(len(keys) - 1):
        (xa, ba), (xb, bb) = keys[i], keys[i + 1]
        if xa <= x <= xb:
            t = (x - xa) / (xb - xa)
            return [(ba, 1 - t), (bb, t)] if ba != bb else [(ba, 1.0)]
    return [(keys[-1][1], 1.0)]


def build_body():
    nx, na = 90, 36
    rows = []
    for i in range(nx + 1):
        x = X0 + (X1 - X0) * i / nx
        row = []
        for j in range(na + 1):
            ang = 2 * math.pi * j / na
            row.append(MB.vert(ring_point(x, ang), x_bone_weights(x)))
        rows.append(row)
    for i in range(nx):
        for j in range(na):
            a, b, c, d = rows[i][j], rows[i + 1][j], rows[i + 1][j + 1], rows[i][j + 1]
            v0, v1 = i / nx * VMAX, (i + 1) / nx * VMAX
            uv = [(j / na, v0), (j / na, v1), ((j + 1) / na, v1), ((j + 1) / na, v0)]
            xs = [X0 + (X1 - X0) * k / nx for k in (i, i + 1, i + 1, i)]
            angs = [2 * math.pi * k / na for k in (j, j, j + 1, j + 1)]
            cols = [WHITE] * 4
            # Normalen nach außen: Reihenfolge so, dass (b − a) × (d − a) nach außen zeigt
            MB.face([a, d, c, b], [uv[0], uv[3], uv[2], uv[1]], [cols[0], cols[3], cols[2], cols[1]], MAT_BODY)
    # Kappen an beiden Enden (Schwanzansatz, Kopfspitze)
    for i, flip in ((0, True), (nx, False)):
        x = X0 + (X1 - X0) * i / nx
        hw, hh, zc = station(x)
        cidx = MB.vert((x + (0.004 if not flip else -0.002), 0, zc), x_bone_weights(x))
        for j in range(na):
            a, b = rows[i][j], rows[i][j + 1]
            tri = [cidx, a, b] if flip else [cidx, b, a]
            uvs = [((j + 0.5) / na, i / nx * VMAX), (j / na, i / nx * VMAX), ((j + 1) / na, i / nx * VMAX)]
            MB.face(tri, uvs if flip else [uvs[0], uvs[2], uvs[1]], [WHITE] * 3, MAT_BODY)


def tube(path, radii, cols, bone_of, seg=10, mat=MAT_BODY):
    """Röhre entlang Punkten path (Vector) mit Radien und Farben; schließt mit Spitze"""
    rings = []
    for k, p in enumerate(path):
        tdir = (path[min(k + 1, len(path) - 1)] - path[max(k - 1, 0)]).normalized()
        up = Vector((0, 0, 1)) if abs(tdir.z) < 0.9 else Vector((1, 0, 0))
        uax = tdir.cross(up).normalized()
        wax = tdir.cross(uax)
        ring = []
        for j in range(seg):
            q = 2 * math.pi * j / seg
            ring.append(MB.vert(p + (uax * math.cos(q) + wax * math.sin(q)) * radii[k], bone_of(p)))
        rings.append(ring)
    for k in range(len(path) - 1):
        for j in range(seg):
            a, b = rings[k][j], rings[k][(j + 1) % seg]
            c, d = rings[k + 1][(j + 1) % seg], rings[k + 1][j]
            MB.face([a, b, c, d], [WHITE_UV] * 4, [cols[k], cols[k], cols[k + 1], cols[k + 1]], mat)
    tip = MB.vert(path[-1] + (path[-1] - path[-2]).normalized() * radii[-1] * 0.5, bone_of(path[-1]))
    for j in range(seg):
        MB.face([rings[-1][j], rings[-1][(j + 1) % seg], tip], [WHITE_UV] * 3, [cols[-1]] * 3, mat)
    base = MB.vert(path[0] - (path[1] - path[0]).normalized() * radii[0] * 0.3, bone_of(path[0]))
    for j in range(seg):
        MB.face([rings[0][(j + 1) % seg], rings[0][j], base], [WHITE_UV] * 3, [cols[0]] * 3, mat)


def build_head_parts():
    head = lambda p: [("head", 1.0)]
    # Falkenschnabel: Oberschnabel mit kräftigem Haken, kürzerer Unterschnabel, gelbe Wachshaut mit Nasenloch
    cere, horn, horn_dark = YELLOW, lin(70, 80, 98), lin(22, 22, 26)
    #        x       z-Mitte  halbe Dicke  halbe Breite  Farbe
    upper = [(0.2040, 0.0290, 0.0082, 0.0092, cere), (0.2190, 0.0292, 0.0080, 0.0086, cere),
             (0.2196, 0.0291, 0.0078, 0.0083, horn), (0.2245, 0.0282, 0.0066, 0.0066, horn),
             (0.2290, 0.0262, 0.0052, 0.0048, horn), (0.2323, 0.0228, 0.0040, 0.0034, horn_dark),
             (0.2336, 0.0186, 0.0030, 0.0023, horn_dark), (0.2327, 0.0150, 0.0020, 0.0013, horn_dark),
             (0.2306, 0.0124, 0.0006, 0.0004, horn_dark)]
    BK, PX, PZ = 0.86, 0.212, 0.024            # Schnabel etwas zierlicher: um die Wurzel skaliert
    BX = 0.0024                                # nach vorn, damit die Wachshaut sichtbar bleibt
    sc = lambda st: [(PX + (x - PX) * BK + BX, PZ + (z - PZ) * BK, th * BK, hw * BK, c) for x, z, th, hw, c in st]
    upper = sc(upper)
    loft_beak(upper, pinch=0.85)
    lower = [(0.2050, 0.0196, 0.0030, 0.0070, cere), (0.2160, 0.0196, 0.0026, 0.0058, horn),
             (0.2225, 0.0196, 0.0019, 0.0040, horn), (0.2265, 0.0197, 0.0011, 0.0022, horn_dark),
             (0.2282, 0.0199, 0.0004, 0.0008, horn_dark)]
    lower = sc(lower)
    loft_beak(lower, pinch=1.0)
    for s in (1, -1):                           # Falkenzahn: kleiner Zahn an der Schneide des Oberschnabels
        base = Vector((PX + 0.0165 * BK + BX, s * 0.0033, PZ + (0.0212 - PZ) * BK))
        tube([base, base + Vector((0.0004, 0, -0.0017))], [0.0011, 0.0002], [horn_dark, horn_dark], head, seg=6)
    for s in (1, -1):                           # Nasenloch mit Knöchelchen in der Mitte
        nose = Vector((PX + (0.2175 - PX) * BK + BX, s * 0.0072, PZ + (0.0316 - PZ) * BK))
        sphere(nose, 0.0017, lin(30, 24, 18), head, nu=10, nv=6)
        sphere(nose + Vector((0, s * 0.0009, 0)), 0.0007, lin(200, 160, 40), head, nu=6, nv=4)
    # Augen: tief liegend, dunkelbraune Iris mit Pupille, plastischer gelber Lidring, dunkler Brauenwulst darüber
    for s in (1, -1):
        hw, hh, zc = station(EYE_X)
        ys = hw * math.sqrt(max(0.0, 1 - ((EYE_Z - zc) / hh) ** 2)) * 0.97   # Kopfoberfläche auf Augenhöhe
        n = Vector((0.3, s, 0.1)).normalized()
        c = Vector((EYE_X, s * (ys - 0.0068), EYE_Z))
        u = n.cross(Vector((0, 0, 1))).normalized()
        w = n.cross(u).normalized()           # zeigt nach unten
        sphere(c, 0.0095, lin(52, 30, 14), head, nu=32, nv=16)                       # Iris
        sphere(c + n * 0.0052, 0.0052, lin(6, 5, 5), head, nu=16, nv=8)              # Pupille
        sphere(c + n * 0.0091 - w * 0.0028 + u * 0.0018, 0.0012, WHITE, head, nu=8, nv=4)   # Glanzpunkt
        # Lidring: unten und hinten dicker (nackte Haut)
        torus_arc(c + n * 0.0058, n, u, w, 0.0092,
                  lambda q: 0.0017 + 0.0011 * max(0.0, math.sin(q)) + 0.0005 * max(0.0, -math.cos(q) * s * 0),
                  0.0, 2 * math.pi, YELLOW, closed=True)
        # Brauenwulst: überdacht das Auge oben, gibt den strengen Falkenblick
        # flache Leiste: großer Bogenradius, Mittelpunkt unter dem Auge, deckt das obere Drittel ab
        torus_arc(c + n * 0.0078 + w * 0.0105, n, u, w, 0.0176,
                  lambda q: 0.0032 * max(0.0, math.cos((q - 1.5 * math.pi) / 0.62 * math.pi / 2)) ** 0.8 + 0.0003,
                  1.5 * math.pi - 0.62, 1.5 * math.pi + 0.62, HOOD, closed=False)


def torus_arc(c, n, u, w, rc, rt, q0, q1, col, closed, seg=48, tseg=12):
    """Wulst entlang eines Kreisbogens um c in der Ebene (u, w); rt(q) = Wulstdicke"""
    head = lambda p: [("head", 1.0)]
    nq = seg if closed else seg + 1
    rings = []
    for k in range(nq):
        q = q0 + (q1 - q0) * k / seg
        radial = u * math.cos(q) + w * math.sin(q)
        center = c + radial * rc
        r = rt(q)
        rings.append([MB.vert(center + (radial * math.cos(a) + n * math.sin(a)) * r, head(None))
                      for a in (2 * math.pi * j / tseg for j in range(tseg))])
    for k in range(seg if closed else seg):
        r0, r1 = rings[k], rings[(k + 1) % nq]
        for j in range(tseg):
            MB.face([r0[j], r1[j], r1[(j + 1) % tseg], r0[(j + 1) % tseg]], [WHITE_UV] * 4, [col] * 4, MAT_BODY)


def loft_beak(st, pinch, seg=22):
    """Schnabelteil aus Querschnitten senkrecht zur Mittellinie (x/z-Ebene): oben rund, Seiten steil,
    unten zur Schneide zusammenlaufend (pinch < 1). Spitze am letzten Querschnitt geschlossen."""
    head = lambda p: [("head", 1.0)]
    pts = [Vector((x, 0, z)) for x, z, *_ in st]
    rings = []
    for k, (x, z, th, hw, col) in enumerate(st):
        t = (pts[min(k + 1, len(pts) - 1)] - pts[max(k - 1, 0)]).normalized()
        up = Vector((-t.z, 0, t.x))           # senkrecht zur Mittellinie, nach oben/vorn
        ring = []
        for j in range(seg):
            q = 2 * math.pi * j / seg
            c, sn = math.cos(q), math.sin(q)
            e = 2.6
            cu = math.copysign(abs(c) ** (2 / e), c)
            su = math.copysign(abs(sn) ** (2 / e), sn)
            wide = 1.0 if c > 0 else pinch + (1 - pinch) * (1 + c)
            ring.append(MB.vert(pts[k] + up * (th * cu) + Vector((0, hw * su * wide, 0)), head(None)))
        rings.append((ring, col))
    for k in range(len(rings) - 1):
        (r0, c0), (r1, c1) = rings[k], rings[k + 1]
        for j in range(seg):
            a, b = r0[j], r0[(j + 1) % seg]
            c, d = r1[(j + 1) % seg], r1[j]
            MB.face([a, b, c, d], [WHITE_UV] * 4, [c0, c0, c1, c1], MAT_BODY)
    tip = MB.vert(pts[-1] + (pts[-1] - pts[-2]).normalized() * 0.0006, head(None))
    last, lc = rings[-1]
    for j in range(seg):
        MB.face([last[j], last[(j + 1) % seg], tip], [WHITE_UV] * 3, [lc] * 3, MAT_BODY)


def sphere(c, r, col, bone_of, nu=14, nv=8):
    rows = []
    for i in range(nv + 1):
        th = math.pi * i / nv
        row = []
        for j in range(nu):
            ph = 2 * math.pi * j / nu
            p = c + Vector((math.sin(th) * math.cos(ph), math.sin(th) * math.sin(ph), math.cos(th))) * r
            row.append(MB.vert(p, bone_of(p)))
        rows.append(row)
    for i in range(nv):
        for j in range(nu):
            a, b = rows[i][j], rows[i][(j + 1) % nu]
            cc, d = rows[i + 1][(j + 1) % nu], rows[i + 1][j]
            MB.face([a, d, cc, b], [WHITE_UV] * 4, [col] * 4, MAT_BODY)


def ring_disc(c, n, r0, r1, col, bone_of, seg=32):
    u = n.cross(Vector((0, 0, 1))).normalized()
    w = n.cross(u)
    inner, outer = [], []
    for j in range(seg):
        q = 2 * math.pi * j / seg
        d = u * math.cos(q) + w * math.sin(q)
        inner.append(MB.vert(c + d * r0, bone_of(c)))
        outer.append(MB.vert(c + d * r1 - n * 0.002, bone_of(c)))
    for j in range(seg):
        a, b = inner[j], inner[(j + 1) % seg]
        cc, d = outer[(j + 1) % seg], outer[j]
        MB.face([a, b, cc, d], [WHITE_UV] * 4, [col] * 4, MAT_BODY)
        MB.face([a, d, cc, b], [WHITE_UV] * 4, [col] * 4, MAT_BODY)


HIP = {1: Vector((0.01, 0.026, -0.042)), -1: Vector((0.01, -0.026, -0.042))}
LEG = 0.075


def build_legs():
    """Beine: befiederte, gebänderte Hosen; gelbe Läufe mit Schuppenringen; Zehen mit Gelenkwülsten und Krallen"""
    toe_dark = lin(196, 150, 30)
    for s in (1, -1):
        hip = HIP[s]
        thigh = lambda p, s=s: [("thigh_" + side_name(s), 1.0)]
        foot = lambda p, s=s: [("foot_" + side_name(s), 1.0)]
        g_thigh = [("thigh_" + side_name(s), 1.0)]
        tube([hip + Vector((0, 0, 0.006)), hip + Vector((0.003, 0, -0.022))], [0.016, 0.009],
             [CREAM_WARM, CREAM_WARM], thigh, seg=12)                    # Grundkörper der Hosen
        # Hosenfedern: drei Ringe, nach unten hinten hängend, mit Querbinden
        for r, (zo, rad, ln) in enumerate(((0.004, 0.0165, 0.017), (-0.006, 0.0145, 0.016), (-0.015, 0.0115, 0.014))):
            n_ring = 11
            for j in range(n_ring):
                a = 2 * math.pi * (j + 0.5 * (r % 2)) / n_ring + RNG.uniform(-0.1, 0.1)
                out = Vector((math.cos(a), math.sin(a), 0))
                root = hip + Vector((0.002, 0, zo)) + out * rad * 0.8
                along = Vector((-0.25, 0, -1)) + out * 0.25
                card(root, along, out, ln * RNG.uniform(0.9, 1.1), ln * 0.8, "belly", CREAM_WARM, g_thigh,
                     segs=2, bend=0.001, jitter=0.03)
        # Lauf: Schuppenringe (abwechselnd heller/dunkler, leicht gewellt)
        ankle = hip + Vector((0.002, 0, -LEG + 0.004))
        top = hip + Vector((0.003, 0, -0.02))
        k_n = 11
        path = [lerpv(top, ankle, k / (k_n - 1)) for k in range(k_n)]
        radii = [(0.0056 - 0.0007 * k / (k_n - 1)) * (1.0 if k % 2 == 0 else 1.04) for k in range(k_n)]
        cols = [YELLOW if k % 2 == 0 else lin(222, 176, 38) for k in range(k_n)]
        tube(path, radii, cols, thigh, seg=10)
        for yaw, ln in ((-28, 0.029), (0, 0.036), (26, 0.027), (180, 0.019)):
            dvec = Vector((math.cos(math.radians(yaw)), math.sin(math.radians(yaw)) * s, 0))
            end = ankle + dvec * ln + Vector((0, 0, -0.0015))
            n_seg = 7
            path = [lerpv(ankle, end, k / (n_seg - 1)) for k in range(n_seg)]
            radii = [(0.0043 - 0.0014 * k / (n_seg - 1)) * (1.12 if k in (2, 4) else 1.0) for k in range(n_seg)]
            cols = [YELLOW if k not in (2, 4) else toe_dark for k in range(n_seg)]
            tube(path, radii, cols, foot, seg=8)
            claw = [end, end + dvec * 0.004 + Vector((0, 0, -0.0012)), end + dvec * 0.0068 + Vector((0, 0, -0.0048))]
            tube(claw, [0.0026, 0.0017, 0.0004], [BLACK, BLACK, BLACK], foot, seg=6)


def side_name(s):
    return "L" if s > 0 else "R"


# ------------------------------------------------------------------ Federkarten
def card(root, along, normal, length, width, kind, col, groups, lead=None, bend=0.0, segs=3, fold=None, jitter=0.07,
         sweep=0.0):
    """Federkarte: Ansatz root, Richtung along, sichtbar von der Seite normal. Biegt sich um bend (m) zur Normalen.
    fold = (root, along, normal): Lage der Feder in der Faltform.
    sweep: seitlicher Schwung der Spitze (m) zur Hinterkante (weg von lead), passend zur gebogenen Federform der Textur."""
    MB.cur_part += 1
    a = along.normalized()
    n = normal.normalized()
    c = a.cross(n).normalized()               # quer; (c × a) zeigt zur Normalen
    if fold is not None:
        fr, fa, fn = fold[0], fold[1].normalized(), fold[2].normalized()
        fc = fa.cross(fn).normalized()
    u0, v0, u1, v1 = atlas_rect(kind)
    mirror = lead is not None and c.dot(lead) > 0   # schmale Außenfahne (w < 0) zur Vorderkante drehen
    if mirror:
        u0, u1 = u1, u0
    sw = c * (sweep * (-1 if mirror else 1)) if lead is not None else c * sweep
    fsw = None
    if fold is not None:
        fsw = fc * (sweep * (-1 if mirror else 1)) if lead is not None else fc * sweep
    hw = width / 2
    cup = width * 0.09                        # Feder leicht gewölbt: Schaft höher als die Ränder (Licht spielt darauf)
    jit = RNG.uniform(1 - jitter, 1 + jitter * 0.8)   # jede Feder etwas anders getönt
    col = (col[0] * jit, col[1] * jit * RNG.uniform(0.985, 1.015), col[2] * jit * RNG.uniform(0.98, 1.02), 1.0)
    um = (u0 + u1) / 2
    rows = []
    for k in range(segs + 1):
        t = k / segs
        p = root + a * (length * t) + n * (bend * t * t) + sw * (t * t)
        lift = n * cup * (1 - t * 0.6)
        if fold is None:
            rows.append((MB.vert(p - c * hw, groups), MB.vert(p + lift, groups), MB.vert(p + c * hw, groups), t))
        else:
            q = fr + fa * (length * t) - fn * (abs(bend) * t * t * 0.3) + fsw * (t * t) * 0.0   # angelegt: Spitzen zum Körper
            fl = fn * cup * (1 - t * 0.6)
            rows.append((MB.vert(p - c * hw, groups, q - fc * hw), MB.vert(p + lift, groups, q + fl),
                         MB.vert(p + c * hw, groups, q + fc * hw), t))
    for k in range(segs):
        (l0, m0, r0, t0), (l1, m1, r1, t1) = rows[k], rows[k + 1]
        va, vb = v0 + (v1 - v0) * t0, v0 + (v1 - v0) * t1
        MB.face([l0, m0, m1, l1], [(u0, va), (um, va), (um, vb), (u0, vb)], [col] * 4, MAT_FEATHER)
        MB.face([m0, r0, r1, m1], [(um, va), (u1, va), (u1, vb), (um, vb)], [col] * 4, MAT_FEATHER)


def lerpv(a, b, t):
    return a + (b - a) * t


def wing_points(s):
    S = Vector((0.03, 0.035 * s, 0.036))
    E = Vector((0.004, 0.14 * s, 0.04))
    W = Vector((0.026, 0.27 * s, 0.04))
    H = Vector((-0.004, 0.355 * s, 0.037))     # Ende der Handknochen, Ansatz der äußeren Handschwingen
    T = Vector((-0.06, 0.52 * s, 0.035))      # Flügelspitze
    return S, E, W, H, T


def rot_z(v, deg):
    q = Quaternion((0, 0, 1), math.radians(deg))
    return q @ v


def build_wing(s):
    S, E, W, H, T = wing_points(s)
    sn = side_name(s)
    up, down = Vector((0, 0, 1)), Vector((0, 0, -1))
    fwd = Vector((1, 0, 0))
    g_up, g_fore, g_hand = [("upperarm_" + sn, 1.0)], [("forearm_" + sn, 1.0)], [("hand_" + sn, 1.0)]
    back = Vector((-1, 0, 0))

    def outward(deg):                        # Richtung: von „nach hinten“ um deg Grad nach außen gedreht
        return rot_z(back, -deg * s)

    # Faltform: Flügel liegt an der Flanke, alle Federn zeigen nach hinten, die Hand über dem Rücken
    m = lambda x, y, z: Vector((x, y * s, z))
    Sf, Ef, Wf, Hf = m(0.03, 0.05, 0.03), m(-0.005, 0.066, 0.0), m(0.07, 0.064, 0.012), m(0.05, 0.045, 0.04)
    out_sec, out_pri, out_ter, out_cov = m(0, 1, 0.3), m(0, 0.55, 0.85), m(0, 0.6, 0.8), m(0, 1, 0.4)

    def folded(root_f, along_f, out, lift, top):
        """Faltlage: Oberseite nach außen (lift = Abstand nach außen für die Schichtung), Unterseite nach innen"""
        o = out.normalized()
        if top:
            return (root_f + o * lift, along_f, o)
        return (root_f + o * (lift - 0.003), along_f, -o)

    # Handschwingen (P1 innen … P10 außen), Ober- und Unterseite
    for i in range(10):
        f = i / 9
        root = lerpv(W, H, f) + Vector((0, 0, 0.0))
        ang = 24 + 36 * f ** 1.1
        ln = 0.13 + 0.09 * math.sin(min(f * 1.15, 1) * math.pi * 0.5) - (0.012 if i == 9 else 0)
        ln *= RNG.normal(1.0, 0.02)
        ang += RNG.normal(0, 1.2)
        wd = 0.064 - 0.012 * f
        bd = 0.003 + 0.009 * f ** 1.5           # Spitzen biegen sich unter Last nach oben, außen stärker
        swp = 0.006 + 0.014 * f
        z = 0.0004 * (9 - i)                  # äußere liegen unten, innere darüber
        rf, af = lerpv(Wf, Hf, f), m(-1, -0.12 - 0.05 * f, 0.0)
        card(root + Vector((0, 0, z)), outward(ang), up, ln, wd, "primary", SLATE_DARK, g_hand, lead=fwd, bend=bd,
             sweep=swp, segs=6, fold=folded(rf, af, out_pri, 0.0004 * i, True))
        card(root + Vector((0, 0, z - 0.0012)), outward(ang), down, ln, wd, "primary_bar", CREAM, g_hand, lead=fwd, bend=-bd,
             sweep=swp, segs=6, fold=folded(rf, af, out_pri, 0.0004 * i, False))
    # Armschwingen entlang Elle, Schirmfedern am Oberarm
    for j in range(13):
        f = j / 12
        root = lerpv(E, W, f)
        ang = 4 + 14 * f + RNG.normal(0, 1.0)
        sl = 0.125 * (1 + 0.035 * math.sin(j * 1.7) + RNG.normal(0, 0.015))   # ungleich lange Hinterkante
        rf, af = lerpv(Ef, Wf, f), m(-1, 0, -0.14 + 0.06 * f)
        card(root + Vector((0, 0, 0.0002 * j)), outward(ang), up, sl, 0.042, "secondary", SLATE, g_fore, lead=fwd, bend=-0.003, sweep=0.004, segs=5,
             fold=folded(rf, af, out_sec, 0.004 + 0.0002 * j, True))
        card(root + Vector((0, 0, -0.0012)), outward(ang), down, sl, 0.042, "secondary_bar", CREAM, g_fore, lead=fwd, bend=0.003, sweep=0.004, segs=5,
             fold=folded(rf, af, out_sec, 0.004, False))
    for j in range(4):
        f = 0.35 + 0.65 * j / 3
        root = lerpv(S, E, f)
        rf, af = lerpv(Sf, Ef, f) + m(0, -0.012, 0.012), m(-1, -0.02, 0.04)
        card(root + Vector((0, 0, 0.002)), outward(-8 + 6 * j), up, 0.11 * RNG.normal(1, 0.03), 0.042, "secondary", SLATE, g_up, lead=fwd, sweep=-0.004, segs=4,
             fold=folded(rf, af, out_ter, 0.009 + 0.0005 * j, True))
        card(root + Vector((0, 0, -0.002)), outward(-8 + 6 * j), down, 0.11, 0.042, "secondary_bar", CREAM, g_up, lead=fwd, sweep=-0.004, segs=4,
             fold=folded(rf, af, out_ter, 0.009, False))
    # Deckfedern: große, mittlere, kleine Reihen (oben schuppig schiefer, unten hell gefleckt)
    rows = [(0.068, 0.034, 0.006, 0.012), (0.046, 0.028, 0.009, 0.024), (0.032, 0.022, 0.012, 0.036), (0.024, 0.02, 0.014, 0.046)]
    for ln, wd, z, shift in rows:
        n = int(0.42 / (wd * 0.55))
        for k in range(n):
            f = k / (n - 1)
            # Ansatzlinie entlang Oberarm → Elle → Hand, nach vorn versetzt
            if f < 0.25:
                root, g = lerpv(S, E, f / 0.25), g_up
                rf = lerpv(Sf, Ef, f / 0.25)
            elif f < 0.7:
                root, g = lerpv(E, W, (f - 0.25) / 0.45), g_fore
                rf = lerpv(Ef, Wf, (f - 0.25) / 0.45)
            else:
                root, g = lerpv(W, H, (f - 0.7) / 0.3), g_hand
                rf = lerpv(Wf, Hf, (f - 0.7) / 0.3)
            rf = rf + Vector((shift * 0.6, 0, 0))
            af = m(-1, 0, -0.06)
            if g is g_hand and ln < 0.04:
                continue                      # kleine Decken nur auf dem Arm
            root = root + Vector((shift * 0.6, 0, 0))
            ang = 10 + 40 * max(0, f - 0.7) / 0.3 if g is g_hand else 6
            jit = RNG.uniform(-4, 4)
            cs = RNG.uniform(0.0, 0.004)
            ln = ln * RNG.normal(1, 0.05)
            card(root + Vector((0, 0, z)), outward(ang + jit), up, ln * (1.15 if g is g_hand else 1), wd, "covert",
                 SLATE if g is not g_hand else SLATE_DARK, g, lead=fwd, bend=-0.002, sweep=cs,
                 fold=folded(rf, af, out_cov, 0.006 + z, True))
            card(root + Vector((0, 0, -z * 0.7 - 0.001)), outward(ang + jit), down, ln, wd, "covert_bar", CREAM, g,
                 lead=fwd, bend=0.002, sweep=cs, fold=folded(rf, af, out_cov, 0.004, False))
    build_patagium(s, S, E, W, H, g_up, g_fore, g_hand, (Sf, Ef, Wf, Hf), out_cov)


def build_patagium(s, S, E, W, H, g_up, g_fore, g_hand, fold_pts, out):
    """Flughaut zwischen Rumpf und Vorderkante als geschlossene Grundfläche unter den Deckfedern"""
    lead = [S + Vector((0.012, 0, 0.002)), E + Vector((0.03, 0, 0.004)), W + Vector((0.01, 0, 0.002)), H + Vector((0.008, 0, 0))]
    trail = [S + Vector((-0.05, 0, 0)), E + Vector((-0.03, 0, 0)), W + Vector((-0.03, 0, 0)), H + Vector((-0.02, 0, 0))]
    gs = [g_up, [("upperarm_" + side_name(s), 0.5), ("forearm_" + side_name(s), 0.5)], [("forearm_" + side_name(s), 0.5), ("hand_" + side_name(s), 0.5)], g_hand]
    Sf, Ef, Wf, Hf = fold_pts
    o = out.normalized()
    lead_f = [Sf + Vector((0.008, 0, 0.004)), lerpv(Sf, Wf, 0.5) + Vector((0.01, 0, 0.002)), Wf + Vector((0.008, 0, 0.003)), Hf + Vector((0.006, 0, 0))]
    trail_f = [p + Vector((-0.03, 0, -0.008)) for p in lead_f]
    for top, col, off in ((True, SLATE, 0.003), (False, CREAM, -0.003)):
        fo = o * (0.002 if top else -0.002)
        idx = [(MB.vert(lead[k] + Vector((0, 0, off)), gs[k], lead_f[k] + fo),
                MB.vert(trail[k] + Vector((0, 0, off * 0.5)), gs[k], trail_f[k] + fo)) for k in range(4)]
        for k in range(3):
            a, b = idx[k]
            c, d = idx[k + 1]
            quad = [a, c, d, b]
            if (s > 0) != top:
                quad = quad[::-1]
            MB.face(quad, [WHITE_UV] * 4, [col] * 4, MAT_BODY)
    # gerundete Vorderkante: schließt den Spalt zwischen Ober- und Unterseite
    edge = []
    for k in range(4):
        fwd_f = Vector((0.003, 0, 0))
        edge.append((MB.vert(lead[k] + Vector((0, 0, 0.003)), gs[k], lead_f[k] + o * 0.002),
                     MB.vert(lead[k] + Vector((0.0035, 0, 0)), gs[k], lead_f[k] + fwd_f),
                     MB.vert(lead[k] + Vector((0, 0, -0.003)), gs[k], lead_f[k] - o * 0.002)))
    for k in range(3):
        (t0, m0, b0), (t1, m1, b1) = edge[k], edge[k + 1]
        face_out([t0, t1, m1, m0], SLATE, Vector((1, 0, 1)))
        face_out([m0, m1, b1, b0], CREAM, Vector((1, 0, -1)))


def face_out(idx, col, outward):
    """Viereck mit Normale Richtung outward"""
    p = [Vector(MB.v[i]) for i in idx]
    if (p[1] - p[0]).cross(p[3] - p[0]).dot(outward) < 0:
        idx = idx[::-1]
    MB.face(idx, [WHITE_UV] * 4, [col] * 4, MAT_BODY)


def build_tail():
    base = Vector((-0.185, 0, 0.007))
    for i in range(12):
        f = (i + 0.5) / 12 * 2 - 1            # −1 rechts … 1 links
        ang = f * 14
        d = rot_z(Vector((-1, 0, 0)), -ang)
        root = base + Vector((0, f * 0.014, 0.0003 * (6 - abs(i - 5.5))))
        wl = max(0.0, f)
        wr = max(0.0, -f)
        g = [("tail", 1 - wl - wr)] + ([("tail_L", wl)] if wl else []) + ([("tail_R", wr)] if wr else [])
        ln = (0.175 - 0.008 * abs(f)) * RNG.normal(1, 0.012)
        inner = Vector((0, -1 if f > 0 else 1, 0))   # „Vorderkante“ = zur Mitte: Schwung nach außen
        # geschlossen: fast parallel, außen tiefer und nach außen gekippt (flaches Dach), übereinander gestapelt
        fd = rot_z(Vector((-1, 0, 0)), -f * 3)
        froot = base + Vector((0, f * 0.006, 0.006 - 0.008 * abs(f)))
        fn = Vector((0, f * 0.45, 1)).normalized()
        card(root, d, Vector((0, 0, 1)), ln, 0.042, "tail", SLATE_LIGHT, g, bend=-0.004, lead=inner, sweep=0.004 * abs(f), segs=5,
             fold=(froot, fd, fn))
        card(root + Vector((0, 0, -0.0012)), d, Vector((0, 0, -1)), ln, 0.042, "tail", CREAM, g, bend=0.004, lead=inner, sweep=0.004 * abs(f), segs=5,
             fold=(froot - fn * 0.0015, fd, -fn))
    # Ober- und Unterschwanzdecken
    for i in range(7):
        f = (i / 6) * 2 - 1
        d = rot_z(Vector((-1, 0, 0)), -f * 10)
        card(Vector((-0.15, f * 0.016, 0.022)), d + Vector((0, 0, -0.12)), Vector((0, 0, 1)), 0.075, 0.032, "covert", SLATE_LIGHT,
             [("tail", 1.0)])
        card(Vector((-0.15, f * 0.016, -0.008)), d + Vector((0, 0, 0.1)), Vector((0, 0, -1)), 0.07, 0.032, "covert_bar", CREAM,
             [("tail", 1.0)])


def build_contour_feathers():
    """Konturfedern auf Rücken, Flanken und Brust: dachziegelartig nach hinten, leicht abstehend"""
    xs = np.arange(-0.165, 0.118, 0.0078)
    for xi, x in enumerate(xs):
        n = 34
        for j in range(n):
            ang = 2 * math.pi * (j + 0.5 * (xi % 2)) / n
            ang += RNG.uniform(-0.09, 0.09)
            x_j = x + RNG.uniform(-0.0035, 0.0035)
            p = ring_point(x_j, ang)
            dx = 0.004
            p2 = ring_point(x_j - dx, ang)
            pa = ring_point(x_j, ang + 0.05)
            along = (p2 - p).normalized()
            tang = (pa - p).normalized()
            normal = along.cross(tang).normalized()
            if normal.dot(p - Vector((x, 0, station(x)[2]))) < 0:
                normal = -normal
            col = body_paint(x, ang)
            ln = 0.026 + 0.008 * math.sin(math.pi * (x + 0.165) / 0.28)
            ln *= RNG.uniform(0.85, 1.1)
            along = Quaternion(normal, RNG.uniform(-0.15, 0.15)) @ along
            root = p - normal * 0.0012
            d = math.cos(ang)
            if d < 0.05 and x < 0.075:
                # Unterseite: eigene Federzeichnung (Binden am Bauch, Tropfen an der Brust), Grundfarbe ohne Muster
                kind = "belly" if x < 0.03 else "breast"
                k = smoothstep(-0.25, 0.1, d)
                warm = 1 - smoothstep(-0.02, 0.04, x)
                base = [CREAM[i] * (1 - warm) + CREAM_WARM[i] * warm for i in range(3)]
                col = tuple((base[i] * (1 - k) + SLATE[i] * k) * 1.08 for i in range(3)) + (1.0,)
            else:
                kind = "back" if (d > 0.1 and x < 0.105) else "contour"
                col = tuple(min(1.0, c * 1.18) for c in col[:3]) + (1.0,)
            card(root, along + normal * 0.05, normal, ln, ln * 1.05, kind, col, x_bone_weights(x), segs=2, bend=0.0006,
                 jitter=0.025)


def build_head_feathers():
    """Kleine Konturfedern auf Kopf und Hals: liegen flach an, brechen die glatte Kopfform auf"""
    eyes = []
    for sgn in (1, -1):
        hw, hh, zc = station(EYE_X)
        ys = hw * math.sqrt(max(0.0, 1 - ((EYE_Z - zc) / hh) ** 2)) * 0.97
        eyes.append(Vector((EYE_X, sgn * (ys - 0.004), EYE_Z)))
    xs = np.arange(0.118, 0.201, 0.0052)
    for xi, x in enumerate(xs):
        hw, hh, zc = station(x)
        n = int(2 * math.pi * max(hw, hh) / 0.0042)
        for j in range(n):
            ang = 2 * math.pi * (j + 0.5 * (xi % 2)) / n + RNG.uniform(-0.04, 0.04)
            p = ring_point(x, ang)
            if min((p - e).length for e in eyes) < 0.0145:
                continue                      # Auge und Lidring frei lassen
            if x > 0.192 and math.cos(ang) < 0.3:
                continue                      # Zügel/Schnabelansatz glatt
            p2 = ring_point(x - 0.004, ang)
            pa = ring_point(x, ang + 0.05)
            along = (p2 - p).normalized()
            normal = along.cross((pa - p).normalized()).normalized()
            if normal.dot(p - Vector((x, 0, zc))) < 0:
                normal = -normal
            ln = RNG.uniform(0.0085, 0.0125) * (1.0 if x > 0.14 else 1.35)
            along = Quaternion(normal, RNG.uniform(-0.2, 0.2)) @ along
            c0, c1 = body_paint(x, ang), body_paint(x - ln, ang)
            l0, l1 = sum(c0[:3]), sum(c1[:3])
            if abs(l0 - l1) > 0.25 * max(l0, l1) + 0.02:
                continue                      # an Farbkanten (Bartstreif, Kappe) bleibt die glatte Textur, sonst franst es aus
            col = tuple(min(1.0, c * 1.12) for c in c0[:3]) + (1.0,)
            card(p - normal * 0.0007, along + normal * 0.05, normal, ln, ln * 0.8, "contour", col,
                 x_bone_weights(x), segs=2, bend=0.0005, jitter=0.02)


# ------------------------------------------------------------------ Skelett
BONES = {
    # name: (head, tail, parent)
    "pelvis": ((-0.05, 0, 0.0), (0.04, 0, 0.005), None),
    "chest": ((0.04, 0, 0.005), (0.10, 0, 0.015), "pelvis"),
    "neck": ((0.10, 0, 0.015), (0.14, 0, 0.026), "chest"),
    "head": ((0.14, 0, 0.026), (0.215, 0, 0.03), "neck"),
    "tail": ((-0.05, 0, 0.0), (-0.185, 0, 0.007), "pelvis"),
    "tail_L": ((-0.185, 0, 0.007), (-0.35, 0.02, 0.007), "tail"),
    "tail_R": ((-0.185, 0, 0.007), (-0.35, -0.02, 0.007), "tail"),
}


def add_side_bones():
    for s in (1, -1):
        sn = side_name(s)
        S, E, W, H, T = wing_points(s)
        BONES["upperarm_" + sn] = (tuple(S), tuple(E), "chest")
        BONES["forearm_" + sn] = (tuple(E), tuple(W), "upperarm_" + sn)
        BONES["hand_" + sn] = (tuple(W), tuple(T), "forearm_" + sn)
        hip = HIP[s]
        ankle = hip + Vector((0.002, 0, -LEG + 0.004))
        BONES["thigh_" + sn] = (tuple(hip), tuple(ankle), "pelvis")
        BONES["foot_" + sn] = (tuple(ankle), tuple(ankle + Vector((0.035, 0, 0))), "thigh_" + sn)


def build_armature():
    arm_data = bpy.data.armatures.new("FalconSkeleton")
    arm = bpy.data.objects.new("Falcon", arm_data)
    bpy.context.collection.objects.link(arm)
    bpy.context.view_layer.objects.active = arm
    bpy.ops.object.mode_set(mode="EDIT")
    eb = {}
    for name, (h, t, parent) in BONES.items():
        b = arm_data.edit_bones.new(name)
        b.head, b.tail = Vector(h), Vector(t)
        b.roll = 0.0
        eb[name] = b
    for name, (h, t, parent) in BONES.items():
        if parent:
            eb[name].parent = eb[parent]
            eb[name].use_connect = False
    bpy.ops.object.mode_set(mode="OBJECT")
    return arm


# ------------------------------------------------------------------ Materialien (Vorschau in Blender)
def make_material(name, image, masked):
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    nt = m.node_tree
    for n in list(nt.nodes):
        nt.nodes.remove(n)
    out = nt.nodes.new("ShaderNodeOutputMaterial")
    bsdf = nt.nodes.new("ShaderNodeBsdfPrincipled")
    tex = nt.nodes.new("ShaderNodeTexImage")
    tex.image = image
    vc = nt.nodes.new("ShaderNodeVertexColor")
    vc.layer_name = "Col"
    mul = nt.nodes.new("ShaderNodeMix")
    mul.data_type = "RGBA"
    mul.blend_type = "MULTIPLY"
    mul.inputs["Factor"].default_value = 1.0
    nt.links.new(tex.outputs["Color"], mul.inputs[6])
    nt.links.new(vc.outputs["Color"], mul.inputs[7])
    nt.links.new(mul.outputs[2], bsdf.inputs["Base Color"])
    bsdf.inputs["Roughness"].default_value = 0.75
    if masked:
        nt.links.new(tex.outputs["Alpha"], bsdf.inputs["Alpha"])
        m.surface_render_method = "DITHERED"
        m.use_backface_culling = True
    nt.links.new(bsdf.outputs["BSDF"], out.inputs["Surface"])
    return m


def bake_ao(rays=14, reach=0.03):
    """Umgebungsverschattung je Punkt in die Vertexfarben: Strahlen in die Hemisphäre über der Fläche;
    was nahe darüber liegt (Federn der oberen Lage), dunkelt ab. Treffer auf der eigenen Feder zählen nicht."""
    from mathutils.bvhtree import BVHTree
    v = np.array(MB.v)
    bvh = BVHTree.FromPolygons(MB.v, MB.f, all_triangles=False)
    vn = np.zeros_like(v)
    vpart = np.zeros(len(v), np.int64)
    for fi, f in enumerate(MB.f):
        p = v[list(f)]
        nrm = np.cross(p[1] - p[0], p[-1] - p[0])
        for i in f:
            vn[i] += nrm
            vpart[i] = MB.part[fi]
    vn /= np.maximum(np.linalg.norm(vn, axis=1, keepdims=True), 1e-12)
    # feste, kosinusgewichtete Richtungen (Fibonacci-Spirale), je Punkt zufällig gedreht
    k = np.arange(rays) + 0.5
    r = np.sqrt(k / rays)
    th = k * math.pi * (3 - math.sqrt(5))
    dirs = np.stack([r * np.cos(th), r * np.sin(th), np.sqrt(1 - r * r)], 1)
    ao = np.ones(len(v))
    part = MB.part
    for i in range(len(v)):
        n = Vector(vn[i])
        if n.length < 0.5:
            continue
        t = n.orthogonal().normalized()
        t = Quaternion(n, RNG.uniform(0, 2 * math.pi)) @ t
        b = n.cross(t)
        o = Vector(v[i]) + n * 0.0004
        occ = 0.0
        for dx, dy, dz in dirs:
            d = t * dx + b * dy + n * dz
            hit = bvh.ray_cast(o, d, reach)
            if hit[0] is not None and part[hit[2]] != vpart[i]:
                occ += 1 - hit[3] / reach
        ao[i] = 1 - occ / rays
    # räumlich glätten: großflächige Tiefe behalten, Umrisse einzelner Federn nicht nachzeichnen
    from mathutils.kdtree import KDTree
    kd = KDTree(len(v))
    for i, p in enumerate(v):
        kd.insert(p, i)
    kd.balance()
    blur = np.empty_like(ao)
    for i, p in enumerate(v):
        idx = [j for _, j, _ in kd.find_range(p, 0.011)]
        blur[i] = ao[idx].mean()
    shade = 0.5 + 0.5 * np.clip(blur, 0, 1) ** 1.2
    corner = 0
    for f in MB.f:
        for vi in f:
            c = MB.col[corner]
            MB.col[corner] = (c[0] * shade[vi], c[1] * shade[vi], c[2] * shade[vi], 1.0)
            corner += 1
    print(f"[Falke] Verschattung gebacken, Mittel {ao.mean():.2f}")


def build_mesh_object(arm):
    bake_ao()
    me = bpy.data.meshes.new("FalconMesh")
    me.from_pydata(MB.v, [], MB.f)
    me.update()
    uvl = me.uv_layers.new(name="UVMap")
    uvl.data.foreach_set("uv", np.array(MB.uv, np.float32).ravel())
    ca = me.color_attributes.new("Col", "FLOAT_COLOR", "CORNER")
    ca.data.foreach_set("color", np.array(MB.col, np.float32).ravel())
    me.polygons.foreach_set("material_index", MB.mat)
    me.polygons.foreach_set("use_smooth", [True] * len(MB.f))
    obj = bpy.data.objects.new("FalconMesh", me)
    bpy.context.collection.objects.link(obj)
    vgs = {}
    for vi, groups in enumerate(MB.groups):
        for name, w in groups:
            if w <= 0:
                continue
            if name not in vgs:
                vgs[name] = obj.vertex_groups.new(name=name)
            vgs[name].add([vi], w, "REPLACE")
    obj.shape_key_add(name="Basis")
    fold = obj.shape_key_add(name="Fold")
    fold.data.foreach_set("co", np.array(MB.alt, np.float32).ravel())
    fold.value = 0.0                          # Standard ist Flug; Unreal setzt den Wert am Boden
    obj.parent = arm
    mod = obj.modifiers.new("Armature", "ARMATURE")
    mod.object = arm
    return obj


# ------------------------------------------------------------------ Posen zum Testen
def rotate_pose(arm, bone, axis, deg):
    """Dreht einen Knochen um eine Achse im Objektraum (um seinen Kopf)"""
    pb = arm.pose.bones[bone]
    bpy.context.view_layer.update()
    m = pb.matrix.copy()
    head = m.to_translation()
    r = Matrix.Translation(head) @ Quaternion(Vector(axis).normalized(), math.radians(deg)).to_matrix().to_4x4() @ Matrix.Translation(-head)
    pb.matrix = r @ m
    bpy.context.view_layer.update()


def aim_bone(arm, name, direction, up):
    """Richtet einen Knochen aus: Knochenachse nach direction, ursprüngliches Oben (Welt-Z der Ruhepose) nach up"""
    bone = arm.data.bones[name]
    pb = arm.pose.bones[name]
    bpy.context.view_layer.update()
    rest = bone.matrix_local.to_3x3()
    d0 = (rest @ Vector((0, 1, 0))).normalized()
    u0 = (Vector((0, 0, 1)) - d0 * d0.z).normalized()
    d1 = Vector(direction).normalized()
    u1 = (Vector(up) - d1 * d1.dot(Vector(up))).normalized()
    f0 = Matrix((d0, u0, d0.cross(u0))).transposed()
    f1 = Matrix((d1, u1, d1.cross(u1))).transposed()
    r = f1 @ f0.inverted()
    head = pb.matrix.to_translation()
    pb.matrix = Matrix.Translation(head) @ (r @ rest).to_4x4()
    bpy.context.view_layer.update()


FOLD = {   # links; rechts gespiegelt (y → −y)
    "upperarm": ((-0.07, 0.03, -0.03), (0.0, 0.9, 0.45)),
    "forearm": ((0.11, 0.012, 0.012), (0.0, 0.95, -0.3)),
    "hand": ((-1.0, -0.2, 0.08), (0.0, 0.3, 0.95)),
}


def pose_stand(arm, obj):
    """Am Boden: Faltform an, Körper aufgerichtet, Schwanz geschlossen"""
    obj.data.shape_keys.key_blocks["Fold"].value = 1.0
    rotate_pose(arm, "pelvis", (0, 1, 0), -18)
    pass


def pose_dive(arm):
    for s in (1, -1):
        sn = side_name(s)
        rotate_pose(arm, "upperarm_" + sn, (0, 0, 1), 35 * s)
        rotate_pose(arm, "forearm_" + sn, (0, 0, 1), -40 * s)
        rotate_pose(arm, "hand_" + sn, (0, 0, 1), 30 * s)
        rotate_pose(arm, "thigh_" + sn, (0, 1, 0), -80)


# ------------------------------------------------------------------ Rendern
def setup_render():
    sc = bpy.context.scene
    sc.render.engine = "BLENDER_EEVEE"
    sc.render.resolution_x, sc.render.resolution_y = 1280, 800
    sc.render.film_transparent = False
    world = bpy.data.worlds.new("Sky")
    sc.world = world
    world.use_nodes = True
    world.node_tree.nodes["Background"].inputs["Color"].default_value = (0.45, 0.55, 0.7, 1)
    world.node_tree.nodes["Background"].inputs["Strength"].default_value = 0.9
    sun_d = bpy.data.lights.new("Sun", "SUN")
    sun_d.energy = 4.0
    sun_d.color = (1.0, 0.95, 0.88)
    sun = bpy.data.objects.new("Sun", sun_d)
    sun.rotation_euler = (math.radians(40), math.radians(15), math.radians(30))
    sc.collection.objects.link(sun)
    cam_d = bpy.data.cameras.new("Cam")
    cam_d.lens = 70
    cam = bpy.data.objects.new("Cam", cam_d)
    sc.collection.objects.link(cam)
    sc.camera = cam
    return cam


def look_at(cam, pos, target=(0, 0, 0.02)):
    cam.location = Vector(pos)
    d = Vector(target) - cam.location
    cam.rotation_euler = d.to_track_quat("-Z", "Y").to_euler()


def render(cam, name, pos, target=(0, 0, 0.02)):
    look_at(cam, pos, target)
    bpy.context.scene.render.filepath = os.path.join(OUT, f"render_{name}.png")
    bpy.ops.render.render(write_still=True)


# ------------------------------------------------------------------ Ablauf
def main():
    os.makedirs(OUT, exist_ok=True)
    bpy.ops.wm.read_factory_settings(use_empty=True)
    atlas_path = os.path.join(OUT, "T_FalconFeathers.png")
    body_path = os.path.join(OUT, "T_FalconBody.png")
    build_atlas(atlas_path)
    build_body_texture(body_path)

    build_body()
    build_head_parts()
    build_legs()
    for s in (1, -1):
        build_wing(s)
    build_tail()
    build_contour_feathers()
    build_head_feathers()
    add_side_bones()
    arm = build_armature()
    obj = build_mesh_object(arm)
    obj.data.materials.append(make_material("M_FalconBody", bpy.data.images["T_FalconBody"], False))
    obj.data.materials.append(make_material("M_FalconFeathers", bpy.data.images["T_FalconFeathers"], True))
    print(f"[Falke] {len(MB.v)} Punkte, {len(MB.f)} Flächen, {len(BONES)} Knochen")

    bpy.ops.wm.save_as_mainfile(filepath=os.path.join(OUT, "falcon.blend"))
    bpy.ops.object.select_all(action="DESELECT")
    arm.select_set(True)
    obj.select_set(True)
    bpy.context.view_layer.objects.active = arm
    bpy.ops.export_scene.fbx(filepath=os.path.join(OUT, "falcon.fbx"), use_selection=True,
                             object_types={"ARMATURE", "MESH"}, add_leaf_bones=False, bake_anim=False,
                             apply_unit_scale=True, apply_scale_options="FBX_SCALE_ALL",
                             axis_forward="X", axis_up="Z", mesh_smooth_type="FACE", colors_type="SRGB",
                             primary_bone_axis="Y", secondary_bone_axis="X", armature_nodetype="NULL")
    print("[Falke] FBX exportiert")

    if "--render" in ARGS:
        cam = setup_render()
        render(cam, "oben_schraeg", (0.9, 1.0, 0.9))
        render(cam, "unten", (0.6, -0.7, -0.8))
        render(cam, "kopf", (0.55, 0.3, 0.12), (0.15, 0, 0.03))
        render(cam, "schnabel", (0.34, 0.12, 0.05), (0.205, 0, 0.026))
        render(cam, "hinten", (-1.4, 0.0, 0.45))
        render(cam, "unten_nah", (0.3, 0.05, -0.45), (0.02, 0.16, 0.03))
        render(cam, "fuesse", (0.25, 0.3, -0.12), (0.01, 0.0, -0.06))
        render(cam, "vorn", (1.0, 0.0, 0.1), (0, 0, 0.03))
        if "stand" in ARGS:
            pose_stand(arm, obj)
            render(cam, "stehend", (0.8, 0.9, 0.25), (0, 0, -0.02))
            render(cam, "stehend_hinten", (-0.9, 0.5, 0.3), (0, 0, -0.02))
            render(cam, "stehend_oben", (0.05, 0.0, 1.3), (-0.05, 0, 0))
            render(cam, "stehend_seite", (0.0, 1.2, 0.05), (-0.05, 0, -0.02))
        print("[Falke] Testbilder gerendert")


main()
