"""Read-only combat clip/weapon audit; run with Unreal's PythonScript commandlet."""
import json
import os
import unreal

ROOT = "/Game/GhostSamurai_Bundle/GhostSamurai"
OUTPUT = os.path.join(unreal.Paths.project_saved_dir(), "SamuraiCombat", "asset-audit.json")
CLIPS = {
    "attack_1": "/Katana/Apose/Attack/Inplace/GhostSamurai_APose_Attack01_1_ALL_Inplace",
    "attack_2": "/Katana/Apose/Attack/Inplace/GhostSamurai_APose_Attack01_2_Inplace",
    "attack_3": "/Katana/Apose/Attack/Inplace/GhostSamurai_APose_Attack01_3_Inplace",
    "attack_2_full": "/Katana/Apose/Attack/Inplace/GhostSamurai_APose_Attack01_2_ALL_Inplace",
    "attack_3_full": "/Katana/Apose/Attack/Inplace/GhostSamurai_APose_Attack01_3_ALL_Inplace",
    "skill_1": "/Katana/Apose/Attack/Inplace/GhostSamurai_APose_SPAttack01_Inplace",
    "block": "/Katana/Defense/Inplace/GhostSamurai_DefenseR_Loop_Inplace",
    "dodge_f": "/Katana/Apose/Dodge/Inplace/GhostSamurai_APose_Dodge_F_Inplace",
    "dodge_b": "/Katana/Apose/Dodge/Inplace/GhostSamurai_APose_Dodge_B_Inplace",
    "dodge_l": "/Katana/Apose/Dodge/Inplace/GhostSamurai_APose_Dodge_L_Inplace",
    "dodge_r": "/Katana/Apose/Dodge/Inplace/GhostSamurai_APose_Dodge_R_Inplace",
    "jump_start": "/Katana/Common/Inplace/GhostSamurai_Common_Jump_Start_Inplace",
    "jump_loop": "/Katana/Common/Inplace/GhostSamurai_Common_Jump_Loop_Inplace",
    "jump_end": "/Katana/Common/Inplace/GhostSamurai_Common_Jump_End_Inplace",
}
BONES = ["root", "pelvis", "hand_r", "hand_l", "weapon_r", "weapon_l", "katana_r", "katana_l", "Scabbard_Target01", "katana_Targer01"]
report = {"clips": {}, "meshes": [], "weapons": [], "errors": []}


def vector(value):
    return [round(value.x, 5), round(value.y, 5), round(value.z, 5)]


def transform(value):
    rotation = value.rotation
    return {"translation": vector(value.translation), "rotation_xyzw": [round(rotation.x, 6), round(rotation.y, 6), round(rotation.z, 6), round(rotation.w, 6)], "scale": vector(value.scale3d)}


def bones_in_pose(pose, names):
    result = {}
    for name in names:
        result[name] = {
            "local": transform(unreal.AnimPoseExtensions.get_bone_pose(pose, name, unreal.AnimPoseSpaces.LOCAL)),
            "component": transform(unreal.AnimPoseExtensions.get_bone_pose(pose, name, unreal.AnimPoseSpaces.WORLD)),
        }
    return result


for name, relative in CLIPS.items():
    path = ROOT + relative
    anim = unreal.load_asset(path)
    entry = {"path": path, "loaded": isinstance(anim, unreal.AnimSequence)}
    report["clips"][name] = entry
    if not entry["loaded"]:
        report["errors"].append("Animation missing: " + path)
        continue
    duration = float(anim.get_editor_property("sequence_length"))
    entry["duration"] = duration
    entry["skeleton"] = anim.get_editor_property("skeleton").get_path_name()
    for prop in ["enable_root_motion", "force_root_lock", "rate_scale", "root_motion_root_lock"]:
        try:
            entry[prop] = str(anim.get_editor_property(prop))
        except Exception as exc:
            entry[prop + "_error"] = str(exc)
    entry["root_samples"] = []
    for i in range(21):
        sample_time = duration * i / 20.0
        pose = unreal.AnimationLibrary.get_bone_pose_for_time(anim, "root", sample_time, False)
        entry["root_samples"].append({"time": round(sample_time, 5), "transform": transform(pose)})
    entry["pose_samples"] = []
    try:
        options = unreal.AnimPoseEvaluationOptions()
        for sample_time in sorted(set([0.0, duration * .15, duration * .3, duration * .5, duration * .75, duration])):
            pose = unreal.AnimPoseExtensions.get_anim_pose_at_time(anim, sample_time, options)
            entry["pose_samples"].append({"time": round(sample_time, 5), "bones": bones_in_pose(pose, BONES)})
    except Exception as exc:
        entry["pose_error"] = str(exc)
        report["errors"].append(name + " pose: " + str(exc))

for name in ["SK_GhostSamurai", "SK_GhostSamurai_katana"]:
    path = ROOT + "/Character/Mesh/" + name
    mesh = unreal.load_asset(path)
    entry = {"path": path, "loaded": mesh is not None}
    report["meshes"].append(entry)
    if not mesh:
        continue
    skeleton = mesh.get_editor_property("skeleton")
    entry["skeleton"] = skeleton.get_path_name()
    try:
        entry["num_sockets"] = mesh.num_sockets()
        entry["sockets"] = []
        for i in range(entry["num_sockets"]):
            socket = mesh.get_socket_by_index(i)
            entry["sockets"].append({"name": str(socket.get_editor_property("socket_name")), "bone": str(socket.get_editor_property("bone_name"))})
    except Exception as exc:
        entry["socket_error"] = str(exc)
    try:
        component = unreal.new_object(unreal.SkeletalMeshComponent)
        component.set_skeletal_mesh_asset(mesh)
        entry["component_all_socket_names"] = [str(item) for item in component.get_all_socket_names()]
        entry["parents"] = {bone: str(component.get_parent_bone(bone)) for bone in BONES}
        entry["component_ref_local"] = {bone: transform(component.get_ref_pose_transform(component.get_bone_index(bone))) for bone in BONES}
    except Exception as exc:
        entry["component_error"] = str(exc)
    try:
        pose = unreal.AnimPoseExtensions.get_reference_pose(skeleton)
        entry["bone_names"] = [str(item) for item in unreal.AnimPoseExtensions.get_bone_names(pose)]
        entry["reference_bones"] = bones_in_pose(pose, BONES)
        entry["pose_socket_names"] = [str(item) for item in unreal.AnimPoseExtensions.get_socket_names(pose)]
    except Exception as exc:
        entry["reference_error"] = str(exc)

for name in ["SM_Katana01", "SM_Scabbard01"]:
    path = ROOT + "/Weapon/Mesh/Katana/" + name
    mesh = unreal.load_asset(path)
    entry = {"path": path, "loaded": mesh is not None}
    report["weapons"].append(entry)
    if mesh:
        bounds = mesh.get_bounds()
        origin = vector(bounds.origin)
        extent = vector(bounds.box_extent)
        entry["bounds_origin"] = origin
        entry["bounds_extent"] = extent
        entry["bounds_min"] = [round(a-b, 5) for a, b in zip(origin, extent)]
        entry["bounds_max"] = [round(a+b, 5) for a, b in zip(origin, extent)]
        entry["long_axis"] = "XYZ"[max(range(3), key=lambda axis: extent[axis])]
        entry["socket_methods"] = [item for item in dir(mesh) if "socket" in item]

os.makedirs(os.path.dirname(OUTPUT), exist_ok=True)
with open(OUTPUT, "w", encoding="utf-8") as stream:
    json.dump(report, stream, indent=2, ensure_ascii=False)
unreal.log("SAMURAI_COMBAT_AUDIT_OK " + OUTPUT)
if report["errors"]:
    unreal.log_warning("SAMURAI_COMBAT_AUDIT_WARN " + json.dumps(report["errors"]))
