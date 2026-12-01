"""Real PIE poses, navigation, mapped inputs and GAS contacts; no synthetic parry calls."""
import json, math, time, traceback
from pathlib import Path
import unreal
flags=unreal.SystemLibrary.get_command_line().lower().split()
assert '-samuraicombodeflectionvalidate' in flags
CASE=next((s.split('=',1)[1] for s in flags if s.startswith('-combocase=')),'tap')
FPS=int(next((s.split('=',1)[1] for s in flags if s.startswith('-combofps=')),'60'))
out=Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_saved_dir()))/'CodexEnemy'
images=out/('ComboDeflection-'+CASE+'-'+str(FPS));images.mkdir(exist_ok=True)
report={'case':CASE,'fps':FPS,'rows':[],'checks':[],'taps':[],'captures':[],'inputs':[]}
level=unreal.get_editor_subsystem(unreal.LevelEditorSubsystem);editor=unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem)
world=pc=player=enemy=attack=move=ai=None
stage='begin';handle=None;started=time.monotonic();start=0.;last=-1.;immersive=False;stable_frames=0
keys={};last_taps=0;last_contacts=0;last_detected=-1.;cancelled_at=None;seen_groups=[];active_pause=None
def xyz(v):return [float(v.x),float(v.y),float(v.z)]
def name(e):return str(e).split('.')[-1].split(':')[0].strip('<>').upper().replace('_','')
def check(v,label,**kw):report['checks'].append(dict(passed=bool(v),label=label,**kw))
def key(k,down):
    if keys.get(k,False)==down:return
    keys[k]=down;unreal.SystemLibrary.execute_console_command(world,'Input.'+('+key ' if down else '-key ')+k,pc)
def capture(label):
    if FPS!=60 or CASE!='tap' or any(c['label']==label for c in report['captures']):return
    f=images/(label+'.png')
    if unreal.SamuraiEnemyAssetLibrary.capture_pie_viewport(pc,str(f)):
        report['captures'].append(dict(label=label,file=str(f),row=len(report['rows'])-1))
def finish(error=None):
    global handle
    if handle is not None:unreal.unregister_slate_post_tick_callback(handle);handle=None
    if world:
        key('RightMouseButton',False);key('LeftMouseButton',False)
    report['error']=error;report['failures']=sum(not c['passed'] for c in report['checks']);report['status']='failed' if error or report['failures'] else 'passed'
    (out/('boris-combo-deflection-'+CASE+'-'+str(FPS)+'.json')).write_text(json.dumps(report,indent=2),encoding='utf-8')
    level.editor_request_end_play();unreal.SystemLibrary.quit_editor()
def validate():
    rows=report['rows'];combat=player.combat
    check(all(r['serial']==1 for r in rows),'Retains one attack serial throughout the exchange')
    check(all(not (r['hit_open'] or r['tap_open'] or r['precision_open']) for r in rows if r['pause']),'Recoil closes all contact/defense windows')
    check(any(r['reaction'] and r['pause'] for r in rows),'Short recoil plays over the paused attack')
    check(max(r['lean'] for r in rows)>10 and max(r['bone_lean'] for r in rows)>5,'Evaluated upper body visibly leans backward')
    check(all(not r['paralyzed'] and not r['standing'] for r in rows),'Flurry never enters the one-second Recall reaction')
    check(all(r['state']=='ATTACK' and r['ends']==0 for r in rows if r['pause']),'Deflection preserves attack ownership and AI execution')
    check(float(player.combat_attributes.get_editor_property('health').get_editor_property('current_value'))==100,'Player takes no damage from the successfully defended strikes')
    check(bool(report['inputs']) and all(0<=r['pressed']-r['detected']<1./FPS+.005 for r in report['inputs']),
        'Mapped defense inputs are submitted on observed physical contact, without animation anticipation')
    pauses=[p for p in report['taps'] if 'duration' in p] if CASE!='cancel' else []
    for i,p in enumerate(pauses):
        check(.18<=p['duration']<=.30,'Short deflection preserves rhythm '+str(i+1),seconds=p['duration'])
        check(12<=p['retreat']<=28,'Small swept retreat '+str(i+1),cm=p['retreat'])
    if CASE=='tap':
        check(int(combat.tap_parry_count)==10 and int(attack.combo_continuation_count)==10,'All ten real contacts can be tap-parried successively',taps=int(combat.tap_parry_count),resumes=int(attack.combo_continuation_count))
        check(seen_groups==['Flurry'+str(i) for i in range(1,11)],'Consumes exactly one alternating strike per tap, without replay or phantom contact',groups=seen_groups)
        check(attack.attack_end_count==1 and attack.completed_attack_count==1 and name(attack.last_end_reason)=='COMPLETED','Only one natural completion, after the final recovery')
        check(combat.precision_defense_count==0 and combat.counter_skill_count==0,'RMB creates no precision Counter')
        check(not attack.is_attacking() and not attack.is_combo_deflecting(),'Final tap leaves no paused attack')
    elif CASE=='precision':
        check(combat.tap_parry_count==3 and combat.precision_defense_count==1,'Three successive RMB deflections followed by an LMB precision parry')
        check(attack.combo_continuation_count==3 and attack.parried_count==1 and name(attack.last_end_reason)=='PRECISIONPARRIED','Precision cancels the remaining combo permanently')
        check(attack.attack_end_count==1 and attack.completed_attack_count==0,'Interrupted combo is not reported as natural completion')
        check(combat.counter_skill_count==1,'Precision still enters the earned Counter follow-up')
        check(not attack.is_attacking() and not attack.is_combo_deflecting(),'Counter has no delayed combo restart')
    else:
        after=[r for r in rows if cancelled_at is not None and r['time']>cancelled_at+.25]
        check(cancelled_at is not None and after and all(not r['pause'] and not r['reaction'] and r['source']<0 for r in after),'Disable during deflection clears reaction and pending resume')
        check(attack.combo_continuation_count==0 and attack.contact_count==1,'Cancelled recoil never advances to a new strike')
    finish()
def tick(dt):
    global world,pc,player,enemy,attack,move,ai,stage,start,last,immersive,last_taps,last_contacts,last_detected,active_pause,cancelled_at,stable_frames
    try:
        if time.monotonic()-started>150:raise RuntimeError('Timeout '+stage)
        if stage=='begin':level.editor_request_begin_play();stage='wait';return
        if stage=='wait':
            world=editor.get_game_world()
            if not world:return
            player=unreal.GameplayStatics.get_player_pawn(world,0);pc=unreal.GameplayStatics.get_player_controller(world,0)
            enemies=unreal.GameplayStatics.get_all_actors_of_class(world,unreal.SamuraiEnemyCharacter)
            if not pc or not player or len(enemies)!=1:return
            enemy=enemies[0];enemy.set_ai_enabled(False);attack=enemy.attacks;ai=enemy.get_controller()
            move=unreal.load_asset('/Game/SamuraiEnemy/Boris/DA_Boris_MarchingFlurry')
            # Force a close-range contact fixture, while keeping real navigation.
            # Asset range/cooldown/selection remain unchanged on disk.
            enemy.config.set_editor_property('moves',[move]);move.set_editor_property('cooldown',999.)
            e=enemy.get_actor_location();p=player.get_actor_location()
            player.set_actor_location(unreal.Vector(e.x-112,e.y,p.z),False,True)
            player.set_actor_rotation(unreal.Rotator(yaw=0),True);enemy.set_actor_rotation(unreal.Rotator(yaw=180),True)
            pc.set_control_rotation(unreal.Rotator(pitch=-8,yaw=0))
            if pc.get_viewport_size()[1]<400:unreal.SystemLibrary.execute_console_command(world,'LevelEditor.ToggleImmersive',pc);immersive=True
            start=float(unreal.GameplayStatics.get_time_seconds(world));stage='settle';return
        t=float(unreal.GameplayStatics.get_time_seconds(world))
        if t<=last:return
        step_seconds=t-last if last>=0 else 0.
        last=t
        if stage=='settle':
            # Console key events enter through the next input poll. Submit them
            # only after a real collision is visible, exercising the short
            # contact grace at both 30 and 60 Hz instead of anticipating clips.
            stable_frames=stable_frames+1 if 0<step_seconds<.08 else 0
            if t-start<1 or stable_frames<20:return
            enemy.set_ai_enabled(True)
            check(enemy.try_start_move(move,player),'Starts authored ten-strike attack')
            start=t;stage='play';return
        combat=player.combat;anim=enemy.mesh.get_anim_instance();source=float(attack.get_source_time())
        pause=attack.is_combo_deflecting();taps=int(combat.tap_parry_count)
        if attack.contact_count>last_contacts:
            seen_groups.append(str(attack.last_contact_group));last_contacts=int(attack.contact_count)
            if CASE!='precision' or last_contacts<3:key('RightMouseButton',False)
        if taps>last_taps:
            active_pause=dict(time=t-start,source=source,position=xyz(enemy.get_actor_location()))
            report['taps'].append(active_pause);last_taps=taps
            if CASE!='precision' or taps<3:key('RightMouseButton',False)
        if active_pause and not pause and 'duration' not in active_pause:
            active_pause.update(duration=t-start-active_pause['time'],retreat=math.dist(xyz(enemy.get_actor_location())[:2],active_pause['position'][:2]),resume_source=source)
        if CASE=='cancel' and pause and active_pause and t-start-active_pause['time']>.07 and cancelled_at is None:
            enemy.set_ai_enabled(False);cancelled_at=t-start
        elif source>=0 and not pause and attack.last_contact_detected_at>last_detected and attack.last_contact_detected_at>=start:
            last_detected=float(attack.last_contact_detected_at)
            precision=CASE=='precision' and taps>=3
            # Keep RMB held after the third deflection; the fourth contact's
            # LMB is the actual guarded precision-parry input route.
            key('LeftMouseButton' if precision else 'RightMouseButton',True)
            report['inputs'].append(dict(detected=last_detected,pressed=t,precision=precision))
        if combat.precision_defense_count:key('LeftMouseButton',False)
        source=float(attack.get_source_time());pause=attack.is_combo_deflecting()
        row=dict(time=t-start,source=source,enemy=xyz(enemy.get_actor_location()),player=xyz(player.get_actor_location()),
            state=name(enemy.state),tactic=name(ai.combat_state),serial=int(attack.attack_serial),ends=int(attack.attack_end_count),
            contacts=int(attack.contact_count),taps=taps,precision=int(combat.precision_defense_count),counter=int(combat.counter_skill_count),
            player_tap_open=combat.is_tap_parry_window_open(),health=float(player.combat_attributes.get_editor_property('health').get_editor_property('current_value')),
            pause=pause,reaction=anim.montage_is_playing(move.combo_deflection_montage),resumes=int(attack.combo_continuation_count),
            paralyzed=bool(enemy.tap_parry_paralyzed),standing=bool(enemy.tap_parry_standing_up),pelvis_z=float(enemy.mesh.get_socket_location('pelvis').z-enemy.mesh.get_world_location().z),
            lean=float(attack.get_combo_deflection_lean_degrees()),bone_lean=float(abs(anim.last_light_hit_chest_rotation.pitch)+abs(anim.last_light_hit_chest_rotation.roll)),
            hit_open=attack.is_hit_window_open(),tap_open=attack.is_tap_parry_window_open(),precision_open=attack.is_precision_parry_window_open(),
            speed=float(enemy.get_velocity().length()),torso=xyz(enemy.mesh.get_socket_location('spine_03')),
            action=name(combat.get_current_action()),phase=name(combat.get_current_phase()))
        report['rows'].append(row)
        if pause and active_pause and .05<t-start-active_pause['time']<.13:capture('BackLean')
        if taps>=3 and pause and active_pause and t-start-active_pause['time']>.05:capture('RepeatedDeflect')
        if (CASE=='cancel' and t-start>2) or (CASE=='tap' and attack.completed_attack_count and t-start>5) or (CASE=='precision' and combat.counter_skill_count and t-start>10) or t-start>26:validate()
    except Exception:finish(traceback.format_exc())
handle=unreal.register_slate_post_tick_callback(tick)
