"""Create editable combat defaults and upgrade the three authored focus targets.

Run with UnrealEditor-Cmd -run=pythonscript -script=<this file> after building.
Existing user-edited action data is preserved on reruns.
"""
import json
import os
import shutil
import traceback
import unreal

ROOT = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
OUT = os.path.join(ROOT, "Saved", "CodexCombat")
os.makedirs(OUT, exist_ok=True)
REPORT = {"status": "started", "targets": [], "checks": {}}
MAP = "/Game/Samurai3C/Maps/L_SamuraiMovement"
CONFIG = "/Game/SamuraiCombat/DA_SamuraiCombatConfig"
BP = "/Game/Samurai3C/Blueprints/BP_SamuraiCharacter"

def require_class(path):
    result = unreal.load_class(None, path)
    if not result:
        raise RuntimeError("Missing compiled class: " + path)
    return result

def backup():
    dest = os.path.join(OUT, "Backups", "BeforeCombatAssets")
    if os.path.exists(dest):
        return
    for rel in ["Content/Samurai3C", "Content/__ExternalActors__/Samurai3C",
                "Content/__ExternalObjects__/Samurai3C"]:
        src = os.path.join(ROOT, rel)
        if os.path.isdir(src):
            shutil.copytree(src, os.path.join(dest, rel))

def snapshot(actor):
    t = actor.get_actor_transform()
    p, q, s = t.translation, t.rotation, t.scale3d
    return {"label": actor.get_actor_label(), "class": actor.get_class().get_path_name(),
            "transform": [round(v, 5) for v in [p.x,p.y,p.z,q.x,q.y,q.z,q.w,s.x,s.y,s.z]]}

try:
    backup()
    config_class = require_class("/Script/bigbighdemo.SamuraiCombatConfig")
    target_class = require_class("/Script/bigbighdemo.SamuraiTrainingTarget")
    config = unreal.load_asset(CONFIG)
    if not config:
        unreal.EditorAssetLibrary.make_directory("/Game/SamuraiCombat")
        factory = unreal.DataAssetFactory()
        factory.set_editor_property("data_asset_class", config_class)
        config = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
            "DA_SamuraiCombatConfig", "/Game/SamuraiCombat", config_class, factory)
    if not config:
        raise RuntimeError("Could not create combat config")
    config.modify()
    config.build_default_actions()
    if not unreal.EditorAssetLibrary.save_loaded_asset(config, False):
        raise RuntimeError("Could not save combat config")
    bp = unreal.load_asset(BP)
    bp_class = unreal.EditorAssetLibrary.load_blueprint_class(BP)
    cdo = unreal.get_default_object(bp_class)
    combat = cdo.get_editor_property("combat")
    bp.modify()
    cdo.modify()
    combat.modify()
    combat.set_editor_property("config", config)
    if not unreal.EditorAssetLibrary.save_loaded_asset(bp, False):
        raise RuntimeError("Could not save character Blueprint")

    levels = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    if not levels.load_level(MAP):
        raise RuntimeError("Could not load playground map")
    all_before = list(actors.get_all_level_actors())
    labels = {"Samurai3C_Focus_%02d" % i for i in range(1, 4)}
    owned = labels | {"Samurai3C_Title", "Samurai3C_Controls"}
    unchanged_before = sorted([snapshot(a) for a in all_before if a.get_actor_label() not in owned], key=lambda a:a["label"])
    for label in sorted(labels):
        matches = [a for a in actors.get_all_level_actors() if a.get_actor_label() == label]
        if len(matches) != 1:
            raise RuntimeError("Expected exactly one authored target: " + label)
        old = matches[0]
        before = snapshot(old)
        if old.get_class() != target_class:
            transform = old.get_actor_transform()
            focus_offset = old.get_editor_property("focus_offset")
            framing_radius = old.get_editor_property("framing_radius")
            tags = list(old.tags)
            new = actors.spawn_actor_from_class(target_class, old.get_actor_location(), old.get_actor_rotation())
            if not new:
                raise RuntimeError("Failed to spawn target: " + label)
            new.set_actor_transform(transform, False, True)
            new.set_editor_property("focus_offset", focus_offset)
            new.set_editor_property("framing_radius", framing_radius)
            new.tags = tags
            if not actors.destroy_actor(old):
                actors.destroy_actor(new)
                raise RuntimeError("Failed to replace target: " + label)
            new.set_actor_label(label)
        else:
            new = old
        REPORT["targets"].append({"before": before, "after": snapshot(new)})
    for a in actors.get_all_level_actors():
        if a.get_actor_label() == "Samurai3C_Title":
            a.get_component_by_class(unreal.TextRenderComponent).set_text("SAMURAI / COMBAT STUDY")
        elif a.get_actor_label() == "Samurai3C_Controls":
            a.get_component_by_class(unreal.TextRenderComponent).set_text(
                "LMB Combo   F Skill   RMB Block\nAlt Dodge   Space Jump   MMB Focus\nWASD Move   Shift Sprint   F1 Debug")
    if not levels.save_current_level():
        raise RuntimeError("Could not save playground map")
    unchanged_after = sorted([snapshot(a) for a in actors.get_all_level_actors() if a.get_actor_label() not in owned], key=lambda a:a["label"])
    actions = config.get_editor_property("actions")
    REPORT["actions"] = [{key: str(action.get_editor_property(key)) for key in
                          ["id", "layer", "animation", "animation_play_rate", "windup_duration",
                           "active_duration", "recovery_duration", "damage", "scan_weapon", "allow_movement"]}
                         for action in actions]
    REPORT["matrix"] = [{key: str(row.get_editor_property(key)) for key in
                         ["current_layer", "current_phase", "locomotion", "basic", "skill", "defense"]}
                        for row in config.get_editor_property("cancel_matrix")]
    REPORT["checks"] = {"action_count": len(actions), "matrix_rows": len(REPORT["matrix"]),
                        "other_actors_unchanged": unchanged_before == unchanged_after,
                        "blueprint_config": combat.get_editor_property("config").get_path_name(),
                        "target_transforms_preserved": all(x["before"]["transform"] == x["after"]["transform"] for x in REPORT["targets"])}
    if len(actions) != 8 or len(REPORT["matrix"]) != 12 or not REPORT["checks"]["other_actors_unchanged"] or not REPORT["checks"]["target_transforms_preserved"]:
        raise RuntimeError("Combat bootstrap verification failed")
    REPORT["status"] = "complete"
    unreal.log("SAMURAI_COMBAT_BOOTSTRAP_OK")
except Exception:
    REPORT["status"] = "failed"
    REPORT["error"] = traceback.format_exc()
    raise
finally:
    with open(os.path.join(OUT, "bootstrap-combat.json"), "w", encoding="utf-8") as stream:
        json.dump(REPORT, stream, ensure_ascii=False, indent=2)
