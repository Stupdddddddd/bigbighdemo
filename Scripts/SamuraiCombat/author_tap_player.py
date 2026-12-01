"""Synchronize owned player config for the explicit RMB-earned Skill follow-up."""
import datetime,json,shutil
from pathlib import Path
import unreal
assert '-samuraiapplytapknockback' in unreal.SystemLibrary.get_command_line().lower().split()
root=Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()))
cfg=unreal.load_asset('/Game/SamuraiCombat/DA_SamuraiCombatConfig')
tag='SamuraiTapFollowup';version='v1'
if unreal.EditorAssetLibrary.get_metadata_tag(cfg,tag)!=version:
    src=root/'Content/SamuraiCombat/DA_SamuraiCombatConfig.uasset'
    dest=root/'Saved/CodexEnemy/TapKnockbackBackups'/datetime.datetime.now().strftime('%Y%m%d-%H%M%S')/'DA_SamuraiCombatConfig.uasset'
    dest.parent.mkdir(parents=True,exist_ok=True);shutil.copy2(src,dest)
    cfg.modify();cfg.set_editor_property('tap_followup_seconds',1.15);cfg.set_editor_property('skill_recovery_cancel_seconds',.06)
    for action in cfg.actions:
        if action.id==unreal.SamuraiActionId.SKILL:action.set_editor_property('allow_recovery_move_cancel',True)
    unreal.EditorAssetLibrary.set_metadata_tag(cfg,tag,version)
    assert unreal.EditorAssetLibrary.save_loaded_asset(cfg,False)
(root/'Saved/CodexEnemy/tap-player-assets.json').write_text(json.dumps(dict(status='passed',followup_seconds=cfg.tap_followup_seconds,
    recovery_cancel_seconds=cfg.skill_recovery_cancel_seconds)),encoding='utf-8')
