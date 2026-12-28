"""Baut die Wüstenwelt in Unreal: Landscape aus der Höhenkarte, Material, Himmel, Licht, Nebel, Wolken.

Voraussetzung: tools/terrain/generate_heightmap.py wurde ausgeführt (SourceArt/Terrain/ ist gefüllt).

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
MAT_NAME = "M_DesertLandscape"
LAYERS = {  # Name: (Datei, Grundfarbe linear, Rauheit)
    "Sand": ("layer_sand.png", (0.60, 0.34, 0.135), 0.92),
    "Rock": ("layer_rock.png", (0.26, 0.10, 0.047), 0.80),
    "Wet": ("layer_wet.png", (0.20, 0.12, 0.060), 0.55),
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

def build_material():
    mat = fresh_asset(MAT_NAME, LAND_DIR, unreal.Material, unreal.MaterialFactoryNew())
    E = lambda cls, x, y: mel.create_material_expression(mat, cls, x, y)

    # großräumige Helligkeitsschwankung, damit die Fläche nicht einfarbig wirkt
    macro = E(unreal.MaterialExpressionNoise, -1200, -300)
    set_props(macro, scale=0.00004, levels=3, output_min=0.82, output_max=1.12, quality=1)
    fine = E(unreal.MaterialExpressionNoise, -1200, -100)
    set_props(fine, scale=0.002, levels=2, output_min=0.93, output_max=1.05, quality=1)
    variation = E(unreal.MaterialExpressionMultiply, -950, -200)
    mel.connect_material_expressions(macro, "", variation, "A")
    mel.connect_material_expressions(fine, "", variation, "B")

    color_sum = rough_sum = None
    y = 0
    for name, (_, rgb, rough) in LAYERS.items():
        w = E(unreal.MaterialExpressionLandscapeLayerSample, -1200, y)
        set_props(w, parameter_name=name, preview_weight=1.0 if name == "Sand" else 0.0)
        c = E(unreal.MaterialExpressionConstant3Vector, -1000, y + 60)
        set_props(c, constant=unreal.LinearColor(*rgb, 1.0))
        r = E(unreal.MaterialExpressionConstant, -1000, y + 140)
        set_props(r, r=rough)
        cw = E(unreal.MaterialExpressionMultiply, -800, y + 60)
        mel.connect_material_expressions(c, "", cw, "A")
        mel.connect_material_expressions(w, "", cw, "B")
        rw = E(unreal.MaterialExpressionMultiply, -800, y + 140)
        mel.connect_material_expressions(r, "", rw, "A")
        mel.connect_material_expressions(w, "", rw, "B")
        if color_sum is None:
            color_sum, rough_sum = cw, rw
        else:
            ca = E(unreal.MaterialExpressionAdd, -600, y + 60)
            mel.connect_material_expressions(color_sum, "", ca, "A")
            mel.connect_material_expressions(cw, "", ca, "B")
            ra = E(unreal.MaterialExpressionAdd, -600, y + 140)
            mel.connect_material_expressions(rough_sum, "", ra, "A")
            mel.connect_material_expressions(rw, "", ra, "B")
            color_sum, rough_sum = ca, ra
        y += 260

    base = E(unreal.MaterialExpressionMultiply, -350, 0)
    mel.connect_material_expressions(color_sum, "", base, "A")
    mel.connect_material_expressions(variation, "", base, "B")
    mel.connect_material_property(base, "", unreal.MaterialProperty.MP_BASE_COLOR)
    mel.connect_material_property(rough_sum, "", unreal.MaterialProperty.MP_ROUGHNESS)
    mel.recompile_material(mat)
    assets.save_loaded_asset(mat)
    log(f"Material {LAND_DIR}/{MAT_NAME} angelegt")
    return mat


# ---------------------------------------------------------------- Level und Landscape

def build_level(mat, terrain_dir, meta):
    les = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    if assets.does_asset_exist(MAP_PATH):
        # die alte Map darf nicht geöffnet sein, wenn sie gelöscht wird
        les.new_level("/Game/Maps/_BuildTemp", False)
        assets.delete_asset(MAP_PATH)
    les.new_level(MAP_PATH, False)   # ohne World Partition (8 km sind so gut handhabbar)
    if assets.does_asset_exist("/Game/Maps/_BuildTemp"):
        assets.delete_asset("/Game/Maps/_BuildTemp")

    land_sub = unreal.get_editor_subsystem(unreal.LandscapeEditorSubsystem)
    size = meta["size"]
    quads = 63
    comps = (size - 1) // quads
    sp_cm = meta["spacing_m"] * 100
    land = land_sub.create_landscape(
        unreal.Vector(0, 0, 0), unreal.Rotator(0, 0, 0), unreal.Vector(sp_cm, sp_cm, 100.0),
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
    for name, (file, _, _) in LAYERS.items():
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

    # Startpunkt in der Mitte, Blick entlang der Dünen
    start = spawn(unreal.PlayerStart, (0, 0, 30000), (0, 0, 30), "FalconStart")
    log("Sonne, Himmel, Nebel, Wolken und Startpunkt angelegt")


def main():
    terrain_dir = os.path.join(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()), "SourceArt", "Terrain")
    meta_file = os.path.join(terrain_dir, "terrain.json")
    if not os.path.exists(meta_file):
        unreal.log_error("[Farwing] SourceArt/Terrain/terrain.json fehlt – zuerst tools/terrain/generate_heightmap.py ausführen")
        return
    meta = json.load(open(meta_file))

    assets.make_directory(LAND_DIR)
    assets.make_directory("/Game/Maps")
    mat = build_material()
    build_level(mat, terrain_dir, meta)
    build_atmosphere(meta)

    les = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    les.save_current_level()
    unreal.EditorLoadingAndSavingUtils.save_dirty_packages(True, True)
    log(f"Fertig: {MAP_PATH} gespeichert")


main()
