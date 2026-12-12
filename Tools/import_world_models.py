"""Imports the Poly Haven FBX models fetched by Tools/fetch_world_models.ps1 into
/Game/World/PolyHaven/<slug>/ (Nanite on, materials and textures created), then
writes Content/World/PolyHaven/manifest.txt ("<kind> <object path>" per line),
which the world scatters at runtime (SnowmanScatter).

Run (no editor window):
  UnrealEditor-Cmd.exe "<project>/Snowman.uproject" -run=pythonscript -script="<project>/Tools/import_world_models.py" -unattended -nosplash
"""
import os
import unreal

project_dir = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
src_root = os.path.join(project_dir, "ExternalAssets", "PolyHaven")
manifest_in = os.path.join(src_root, "manifest.txt")
out_lines = []

tools = unreal.AssetToolsHelpers.get_asset_tools()
with open(manifest_in, "r", encoding="utf-8-sig") as f:
    entries = [line.split() for line in f if line.strip()]

for kind, slug in entries:
    fbx = os.path.join(src_root, slug, slug + ".fbx")
    if not os.path.exists(fbx):
        unreal.log_warning("missing " + fbx)
        continue
    dest = "/Game/World/PolyHaven/" + slug
    task = unreal.AssetImportTask()
    task.filename = fbx
    task.destination_path = dest
    task.automated = True
    task.replace_existing = True
    task.save = True
    opts = unreal.FbxImportUI()
    opts.import_mesh = True
    opts.import_materials = True
    opts.import_textures = True
    opts.import_as_skeletal = False
    opts.static_mesh_import_data.combine_meshes = True
    opts.static_mesh_import_data.auto_generate_collision = kind == "rock"
    try:
        opts.static_mesh_import_data.set_editor_property("build_nanite", True)
    except Exception as e:  # property name differs between versions
        unreal.log_warning("nanite flag: " + str(e))
    task.options = opts
    tools.import_asset_tasks([task])
    meshes = [p for p in task.imported_object_paths if unreal.EditorAssetLibrary.find_asset_data(p).asset_class_path.asset_name == "StaticMesh"]
    for p in meshes:
        out_lines.append(kind + " " + p)
        unreal.log("imported %s %s" % (kind, p))
    if not meshes:
        unreal.log_warning("no static mesh imported for " + slug)

out_dir = os.path.join(project_dir, "Content", "World", "PolyHaven")
os.makedirs(out_dir, exist_ok=True)
with open(os.path.join(out_dir, "manifest.txt"), "w", encoding="utf-8") as f:
    f.write("\n".join(out_lines) + "\n")
unreal.log("World models manifest: %d meshes" % len(out_lines))
