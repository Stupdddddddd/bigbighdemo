"""Backed-up, opt-in moving combo / long pounce / fist impact / defense tuning.
Requires -SamuraiApplyEnemyAssets -SamuraiApplyBorisExchange -SamuraiApplyBorisPresentation.
Version tags make reruns preserve subsequent designer edits. Vendor assets are read-only.
"""
import datetime, json, shutil, traceback
from pathlib import Path
import unreal

flags=unreal.SystemLibrary.get_command_line().lower().split()
assert all(f in flags for f in ['-samuraiapplyenemyassets','-samuraiapplyborisexchange','-samuraiapplyborispresentation'])
ROOT='/Game/SamuraiEnemy/Boris'; VENDOR='/Game/ParagonBoris/Characters/Heroes/Boris/Animations/'
TAG='SamuraiExchange'; VERSION='moving10_fist_650_v1'
COMBO_VERSION=VERSION+'_contacts2'
out=Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_saved_dir()))/'CodexEnemy'
content=Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_content_dir()))
backup=out/'ExchangeBackups'/datetime.datetime.now().strftime('%Y%m%d-%H%M%S')
report={'status':'starting','backups':[],'changes':[]}

def require(ok,why):
    if not ok: raise RuntimeError(why)

def back(a):
    f=content/(a.get_path_name().split('.')[0].removeprefix('/Game/')+'.uasset')
    dest=backup/f.relative_to(content); dest.parent.mkdir(parents=True,exist_ok=True)
    shutil.copy2(f,dest); report['backups'].append(str(dest))

def done(a): return unreal.EditorAssetLibrary.get_metadata_tag(a,TAG)==VERSION

def save(a,version=VERSION):
    require(a.get_path_name().startswith(('/Game/SamuraiEnemy/','/Game/SamuraiCombat/')),'owned assets only')
    unreal.EditorAssetLibrary.set_metadata_tag(a,TAG,version)
    require(unreal.EditorAssetLibrary.save_loaded_asset(a,False),'save failed '+a.get_path_name())
    report['changes'].append(a.get_path_name())

def props(a,values):
    for k,v in values.items():a.set_editor_property(k,v)

def create_montage(name,clip):
    path=ROOT+'/Montages/'+name
    if unreal.EditorAssetLibrary.does_asset_exist(path):return unreal.load_asset(path)
    factory=unreal.AnimMontageFactory(); factory.source_animation=clip; factory.target_skeleton=clip.get_editor_property('skeleton')
    a=unreal.AssetToolsHelpers.get_asset_tools().create_asset(name,ROOT+'/Montages',unreal.AnimMontage,factory)
    require(a is not None,'create '+name)
    for prop,t in [('blend_in',.10),('blend_out',.15)]:
        b=a.get_editor_property(prop);b.set_editor_property('blend_time',t);a.set_editor_property(prop,b)
    a.set_editor_property('blend_out_trigger_time',0.)
    return a

def add_windows(a,start,end,parry_start,parry_end,group,side):
    for track,bone,radius in [('Hit - Palm','hand_'+side,18.),('Hit - Claw','FX_Trail_'+side.upper()+'_02',10.)]:
        n=unreal.AnimationLibrary.add_animation_notify_state_event(a,track,start,end-start,unreal.SamuraiEnemyHitWindow)
        props(n,{'hit_group':group,'socket_name':bone,'radius':radius})
    unreal.AnimationLibrary.add_animation_notify_state_event(a,'Precision Parry',parry_start,parry_end-parry_start,unreal.SamuraiEnemyPrecisionParryWindow)

def tracks(a):
    for name in ['Hit - Palm','Hit - Claw','Precision Parry']:
        unreal.AnimationLibrary.add_animation_notify_track(a,name,unreal.LinearColor(1.,.5,.2,1.))

try:
    config=unreal.load_asset(ROOT+'/DA_BorisEnemy'); pounce=unreal.load_asset(ROOT+'/DA_Boris_Pounce')
    combo_path=ROOT+'/DA_Boris_MarchingFlurry'
    combo=unreal.load_asset(combo_path) if unreal.EditorAssetLibrary.does_asset_exist(combo_path) else None
    if not combo:
        factory=unreal.DataAssetFactory();factory.set_editor_property('data_asset_class',unreal.SamuraiEnemyMove)
        combo=unreal.AssetToolsHelpers.get_asset_tools().create_asset('DA_Boris_MarchingFlurry',ROOT,unreal.SamuraiEnemyMove,factory)
    if unreal.EditorAssetLibrary.get_metadata_tag(combo,TAG)!=COMBO_VERSION:
        if done(combo):back(combo);back(combo.montage)
        # Keep the previous pounce band even though the new long pounce moves farther.
        seq_path=ROOT+'/RootMotion/AS_Boris_MarchingFlurry'
        seq=unreal.load_asset(seq_path) if unreal.EditorAssetLibrary.does_asset_exist(seq_path) else unreal.EditorAssetLibrary.duplicate_asset(VENDOR+'Primary_B',seq_path)
        montage=create_montage('AM_Boris_MarchingFlurry',seq)
        require(unreal.SamuraiEnemyAssetLibrary.build_moving_combo(montage,seq,unreal.load_asset(VENDOR+'Primary_B'),unreal.load_asset(VENDOR+'Primary_A')),'combo bake')
        unreal.AnimationLibrary.remove_all_animation_notify_tracks(montage);tracks(montage)
        for i in range(10):
            t=i*.6
            if i%2==0:add_windows(montage,t+.12,t+.28,t+.105,t+.275,'Flurry'+str(i+1),'l')
            else:add_windows(montage,t+.27,t+.43,t+.255,t+.425,'Flurry'+str(i+1),'r')
        save(seq);save(montage)
        props(combo,{'display_name':'追步左右十连爪','montage':montage,'moving_upper_body_attack':True,
            'moving_attack_speed':380.,'moving_attack_stand_off':110.,'tracking_end_time':6.0,
            'min_range':480.,'max_range':650.,'preferred_range':565.,'role':unreal.SamuraiEnemyMoveRole.GAP_CLOSER,
            'weight':1.4,'cooldown':10.,'signature_move':True,'max_ready_move_skips':2,'damage':9.,
            'post_attack_recovery_seconds':.65,'prefer_orbit_after_finish':True,'impact_hit_pause_seconds':.045,
            'impact_hit_pause_multiplier':.22,'design_notes':'左/右各5击，每段0.6秒，左右实际出拳形成长短节奏；80ms接招混合。UpperBody槽从spine_01分层，下半身按实际导航速度跑动。起招480–650cm；接近110cm停步、128cm外重新追击，接近时平滑减速。十组独立命中/弹反窗口；收招额外.65秒移动游弋。'})
        save(combo,COMBO_VERSION)
    if combo not in list(config.moves):
        back(config);config.set_editor_property('moves',list(config.moves)+[combo]);save(config)

    if not done(pounce):
        back(pounce);back(pounce.montage)
        baseline=unreal.load_asset(ROOT+'/RootMotion/AS_Boris_Pounce_Baseline')
        path=ROOT+'/RootMotion/AS_Boris_Pounce_Long_RM'
        seq=unreal.load_asset(path) if unreal.EditorAssetLibrary.does_asset_exist(path) else unreal.EditorAssetLibrary.duplicate_asset(baseline.get_path_name(),path)
        duration=float(pounce.montage.sequence_length); length=float(baseline.sequence_length);ratio=length/duration
        require(unreal.SamuraiEnemyAssetLibrary.apply_attack_root_translation_curve(baseline,seq,[0.,.40*ratio,.99*ratio,1.10*ratio,length],[0.,0.,580.,650.,650.]),'long pounce curve')
        require(unreal.SamuraiEnemyAssetLibrary.configure_montage(pounce.montage,[seq],[0.],[length],[ratio]),'long pounce link')
        props(pounce,{'min_range':650.,'max_range':850.,'preferred_range':750.,
            'design_notes':'完整RMB飞扑；基础前移650cm（原450cm），起招650–850cm，按起招距离一次性缩放，落点提交后不追踪。未防御命中击飞倒地，格挡退步2m。'})
        require(unreal.SamuraiEnemyAssetLibrary.measure_move_root_motion(pounce),'measure long pounce')
        save(seq);save(pounce.montage);save(pounce)

    slam=unreal.load_asset(ROOT+'/DA_Boris_LeapSlam')
    if not done(slam):
        back(slam);back(slam.montage)
        a=slam.montage;unreal.AnimationLibrary.remove_all_animation_notify_tracks(a);tracks(a)
        unreal.AnimationLibrary.add_animation_notify_track(a,'Landing Impact',unreal.LinearColor(1.,.6,.1,1.))
        # Retain editable contact phase, but runtime ground shock replaces all bone damage sweeps.
        add_windows(a,1.23,1.43,1.20,1.42,'UltimateSlam','r')
        unreal.AnimationLibrary.add_animation_notify_event(a,'Landing Impact',1.23,unreal.SamuraiEnemyGroundImpact)
        props(slam,{'ground_impact_socket':'hand_r','ground_impact_fist_radius':12.,'ground_impact_damage_radius':280.,
            'ground_impact_camera_strength':1.5,'ground_impact_camera_radius':1000.,'ground_impact_scale':.55,'ground_impact_volume':1.,
            'knockdown_horizontal_speed':800.,'knockdown_vertical_speed':760.,'block_recoil_distance':250.,'block_recoil_seconds':.35,
            'design_notes':'Ultimate_LSA完整动作。1.23秒后以右拳实际下降触地为唯一事件（拳面半径12cm）；同一地面中心发出280cm冲击、特效、音效、强震屏；伤害/格挡/弹反共用一次接触。未防御以落点为圆心800水平+760向上击飞倒地，格挡250cm退步。'})
        save(a);save(slam)

    combat=unreal.load_asset('/Game/SamuraiCombat/DA_SamuraiCombatConfig')
    if unreal.EditorAssetLibrary.get_metadata_tag(slam,TAG+'Air')!='radial_air_v1':
        back(slam);slam.set_editor_property('knockdown_air_braking_scale',.22)
        unreal.EditorAssetLibrary.set_metadata_tag(slam,TAG+'Air','radial_air_v1');save(slam)
    if not done(combat):
        back(combat);props(combat,{'guard_minimum_action_seconds':.12,'defense_recovery_cancel_seconds':.045});save(combat)
    report.update(status='complete',combo=combo.get_path_name(),pounce_range=[float(pounce.min_range),float(pounce.max_range)],pounce_root=float(pounce.root_motion_end_forward),slam_radius=float(slam.ground_impact_damage_radius))
except Exception:
    report.update(status='failed',error=traceback.format_exc());raise
finally:
    (out/'boris-exchange-tuning.json').write_text(json.dumps(report,ensure_ascii=False,indent=2),encoding='utf-8')
