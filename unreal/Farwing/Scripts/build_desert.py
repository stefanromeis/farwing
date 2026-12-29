"""Baut die Wüstenwelt in Unreal: Landscape aus der Höhenkarte, Material, Himmel, Licht, Nebel, Wolken.

Voraussetzung: tools/terrain/generate_heightmap.py und tools/textures/generate_textures.py wurden ausgeführt
(SourceArt/Terrain/ und SourceArt/Textures/ sind gefüllt).

Im Editor:   Tools → Execute Python Script… → unreal/Farwing/Scripts/build_desert.py
Ohne Editor: UnrealEditor-Cmd Farwing.uproject -run=pythonscript -script=<Pfad>/build_desert.py

Das Skript legt alles neu an (Map /Game/Maps/Desert, Material, Layer-Infos) und kann beliebig oft
laufen. Bestehende Assets mit denselben Namen werden ersetzt.
"""
import json
import os

import unreal

MAP_PATH = "/Game/Maps/Desert"
LAND_DIR = "/Game/Farwing/Landscape"
BIRD_DIR = "/Game/Farwing/Birds"
VEG_DIR = "/Game/Farwing/Vegetation"
MAT_NAME = "M_DesertLandscape"
LAYERS = {  # Malschicht: Maskendatei aus SourceArt/Terrain
    "Sand": ("layer_sand.png",),
    "Rock": ("layer_rock.png",),
    "Mountain": ("layer_mountain.png",),
    "Wet": ("layer_wet.png",),
}

log = lambda msg: unreal.log(f"[Farwing] {msg}")
warn = lambda msg: unreal.log_warning(f"[Farwing] {msg}")

assets = unreal.EditorAssetLibrary
mel = unreal.MaterialEditingLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()


def set_props(obj, **props):
    """Setzt Eigenschaften; unbekannte werden nur gemeldet, damit das Skript über Engine-Versionen robust bleibt."""
    for key, value in props.items():
        try:
            obj.set_editor_property(key, value)
        except Exception as e:  # noqa: BLE001
            warn(f"{obj.get_name()}.{key} nicht gesetzt: {e}")


def fresh_asset(name, folder, cls, factory):
    path = f"{folder}/{name}"
    if assets.does_asset_exist(path):
        assets.delete_asset(path)
    return tools.create_asset(name, folder, cls, factory)


# ---------------------------------------------------------------- Material

TEX_DIR = f"{LAND_DIR}/Textures"
TEXTURES = {  # Name: (Normalmap?, sRGB?)
    "T_SandRipple_N": (True, False),
    "T_SandGrain": (False, False),
    "T_Strata": (False, True),
    "T_Rock_N": (True, False),
    "T_Granite": (False, False),
    "T_Water_N": (True, False),
}


def import_textures(tex_dir):
    """Importiert die Detailtexturen aus SourceArt/Textures (tools/textures/generate_textures.py)."""
    tasks = []
    for name in TEXTURES:
        t = unreal.AssetImportTask()
        set_props(t, filename=os.path.join(tex_dir, f"{name}.png"), destination_path=TEX_DIR,
                  destination_name=name, replace_existing=True, automated=True, save=False)
        tasks.append(t)
    tools.import_asset_tasks(tasks)
    out = {}
    for name, (is_normal, srgb) in TEXTURES.items():
        tex = unreal.load_asset(f"{TEX_DIR}/{name}")
        if tex is None:
            raise RuntimeError(f"Textur {name} wurde nicht importiert")
        set_props(tex, srgb=srgb, compression_settings=unreal.TextureCompressionSettings.TC_NORMALMAP if is_normal
                  else unreal.TextureCompressionSettings.TC_DEFAULT)
        assets.save_loaded_asset(tex)
        out[name] = tex
    log(f"{len(out)} Texturen importiert")
    return out


def build_material(tex):
    """Landscape-Material: Sand mit Windrippeln und Korn, Tafelberg-Fels mit unregelmäßiger Schichtfolge,
    Gebirgsgranit, feuchtes Ufer; steile Hänge zeigen Fels. Detailtexturen sind weltausgerichtet."""
    mat = fresh_asset(MAT_NAME, LAND_DIR, unreal.Material, unreal.MaterialFactoryNew())
    E = lambda cls, x, y, **p: _expr(mat, cls, x, y, p)

    def link(a, b, pin="", out=""):
        mel.connect_material_expressions(a, out, b, pin)

    def op(cls, a, b=None, const=None, x=0, y=0):
        m = E(cls, x, y)
        link(a, m, "A")
        if b is not None:
            link(b, m, "B")
        else:
            set_props(m, const_b=const)
        return m

    mul = lambda a, b=None, const=None, x=0, y=0: op(unreal.MaterialExpressionMultiply, a, b, const, x, y)
    add = lambda a, b=None, const=None, x=0, y=0: op(unreal.MaterialExpressionAdd, a, b, const, x, y)

    def lerp(a, b, alpha, x=0, y=0):
        m = E(unreal.MaterialExpressionLinearInterpolate, x, y)
        link(a, m, "A"); link(b, m, "B")
        if isinstance(alpha, float):
            set_props(m, const_alpha=alpha)
        else:
            link(alpha, m, "Alpha")
        return m

    def saturate(a, x=0, y=0):
        c = E(unreal.MaterialExpressionClamp, x, y, min_default=0.0, max_default=1.0)
        link(a, c)
        return c

    def color(rgb, x=0, y=0):
        return E(unreal.MaterialExpressionConstant3Vector, x, y, constant=unreal.LinearColor(*rgb, 1.0))

    def sample(name, uv, x=0, y=0):
        is_normal, srgb = TEXTURES[name]
        st = (unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL if is_normal else
              unreal.MaterialSamplerType.SAMPLERTYPE_COLOR if srgb else unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR)
        t = E(unreal.MaterialExpressionTextureSample, x, y, texture=tex[name], sampler_type=st)
        link(uv, t, "UVs")
        return t

    def mask(src, r=False, g=False, b=False, x=0, y=0):
        m = E(unreal.MaterialExpressionComponentMask, x, y, r=r, g=g, b=b, a=False)
        link(src, m)
        return m

    # --- Weltkoordinaten
    wpos = E(unreal.MaterialExpressionWorldPosition, -3000, 0)
    xy = mask(wpos, r=True, g=True, x=-2800, y=0)
    z = mask(wpos, b=True, x=-2800, y=400)
    uv = lambda tile_cm, x, y: mul(xy, const=1.0 / tile_cm, x=x, y=y)

    # --- Sand: zwei Grundtöne großräumig gemischt, Korn-Textur, Rippel in zwei Maßstäben
    # großräumig (≈ 100 m) und mit nah beieinander liegenden Tönen, sonst wirkt der Sand von oben fleckig
    sand_mix = E(unreal.MaterialExpressionNoise, -2000, -900, scale=0.0001, levels=3, output_min=0.0, output_max=1.0, quality=1)
    grain = sample("T_SandGrain", uv(120.0, -2500, -700), -2300, -700)
    grain_k = add(mul(_r(grain, link, E), const=0.34, x=-2050, y=-700), const=0.83, x=-1900, y=-700)
    sand_c = mul(lerp(color((0.60, 0.32, 0.115)), color((0.66, 0.37, 0.140)), sand_mix, -1800, -900), grain_k, x=-1600, y=-850)
    rip1 = sample("T_SandRipple_N", uv(400.0, -2500, -500), -2300, -500)
    rip2 = sample("T_SandRipple_N", uv(1700.0, -2500, -350), -2300, -350)
    ripples = lerp(rip1, rip2, 0.4, -2000, -450)

    # --- Tafelberg-Fels: Schichtfolge aus Textur, Höhe leicht gewellt und geneigt
    dip = E(unreal.MaterialExpressionNoise, -3000, 500, scale=0.00003, levels=2, output_min=-1500.0, output_max=1500.0, quality=1)
    wob = E(unreal.MaterialExpressionNoise, -3000, 650, scale=0.0004, levels=2, output_min=-120.0, output_max=120.0, quality=1)
    zz = add(add(z, dip, x=-2600, y=450), wob, x=-2450, y=500)
    v = mul(zz, const=1.0 / 12000.0, x=-2300, y=500)
    strata_uv = E(unreal.MaterialExpressionAppendVector, -2150, 500)
    link(E(unreal.MaterialExpressionConstant, -2300, 600, r=0.5), strata_uv, "A")
    link(v, strata_uv, "B")
    strata = sample("T_Strata", strata_uv, -2000, 500)
    rock_grain = sample("T_Granite", uv(600.0, -2500, 750), -2300, 750)
    rock_grain_k = add(mul(_r(rock_grain, link, E), const=0.3, x=-2050, y=750), const=0.85, x=-1900, y=750)
    # Schichtbänder nur an Wänden (ab ≈ 25°, voll ab ≈ 50°); flache Felsflächen bleiben einfarbig verwittert,
    # sonst zeichnen die Bänder jede kleine Unebenheit als Höhenlinie nach
    nz_r = mask(E(unreal.MaterialExpressionVertexNormalWS, -2300, 900), b=True, x=-2150, y=900)
    wall = saturate(add(mul(nz_r, const=-4.0, x=-2000, y=900), const=3.6, x=-1900, y=900), -1800, 900)
    rock_band = lerp(color((0.30, 0.14, 0.065)), strata, 0.7, -1750, 550)
    rock_c = mul(lerp(color((0.46, 0.27, 0.14)), rock_band, wall, -1700, 650), rock_grain_k, x=-1600, y=600)

    # --- Gebirgsfels: Farbe folgt der Geländeform statt gleichmäßigem Rauschen.
    # Großräumige Gesteinszonen, dunkle Wüstenlack-Streifen die an steilen Wänden hangabwärts laufen,
    # schwache Schichtbänder an Wänden, Schutt und Sand auf flachen Absätzen. Kachel-Texturen werden in zwei
    # krummen Maßstäben gemischt, damit keine Wiederholung sichtbar wird.
    gran_a = sample("T_Granite", uv(170.0, -2500, 1150), -2300, 1150)
    gran_b = sample("T_Granite", uv(433.0, -2500, 1050), -2300, 1050)
    gran_raw = mul(_r(gran_a, link, E), _r(gran_b, link, E), x=-2000, y=1100)
    gran_k = add(mul(saturate(mul(gran_raw, const=2.2, x=-1950, y=1050), -1880, 1050), const=0.22, x=-1800, y=1000), const=0.86, x=-1750, y=1000)
    zone_a = E(unreal.MaterialExpressionNoise, -2300, 1250, scale=0.00006, levels=3, output_min=-0.3, output_max=1.3, quality=1, turbulence=False)
    zone_b = E(unreal.MaterialExpressionNoise, -2300, 1350, scale=0.000022, levels=2, output_min=-0.4, output_max=1.2, quality=1, turbulence=False)
    za, zb = saturate(zone_a, -2150, 1250), saturate(zone_b, -2150, 1350)
    m_tone = lerp(lerp(color((0.33, 0.165, 0.085)), color((0.27, 0.21, 0.15)), za, -1950, 1300),
                  color((0.40, 0.26, 0.13)), zb, -1800, 1300)
    nz_m = mask(E(unreal.MaterialExpressionVertexNormalWS, -2300, 1550), b=True, x=-2150, y=1550)
    m_wall = saturate(add(mul(nz_m, const=-3.0, x=-2000, y=1500), const=2.7, x=-1900, y=1500), -1800, 1500)   # ab ≈ 25° bis ≈ 55°
    # Wüstenlack: 3D-Rauschen, senkrecht stark gestreckt -> Streifen hangabwärts
    stretch = E(unreal.MaterialExpressionAppendVector, -2150, 1750)
    link(xy, stretch, "A")
    link(mul(z, const=0.06, x=-2300, y=1800), stretch, "B")
    streak = E(unreal.MaterialExpressionNoise, -2000, 1750, scale=0.0012, levels=3, output_min=-0.6, output_max=1.4, quality=1, turbulence=False)
    link(stretch, streak, "Position")
    varnish_zone = E(unreal.MaterialExpressionNoise, -2000, 1850, scale=0.00012, levels=2, output_min=-0.2, output_max=1.3, quality=1, turbulence=False)
    varnish = mul(mul(saturate(streak, -1850, 1750), saturate(varnish_zone, -1850, 1850), x=-1750, y=1800), m_wall, x=-1650, y=1800)
    m_varn = lerp(m_tone, color((0.085, 0.055, 0.04)), mul(varnish, const=0.75, x=-1550, y=1800), -1450, 1700)
    # schwache Schichtbänder nur an Wänden
    band_k = add(mul(mask(strata, g=True, x=-1850, y=600), const=1.4, x=-1750, y=600), const=0.75, x=-1650, y=600)   # nur Helligkeit, keine Farbe
    m_strata = lerp(m_varn, mul(m_varn, band_k, x=-1550, y=650), mul(m_wall, const=0.35, x=-1550, y=1600), -1400, 1600)
    m_base = mul(m_strata, gran_k, x=-1350, y=1300)
    # Schutt und Sand auf flachen Absätzen, mit unregelmäßigem Rand
    scree_n = E(unreal.MaterialExpressionNoise, -2150, 1650, scale=0.0004, levels=4, output_min=-0.10, output_max=0.10, quality=1, turbulence=False)
    ledge = saturate(mul(add(add(nz_m, scree_n, x=-2000, y=1600), const=-0.86, x=-1900, y=1600), const=7.0, x=-1800, y=1600), -1700, 1600)
    scree_c = lerp(mul(m_tone, const=1.25, x=-1700, y=1450), sand_c, 0.7, -1650, 1500)
    mountain_c = lerp(m_base, scree_c, ledge, -1250, 1300)

    # Ufer: feuchter, dunkler Sand mit grünen Grasflecken
    shore_veg = E(unreal.MaterialExpressionNoise, -2000, 1350, scale=0.0015, levels=3, output_min=-0.4, output_max=1.2, quality=1, turbulence=False)
    wet_base = lerp(color((0.17, 0.10, 0.050)), color((0.055, 0.085, 0.022)), mul(saturate(shore_veg, -1850, 1350), const=0.8, x=-1750, y=1350), -1650, 1300)
    wet_c = mul(wet_base, grain_k, x=-1550, y=1300)

    # --- Schichten mischen
    layer_cols = {"Sand": (sand_c, 0.93), "Rock": (rock_c, 0.82), "Mountain": (mountain_c, 0.78), "Wet": (wet_c, 0.5)}
    weights = {}
    color_sum = rough_sum = None
    y = -600
    for name in LAYERS:
        col, rough = layer_cols[name]
        w = E(unreal.MaterialExpressionLandscapeLayerSample, -1300, y, parameter_name=name,
              preview_weight=1.0 if name == "Sand" else 0.0)
        weights[name] = w
        cw = mul(col, w, x=-1100, y=y)
        rw = mul(w, const=rough, x=-1100, y=y + 80)
        if color_sum is None:
            color_sum, rough_sum = cw, rw
        else:
            color_sum = add(color_sum, cw, x=-900, y=y)
            rough_sum = add(rough_sum, rw, x=-900, y=y + 80)
        y += 300

    # --- steile Hänge: Fels (im Gebirge Granit), ab ≈ 45°
    nz = mask(E(unreal.MaterialExpressionVertexNormalWS, -1500, 1500), b=True, x=-1300, y=1500)
    steep = saturate(add(mul(nz, const=-4.0, x=-1100, y=1500), const=2.8, x=-950, y=1500), -800, 1500)
    steep_c = lerp(rock_c, mountain_c, weights["Mountain"], -800, 1300)
    final_c = lerp(color_sum, steep_c, steep, -600, 400)
    final_r = lerp(rough_sum, E(unreal.MaterialExpressionConstant, -800, 1650, r=0.8), steep, -600, 700)

    # großräumige Helligkeitsschwankung
    macro = E(unreal.MaterialExpressionNoise, -800, 150, scale=0.00003, levels=3, output_min=0.94, output_max=1.05, quality=1)
    base = mul(final_c, macro, x=-400, y=300)

    # --- Normalen: Rippel auf Sand (nicht an steilen Hängen), Felsstruktur auf Fels/Granit
    flat = color((0.0, 0.0, 1.0), -800, 1900)
    sand_a = mul(weights["Sand"], add(mul(steep, const=-1.0, x=-1000, y=2000), const=1.0, x=-850, y=2000), x=-700, y=2000)
    rock_n_fine = sample("T_Rock_N", uv(600.0, -2500, 1900), -2300, 1900)
    rock_n_mid = sample("T_Rock_N", uv(1370.0, -2500, 1800), -2300, 1800)   # krummer zweiter Maßstab gegen sichtbare Kachelung
    rock_n = lerp(rock_n_fine, rock_n_mid, 0.45, -2100, 1850)
    rock_a = saturate(mul(add(add(weights["Rock"], weights["Mountain"], x=-1000, y=2150), steep, x=-850, y=2150), nz, x=-700, y=2150), -550, 2150)
    n1 = lerp(flat, ripples, sand_a, -500, 1950)
    normal = lerp(n1, rock_n, rock_a, -350, 2050)

    mel.connect_material_property(base, "", unreal.MaterialProperty.MP_BASE_COLOR)
    mel.connect_material_property(final_r, "", unreal.MaterialProperty.MP_ROUGHNESS)
    mel.connect_material_property(normal, "", unreal.MaterialProperty.MP_NORMAL)
    mel.connect_material_property(E(unreal.MaterialExpressionConstant, -400, 900, r=0.35), "", unreal.MaterialProperty.MP_SPECULAR)
    mel.recompile_material(mat)
    assets.save_loaded_asset(mat)
    log(f"Material {LAND_DIR}/{MAT_NAME} angelegt")
    return mat


def build_water_material(tex):
    """Seen: dunkles Türkis, glatt spiegelnd, zwei gegeneinander laufende Wellen-Normalmaps (weltausgerichtet).
    Wird von AFarwingWater zur Laufzeit benutzt."""
    mat = fresh_asset("M_Water", LAND_DIR, unreal.Material, unreal.MaterialFactoryNew())
    E = lambda cls, x, y, **p: _expr(mat, cls, x, y, p)
    link = lambda a, b, pin="", out="": mel.connect_material_expressions(a, out, b, pin)

    wpos = E(unreal.MaterialExpressionWorldPosition, -1400, 0)
    xy = E(unreal.MaterialExpressionComponentMask, -1250, 0, r=True, g=True, b=False, a=False)
    link(wpos, xy)
    samples = []
    for i, (tile, sx, sy) in enumerate(((800.0, 0.012, 0.006), (2300.0, -0.004, 0.009))):
        scale = E(unreal.MaterialExpressionMultiply, -1100, i * 250, const_b=1.0 / tile)
        link(xy, scale, "A")
        pan = E(unreal.MaterialExpressionPanner, -950, i * 250, speed_x=sx, speed_y=sy)
        link(scale, pan, "Coordinate")
        t = E(unreal.MaterialExpressionTextureSample, -750, i * 250, texture=tex["T_Water_N"],
              sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
        link(pan, t, "UVs")
        samples.append(t)
    both = E(unreal.MaterialExpressionLinearInterpolate, -500, 100, const_alpha=0.5)
    link(samples[0], both, "A"); link(samples[1], both, "B")
    calm = E(unreal.MaterialExpressionLinearInterpolate, -300, 100, const_alpha=0.55)   # Wellen etwas beruhigen
    link(both, calm, "A")
    link(E(unreal.MaterialExpressionConstant3Vector, -500, 300, constant=unreal.LinearColor(0, 0, 1, 1)), calm, "B")

    mel.connect_material_property(E(unreal.MaterialExpressionConstant3Vector, -300, -200,
                                    constant=unreal.LinearColor(0.012, 0.040, 0.045, 1)), "", unreal.MaterialProperty.MP_BASE_COLOR)
    mel.connect_material_property(E(unreal.MaterialExpressionConstant, -300, -80, r=0.04), "", unreal.MaterialProperty.MP_ROUGHNESS)
    mel.connect_material_property(E(unreal.MaterialExpressionConstant, -300, -20, r=0.5), "", unreal.MaterialProperty.MP_SPECULAR)
    mel.connect_material_property(calm, "", unreal.MaterialProperty.MP_NORMAL)
    mel.recompile_material(mat)
    assets.save_loaded_asset(mat)
    log(f"Material {LAND_DIR}/M_Water angelegt")
    return mat


def _r(texsample, link, E):
    """Rotkanal einer Textur als eigener Knoten (für Graustufen-Texturen)."""
    m = E(unreal.MaterialExpressionComponentMask, 0, 0, r=True, g=False, b=False, a=False)
    link(texsample, m, "", "RGB")
    return m


def build_actor_materials():
    """Materialien für die Laufzeit-Meshes: Vogel (Gefieder in Vertexfarben), Strömungslinien und Pflanzen.
    Vertexfarben kommen als sRGB an und werden mit Potenz 2,2 entzerrt."""
    MP = unreal.MaterialProperty

    def new_mat(name, folder):
        assets.make_directory(folder)
        mat = fresh_asset(name, folder, unreal.Material, unreal.MaterialFactoryNew())
        E = lambda cls, x, y, **p: _expr(mat, cls, x, y, p)
        link = lambda a, b, pin="", out="": mel.connect_material_expressions(a, out, b, pin)
        return mat, E, link

    def vertex_rgb(E, link):
        vc = E(unreal.MaterialExpressionVertexColor, -900, 0)
        rgb = E(unreal.MaterialExpressionComponentMask, -700, 0, r=True, g=True, b=True, a=False)
        link(vc, rgb)
        lin = E(unreal.MaterialExpressionPower, -500, 0, const_exponent=2.2)
        link(rgb, lin, "Base")
        return vc, lin

    def finish(mat, name, folder):
        mel.recompile_material(mat)
        assets.save_loaded_asset(mat)
        log(f"Material {folder}/{name} angelegt")

    # Vogel
    mat, E, link = new_mat("M_BirdVertex", BIRD_DIR)
    _, lin = vertex_rgb(E, link)
    mel.connect_material_property(lin, "", MP.MP_BASE_COLOR)
    mel.connect_material_property(E(unreal.MaterialExpressionConstant, -300, 150, r=0.7), "", MP.MP_ROUGHNESS)
    mel.connect_material_property(E(unreal.MaterialExpressionConstant, -300, 250, r=0.3), "", MP.MP_SPECULAR)
    finish(mat, "M_BirdVertex", BIRD_DIR)

    # Strömungslinien: unbeleuchtet, durchscheinend, Deckkraft aus dem Vertex-Alpha
    mat, E, link = new_mat("M_WingTrail", BIRD_DIR)
    set_props(mat, blend_mode=unreal.BlendMode.BLEND_TRANSLUCENT, shading_model=unreal.MaterialShadingModel.MSM_UNLIT, two_sided=True)
    vc = E(unreal.MaterialExpressionVertexColor, -700, 0)
    alpha = E(unreal.MaterialExpressionMultiply, -450, 100, const_b=0.45)
    link(vc, alpha, "A", "A")
    mel.connect_material_property(E(unreal.MaterialExpressionConstant3Vector, -300, -100, constant=unreal.LinearColor(2.4, 2.45, 2.6, 1)), "", MP.MP_EMISSIVE_COLOR)
    mel.connect_material_property(alpha, "", MP.MP_OPACITY)
    finish(mat, "M_WingTrail", BIRD_DIR)

    # Pflanzen: beidseitig, Wind wiegt Kronen und Halme (Stärke im Vertex-Alpha)
    mat, E, link = new_mat("M_Vegetation", VEG_DIR)
    set_props(mat, two_sided=True, used_with_instanced_static_meshes=True)
    vc, lin = vertex_rgb(E, link)
    mel.connect_material_property(lin, "", MP.MP_BASE_COLOR)
    mel.connect_material_property(E(unreal.MaterialExpressionConstant, -300, 150, r=0.85), "", MP.MP_ROUGHNESS)
    mel.connect_material_property(E(unreal.MaterialExpressionConstant, -300, 250, r=0.25), "", MP.MP_SPECULAR)
    t = E(unreal.MaterialExpressionTime, -1300, 400)
    t_scaled = E(unreal.MaterialExpressionMultiply, -1150, 400, const_b=0.35)
    link(t, t_scaled, "A")
    wpos = E(unreal.MaterialExpressionWorldPosition, -1300, 550)
    wx = E(unreal.MaterialExpressionComponentMask, -1150, 550, r=True, g=False, b=False, a=False)
    link(wpos, wx)
    wy = E(unreal.MaterialExpressionComponentMask, -1150, 650, r=False, g=True, b=False, a=False)
    link(wpos, wy)
    wsum = E(unreal.MaterialExpressionAdd, -1000, 600)
    link(wx, wsum, "A"); link(wy, wsum, "B")
    wphase = E(unreal.MaterialExpressionMultiply, -880, 600, const_b=0.00025)
    link(wsum, wphase, "A")
    phase = E(unreal.MaterialExpressionAdd, -750, 450)
    link(t_scaled, phase, "A"); link(wphase, phase, "B")
    sine = E(unreal.MaterialExpressionSine, -620, 450)
    link(phase, sine)
    sway = E(unreal.MaterialExpressionMultiply, -480, 450)
    link(sine, sway, "A"); link(vc, sway, "B", "A")
    offset = E(unreal.MaterialExpressionMultiply, -330, 450)
    link(sway, offset, "A")
    link(E(unreal.MaterialExpressionConstant3Vector, -480, 600, constant=unreal.LinearColor(14, 8, 0, 1)), offset, "B")
    mel.connect_material_property(offset, "", MP.MP_WORLD_POSITION_OFFSET)
    finish(mat, "M_Vegetation", VEG_DIR)


def _expr(mat, cls, x, y, props):
    e = mel.create_material_expression(mat, cls, x, y)
    if props:
        set_props(e, **props)
    return e


# ---------------------------------------------------------------- Level und Landscape

def build_level(mat, terrain_dir, meta):
    les = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    if assets.does_asset_exist(MAP_PATH):
        # bestehende Map öffnen und leeren (Löschen und Neuanlegen scheitert, solange sie im Speicher ist)
        if not les.load_level(MAP_PATH):
            raise RuntimeError(f"Konnte {MAP_PATH} nicht öffnen")
        eas.destroy_actors(eas.get_all_level_actors())
    elif not les.new_level(MAP_PATH, False):   # ohne World Partition (8 km sind so gut handhabbar)
        raise RuntimeError(f"Konnte {MAP_PATH} nicht anlegen")
    world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
    if world.get_path_name().split(".")[0] != MAP_PATH:
        raise RuntimeError(f"Falsche Map geöffnet: {world.get_path_name()}")
    if assets.does_asset_exist("/Game/Maps/_BuildTemp"):   # Rest eines älteren Laufs
        assets.delete_asset("/Game/Maps/_BuildTemp")

    land_sub = unreal.get_editor_subsystem(unreal.LandscapeEditorSubsystem)
    size = meta["size"]
    quads = 63
    comps = (size - 1) // quads
    sp_cm = meta["spacing_m"] * 100
    z_scale = meta["unreal_import"]["scale"][2]   # passt zum Höhenbereich der Karte
    land = land_sub.create_landscape(
        unreal.Vector(0, 0, 0), unreal.Rotator(0, 0, 0), unreal.Vector(sp_cm, sp_cm, z_scale),
        unreal.IntPoint(comps, comps), 1, quads, mat)
    land.set_actor_label("DesertLandscape")
    log(f"Landscape {size}×{size} ({comps}×{comps} Komponenten, {meta['extent_m'] / 1000:.1f} km) angelegt")

    layer_dir = f"{LAND_DIR}/Layers"
    for name in LAYERS:
        p = f"{layer_dir}/{name}_LayerInfo"
        if assets.does_asset_exist(p):
            info = assets.load_asset(p)
        else:
            info = land_sub.create_target_layer_info(name, layer_dir)
            assets.save_loaded_asset(info)
        if name in land.get_target_layer_names():
            land.set_target_layer_info(name, info)
        else:
            land.add_target_layer(name, info)

    land_sub.import_heightmap_from_file(land, "Layer", os.path.join(terrain_dir, "heightmap.png"))
    for name, (file,) in LAYERS.items():
        land_sub.import_weightmap_from_file(land, "Layer", name, os.path.join(terrain_dir, file))
    log("Höhen und Malschichten importiert")
    return land


def spawn(cls, loc=(0, 0, 0), rot=(0, 0, 0), label=None):
    eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    actor = eas.spawn_actor_from_class(cls, unreal.Vector(*loc), unreal.Rotator(*rot))
    if label:
        actor.set_actor_label(label)
    return actor


def build_atmosphere(meta):
    # Sonne: Nachmittag, flach genug für lange Dünenschatten. Rotator(roll, pitch, yaw)
    sun = spawn(unreal.DirectionalLight, (0, 0, 50000), (0, -24, -35), "Sun")
    set_props(sun.light_component, mobility=unreal.ComponentMobility.MOVABLE, intensity=10.0,
              atmosphere_sun_light=True, light_source_angle=0.53,
              light_color=unreal.Color(255, 244, 228, 255))

    spawn(unreal.SkyAtmosphere, label="SkyAtmosphere")

    sky = spawn(unreal.SkyLight, (0, 0, 40000), label="SkyLight")
    set_props(sky.light_component, mobility=unreal.ComponentMobility.MOVABLE, real_time_capture=True)

    fog = spawn(unreal.ExponentialHeightFog, (0, 0, -3000), label="DesertHaze")
    set_props(fog.component, fog_density=0.006, fog_height_falloff=0.035,
              fog_inscattering_luminance=unreal.LinearColor(0.55, 0.45, 0.35, 1.0),
              directional_inscattering_luminance=unreal.LinearColor(0.6, 0.45, 0.3, 1.0),
              start_distance=1500.0)

    clouds = spawn(unreal.VolumetricCloud, label="Clouds")
    cloud_mat = unreal.load_asset("/Engine/EngineSky/VolumetricClouds/m_SimpleVolumetricCloud_Inst")
    if cloud_mat:
        set_props(clouds.volumetric_cloud_component, material=cloud_mat)

    ppv = spawn(unreal.PostProcessVolume, label="PostProcess")
    set_props(ppv, unbound=True)

    # Startpunkt in der Mitte, Blick nach Süden
    start = spawn(unreal.PlayerStart, (0, 0, 30000), (0, 0, 180), "FalconStart")   # Blick nach Süden
    log("Sonne, Himmel, Nebel, Wolken und Startpunkt angelegt")


def main():
    terrain_dir = os.path.join(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()), "SourceArt", "Terrain")
    meta_file = os.path.join(terrain_dir, "terrain.json")
    if not os.path.exists(meta_file):
        unreal.log_error("[Farwing] SourceArt/Terrain/terrain.json fehlt – zuerst tools/terrain/generate_heightmap.py ausführen")
        return
    if not os.path.exists(os.path.join(os.path.dirname(terrain_dir), "Textures", "T_SandRipple_N.png")):
        unreal.log_error("[Farwing] SourceArt/Textures fehlt – zuerst tools/textures/generate_textures.py ausführen")
        return
    meta = json.load(open(meta_file))

    assets.make_directory(LAND_DIR)
    assets.make_directory("/Game/Maps")
    tex = import_textures(os.path.join(os.path.dirname(terrain_dir), "Textures"))
    mat = build_material(tex)
    build_water_material(tex)
    build_actor_materials()
    build_level(mat, terrain_dir, meta)
    build_atmosphere(meta)

    les = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    les.save_current_level()
    unreal.EditorLoadingAndSavingUtils.save_dirty_packages(True, True)
    log(f"Fertig: {MAP_PATH} gespeichert")


if not globals().get("FARWING_NO_MAIN"):   # build_dunes.py lädt die Funktionen ohne zu bauen
    main()
