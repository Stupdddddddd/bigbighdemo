"""Versioned, backed-up balance migration. Paragon sources are read-only.
Run with -SamuraiApplyEnemyAssets -SamuraiApplyBorisBalance after compiling.
"""
import datetime, json, shutil, traceback
from pathlib import Path
import unreal

flags=unreal.SystemLibrary.get_command_line().lower().split()
assert '-samuraiapplyenemyassets' in flags and '-samuraiapplyborisbalance' in flags
ROOT='/Game/SamuraiEnemy/Boris'; TAG='SamuraiBorisBalance'; VERSION='ranked_recoil_recall_5_10_v1'
out=Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_saved_dir()))/'CodexEnemy'
content=Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_content_dir()))
backup=out/'BalanceBackups'/datetime.datetime.now().strftime('%Y%m%d-%H%M%S')
report={'status':'starting','backups':[],'changes':[],'moves':[]}

def done(obj):return unreal.EditorAssetLibrary.get_metadata_tag(obj,TAG)==VERSION
def back(obj):
    src=content/(obj.get_path_name().split('.')[0].removeprefix('/Game/')+'.uasset')
    if src.exists():
        dst=backup/src.relative_to(content);dst.parent.mkdir(parents=True,exist_ok=True)
        shutil.copy2(src,dst);report['backups'].append(str(dst))
def props(obj,values):
    obj.modify()
    for key,value in values.items():obj.set_editor_property(key,value)
def save(obj):
    assert obj.get_path_name().startswith(('/Game/SamuraiEnemy/','/Game/SamuraiCombat/'))
    unreal.EditorAssetLibrary.set_metadata_tag(obj,TAG,VERSION)
    assert unreal.EditorAssetLibrary.save_loaded_asset(obj,False)
    report['changes'].append(obj.get_path_name())
def reaction(name,clip,starts,ends,rates,auto):
    path=ROOT+'/Montages/'+name
    obj=unreal.load_asset(path) if unreal.EditorAssetLibrary.does_asset_exist(path) else None
    if obj and done(obj):return obj
    if obj:back(obj)
    else:
        factory=unreal.AnimMontageFactory();factory.source_animation=clip;factory.target_skeleton=clip.get_editor_property('skeleton')
        obj=unreal.AssetToolsHelpers.get_asset_tools().create_asset(name,ROOT+'/Montages',unreal.AnimMontage,factory)
    assert unreal.SamuraiEnemyAssetLibrary.configure_montage(obj,[clip]*len(starts),starts,ends,rates)
    tracks=list(obj.get_editor_property('slot_anim_tracks'));tracks[0].set_editor_property('slot_name','ComboDeflection')
    props(obj,{'slot_anim_tracks':tracks,'enable_auto_blend_out':auto,'blend_out_trigger_time':0.,'rate_scale':1.})
    for key,seconds in [('blend_in',.04),('blend_out',.08)]:
        blend=obj.get_editor_property(key);blend.set_editor_property('blend_time',seconds);obj.set_editor_property(key,blend)
    save(obj);return obj

try:
    config=unreal.load_asset(ROOT+'/DA_BorisEnemy')
    clip=unreal.load_asset('/Game/ParagonBoris/Characters/Heroes/Boris/Animations/Recall')
    collapse=reaction('AM_Boris_TapParryCollapse',clip,[.65,1.30],[1.30,1.34],[.65/.18,.04/.82],False)
    stand=reaction('AM_Boris_TapParryStandUp',clip,[.50],[1.34],[-.84/.40],True)
    if not done(config):
        back(config)
        report['previous_health']=float(config.max_health)
        props(config,{'max_health':float(config.max_health)*5.,'tap_parry_collapse_montage':collapse,
                      'tap_parry_stand_up_montage':stand,'tap_parry_paralysis_seconds':1.})
        save(config)
    for rank,(name,cd) in enumerate([('Probe',0),('DoubleClaw',5),('MarchingFlurry',6),('HeavyClaw',8),('LowGrab',10),('Pounce',12),('LeapSlam',15)]):
        move=unreal.load_asset(ROOT+'/DA_Boris_'+name);distance=100.*1.2**rank
        if not done(move):
            back(move)
            values={'cooldown':float(cd),'cooldown_after_finish':rank>0,'block_recoil_distance':distance,'block_recoil_seconds':.32+.02*rank}
            if name in ('Probe','DoubleClaw','MarchingFlurry'):
                values.update(player_light_hit_recoil_distance=distance,player_light_hit_recoil_seconds=.32+.02*rank)
            elif name=='HeavyClaw':values.update(impact_knockback_distance=distance,impact_knockback_seconds=.38)
            else:values.update(knockdown_horizontal_distance=distance,knockdown_air_braking_scale=0.)
            props(move,values);save(move)
        report['moves'].append({'move':name,'rank':rank,'recoil_cm':distance,'cooldown':float(move.cooldown),'cooldown_after_finish':bool(move.cooldown_after_finish),
                               'block_cm':float(move.block_recoil_distance),'light_cm':float(move.player_light_hit_recoil_distance),
                               'heavy_cm':float(move.impact_knockback_distance),'flight_cm':float(move.knockdown_horizontal_distance)})
    combat=unreal.load_asset('/Game/SamuraiCombat/DA_SamuraiCombatConfig')
    # At 30 Hz the hand centre can bottom out at ~15 cm, skipping the old
    # 12 cm sphere. A 20 cm fist still waits for the armed physical downstroke.
    slam=unreal.load_asset(ROOT+'/DA_Boris_LeapSlam')
    if unreal.EditorAssetLibrary.get_metadata_tag(slam,TAG+'Fist')!='physical_fist20_v1':
        back(slam);props(slam,{'ground_impact_fist_radius':20.})
        unreal.EditorAssetLibrary.set_metadata_tag(slam,TAG+'Fist','physical_fist20_v1');save(slam)
    report['ground_fist_radius_cm']=float(slam.ground_impact_fist_radius)
    parry=next(a for a in combat.actions if a.id==unreal.SamuraiActionId.PARRY)
    montage=parry.montage
    if not done(montage):
        back(montage);back(combat)
        events=unreal.AnimationLibrary.get_animation_notify_events(montage)
        phases={}
        for event in events:
            notify=event.get_editor_property('notify')
            if notify and isinstance(notify,unreal.SamuraiActionPhaseNotify):
                phases[notify.phase]=float(unreal.AnimationLibrary.get_anim_notify_event_trigger_time(event))
        rate=float(parry.animation_play_rate)*float(montage.get_editor_property('rate_scale'))
        begin=phases[unreal.SamuraiActionPhase.ACTIVE];end=begin+5./60.*rate
        assert 0<begin<end<phases[unreal.SamuraiActionPhase.NONE] and rate>0
        assert unreal.AnimationLibrary.remove_animation_notify_events_by_track(montage,'02 Recovery Start')==1
        notify=unreal.AnimationLibrary.add_animation_notify_event(montage,'02 Recovery Start',end,unreal.SamuraiActionPhaseNotify)
        notify.set_editor_property('phase',unreal.SamuraiActionPhase.RECOVERY)
        props(parry,{'active_duration':5./60.,'recovery_duration':(phases[unreal.SamuraiActionPhase.NONE]-end)/rate})
        save(montage);save(combat)
    report.update(status='complete',health=float(config.max_health),collapse_length=float(collapse.get_editor_property('sequence_length')),stand_length=float(stand.get_editor_property('sequence_length')),
                  precision_seconds=5./60.,tap_seconds=10./60.)
except Exception:
    report.update(status='failed',error=traceback.format_exc());raise
finally:
    (out/'boris-balance-tuning.json').write_text(json.dumps(report,ensure_ascii=False,indent=2),encoding='utf-8')
