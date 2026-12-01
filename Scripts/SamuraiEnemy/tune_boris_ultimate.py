"""Explicit owned-asset Ultimate_LSA migration. Vendor clips are read-only."""
import datetime
import hashlib
import json
from pathlib import Path
import shutil
import traceback
import unreal

FLAGS=unreal.SystemLibrary.get_command_line().lower().split()
assert '-samuraiapplyenemyassets' in FLAGS and '-samuraiapplyborisultimate' in FLAGS
ROOT='/Game/SamuraiEnemy/Boris'
VENDOR='/Game/ParagonBoris/Characters/Heroes/Boris'
TAG='SamuraiBorisUltimate'
VERSION='full_ultimate_lsa_z_v1'
OUT=Path(unreal.Paths.project_saved_dir())/'CodexEnemy'
BACKUP=OUT/'UltimateBackups'/datetime.datetime.now().strftime('%Y%m%d-%H%M%S')
report={'status':'starting','backups':[]}

def require(ok,msg):
    if not ok: raise RuntimeError(msg)

def save(a):
    require(a.get_path_name().startswith(ROOT+'/'),'owned package required')
    unreal.EditorAssetLibrary.set_metadata_tag(a,TAG,VERSION)
    require(unreal.EditorAssetLibrary.save_loaded_asset(a,False),'save failed')

def existing(path):
    a=unreal.load_asset(path) if unreal.EditorAssetLibrary.does_asset_exist(path) else None
    if a: require(unreal.EditorAssetLibrary.get_metadata_tag(a,TAG)==VERSION,'unrecognized existing output '+path)
    return a

def montage(name,clip):
    a=existing(ROOT+'/Montages/'+name)
    if a:return a
    factory=unreal.AnimMontageFactory()
    factory.set_editor_property('source_animation',clip)
    factory.set_editor_property('target_skeleton',clip.get_editor_property('skeleton'))
    a=unreal.AssetToolsHelpers.get_asset_tools().create_asset(name,ROOT+'/Montages',unreal.AnimMontage,factory)
    length=float(clip.sequence_length)
    require(unreal.SamuraiEnemyAssetLibrary.configure_montage(a,[clip],[0.],[length],[1.]),'configure montage failed')
    a.set_editor_property('blend_out_trigger_time',0.)
    a.set_editor_property('enable_auto_blend_out',True)
    for prop,seconds in [('blend_in',.08),('blend_out',.14)]:
        blend=a.get_editor_property(prop);blend.set_editor_property('blend_time',seconds);a.set_editor_property(prop,blend)
    return a

try:
    vendor_file=Path(unreal.Paths.project_content_dir())/'ParagonBoris/Characters/Heroes/Boris/Animations/Ultimate_LSA.uasset'
    before=hashlib.sha256(vendor_file.read_bytes()).hexdigest()
    clip=unreal.load_asset(VENDOR+'/Animations/Ultimate_LSA')
    length=float(clip.sequence_length)
    report['source_additive_type']=str(clip.get_editor_property('additive_anim_type'))
    # The vendor marks LSA as LocalSpace additive. Its data model stores full
    # local bone tracks (UE subtracts the reference only during evaluation).
    # Resolve that representation in an owned copy before the FullBody bake.
    full_path=ROOT+'/RootMotion/AS_Boris_Ultimate_FullPose'
    full=existing(full_path)
    if not full:
        full=unreal.EditorAssetLibrary.duplicate_asset(VENDOR+'/Animations/Ultimate_LSA',full_path)
        full.set_editor_property('additive_anim_type',unreal.AdditiveAnimationType.AAT_NONE)
        save(full)
    source=montage('AM_Boris_Ultimate_Source',full)
    require(unreal.SamuraiEnemyAssetLibrary.configure_montage(source,[full],[0.],[length],[1.]),'full-pose source link failed')
    save(source)
    base_path=ROOT+'/RootMotion/AS_Boris_Ultimate_Baseline'
    base=existing(base_path)
    if not base:
        base=unreal.EditorAssetLibrary.duplicate_asset(full_path,base_path)
        require(unreal.SamuraiEnemyAssetLibrary.bake_montage_root_motion(source,base,unreal.load_asset(VENDOR+'/Animations/Idle')),'root baseline bake failed')
        save(base)
    target_path=ROOT+'/RootMotion/AS_Boris_Ultimate_RM'
    target=existing(target_path)
    times=[0.,.06,.22,.55,.82,1.,1.15,1.23,1.30,1.36,float(base.sequence_length)]
    heights=[0.,0.,85.,225.,250.,230.,190.,180.,80.,0.,0.]
    if not target:
        target=unreal.EditorAssetLibrary.duplicate_asset(base_path,target_path)
        require(unreal.SamuraiEnemyAssetLibrary.apply_slam_root_height_curve(base,target,times,heights),'root height curve failed')
        save(target)
    for absolute_clip in [base,target]:
        if absolute_clip.get_editor_property('additive_anim_type')!=unreal.AdditiveAnimationType.AAT_NONE:
            absolute_clip.set_editor_property('additive_anim_type',unreal.AdditiveAnimationType.AAT_NONE);save(absolute_clip)
    destination=ROOT+'/Montages/AM_Boris_UltimateSlam'
    attack=existing(destination)
    if not attack:
        attack=montage('AM_Boris_UltimateSlam',target)
        for track in ['Hit - Palms','Hit - Claws','Precision Parry']:
            unreal.AnimationLibrary.add_animation_notify_track(attack,track,unreal.LinearColor(1.,.5,.2,1.))
        for side in ['l','r']:
            for track,bone,radius in [('Hit - Palms','hand_'+side,18.),('Hit - Claws','FX_Trail_'+side.upper()+'_02',10.)]:
                notify=unreal.AnimationLibrary.add_animation_notify_state_event(attack,track,1.27,.13,unreal.SamuraiEnemyHitWindow)
                notify.set_editor_property('hit_group','UltimateSlam')
                notify.set_editor_property('socket_name',bone)
                notify.set_editor_property('radius',radius)
        require(unreal.AnimationLibrary.add_animation_notify_state_event(attack,'Precision Parry',1.24,.16,unreal.SamuraiEnemyPrecisionParryWindow) is not None,'parry notify failed')
        save(attack)
    # This source lands with head/shoulder before its hands finish the arc.
    # A head-sized contact volume follows that evaluated bone, in the same
    # strike group as both claws; it is not a larger remote fist or ground AoE.
    if unreal.EditorAssetLibrary.get_metadata_tag(attack,TAG+'Body')!=VERSION:
        BACKUP.mkdir(parents=True,exist_ok=True)
        file=Path(unreal.Paths.project_content_dir())/'SamuraiEnemy/Boris/Montages/AM_Boris_UltimateSlam.uasset'
        shutil.copy2(file,BACKUP/file.name);report['backups'].append(str(BACKUP/file.name))
        unreal.AnimationLibrary.add_animation_notify_track(attack,'Hit - Body',unreal.LinearColor(1.,.3,.15,1.))
        notify=unreal.AnimationLibrary.add_animation_notify_state_event(attack,'Hit - Body',1.27,.13,unreal.SamuraiEnemyHitWindow)
        notify.set_editor_property('hit_group','UltimateSlam')
        notify.set_editor_property('socket_name','head')
        notify.set_editor_property('radius',35.)
        unreal.EditorAssetLibrary.set_metadata_tag(attack,TAG+'Body',VERSION);save(attack)
    if unreal.EditorAssetLibrary.get_metadata_tag(attack,TAG+'BodyBone')!='head_35_v1':
        for event in unreal.AnimationLibrary.get_animation_notify_events(attack):
            state=event.get_editor_property('notify_state_class')
            if isinstance(state,unreal.SamuraiEnemyHitWindow) and str(state.get_editor_property('socket_name'))=='spine_03':
                state.set_editor_property('socket_name','head');state.set_editor_property('radius',35.)
        unreal.EditorAssetLibrary.set_metadata_tag(attack,TAG+'BodyBone','head_35_v1');save(attack)
    move=unreal.load_asset(ROOT+'/DA_Boris_LeapSlam')
    require(unreal.SamuraiEnemyAssetLibrary.configure_montage(attack,[target],[0.],[float(target.sequence_length)],[1.]),'absolute output relink failed')
    save(attack)
    if unreal.EditorAssetLibrary.get_metadata_tag(move,TAG)!=VERSION:
        BACKUP.mkdir(parents=True,exist_ok=True)
        file=Path(unreal.Paths.project_content_dir())/'SamuraiEnemy/Boris/DA_Boris_LeapSlam.uasset'
        shutil.copy2(file,BACKUP/file.name);report['backups'].append(str(BACKUP/file.name))
        for prop,value in {'montage':attack,'display_name':'腾空翻身下砸','uses_vertical_root_motion':True,
            'root_motion_land_time':1.38,'tracking_end_time':.30,'uses_authored_root_motion':True,
            'design_notes':'完整Ultimate_LSA；项目副本root上升250cm后随翻身下砸落地，CMC扫掠碰撞。1.27–1.40秒双掌/爪同组命中，1.24–1.40独立精防窗口；中断释放垂直root控制。'}.items():
            move.set_editor_property(prop,value)
        require(unreal.SamuraiEnemyAssetLibrary.measure_move_root_motion(move),'measure move failed');save(move)
    options=unreal.AnimPoseEvaluationOptions()
    options.set_editor_property('optional_skeletal_mesh',unreal.load_asset(VENDOR+'/Meshes/Boris'))
    options.set_editor_property('evaluation_type',unreal.AnimDataEvalType.SOURCE)
    options.set_editor_property('should_retarget',False)
    options.set_editor_property('extract_root_motion',False)
    options.set_editor_property('incorporate_root_motion_into_pose',True)
    rows=[];max_pose_error=0.
    for i in range(round(length*120)+1):
        t=min(length,i/120)
        pose=unreal.AnimPoseExtensions.get_anim_pose_at_time(target,t,options)
        original=unreal.AnimPoseExtensions.get_anim_pose_at_time(clip,t,options)
        height=unreal.AnimPoseExtensions.get_bone_pose(pose,'root',unreal.AnimPoseSpaces.WORLD).translation.z
        positions={}
        for bone in ['root','head','hand_l','hand_r','foot_l','foot_r']:
            p=unreal.AnimPoseExtensions.get_bone_pose(pose,bone,unreal.AnimPoseSpaces.WORLD).translation
            positions[bone]=[p.x,p.y,p.z]
            if t>=.081 and bone!='root':
                before_pose=unreal.AnimPoseExtensions.get_bone_pose(original,bone,unreal.AnimPoseSpaces.WORLD).translation
                max_pose_error=max(max_pose_error,(p-before_pose-unreal.Vector(0,0,height)).length())
        rows.append(dict(time=t,positions=positions))
    require(before==hashlib.sha256(vendor_file.read_bytes()).hexdigest(),'vendor source changed')
    require(abs(float(attack.sequence_length)-length)<.0001,'full source duration changed')
    report.update(maximum_full_source_pose_error_cm=max_pose_error,rows=rows)
    require(max_pose_error<.1,'Resolved additive body pose differs from full evaluated Ultimate_LSA: '+str(max_pose_error))
    report.update(status='complete',source=clip.get_path_name(),source_sha256=before,source_length=length,
        montage=attack.get_path_name(),maximum_full_source_pose_error_cm=max_pose_error,root_curve={'times':times,'heights':heights},rows=rows)
except Exception:
    report.update(status='failed',error=traceback.format_exc());raise
finally:
    (OUT/'boris-ultimate-tuning.json').write_text(json.dumps(report,ensure_ascii=False,indent=2),encoding='utf-8')
