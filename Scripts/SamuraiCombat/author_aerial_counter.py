"""Audit the exact JumpAttack03_Root_1 aerial-counter source, then author owned assets.

Default mode only reads Unreal assets. -SamuraiApplyAerialCounterAssets authors
the confirmed counter action contract; ordinary AM_Skill is never modified.
"""
import json
import math
import os
import traceback
import unreal

APPLY='-samuraiapplyaerialcounterassets' in unreal.SystemLibrary.get_command_line().lower().split()
OUT=os.path.join(unreal.Paths.project_saved_dir(),'CodexCombat','aerial-counter-assets.json' if APPLY else 'aerial-counter-audit.json')
SOURCE='/Game/GhostSamurai_Bundle/GhostSamurai/Katana/Apose/Attack/Root/GhostSamurai_APose_JumpAttack03_Root_1'
COMPARISON='/Game/GhostSamurai_Bundle/GhostSamurai/Katana/Apose/Attack/Root/GhostSamurai_APose_JumpAttack03_Root'
COPY='/Game/SamuraiCombat/Animations/A_Counter_Root'
MONTAGE='/Game/SamuraiCombat/Montages/AM_Counter'
REPORT={'status':'started','apply_requested':APPLY,'exact_source':SOURCE,'ordinary_skill_unchanged':True}
PHASE_TIMES=(.390,1.360)
HIT_WINDOWS=(('Launch',.400,.540,.65),('Slam',1.190,1.335,1.0))

def require(ok,message):
    if not ok: raise RuntimeError(message)
def xyz(v): return [float(v.x),float(v.y),float(v.z)]
def rotation(q): return [float(q.x),float(q.y),float(q.z),float(q.w)]
def describe(path,full_pose):
    clip=unreal.load_asset(path)
    require(isinstance(clip,unreal.AnimSequence),'Missing exact animation '+path)
    length=float(clip.get_editor_property('sequence_length'))
    count=unreal.AnimationLibrary.get_num_frames(clip)
    options=unreal.AnimPoseEvaluationOptions()
    options.set_editor_property('evaluation_type',unreal.AnimDataEvalType.RAW)
    options.set_editor_property('extract_root_motion',False)
    options.set_editor_property('incorporate_root_motion_into_pose',True)
    options.set_editor_property('should_retarget',False)
    rows=[]
    for frame in range(count+1):
        t=length*frame/count
        root=unreal.AnimationLibrary.get_bone_pose_for_time(clip,'root',t,False)
        row={'frame':frame,'time':t,'root_cm':xyz(root.translation),'root_rotation_xyzw':rotation(root.rotation)}
        if full_pose:
            pose=unreal.AnimPoseExtensions.get_anim_pose_at_time(clip,t,options)
            for bone in ['pelvis','hand_r','hand_l','katana_r','foot_l','foot_r']:
                transform=unreal.AnimPoseExtensions.get_bone_pose(pose,bone,unreal.AnimPoseSpaces.WORLD)
                row[bone+'_component_cm']=xyz(transform.translation)
                if bone=='katana_r':
                    row['blade_tip_component_cm']=xyz(unreal.MathLibrary.transform_location(transform,unreal.Vector(0,96,0)))
                    row['blade_base_component_cm']=xyz(unreal.MathLibrary.transform_location(transform,unreal.Vector(0,5,0)))
        rows.append(row)
    return {'path':path,'duration':length,'frame_count':count,'sample_rate_hz':count/length,
            'rate_scale':float(clip.get_editor_property('rate_scale')),
            'root_enabled':bool(clip.get_editor_property('enable_root_motion')),
            'skeleton':clip.get_editor_property('skeleton').get_path_name(),
            'root_z_min':min(r['root_cm'][2] for r in rows),'root_z_max':max(r['root_cm'][2] for r in rows),
            'root_end_delta_cm':[b-a for a,b in zip(rows[0]['root_cm'],rows[-1]['root_cm'])],
            'samples':rows}

def timeline_snapshot(montage):
    result=[]
    for event in unreal.AnimationLibrary.get_animation_notify_events(montage):
        notify=event.get_editor_property('notify')
        state=event.get_editor_property('notify_state_class')
        row={'source_time':float(unreal.AnimationLibrary.get_anim_notify_event_trigger_time(event)),
             'duration':float(unreal.AnimationLibrary.get_anim_notify_event_duration(event))}
        if notify and notify.get_class().get_name()=='SamuraiActionPhaseNotify':
            row['phase']=str(notify.get_editor_property('phase'))
        if state and state.get_class().get_name()=='SamuraiHitWindowNotifyState':
            row['hit_group']=str(state.get_editor_property('hit_group'))
            row['damage_multiplier']=float(state.get_editor_property('damage_multiplier'))
        result.append(row)
    return result

def ordinary_skill_snapshot(config):
    matching=[a for a in config.get_editor_property('actions') if a.get_editor_property('id')==unreal.SamuraiActionId.SKILL]
    require(len(matching)==1,'Exactly one existing ordinary F skill is required')
    skill=matching[0]
    clip=skill.get_editor_property('animation')
    montage=skill.get_editor_property('montage')
    return {'animation':clip.get_path_name() if clip else None,'montage':montage.get_path_name() if montage else None,
            'damage':float(skill.get_editor_property('damage')),'play_rate':float(skill.get_editor_property('animation_play_rate')),
            'timeline':timeline_snapshot(montage) if montage else None}

def author_counter():
    require(hasattr(unreal.SamuraiActionId,'COUNTER'),'Compile the new Counter action before applying assets')
    config=unreal.load_asset('/Game/SamuraiCombat/DA_SamuraiCombatConfig')
    source=unreal.load_asset(SOURCE)
    require(config is not None,'Existing combat config is required')
    ordinary_before=ordinary_skill_snapshot(config)
    length=float(source.get_editor_property('sequence_length'))
    actions=list(config.get_editor_property('actions'))
    counters=[a for a in actions if a.get_editor_property('id')==unreal.SamuraiActionId.COUNTER]
    blocks=[a for a in actions if a.get_editor_property('id')==unreal.SamuraiActionId.BLOCK]
    require(len(counters)<=1 and len(blocks)==1,'Invalid Counter or Block action definitions')
    phase_class=unreal.load_class(None,'/Script/bigbighdemo.SamuraiActionPhaseNotify')
    hit_class=unreal.load_class(None,'/Script/bigbighdemo.SamuraiHitWindowNotifyState')
    require(phase_class is not None and hit_class is not None,'Native gameplay notify classes must be compiled')
    root=unreal.load_asset(COPY) if unreal.EditorAssetLibrary.does_asset_exist(COPY) else None
    montage=unreal.load_asset(MONTAGE) if unreal.EditorAssetLibrary.does_asset_exist(MONTAGE) else None
    if root:
        require(isinstance(root,unreal.AnimSequence) and root.get_editor_property('skeleton')==source.get_editor_property('skeleton')
                and abs(float(root.get_editor_property('sequence_length'))-length)<.001,'Existing Counter Root copy is incompatible')
    before=None
    if montage:
        require(isinstance(montage,unreal.AnimMontage),'Existing Counter object is not a montage')
        tracks=list(montage.get_editor_property('slot_anim_tracks'))
        require(len(tracks)==1 and str(tracks[0].get_editor_property('slot_name'))=='FullBody','Existing Counter montage slot changed')
        segments=list(tracks[0].get_editor_property('anim_track').get_editor_property('anim_segments'))
        require(len(segments)==1 and root is not None and segments[0].get_editor_property('anim_reference')==root,
                'Existing Counter montage source changed; review manually instead of overwriting')
        before=timeline_snapshot(montage)
        require(len([e for e in before if 'phase' in e])==3 and {e.get('hit_group') for e in before if 'hit_group' in e}=={'Launch','Slam'},
                'Existing Counter phase/hit-window structure changed; review manually')
    unreal.EditorAssetLibrary.make_directory('/Game/SamuraiCombat/Animations')
    unreal.EditorAssetLibrary.make_directory('/Game/SamuraiCombat/Montages')
    if root is None: root=unreal.EditorAssetLibrary.duplicate_asset(SOURCE,COPY)
    require(root is not None,'Could not create owned Counter Root copy')
    root.modify()
    root.set_editor_property('enable_root_motion',True)
    root.set_editor_property('root_motion_root_lock',unreal.RootMotionRootLock.ANIM_FIRST_FRAME)
    root.set_editor_property('force_root_lock',False)
    require(unreal.EditorAssetLibrary.save_loaded_asset(root,False),'Counter Root save failed')
    created=montage is None
    if created:
        factory=unreal.AnimMontageFactory()
        factory.set_editor_property('source_animation',root)
        factory.set_editor_property('target_skeleton',root.get_editor_property('skeleton'))
        montage=unreal.AssetToolsHelpers.get_asset_tools().create_asset('AM_Counter','/Game/SamuraiCombat/Montages',unreal.AnimMontage,factory)
        require(montage is not None,'Counter montage creation failed')
        tracks=list(montage.get_editor_property('slot_anim_tracks'))
        tracks[0].set_editor_property('slot_name','FullBody')
        montage.set_editor_property('slot_anim_tracks',tracks)
        montage.set_editor_property('enable_auto_blend_out',False)
        for prop,value in [('blend_in',.065),('blend_out',.16)]:
            blend=montage.get_editor_property(prop); blend.set_editor_property('blend_time',value); montage.set_editor_property(prop,blend)
        for track,t,phase,color in [
            ('01 Active Start',PHASE_TIMES[0],unreal.SamuraiActionPhase.ACTIVE,unreal.LinearColor(1,.4,.1,1)),
            ('02 Recovery Start',PHASE_TIMES[1],unreal.SamuraiActionPhase.RECOVERY,unreal.LinearColor(.3,.7,1,1)),
            ('03 Action End',length-.0001,unreal.SamuraiActionPhase.NONE,unreal.LinearColor(.4,.9,.4,1))]:
            unreal.AnimationLibrary.add_animation_notify_track(montage,track,color)
            notify=unreal.AnimationLibrary.add_animation_notify_event(montage,track,t,phase_class)
            require(notify is not None,'Could not create phase marker '+track)
            notify.set_editor_property('phase',phase)
        track='04 Damage Windows'
        unreal.AnimationLibrary.add_animation_notify_track(montage,track,unreal.LinearColor(1,.65,.15,1))
        for group,start,end,multiplier in HIT_WINDOWS:
            state=unreal.AnimationLibrary.add_animation_notify_state_event(montage,track,start,end-start,hit_class)
            require(state is not None,'Could not create Counter hit window '+group)
            state.set_editor_property('hit_group',group)
            state.set_editor_property('damage_multiplier',multiplier)
        require(unreal.EditorAssetLibrary.save_loaded_asset(montage,False),'Counter montage save failed')
    else:
        require(timeline_snapshot(montage)==before,'Existing Counter authored timeline unexpectedly changed')
    config.modify()
    if counters:
        counter=counters[0]
        counter.modify()
    else:
        counter=unreal.new_object(unreal.SamuraiActionConfig,outer=config)
        counter.set_editor_property('id',unreal.SamuraiActionId.COUNTER)
        counter.set_editor_property('layer',unreal.SamuraiActionLayer.SKILL)
        counter.set_editor_property('animation_play_rate',1.0)
        counter.set_editor_property('damage',40.0)
        counter.set_editor_property('blend_in',.065)
        counter.set_editor_property('blend_out',.16)
        counter.set_editor_property('windup_duration',PHASE_TIMES[0])
        counter.set_editor_property('active_duration',PHASE_TIMES[1]-PHASE_TIMES[0])
        counter.set_editor_property('recovery_duration',length-PHASE_TIMES[1])
        actions.append(counter)
    counter.set_editor_property('animation',root)
    counter.set_editor_property('montage',montage)
    counter.set_editor_property('scan_weapon',True)
    counter.set_editor_property('use_montage_hit_windows',True)
    counter.set_editor_property('require_animation_root_motion',True)
    counter.set_editor_property('allow_movement',False)
    counter.set_editor_property('allow_recovery_move_cancel',True)
    # Counter-specific launch/hold/slam UPROPERTY values retain their native
    # defaults (or any existing designer edits). No duplicated constants here.
    blocks[0].modify()
    blocks[0].set_editor_property('allow_recovery_move_cancel',True)
    config.set_editor_property('actions',actions)
    ordinary_after=ordinary_skill_snapshot(config)
    require(ordinary_before==ordinary_after,'Ordinary F skill changed unexpectedly')
    require(unreal.EditorAssetLibrary.save_loaded_asset(config,False),'Combat config save failed')
    REPORT['authored_counter']={'animation':root.get_path_name(),'montage':montage.get_path_name(),
        'montage_created':created,'existing_timeline_preserved':not created,'timeline':timeline_snapshot(montage),
        'damage':float(counter.get_editor_property('damage')),'play_rate':float(counter.get_editor_property('animation_play_rate')),
        'counter_recovery_move_cancel':bool(counter.get_editor_property('allow_recovery_move_cancel')),
        'block_recovery_move_cancel':bool(blocks[0].get_editor_property('allow_recovery_move_cancel'))}
    REPORT['ordinary_skill_before']=ordinary_before
    REPORT['ordinary_skill_after']=ordinary_after

try:
    REPORT['source']=describe(SOURCE,True)
    REPORT['comparison_without_suffix']=describe(COMPARISON,False)
    samples=REPORT['source']['samples']
    airborne=[r for r in samples if r['root_cm'][2]>.01]
    apex=max(samples,key=lambda r:r['root_cm'][2])
    REPORT['landmarks']={
        'first_nonzero_root_height_source_seconds':airborne[0]['time'],
        'last_nonzero_root_height_source_seconds':airborne[-1]['time'],
        'apex_source_seconds':apex['time'],'apex_root_height_cm':apex['root_cm'][2],
        'landing_source_seconds':next(r['time'] for r in samples if r['time']>apex['time'] and r['root_cm'][2]<=.01),
        'initial_authoring_recommendation':{
            'active_source_seconds':[.390,1.360],
            'recovery_source_seconds':[1.360,REPORT['source']['duration']-.0001],
            'launch_hit_window_source_seconds':[.400,.540],
            'slam_hit_window_source_seconds':[1.190,1.335],
            'reason':'At .400-.450 s the component-space blade tip rises from 19.8 to 296.6 cm. At 1.200-1.283 s it drops from 301.2 to .4 cm. Root height returns to zero at 1.300 s. Windows bracket these observed sweeps and remain strictly inside Active.',
            'movement_requirement':'Preserve authored root Z during .40833-1.300 s; the unsuffixed Root asset has zero root Z and is not an equivalent source.'}}
    if APPLY:
        author_counter()
    REPORT['status']='complete' if APPLY else 'audit_complete'
    unreal.log('SAMURAI_AERIAL_COUNTER_'+('APPLY_OK' if APPLY else 'AUDIT_OK'))
except Exception:
    REPORT['status']='failed'; REPORT['error']=traceback.format_exc()
    raise
finally:
    os.makedirs(os.path.dirname(OUT),exist_ok=True)
    with open(OUT,'w',encoding='utf-8') as f: json.dump(REPORT,f,ensure_ascii=False,indent=2)
