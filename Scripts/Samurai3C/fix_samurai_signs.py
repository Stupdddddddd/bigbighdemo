"""Repair only the two owned instruction signs; preserve every other actor."""
import json
import os
import unreal

MAP = "/Game/Samurai3C/Maps/L_SamuraiMovement"
LABELS = {"Samurai3C_Title", "Samurai3C_Controls"}
TAG = "Samurai3C_Bootstrap"
levels = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
actors_api = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
if not levels.load_level(MAP):
    raise RuntimeError("Could not load Samurai movement map")
actors = list(actors_api.get_all_level_actors())

def transform(actor):
    p, r, s = actor.get_actor_location(), actor.get_actor_rotation(), actor.get_actor_scale3d()
    return [p.x, p.y, p.z, r.pitch, r.yaw, r.roll, s.x, s.y, s.z]

before = {a.get_path_name(): transform(a) for a in actors if a.get_actor_label() not in LABELS}
changes = []
for actor in actors:
    if actor.get_actor_label() not in LABELS:
        continue
    if TAG not in [str(t) for t in actor.tags] or not isinstance(actor, unreal.TextRenderActor):
        raise RuntimeError("Refusing to change unowned sign: " + actor.get_actor_label())
    original = transform(actor)
    actor.modify()
    actor.set_actor_rotation(unreal.Rotator(pitch=0.0, yaw=180.0, roll=0.0), False)
    changes.append({"label": actor.get_actor_label(), "before": original, "after": transform(actor)})
if len(changes) != 2:
    raise RuntimeError("Expected exactly two owned instruction signs")
after = {a.get_path_name(): transform(a) for a in actors if a.get_actor_label() not in LABELS}
if before != after:
    raise RuntimeError("Unexpected change outside the two signs")
if not levels.save_current_level():
    raise RuntimeError("Could not save sign repairs")

mesh = unreal.load_asset("/Game/GhostSamurai_Bundle/GhostSamurai/Character/Mesh/SK_GhostSamurai")
materials = [str(slot.get_editor_property("material_interface").get_path_name())
             for slot in mesh.get_editor_property("materials") if slot.get_editor_property("material_interface")]
report = {"status": "complete", "changes": changes, "other_actor_transforms_unchanged": before == after,
          "mesh": mesh.get_path_name(), "mesh_materials": materials}
output = os.path.join(unreal.Paths.project_saved_dir(), "Codex3C", "sign-repair-verify.json")
with open(output, "w", encoding="utf-8") as stream:
    json.dump(report, stream, ensure_ascii=False, indent=2)
unreal.log("SAMURAI_SIGN_REPAIR_OK")
