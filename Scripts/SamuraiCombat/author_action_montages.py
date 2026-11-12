"""One-time migration to editable, branching-point montage timelines.

Existing montage assets and their authored markers are preserved on reruns.
Legacy gameplay seconds are converted to source-animation seconds using play rate.
"""
import json
import os
import traceback
import unreal

OUT = os.path.join(unreal.Paths.project_saved_dir(), "CodexCombat")
os.makedirs(OUT, exist_ok=True)
ROOT = "/Game/SamuraiCombat/Montages"
CONFIG_PATH = "/Game/SamuraiCombat/DA_SamuraiCombatConfig"
REPORT = {"status": "started", "montages": [], "actions": []}
PHASE = unreal.SamuraiActionPhase

def source_times(action, length):
    rate = float(action.get_editor_property("animation_play_rate"))
    windup = float(action.get_editor_property("windup_duration"))
    active = float(action.get_editor_property("active_duration"))
    recovery = float(action.get_editor_property("recovery_duration"))
    return [windup * rate, (windup + active) * rate,
            min((windup + active + recovery) * rate, length - .0001)]

def make_montage(name, clip, times, action):
    path = ROOT + "/" + name
    montage = unreal.load_asset(path)
    created = not montage
    if created:
        length = float(clip.get_editor_property("sequence_length"))
        if not 0 < times[0] < times[1] < times[2] <= length:
            raise RuntimeError("Invalid legacy phase times for " + name + ": " + str(times))
        factory = unreal.AnimMontageFactory()
        factory.set_editor_property("source_animation", clip)
        factory.set_editor_property("target_skeleton", clip.get_editor_property("skeleton"))
        montage = unreal.AssetToolsHelpers.get_asset_tools().create_asset(name, ROOT, unreal.AnimMontage, factory)
        if not montage:
            raise RuntimeError("Could not create " + path)
        tracks = list(montage.get_editor_property("slot_anim_tracks"))
        tracks[0].set_editor_property("slot_name", "FullBody")
        montage.set_editor_property("slot_anim_tracks", tracks)
        montage.set_editor_property("enable_auto_blend_out", False)
        for prop in ["blend_in", "blend_out"]:
            blend = montage.get_editor_property(prop)
            blend.set_editor_property("blend_time", float(action.get_editor_property(prop)))
            montage.set_editor_property(prop, blend)
        for track, color, time, phase in [
            ("01 Active Start", unreal.LinearColor(.95,.3,.15,1), times[0], PHASE.ACTIVE),
            ("02 Recovery Start", unreal.LinearColor(.3,.7,1,1), times[1], PHASE.RECOVERY),
            ("03 Action End", unreal.LinearColor(.45,.9,.4,1), times[2], PHASE.NONE)]:
            unreal.AnimationLibrary.add_animation_notify_track(montage, track, color)
            notify = unreal.AnimationLibrary.add_animation_notify_event(montage, track, time, NOTIFY_CLASS)
            if not notify:
                raise RuntimeError("Failed to add marker " + track)
            notify.set_editor_property("phase", phase)
        if not unreal.EditorAssetLibrary.save_loaded_asset(montage, False):
            raise RuntimeError("Could not save montage " + path)
    REPORT["montages"].append({"path": path, "created": created,
                                "source_clip": clip.get_path_name(), "initial_source_seconds": times,
                                "existing_markers_preserved": not created})
    return montage

try:
    NOTIFY_CLASS = unreal.load_class(None, "/Script/bigbighdemo.SamuraiActionPhaseNotify")
    if not NOTIFY_CLASS:
        raise RuntimeError("Build the new native notify before running this script")
    config = unreal.load_asset(CONFIG_PATH)
    if not config:
        raise RuntimeError("Existing combat config is required")
    unreal.EditorAssetLibrary.make_directory(ROOT)
    config.modify()
    actions = config.get_editor_property("actions")
    names = {unreal.SamuraiActionId.LIGHT1: "AM_Light1", unreal.SamuraiActionId.LIGHT2: "AM_Light2",
             unreal.SamuraiActionId.LIGHT3: "AM_Light3", unreal.SamuraiActionId.SKILL: "AM_Skill",
             unreal.SamuraiActionId.DODGE: "AM_DodgeF"}
    for action in actions:
        action_id = action.get_editor_property("id")
        if action_id not in names:
            continue
        action.modify()
        clip = action.get_editor_property("animation")
        if not clip:
            raise RuntimeError("Missing source animation for " + str(action_id))
        length = float(clip.get_editor_property("sequence_length"))
        times = source_times(action, length)
        montage = action.get_editor_property("montage")
        if not montage:
            montage = make_montage(names[action_id], clip, times, action)
            action.set_editor_property("montage", montage)
        action.set_editor_property("allow_recovery_move_cancel", action_id in [unreal.SamuraiActionId.LIGHT1,unreal.SamuraiActionId.LIGHT2,unreal.SamuraiActionId.LIGHT3])
        REPORT["actions"].append({"id": str(action_id), "montage": montage.get_path_name(),
                                  "play_rate": action.get_editor_property("animation_play_rate")})
        if action_id == unreal.SamuraiActionId.DODGE:
            for suffix, prop in [("B", "dodge_backward_montage"),("L", "dodge_left_montage"),("R", "dodge_right_montage")]:
                if action.get_editor_property(prop):
                    continue
                directional = unreal.load_asset("/Game/GhostSamurai_Bundle/GhostSamurai/Katana/Apose/Dodge/Inplace/GhostSamurai_APose_Dodge_" + suffix + "_Inplace")
                if not directional:
                    raise RuntimeError("Missing directional dodge " + suffix)
                d_length = float(directional.get_editor_property("sequence_length"))
                d_times = [times[0]*d_length/length, times[1]*d_length/length, d_length-.0001]
                d_montage = make_montage("AM_Dodge" + suffix, directional, d_times, action)
                action.set_editor_property(prop, d_montage)
    rows = list(config.get_editor_property("cancel_matrix"))
    for row in rows:
        if row.get_editor_property("current_layer") == unreal.SamuraiActionLayer.BASIC and row.get_editor_property("current_phase") == PHASE.RECOVERY:
            row.set_editor_property("locomotion", unreal.SamuraiActionResponse.INTERRUPT)
    config.set_editor_property("cancel_matrix", rows)
    if not unreal.EditorAssetLibrary.save_loaded_asset(config, False):
        raise RuntimeError("Could not save migrated combat config")
    REPORT["status"] = "complete"
    unreal.log("SAMURAI_ACTION_TIMELINE_OK")
except Exception:
    REPORT["status"] = "failed"
    REPORT["error"] = traceback.format_exc()
    raise
finally:
    with open(os.path.join(OUT, "action-timeline-assets.json"), "w", encoding="utf-8") as stream:
        json.dump(REPORT, stream, ensure_ascii=False, indent=2)
