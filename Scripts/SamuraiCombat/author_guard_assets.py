"""Audit guard animation sources; -SamuraiApplyGuardAssets authors owned assets.

The default invocation is read-only for Unreal assets. Existing phase edits are
preserved. Native animation initialization registers GuardReactionGroup without
saving changes to the vendor skeleton.
"""
import json
import math
import os
import traceback
import unreal

APPLY = '-samuraiapplyguardassets' in unreal.SystemLibrary.get_command_line().lower().split()
OUTPUT = os.path.join(unreal.Paths.project_saved_dir(), 'CodexCombat',
                      'guard-assets.json' if APPLY else 'guard-animation-audit.json')
REPORT = {'status':'started', 'apply_requested':APPLY, 'sources':[]}
VENDOR = '/Game/GhostSamurai_Bundle/GhostSamurai/Katana/Defense/'
ROOT_SOURCE = VENDOR+'Root/GhostSamurai_DefenseL_Parry01_Root'
ROOT_COPY = '/Game/SamuraiCombat/Animations/A_Parry_Root'
MONTAGES = '/Game/SamuraiCombat/Montages'
CONFIG = '/Game/SamuraiCombat/DA_SamuraiCombatConfig'

def require(ok, message):
    if not ok: raise RuntimeError(message)

def describe_clip(path):
    clip = unreal.load_asset(path)
    require(isinstance(clip, unreal.AnimSequence), 'Missing source clip '+path)
    length = float(clip.get_editor_property('sequence_length'))
    samples=[]
    for index in range(31):
        t=length*index/30
        root=unreal.AnimationLibrary.get_bone_pose_for_time(clip,'root',t,False)
        sword=unreal.AnimationLibrary.get_bone_pose_for_time(clip,'hand_r',t,False)
        p=root.translation
        q=sword.rotation
        samples.append({'time':t, 'root_cm':[p.x,p.y,p.z], 'hand_r_local_rotation':[q.x,q.y,q.z,q.w]})
    first,last=samples[0]['root_cm'],samples[-1]['root_cm']
    delta=[b-a for a,b in zip(first,last)]
    row={'path':path,'length':length,'skeleton':clip.get_editor_property('skeleton').get_path_name(),
         'root_enabled':clip.get_editor_property('enable_root_motion'),
         'net_root_cm':delta,'net_planar_cm':math.hypot(delta[0],delta[1]),
         'average_root_speed_cm_s':math.hypot(delta[0],delta[1])/length,'samples':samples}
    REPORT['sources'].append(row)
    return clip

def phase_snapshot(montage):
    result=[]
    for event in unreal.AnimationLibrary.get_animation_notify_events(montage):
        notify=event.get_editor_property('notify')
        if notify and notify.get_class().get_name()=='SamuraiActionPhaseNotify':
            result.append({'phase':str(notify.get_editor_property('phase')),
                           'source_time':float(unreal.AnimationLibrary.get_anim_notify_event_trigger_time(event))})
    return result

def make_montage(name, clip, slot, blend_in, blend_out, timeline=None):
    path=MONTAGES+'/'+name
    montage=unreal.load_asset(path) if unreal.EditorAssetLibrary.does_asset_exist(path) else None
    created=montage is None
    if created:
        factory=unreal.AnimMontageFactory()
        factory.set_editor_property('source_animation',clip)
        factory.set_editor_property('target_skeleton',clip.get_editor_property('skeleton'))
        montage=unreal.AssetToolsHelpers.get_asset_tools().create_asset(name,MONTAGES,unreal.AnimMontage,factory)
        require(montage is not None,'Could not create '+path)
        tracks=list(montage.get_editor_property('slot_anim_tracks'))
        tracks[0].set_editor_property('slot_name',slot)
        montage.set_editor_property('slot_anim_tracks',tracks)
        for prop,value in [('blend_in',blend_in),('blend_out',blend_out)]:
            blend=montage.get_editor_property(prop)
            blend.set_editor_property('blend_time',value)
            montage.set_editor_property(prop,blend)
        montage.set_editor_property('enable_auto_blend_out',timeline is None)
        if timeline:
            notify_class=unreal.load_class(None,'/Script/bigbighdemo.SamuraiActionPhaseNotify')
            require(notify_class is not None,'Compile SamuraiActionPhaseNotify first')
            for track,t,phase,color in [
                ('01 Precision Window Start',timeline[0],unreal.SamuraiActionPhase.ACTIVE,unreal.LinearColor(1,.7,.15,1)),
                ('02 Recovery Start',timeline[1],unreal.SamuraiActionPhase.RECOVERY,unreal.LinearColor(.3,.7,1,1)),
                ('03 Action End',timeline[2],unreal.SamuraiActionPhase.NONE,unreal.LinearColor(.4,.9,.5,1))]:
                unreal.AnimationLibrary.add_animation_notify_track(montage,track,color)
                notify=unreal.AnimationLibrary.add_animation_notify_event(montage,track,t,notify_class)
                require(notify is not None,'Could not add marker '+track)
                notify.set_editor_property('phase',phase)
        require(unreal.EditorAssetLibrary.save_loaded_asset(montage,False),'Save failed '+path)
    else:
        require(isinstance(montage,unreal.AnimMontage),'Existing object is not montage '+path)
        tracks=list(montage.get_editor_property('slot_anim_tracks'))
        require(len(tracks)==1 and str(tracks[0].get_editor_property('slot_name'))==slot,
                'Existing montage slot was changed: '+path)
        require(montage.get_editor_property('skeleton')==clip.get_editor_property('skeleton'),
                'Existing montage skeleton mismatch '+path)
    REPORT.setdefault('montages',[]).append({'path':path,'created':created,'slot':slot,
                                             'phase_markers':phase_snapshot(montage),'existing_edits_preserved':not created})
    return montage

try:
    parry_source=describe_clip(ROOT_SOURCE)
    REPORT['bone_paths']={name:[str(b) for b in unreal.AnimationLibrary.find_bone_path_to_root(parry_source,name)]
                          for name in ['katana_r','hand_r','spine_01','spine_02','spine_03']}
    idle=describe_clip(VENDOR+'Inplace/GhostSamurai_DefenseL_Loop_Inplace')
    hits=[describe_clip(VENDOR+'Inplace/GhostSamurai_DefenseL_Hit%02d_Inplace'%i) for i in [1,2]]
    for direction in ['F','FR','R','BR','B','BL','L','FL']:
        describe_clip(VENDOR+'Inplace/GhostSamurai_DefenseL_Walk_'+direction+'_Inplace')
        describe_clip(VENDOR+'Root/GhostSamurai_DefenseL_Walk_'+direction+'_Root')
    length=float(parry_source.get_editor_property('sequence_length'))
    # Initial authored precision window. Existing montage markers survive reruns.
    timeline=[.10,.30,length-.0001]
    require(0<timeline[0]<timeline[1]<timeline[2],'Parry source too short for its initial timeline')
    REPORT['initial_parry_source_seconds']=timeline
    if APPLY:
        require(hasattr(unreal.SamuraiActionId,'PARRY'),'Compile the new Parry action before applying assets')
        config=unreal.load_asset(CONFIG)
        require(config is not None,'Existing combat config is required')
        unreal.EditorAssetLibrary.make_directory('/Game/SamuraiCombat/Animations')
        unreal.EditorAssetLibrary.make_directory(MONTAGES)
        root=unreal.load_asset(ROOT_COPY) if unreal.EditorAssetLibrary.does_asset_exist(ROOT_COPY) else None
        if root is None: root=unreal.EditorAssetLibrary.duplicate_asset(ROOT_SOURCE,ROOT_COPY)
        require(root is not None,'Could not create project parry clip')
        require(root.get_editor_property('skeleton')==parry_source.get_editor_property('skeleton') and
                abs(float(root.get_editor_property('sequence_length'))-length)<.001,'Existing parry copy is incompatible')
        root.modify()
        root.set_editor_property('enable_root_motion',True)
        root.set_editor_property('root_motion_root_lock',unreal.RootMotionRootLock.ANIM_FIRST_FRAME)
        root.set_editor_property('force_root_lock',False)
        require(unreal.EditorAssetLibrary.save_loaded_asset(root,False),'Root clip save failed')
        parry_montage=make_montage('AM_Parry',root,'FullBody',.045,.10,timeline)
        hit_montages=[make_montage('AM_GuardHit%02d'%i,clip,'GuardReaction',.035,.10) for i,clip in enumerate(hits,1)]
        actions=list(config.get_editor_property('actions'))
        parries=[a for a in actions if a.get_editor_property('id')==unreal.SamuraiActionId.PARRY]
        require(len(parries)<=1,'Duplicate Parry action definitions')
        if parries:
            parry=parries[0]
        else:
            parry=unreal.new_object(unreal.SamuraiActionConfig,outer=config)
            parry.set_editor_property('id',unreal.SamuraiActionId.PARRY)
            parry.set_editor_property('layer',unreal.SamuraiActionLayer.DEFENSE)
            parry.set_editor_property('animation_play_rate',1.0)
            parry.set_editor_property('windup_duration',timeline[0])
            parry.set_editor_property('active_duration',timeline[1]-timeline[0])
            parry.set_editor_property('recovery_duration',length-timeline[1])
            parry.set_editor_property('blend_in',.045)
            parry.set_editor_property('blend_out',.10)
            actions.append(parry)
        config.modify(); parry.modify()
        parry.set_editor_property('animation',root)
        parry.set_editor_property('montage',parry_montage)
        parry.set_editor_property('damage',0.0)
        parry.set_editor_property('scan_weapon',False)
        parry.set_editor_property('use_montage_hit_windows',False)
        parry.set_editor_property('require_animation_root_motion',True)
        parry.set_editor_property('allow_movement',False)
        parry.set_editor_property('allow_recovery_move_cancel',False)
        blocks=[a for a in actions if a.get_editor_property('id')==unreal.SamuraiActionId.BLOCK]
        require(len(blocks)==1,'Exactly one held Block definition is required')
        block=blocks[0]; block.modify()
        block.set_editor_property('animation',idle)
        block.set_editor_property('montage',None)
        block.set_editor_property('allow_movement',True)
        block.set_editor_property('scan_weapon',False)
        block.set_editor_property('damage',0.0)
        block.set_editor_property('require_animation_root_motion',False)
        config.set_editor_property('actions',actions)
        if not any(config.get_editor_property('guard_hit_montages')):
            config.set_editor_property('guard_hit_montages',hit_montages)
        require(unreal.EditorAssetLibrary.save_loaded_asset(config,False),'Combat config save failed')
        REPORT['guard_reaction_group']='GuardReactionGroup; registered by native AnimInstance initialization'
        REPORT['status']='complete'
    else:
        REPORT['status']='audit_complete'
    unreal.log('SAMURAI_GUARD_ASSETS_'+REPORT['status'].upper())
except Exception:
    REPORT['status']='failed'; REPORT['error']=traceback.format_exc()
    raise
finally:
    os.makedirs(os.path.dirname(OUTPUT),exist_ok=True)
    with open(OUTPUT,'w',encoding='utf-8') as f: json.dump(REPORT,f,ensure_ascii=False,indent=2)
