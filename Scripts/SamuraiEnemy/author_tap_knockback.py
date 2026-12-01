"""Create the shared RMB knockback/landing montages and tune owned Boris assets.
Run after compiling, with -SamuraiApplyEnemyAssets -SamuraiApplyTapKnockback.
Vendor animations are referenced read-only; every modified owned package is backed up.
"""
import datetime,json,shutil,traceback
from pathlib import Path
import unreal
flags=unreal.SystemLibrary.get_command_line().lower().split()
assert '-samuraiapplyenemyassets' in flags and '-samuraiapplytapknockback' in flags
ROOT='/Game/SamuraiEnemy/Boris';TAG='SamuraiTapKnockback';VERSION='swept_260cm_knockback_bwd_v1'
out=Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_saved_dir()))/'CodexEnemy'
content=Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_content_dir()))
backup=out/'TapKnockbackBackups'/datetime.datetime.now().strftime('%Y%m%d-%H%M%S')
report={'status':'starting','backups':[],'changed':[],'moves':[]}
def done(obj):return unreal.EditorAssetLibrary.get_metadata_tag(obj,TAG)==VERSION
def back(obj):
    src=content/(obj.get_path_name().split('.')[0].removeprefix('/Game/')+'.uasset')
    if src.exists():
        dst=backup/src.relative_to(content);dst.parent.mkdir(parents=True,exist_ok=True);shutil.copy2(src,dst);report['backups'].append(str(dst))
def props(obj,values):
    obj.modify()
    for key,value in values.items():obj.set_editor_property(key,value)
def save(obj):
    assert obj.get_path_name().startswith(ROOT+'/')
    unreal.EditorAssetLibrary.set_metadata_tag(obj,TAG,VERSION)
    assert unreal.EditorAssetLibrary.save_loaded_asset(obj,False)
    report['changed'].append(obj.get_path_name())
def reaction(name,clip,source_end,seconds,auto,blend):
    path=ROOT+'/Montages/'+name
    obj=unreal.load_asset(path) if unreal.EditorAssetLibrary.does_asset_exist(path) else None
    if obj and done(obj):return obj
    if obj:back(obj)
    else:
        factory=unreal.AnimMontageFactory();factory.source_animation=clip;factory.target_skeleton=clip.get_editor_property('skeleton')
        obj=unreal.AssetToolsHelpers.get_asset_tools().create_asset(name,ROOT+'/Montages',unreal.AnimMontage,factory)
    assert unreal.SamuraiEnemyAssetLibrary.configure_montage(obj,[clip],[0.],[source_end],[source_end/seconds])
    props(obj,{'enable_auto_blend_out':auto,'blend_out_trigger_time':0.,'rate_scale':1.})
    for key,duration in [('blend_in',blend),('blend_out',.12)]:
        value=obj.get_editor_property(key);value.set_editor_property('blend_time',duration);obj.set_editor_property(key,value)
    save(obj);return obj
try:
    clip=unreal.load_asset('/Game/ParagonBoris/Characters/Heroes/Boris/Animations/Knockback_Bwd')
    landing=unreal.load_asset('/Game/ParagonBoris/Characters/Heroes/Boris/Animations/Jump_Land_Recovery')
    assert clip and landing and clip.get_editor_property('skeleton')==landing.get_editor_property('skeleton')
    assert not clip.get_editor_property('enable_root_motion') and not landing.get_editor_property('enable_root_motion')
    # Knockback_Bwd is an airborne loop. Actual floor contact switches to the
    # compressed crouch-to-standing prefix; the long idle tail is not replayed.
    knock=reaction('AM_Boris_TapKnockback',clip,.56,.56,False,.045)
    stand=reaction('AM_Boris_TapLanding',landing,.64,.50,True,.12)
    config=unreal.load_asset(ROOT+'/DA_BorisEnemy')
    if not done(config):
        back(config)
        props(config,{'tap_parry_reaction':knock,'tap_parry_landing_montage':stand,
            'tap_parry_collapse_montage':None,'tap_parry_stand_up_montage':None,
            'tap_parry_knockback_distance':260.,'tap_parry_knockback_duration':.56,
            'tap_parry_knockback_height':48.,'tap_parry_recovery_seconds':.50})
        save(config)
    for name in ['Probe','DoubleClaw','MarchingFlurry','HeavyClaw','LowGrab','Pounce','LeapSlam']:
        move=unreal.load_asset(ROOT+'/DA_Boris_'+name)
        if not done(move):
            back(move);props(move,{'continue_after_tap_parry':False,'tap_parry_reaction_montage':knock});save(move)
        report['moves'].append(dict(name=name,continues=bool(move.continue_after_tap_parry)))
    report.update(status='passed',source=clip.get_path_name(),source_seconds=float(clip.get_editor_property('sequence_length')),
        knockback_montage=knock.get_path_name(),landing_montage=stand.get_path_name(),distance_cm=float(config.tap_parry_knockback_distance),
        height_cm=float(config.tap_parry_knockback_height),flight_seconds=float(config.tap_parry_knockback_duration),landing_seconds=float(config.tap_parry_recovery_seconds))
except Exception:
    report.update(status='failed',error=traceback.format_exc());raise
finally:
    out.mkdir(parents=True,exist_ok=True)
    (out/'tap-knockback-assets.json').write_text(json.dumps(report,ensure_ascii=False,indent=2),encoding='utf-8')
