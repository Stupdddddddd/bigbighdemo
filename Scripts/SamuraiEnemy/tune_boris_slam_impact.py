"""Explicit, backed-up Ultimate landing/defense tuning; never rewrites vendor assets."""
import datetime,hashlib,json,math,random,shutil,struct,traceback,wave
from pathlib import Path
import unreal
flags=unreal.SystemLibrary.get_command_line().lower().split()
assert '-samuraiapplyenemyassets' in flags and '-samuraiapplyborisslamimpact' in flags
ROOT='/Game/SamuraiEnemy/Boris';TAG='SamuraiSlamImpact';VERSION='landing_defense_v1'
out=Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_saved_dir()))/'CodexEnemy'
content=Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_content_dir()))
backup=out/'SlamImpactBackups'/datetime.datetime.now().strftime('%Y%m%d-%H%M%S')
report={'status':'starting','backups':[]}
def require(value,message):
    if not value:raise RuntimeError(message)
def save(asset):
    require(asset.get_path_name().startswith(ROOT+'/'),'owned asset required')
    unreal.EditorAssetLibrary.set_metadata_tag(asset,TAG,VERSION)
    require(unreal.EditorAssetLibrary.save_loaded_asset(asset,False),'save failed')
def owned(path):
    a=unreal.load_asset(path) if unreal.EditorAssetLibrary.does_asset_exist(path) else None
    if a:require(unreal.EditorAssetLibrary.get_metadata_tag(a,TAG)==VERSION,'unrecognized output '+path)
    return a
def back(asset):
    file=content/(asset.get_path_name().split('.')[0].removeprefix('/Game/')+'.uasset')
    backup.mkdir(parents=True,exist_ok=True);shutil.copy2(file,backup/file.name);report['backups'].append(str(backup/file.name))
def window_snapshot(montage):
    return [n.notify_state_class.get_path_name()
        for n in unreal.AnimationLibrary.get_animation_notify_events(montage) if n.notify_state_class]
def sound():
    path=ROOT+'/Feedback/SW_Boris_SlamGround';a=owned(path)
    if a:return a
    # Three timed layers: sharp stone contact, low body, scattered grit tail.
    rate=48000;duration=.52;rng=random.Random(7114);samples=[];low=mid=phase=0.
    for i in range(round(rate*duration)):
        t=i/rate;n=rng.uniform(-1,1);low+=.035*(n-low);mid+=.55*(n-mid)
        phase+=2*math.pi*(48+65*math.exp(-t/.018))/rate
        body=.65*math.sin(phase)*math.exp(-t/.09)
        crack=.62*(n-mid)*math.exp(-t/.012)+.60*(mid-low)*math.exp(-t/.055)
        grit=sum(amp*(mid-low)*math.exp(-(t-start)/.023) for start,amp in [(.035,.30),(.076,.22),(.12,.15),(.18,.08)] if t>=start)
        value=math.tanh(body+crack+grit)*min(1,t/.0005)*min(1,(duration-t)/.03)
        samples.append(value)
    dc=sum(samples)/len(samples);samples=[v-dc for v in samples];peak=max(map(abs,samples));samples=[v*.80/peak for v in samples];samples[0]=samples[-1]=0
    file=out/'SW_Boris_SlamGround.wav'
    with wave.open(str(file),'wb') as w:
        w.setnchannels(1);w.setsampwidth(2);w.setframerate(rate);w.writeframes(struct.pack('<'+'h'*len(samples),*[round(v*32767) for v in samples]))
    task=unreal.AssetImportTask();task.filename=str(file);task.destination_path=ROOT+'/Feedback';task.destination_name='SW_Boris_SlamGround';task.automated=True;task.save=True
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task]);a=unreal.load_asset(path)
    require(isinstance(a,unreal.SoundWave),'sound import failed');a.set_editor_property('looping',False);save(a)
    report['audio']={'duration':duration,'peak_dbfs':20*math.log10(max(map(abs,samples))),'rms_dbfs':20*math.log10(math.sqrt(sum(v*v for v in samples)/len(samples))),'source':str(file)}
    return a
try:
    move=unreal.load_asset(ROOT+'/DA_Boris_LeapSlam');montage=move.montage
    require(montage.get_name()=='AM_Boris_UltimateSlam','expected completed Ultimate migration')
    windows=window_snapshot(montage)
    rootfile=content/'SamuraiEnemy/Boris/RootMotion/AS_Boris_Ultimate_RM.uasset';rootsha=hashlib.sha256(rootfile.read_bytes()).hexdigest()
    particlepath=ROOT+'/Feedback/P_Boris_SlamImpact';particle=owned(particlepath)
    if not particle:
        particle=unreal.EditorAssetLibrary.duplicate_asset('/Game/ParagonBoris/FX/Particles/Boris/Abilities/Ultimate/FX/P_ImpactBlast',particlepath)
        require(particle is not None,'particle copy failed')
        require(unreal.SamuraiEnemyAssetLibrary.configure_slam_impact_particle(particle),'particle single-shot setup failed')
        save(particle)
    soundasset=sound()
    reactionpath=ROOT+'/Montages/AM_Boris_SlamDeflect';reaction=owned(reactionpath)
    if not reaction:
        clip=unreal.load_asset('/Game/ParagonBoris/Characters/Heroes/Boris/Animations/Stun_Start')
        factory=unreal.AnimMontageFactory();factory.source_animation=clip;factory.target_skeleton=clip.get_editor_property('skeleton')
        reaction=unreal.AssetToolsHelpers.get_asset_tools().create_asset('AM_Boris_SlamDeflect',ROOT+'/Montages',unreal.AnimMontage,factory)
        require(unreal.SamuraiEnemyAssetLibrary.configure_montage(reaction,[clip],[0.],[min(.55,float(clip.sequence_length))],[1.]),'recoil montage failed')
        reaction.set_editor_property('blend_out_trigger_time',0.)
        for prop,seconds in [('blend_in',.035),('blend_out',.10)]:
            blend=reaction.get_editor_property(prop);blend.set_editor_property('blend_time',seconds);reaction.set_editor_property(prop,blend)
        save(reaction)
    if unreal.EditorAssetLibrary.get_metadata_tag(montage,TAG)!=VERSION:
        back(montage);unreal.AnimationLibrary.add_animation_notify_track(montage,'Landing Impact',unreal.LinearColor(.9,.55,.1,1))
        require(unreal.AnimationLibrary.add_animation_notify_event(montage,'Landing Impact',1.36,unreal.SamuraiEnemyGroundImpact) is not None,'ground marker failed');save(montage)
    if unreal.EditorAssetLibrary.get_metadata_tag(move,TAG)!=VERSION:
        back(move);knock=unreal.load_asset(ROOT+'/DA_Boris_Pounce')
        values={'ground_impact_effect':particle,'ground_impact_sound':soundasset,'ground_impact_scale':.4,'ground_impact_volume':.8,
            'ground_impact_camera_strength':1.15,'ground_impact_camera_radius':850.,'knocks_player_down':True,
            'knockdown_horizontal_speed':440.,'knockdown_vertical_speed':650.,'knockdown_ground_hold_seconds':.30,'knockdown_get_up_play_rate':1.25,
            'block_recoil_distance':200.,'block_recoil_seconds':.35,'tap_parry_reaction_montage':reaction,'tap_parry_recovery_seconds':.65,
            'impact_camera_strength':1.5}
        for prop in ['knockdown_air_montage','knockdown_land_montage','knockdown_get_up_montage']:
            values[prop]=knock.get_editor_property(prop);require(values[prop] is not None,'missing '+prop)
        for prop,val in values.items():move.set_editor_property(prop,val)
        save(move)
    require(window_snapshot(montage)==windows,'hit/parry windows changed')
    require(hashlib.sha256(rootfile.read_bytes()).hexdigest()==rootsha,'root trajectory changed')
    report.update(status='complete',move=move.get_path_name(),particle=particle.get_path_name(),sound=soundasset.get_path_name(),recoil=reaction.get_path_name(),root_sha256=rootsha,windows_preserved=True)
except Exception:
    report.update(status='failed',error=traceback.format_exc());raise
finally:(out/'boris-slam-impact-tuning.json').write_text(json.dumps(report,ensure_ascii=False,indent=2),encoding='utf-8')
