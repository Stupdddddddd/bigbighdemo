"""Owned combat defaults only; vendor animation files remain unchanged."""
import datetime,json,shutil
from pathlib import Path
import unreal
assert '-samuraiapplycontact' in unreal.SystemLibrary.get_command_line().lower().split()
out=Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_saved_dir()))/'CodexEnemy'
cfg=unreal.load_asset('/Game/SamuraiCombat/DA_SamuraiCombatConfig')
if unreal.EditorAssetLibrary.get_metadata_tag(cfg,'SamuraiContactControls')!='v1':
    original=Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_content_dir()))/'SamuraiCombat/DA_SamuraiCombatConfig.uasset'
    backup=out/'ContactBackups'/datetime.datetime.now().strftime('%Y%m%d-%H%M%S');backup.mkdir(parents=True,exist_ok=True)
    shutil.copy2(original,backup/original.name)
    for action in cfg.actions:
        if action.id==unreal.SamuraiActionId.DODGE:action.set_editor_property('animation_play_rate',1.33333/.85)
    unreal.EditorAssetLibrary.set_metadata_tag(cfg,'SamuraiContactControls','v1')
    assert unreal.EditorAssetLibrary.save_loaded_asset(cfg,False)
clip=unreal.load_asset('/Game/GhostSamurai_Bundle/GhostSamurai/Katana/Apose/Die/Inplace/GhostSamurai_APose_Die03_Inplace')
mesh=unreal.load_asset('/Game/GhostSamurai_Bundle/GhostSamurai/Character/Mesh/SK_GhostSamurai')
assert clip and clip.get_editor_property('skeleton')==mesh.get_editor_property('skeleton')
report={'status':'passed','death_clip':clip.get_path_name(),'death_seconds':clip.get_editor_property('sequence_length'),
        'dodge_rate':next(a.animation_play_rate for a in cfg.actions if a.id==unreal.SamuraiActionId.DODGE)}
(out/'contact-assets.json').write_text(json.dumps(report,indent=2),encoding='utf-8')
