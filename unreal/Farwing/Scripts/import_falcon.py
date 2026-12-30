"""Importiert den Blender-Falken (tools/blender/build_falcon.py) als Skelettmesh samt Texturen und Materialien.

Voraussetzung:  /Applications/Blender.app/Contents/MacOS/Blender --background --python tools/blender/build_falcon.py
                (füllt SourceArt/Falcon/ mit falcon.fbx, T_FalconFeathers.png, T_FalconBody.png)

Im Editor:      Tools → Execute Python Script… → unreal/Farwing/Scripts/import_falcon.py
Ergebnis:       /Game/Farwing/Falcon/SK_Falcon (+ Skelett, Morph Target „Fold“), M_FalconFeathers, M_FalconBody.
Der Spielvogel (AFarwingBirdPawn) lädt SK_Falcon beim Start von selbst; fehlt es, fliegt der prozedurale Falke.
Erneut ausführen, wenn der Falke in Blender neu gebaut wurde: Mesh, Texturen und Materialien werden ersetzt.
"""
import os

import unreal

DIR = "/Game/Farwing/Falcon"
MESH = "SK_Falcon"

log = lambda msg: unreal.log(f"[Farwing] {msg}")
warn = lambda msg: unreal.log_warning(f"[Farwing] {msg}")

assets = unreal.EditorAssetLibrary
mel = unreal.MaterialEditingLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()


def set_props(obj, **props):
    for key, value in props.items():
        try:
            obj.set_editor_property(key, value)
        except Exception as e:  # noqa: BLE001
            warn(f"{obj.get_name()}.{key} nicht gesetzt: {e}")


def import_textures(src):
    tasks = []
    for name in ("T_FalconFeathers", "T_FalconBody"):
        t = unreal.AssetImportTask()
        set_props(t, filename=os.path.join(src, f"{name}.png"), destination_path=DIR, destination_name=name,
                  replace_existing=True, automated=True, save=False)
        tasks.append(t)
    tools.import_asset_tasks(tasks)
    out = {}
    for name in ("T_FalconFeathers", "T_FalconBody"):
        tex = unreal.load_asset(f"{DIR}/{name}")
        if tex is None:
            raise RuntimeError(f"Textur {name} wurde nicht importiert")
        # beide sRGB: Feder-Helligkeit und Rumpffarben sind so gespeichert, wie Blender sie anzeigt
        set_props(tex, srgb=True, compression_settings=unreal.TextureCompressionSettings.TC_DEFAULT)
        assets.save_loaded_asset(tex)
        out[name] = tex
    return out


def material(name, tex, masked):
    """Textur × Vertexfarbe. Die Vertexfarben (Federfarbe und eingebackene Verschattung) kommen sRGB-kodiert
    aus dem FBX und werden hier mit ^2,2 linearisiert."""
    path = f"{DIR}/{name}"
    mat = unreal.load_asset(path) if assets.does_asset_exist(path) else None
    if mat is None:
        mat = tools.create_asset(name, DIR, unreal.Material, unreal.MaterialFactoryNew())
    else:
        mel.delete_all_material_expressions(mat)
    set_props(mat, blend_mode=unreal.BlendMode.BLEND_MASKED if masked else unreal.BlendMode.BLEND_OPAQUE,
              two_sided=not masked, used_with_skeletal_mesh=True, used_with_morph_targets=True)
    if masked:
        set_props(mat, opacity_mask_clip_value=0.4, dithered_lod_transition=False)

    def E(cls, x, y, **p):
        e = mel.create_material_expression(mat, cls, x, y)
        for k, v in p.items():
            e.set_editor_property(k, v)
        return e

    ts = E(unreal.MaterialExpressionTextureSample, -700, 0, texture=tex)
    vc = E(unreal.MaterialExpressionVertexColor, -700, 300)
    lin = E(unreal.MaterialExpressionPower, -450, 300, const_exponent=2.2)
    mel.connect_material_expressions(vc, "", lin, "Base")
    mul = E(unreal.MaterialExpressionMultiply, -250, 100)
    mel.connect_material_expressions(ts, "RGB", mul, "A")
    mel.connect_material_expressions(lin, "", mul, "B")
    mel.connect_material_property(mul, "", unreal.MaterialProperty.MP_BASE_COLOR)
    mel.connect_material_property(E(unreal.MaterialExpressionConstant, -250, 300, r=0.72), "",
                                  unreal.MaterialProperty.MP_ROUGHNESS)
    mel.connect_material_property(E(unreal.MaterialExpressionConstant, -250, 380, r=0.35), "",
                                  unreal.MaterialProperty.MP_SPECULAR)
    if masked:
        mel.connect_material_property(ts, "A", unreal.MaterialProperty.MP_OPACITY_MASK)
    mel.recompile_material(mat)
    assets.save_loaded_asset(mat)
    return mat


def import_mesh(fbx):
    # klassischer FBX-Import (Morph Targets, Vertexfarben ersetzen); Interchange vorübergehend aus
    unreal.SystemLibrary.execute_console_command(None, "Interchange.FeatureFlags.Import.FBX false")
    ui = unreal.FbxImportUI()
    set_props(ui, import_mesh=True, import_as_skeletal=True, import_materials=False, import_textures=False,
              import_animations=False, create_physics_asset=False,
              mesh_type_to_import=unreal.FBXImportType.FBXIT_SKELETAL_MESH)
    skel = unreal.load_asset(f"{DIR}/{MESH}_Skeleton") if assets.does_asset_exist(f"{DIR}/{MESH}_Skeleton") else None
    if skel:
        set_props(ui, skeleton=skel)
    data = ui.get_editor_property("skeletal_mesh_import_data")
    set_props(data, import_morph_targets=True, convert_scene=True, force_front_x_axis=False,
              vertex_color_import_option=unreal.VertexColorImportOption.REPLACE,
              normal_import_method=unreal.FBXNormalImportMethod.FBXNIM_IMPORT_NORMALS,
              use_t0_as_ref_pose=False)
    t = unreal.AssetImportTask()
    set_props(t, filename=fbx, destination_path=DIR, destination_name=MESH, replace_existing=True,
              automated=True, save=True, options=ui)
    tools.import_asset_tasks([t])
    mesh = unreal.load_asset(f"{DIR}/{MESH}")
    if mesh is None:
        raise RuntimeError("SK_Falcon wurde nicht importiert – Output Log prüfen")
    return mesh


def main():
    proj = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
    src = os.path.join(proj, "SourceArt", "Falcon")
    fbx = os.path.join(src, "falcon.fbx")
    if not os.path.exists(fbx):
        unreal.log_error("[Farwing] SourceArt/Falcon/falcon.fbx fehlt – zuerst tools/blender/build_falcon.py in Blender ausführen")
        return
    assets.make_directory(DIR)
    tex = import_textures(src)
    m_feather = material("M_FalconFeathers", tex["T_FalconFeathers"], True)
    m_body = material("M_FalconBody", tex["T_FalconBody"], False)
    mesh = import_mesh(fbx)

    # Materialplätze nach Namen belegen (in Blender: M_FalconBody, M_FalconFeathers)
    mats = list(mesh.get_editor_property("materials"))
    for i, sm in enumerate(mats):
        slot = str(sm.get_editor_property("material_slot_name"))
        sm.set_editor_property("material_interface", m_feather if "Feather" in slot else m_body)
        mats[i] = sm
        log(f"Materialplatz {i}: {slot}")
    mesh.set_editor_property("materials", mats)
    assets.save_loaded_asset(mesh)

    # alles speichern – auch das beim Import neu angelegte Skelett, sonst fehlt es nach dem Neustart (Absturz)
    skel = mesh.get_editor_property("skeleton")
    if skel is None:
        raise RuntimeError("SK_Falcon hat kein Skelett – Import fehlgeschlagen")
    assets.save_loaded_asset(skel, only_if_is_dirty=False)
    assets.save_directory(DIR, only_if_is_dirty=True, recursive=True)
    if not assets.does_asset_exist(skel.get_path_name().split(".")[0]):
        warn("Skelett konnte nicht gespeichert werden – bitte File → Save All")

    morphs = [str(m.get_name()) for m in mesh.get_editor_property("morph_targets")]
    bounds = mesh.get_bounds()
    log(f"SK_Falcon importiert: Morph Targets {morphs}, Ausdehnung {bounds.box_extent}")
    if "Fold" not in morphs:
        warn("Morph Target „Fold“ fehlt – am Boden bleiben die Flügel dann gespreizt")


main()
