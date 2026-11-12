"""Read-only GhostSamurai asset audit. Run with Unreal's PythonScript commandlet."""
import json
import os
import unreal

ROOT = "/Game/GhostSamurai_Bundle/GhostSamurai"
OUTPUT = os.path.join(unreal.Paths.project_saved_dir(), "Codex3C", "vendor-audit.json")
report = {"root": ROOT, "meshes": [], "animations": [], "errors": []}

for mesh_name in ["SK_GhostSamurai", "SK_GhostSamurai_katana", "SK_GhostSamurai_Bow01"]:
    path = ROOT + "/Character/Mesh/" + mesh_name
    mesh = unreal.load_asset(path)
    entry = {"path": path, "loaded": mesh is not None}
    if mesh:
        entry["class"] = mesh.get_class().get_name()
        try:
            entry["skeleton"] = mesh.get_editor_property("skeleton").get_path_name()
        except Exception as exc:
            entry["skeleton_error"] = str(exc)
        try:
            b = mesh.get_bounds()
            entry["bounds"] = str(b)
        except Exception:
            try:
                entry["bounds"] = str(mesh.get_editor_property("imported_bounds"))
            except Exception as exc:
                entry["bounds_error"] = str(exc)
        entry["methods"] = [n for n in dir(mesh) if any(k in n for k in ["bounds", "skeleton", "socket", "bone"])]
    report["meshes"].append(entry)

paths = []
content_root = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_content_dir())
for relative in ["GhostSamurai_Bundle/GhostSamurai/Katana/Common", "GhostSamurai_Bundle/GhostSamurai/Katana/Apose/Movement/Inplace"]:
    for directory, _, files in os.walk(os.path.join(content_root, relative)):
        for filename in files:
            if filename.endswith(".uasset"):
                package = os.path.relpath(os.path.join(directory, filename), content_root).replace("\\", "/")[:-7]
                paths.append("/Game/" + package)
for path in paths:
    if not any(x in path for x in ["Walk", "Run", "Jump", "Idle", "Turn"]):
        continue
    anim = unreal.load_asset(path)
    entry = {"path": path, "loaded": anim is not None}
    if isinstance(anim, unreal.AnimSequence):
        for key in ["sequence_length", "enable_root_motion", "force_root_lock", "rate_scale", "root_motion_root_lock"]:
            try:
                entry[key] = str(anim.get_editor_property(key))
            except Exception as exc:
                entry[key + "_error"] = str(exc)
        entry["skeleton"] = anim.get_editor_property("skeleton").get_path_name()
        try:
            duration = float(entry["sequence_length"])
            start = unreal.AnimationLibrary.get_bone_pose_for_time(anim, "root", 0.0, False)
            end = unreal.AnimationLibrary.get_bone_pose_for_time(anim, "root", duration, False)
            entry["root_start"] = str(start)
            entry["root_end"] = str(end)
        except Exception as exc:
            entry["root_error"] = str(exc)
    report["animations"].append(entry)

report["animation_library_methods"] = [n for n in dir(unreal.AnimationLibrary) if any(k in n for k in ["bone", "root", "time", "length"])]
os.makedirs(os.path.dirname(OUTPUT), exist_ok=True)
with open(OUTPUT, "w", encoding="utf-8") as stream:
    json.dump(report, stream, indent=2, ensure_ascii=False)
unreal.log("SAMURAI_VENDOR_AUDIT_OK " + OUTPUT)
