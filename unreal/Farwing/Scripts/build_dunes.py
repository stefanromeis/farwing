"""Baut eine zweite Welt nur aus Dünen: kein Gebirge, keine Tafelberge, keine Pflanzen, nur vereinzelt Seen.

Voraussetzung: tracker/.venv/bin/python tools/terrain/generate_heightmap.py --dunes
(füllt SourceArt/TerrainDunes/) und tools/textures/generate_textures.py.

Im Editor:   Tools → Execute Python Script… → unreal/Farwing/Scripts/build_dunes.py
Legt die Map /Game/Maps/Dunes an (oder baut sie neu). Die Map /Game/Maps/Desert bleibt unberührt.
Material, Texturen und Himmel stammen aus build_desert.py.
"""
import json
import os

import unreal

_here = os.path.dirname(os.path.abspath(__file__)) if "__file__" in globals() else os.path.join(
    unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()), "Scripts")
_src = os.path.join(_here, "build_desert.py")
D = {"FARWING_NO_MAIN": True, "__file__": _src, "__name__": "build_desert"}
exec(compile(open(_src, encoding="utf-8").read(), _src, "exec"), D)
D["MAP_PATH"] = "/Game/Maps/Dunes"


def main():
    proj = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
    terrain_dir = os.path.join(proj, "SourceArt", "TerrainDunes")
    meta_file = os.path.join(terrain_dir, "terrain.json")
    if not os.path.exists(meta_file):
        unreal.log_error("[Farwing] SourceArt/TerrainDunes/terrain.json fehlt – zuerst "
                         "tools/terrain/generate_heightmap.py --dunes ausführen")
        return
    meta = json.load(open(meta_file))
    assets = D["assets"]
    assets.make_directory(D["LAND_DIR"])
    assets.make_directory("/Game/Maps")
    tex = D["import_textures"](os.path.join(proj, "SourceArt", "Textures"))
    mat = D["build_material"](tex)
    D["build_water_material"](tex)
    D["build_actor_materials"]()
    D["build_level"](mat, terrain_dir, meta)
    D["build_atmosphere"](meta)
    unreal.get_editor_subsystem(unreal.LevelEditorSubsystem).save_current_level()
    unreal.EditorLoadingAndSavingUtils.save_dirty_packages(True, True)
    D["log"]("Fertig: /Game/Maps/Dunes gespeichert")


main()
