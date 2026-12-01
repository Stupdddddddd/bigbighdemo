"""Real PIE contacts, mapped RMB/LMB, actual root motion and GAS damage.
All setup changes are transient; every scenario starts in a fresh PIE world.
"""
import json,math,time,traceback
from pathlib import Path
import unreal
flags=unreal.SystemLibrary.get_command_line().lower().split()
assert '-samuraitapreworkvalidate' in flags
CASES=next((x.split('=',1)[1].split('+') for x in flags if x.startswith('-tapcases=')),
 ['probe','flurry','follow_held','follow_released','follow_move','follow_light','follow_dodge','skill_protection','f_recovery','expired','precision','wall','slash_light1','slash_light2'])
FPS=int(next((x.split('=',1)[1] for x in flags if x.startswith('-tapfps=')),'60'))
out=Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_saved_dir()))/'CodexEnemy'
images=out/'TapRework';images.mkdir(exist_ok=True)
level=unreal.get_editor_subsystem(unreal.LevelEditorSubsystem);editor=unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem)
report={'cases':[],'checks':[],'captures':[],'fps':FPS};stage='begin';idx=0;case='';data={};handle=None;started=time.monotonic();last=-1
world=pc=player=enemy=combat=move=feedback=wall=None
keys={};saved_moves=None;saved_cooldown=None
A=unreal.SamuraiActionId;P=unreal.SamuraiActionPhase
def name(v):return str(v).split('.')[-1].split(':')[0].strip('<>').upper().replace('_','')
def xyz(v):return [float(v.x),float(v.y),float(v.z)]
def hp(p):return p.get_health() if isinstance(p,unreal.SamuraiEnemyCharacter) else p.combat_attributes.get_editor_property('health').get_editor_property('current_value')
def check(ok,label,**kw):report['checks'].append(dict(case=case,passed=bool(ok),label=label,**kw))
def key(k,down):
    if keys.get(k,False)==down:return
    keys[k]=down;unreal.SystemLibrary.execute_console_command(world,'Input.'+('+' if down else '-')+'key '+k,pc)
def capture(label):
    if '-tapcapture' not in flags:return
    tag=case+'_'+label
    if any(c['label']==tag for c in report['captures']):return
    path=images/(tag+'.png')
    if unreal.SamuraiEnemyAssetLibrary.capture_pie_viewport(pc,str(path)):
        report['captures'].append(dict(label=tag,file=str(path)))
def restore_fixture():
    global saved_moves,saved_cooldown
    if saved_moves is not None:enemy.config.set_editor_property('moves',saved_moves);saved_moves=None
    if saved_cooldown is not None:move.set_editor_property('cooldown',saved_cooldown);saved_cooldown=None
def finish(error=None):
    global handle
    if handle is not None:unreal.unregister_slate_post_tick_callback(handle);handle=None
    restore_fixture()
    report.update(error=error,failures=sum(not c['passed'] for c in report['checks']))
    report['status']='failed' if error or report['failures'] else 'passed'
    (out/('tap-rework-'+str(FPS)+'.json')).write_text(json.dumps(report,indent=2),encoding='utf-8')
    level.editor_request_end_play();unreal.SystemLibrary.quit_editor()
def end_case():
    global idx,stage
    for k in list(keys):key(k,False)
    restore_fixture();report['cases'].append(data);level.editor_request_end_play();idx+=1;stage='wait_stop'
    (out/('tap-rework-'+str(FPS)+'.json')).write_text(json.dumps(dict(report,status='running'),indent=2),encoding='utf-8')
def check_move_cleanup(rows):
    # D follows the current camera basis; world-X displacement cannot distinguish
    # legitimate player movement from leftover Skill root motion.
    moved=[r for r in rows if 'cancel_at' in data and r['t']>data['cancel_at']+.05 and r['action'] in ('MOVE','NONE')]
    check(bool(moved) and all(not r['anim_root_motion'] for r in moved),'Skill-to-movement handoff clears animation root-motion ownership')
    check(bool(moved) and all(not r['weapon_scanning'] for r in moved),'Skill-to-movement handoff leaves weapon scanning closed')
    settled=[r for r in rows if 'move_released_at' in data and r['t']>data['move_released_at']+.4]
    drift=max((math.dist(r['player'],settled[0]['player']) for r in settled),default=999.)
    speed=max((math.sqrt(sum(v*v for v in r['velocity'])) for r in settled),default=999.)
    check(bool(settled) and drift<1.5 and speed<1.5,'After mapped movement releases and braking settles, no residual Skill displacement remains',drift_cm=drift,max_speed_cm_s=speed)
def validate():
    rows=data['rows'];attack=enemy.attacks
    if case.startswith('slash_'):
        impact=player.weapon_impact
        check(impact.slash_count>0 and hp(enemy)<1500,'Real weapon damage creates a slash')
        check(any(r['slash_count']>0 and r['slash_offset']>=12 for r in rows),'Slash is displaced outside its hit-region surface')
        check(impact.slash_length>=175 and impact.slash_width>=7.5,'Impact strokes are visibly larger and wider')
        check(impact.active_slash_count==0,'Slash geometry expires cleanly')
    elif case=='f_recovery':
        check(combat.tap_parry_count==0 and combat.tap_followup_count==0,'Ordinary F retains its independent activation route')
        check(any(r['action']=='SKILL' for r in rows) and hp(enemy)<1500,'Mapped F starts the same damaging root-motion skill')
        after=[r for r in rows if 'cancel_at' in data and 0<r['t']-data['cancel_at']<.25]
        check(any(r['action'] in ('MOVE','NONE') for r in after),'Ordinary F recovery is also cancelled by movement')
        check_move_cleanup(rows)
    elif case=='precision':
        check(combat.tap_parry_count==0 and combat.tap_followup_count==0,'No RMB success cannot grant the F-skill follow-up')
        check(combat.precision_defense_count==1 and combat.counter_skill_count==1,'Guarded LMB retains its original precision Counter route')
        check(hp(player)==100 and hp(enemy)<1500,'Precision prevents real damage and its Counter still hits')
    else:
        check(combat.tap_parry_count==1 and hp(player)==100,'One real RMB parry prevents health damage')
        check(attack.tap_parried_count==1 and attack.attack_end_count==1 and name(attack.last_end_reason)=='TAPPARRIED','RMB interrupts the entire enemy attack exactly once')
        check(attack.combo_continuation_count==0 and not attack.is_attacking(),'No flurry continuation or delayed attack restart')
        check(enemy.tap_parry_knockback_count==1,'Requested backward-knockback reaction starts once')
        check(all(not r['paralyzed'] and not r['standing'] for r in rows),'RMB never uses the old Recall paralysis route')
        check(any(r['knockback'] for r in rows) and any(r['landing'] for r in rows),'Knockback transitions through a landing recovery')
        check(not enemy.tap_parry_knockback_active and not enemy.tap_parry_landing,'Reaction completes with no stale knockback state')
        if case!='wall':
            check(enemy.last_tap_parry_travel>200 and enemy.last_tap_parry_travel<330,'Actual swept backward travel exceeds two metres',cm=enemy.last_tap_parry_travel)
            check(enemy.last_tap_parry_height>15,'Knockback has a visible airborne arc',cm=enemy.last_tap_parry_height)
        else:
            check(0<enemy.last_tap_parry_travel<150,'A blocking wall truncates retreat instead of allowing penetration',cm=enemy.last_tap_parry_travel)
            check(max(r['enemy'][0] for r in rows)<data['wall_near_x']-45,'Enemy capsule stays on the near side of the wall')
        check(feedback.tap_contact_count==1 and feedback.hit_stop_count==1,'Confirmed RMB contact owns one hitstop/close-up')
        check(player.incoming_hit_feedback.tap_feedback_count==1 and player.incoming_hit_feedback.sound_request_count==1,'Close-up preserves the confirmed tap spark/audio feedback')
        check(min(r['dilation'] for r in rows)<.12,'The RMB hitstop visibly slows the complete world')
        check(max(r['camera'] for r in rows)>.3,'RMB close-up reaches a visible camera weight')
        check(abs(rows[-1]['dilation']-1)<.001 and not feedback.slow_motion_active,'Presentation restores world time')
        if 'tap_at_real' in data:
            frozen=[r for r in rows if 0<=r['real']-data['tap_at_real']<.045]
            check(frozen and max(math.dist(r['enemy'],data['tap_origin']) for r in frozen)<12,'Hitstop slows physical knockback together with its animation')
        follow=case.startswith('follow_') or case=='skill_protection'
        if follow:
            check(combat.tap_followup_count==1 and any(r['action']=='SKILL' for r in rows),'One fresh LMB consumes the tap entitlement into the existing F skill')
            check(combat.precision_defense_count==0 and combat.counter_skill_count==0,'RMB-derived skill does not enter left precision/Counter')
            check(not combat.is_tap_followup_available(),'Skill activation consumes its follow-up entitlement')
            check(hp(enemy)<1500,'The F skill reaches and damages the retreating enemy')
            if case=='follow_held':check(data.get('skill_guard_held',False),'Follow-up works while physical RMB remains held')
            if case=='follow_released':check(not data.get('skill_guard_held',True),'Follow-up also works after releasing RMB')
            if case in ('follow_move','follow_light','follow_dodge'):
                expected={'follow_move':{'MOVE','NONE'},'follow_light':{'LIGHT1','LIGHT2','LIGHT3'},'follow_dodge':{'DODGE'}}[case]
                after=[r for r in rows if 'cancel_at' in data and 0<r['t']-data['cancel_at']<.25]
                check(any(r['action'] in expected for r in after),'Requested input promptly cancels Skill recovery',actions=sorted({r['action'] for r in after}))
                if case=='follow_move':
                    check_move_cleanup(rows)
            if case=='skill_protection':check(data.get('active_rejected',False),'A basic input does not cancel the Skill active strike')
        elif case=='expired':
            check(not data.get('expired_available',True) and combat.tap_followup_count==0,'Expired success cannot trigger a stale F-skill follow-up')
            check(any(r['action']=='PARRY' for r in rows),'Held RMB plus late LMB returns to normal precision attempt')
        else:check(combat.tap_followup_count==0,'RMB success does not automatically activate the follow-up')
    end_case()
def tick(dt):
    global world,pc,player,enemy,combat,move,feedback,wall,case,data,last,stage,idx,keys,saved_moves,saved_cooldown
    try:
        if time.monotonic()-started>500:raise RuntimeError('Timeout '+case+' '+stage)
        if stage=='wait_stop':
            if editor.get_game_world():return
            if idx>=len(CASES):finish();return
            stage='begin';return
        if stage=='begin':
            case=CASES[idx];data={'case':case,'rows':[]};keys={};wall=None
            level.editor_request_begin_play();stage='wait';return
        if stage=='wait':
            world=editor.get_game_world()
            if not world:return
            pc=unreal.GameplayStatics.get_player_controller(world,0);player=unreal.GameplayStatics.get_player_pawn(world,0)
            enemies=unreal.GameplayStatics.get_all_actors_of_class(world,unreal.SamuraiEnemyCharacter)
            if not pc or not player or len(enemies)!=1:return
            enemy=enemies[0];enemy.set_ai_enabled(False);combat=player.combat;feedback=player.precision_feedback
            unreal.GameplayStatics.get_game_mode(world).set_editor_property('enable_battle_results',False)
            move=unreal.load_asset('/Game/SamuraiEnemy/Boris/DA_Boris_'+('MarchingFlurry' if case=='flurry' else 'Probe'))
            if case=='flurry':
                saved_moves=list(enemy.config.moves);saved_cooldown=float(move.cooldown)
                enemy.config.set_editor_property('moves',[move]);move.set_editor_property('cooldown',999.)
            e=enemy.get_actor_location();p=player.get_actor_location();distance=112 if case=='flurry' or case.startswith('slash_') else (120 if case=='precision' else 160)
            player.set_actor_location(unreal.Vector(e.x-distance,e.y,p.z),False,True)
            player.set_actor_rotation(unreal.Rotator(yaw=0),True);enemy.set_actor_rotation(unreal.Rotator(yaw=180),True)
            pc.set_control_rotation(unreal.Rotator(pitch=-8,yaw=0))
            if case=='precision':key('RightMouseButton',True)
            if case=='wall':
                transform=unreal.Transform(location=unreal.Vector(e.x+160,e.y,e.z),scale=unreal.Vector(.2,5,5))
                gameplay=unreal.GameplayStatics.get_default_object()
                wall=gameplay.call_method('BeginDeferredActorSpawnFromClass',args=(world,unreal.StaticMeshActor.static_class(),transform,unreal.SpawnActorCollisionHandlingMethod.ALWAYS_SPAWN))
                wall.static_mesh_component.set_mobility(unreal.ComponentMobility.MOVABLE)
                wall.static_mesh_component.set_static_mesh(unreal.load_asset('/Engine/BasicShapes/Cube'))
                wall.static_mesh_component.set_collision_profile_name('BlockAll')
                gameplay.call_method('FinishSpawningActor',args=(wall,transform));assert 'UEDPIE' in wall.get_path_name()
                data['wall_near_x']=e.x+150
            if pc.get_viewport_size()[1]<400:unreal.SystemLibrary.execute_console_command(world,'LevelEditor.ToggleImmersive',pc)
            data['setup']=unreal.GameplayStatics.get_time_seconds(world);last=-1;stage='settle';return
        now=unreal.GameplayStatics.get_time_seconds(world);rt=unreal.GameplayStatics.get_real_time_seconds(world)
        if now<=last:return
        step=now-last if last>=0 else 0;last=now
        if stage=='settle':
            data['stable']=data.get('stable',0)+1 if 0<step<.08 else 0
            if now-data['setup']<.8 or data['stable']<20:return
            if case.startswith('slash_'):check(combat.request_action(A.LIGHT1 if case=='slash_light1' else A.LIGHT2),'Starts an actual sword attack')
            elif case=='f_recovery':key('F',True)
            else:
                if case=='flurry':enemy.set_ai_enabled(True)
                check(enemy.try_start_move(move,player),'Starts an authored Boris attack')
            data['start']=now;data['real_start']=rt;stage='play';return
        t=now-data['start'];attack=enemy.attacks
        if not case.startswith('slash_') and case!='f_recovery' and attack.last_contact_detected_at>=data['start'] and not data.get('defense_pressed'):
            data['defense_pressed']=now;data['detected']=attack.last_contact_detected_at
            key('LeftMouseButton' if case=='precision' else 'RightMouseButton',True)
            check(now-attack.last_contact_detected_at<=1/FPS+.005,'Mapped defense input is submitted on observed physical contact')
        if combat.tap_parry_count and 'tap_at' not in data:
            data['tap_at']=now;data['tap_at_real']=rt;data['tap_origin']=xyz(enemy.get_actor_location())
            check(combat.is_tap_followup_available(),'Real RMB success grants a temporary follow-up')
            if case.startswith('follow_') or case=='skill_protection':
                if case=='follow_released':key('RightMouseButton',False)
                key('LeftMouseButton',True);data['follow_pressed']=now
        if case=='expired' and 'tap_at' in data and now-data['tap_at']>1.3 and not data.get('late_pressed'):
            data['expired_available']=combat.is_tap_followup_available();key('LeftMouseButton',True);data['late_pressed']=True
        if combat.current_action==A.SKILL and 'skill_at' not in data:
            data['skill_at']=now;data['skill_guard_held']=keys.get('RightMouseButton',False)
        if 'skill_at' in data and case in ('follow_move','follow_light','follow_dodge','skill_protection','f_recovery'):
            key('RightMouseButton',False);key('LeftMouseButton',False)
            if case=='skill_protection' and combat.current_action==A.SKILL and combat.current_phase==P.ACTIVE and not data.get('active_tested'):
                data['active_tested']=True;data['active_rejected']=not combat.request_light_attack()
            if case!='skill_protection' and combat.current_action==A.SKILL and combat.current_phase==P.RECOVERY and combat.get_phase_elapsed()>.085 and 'cancel_at' not in data:
                data['cancel_at']=t;data['cancel_position']=xyz(player.get_actor_location())
                key({'follow_move':'D','follow_light':'LeftMouseButton','follow_dodge':'LeftAlt','f_recovery':'D'}[case],True)
        impact=player.weapon_impact
        row=dict(t=t,real=rt,action=name(combat.current_action),phase=name(combat.current_phase),health=hp(player),enemy_health=hp(enemy),
            enemy=xyz(enemy.get_actor_location()),player=xyz(player.get_actor_location()),velocity=xyz(player.get_velocity()),
            anim_root_motion=player.is_playing_root_motion(),weapon_scanning=combat.is_weapon_scanning(),
            knockback=bool(enemy.tap_parry_knockback_active),landing=bool(enemy.tap_parry_landing),
            paralyzed=bool(enemy.tap_parry_paralyzed),standing=bool(enemy.tap_parry_standing_up),
            dilation=unreal.GameplayStatics.get_global_time_dilation(world),camera=player.samurai_camera.precision_defense_weight,
            available=combat.is_tap_followup_available(),followups=combat.tap_followup_count,
            slash_count=impact.slash_count,slash_offset=impact.last_surface_offset,slash=xyz(impact.last_slash_point))
        data['rows'].append(row)
        if 'tap_at_real' in data and .12<rt-data['tap_at_real']<.25:capture('Clash')
        if row['landing']:capture('Landing')
        if row['slash_count'] and impact.active_slash_count:capture('Slash')
        if case in ('follow_move','f_recovery') and 'cancel_at' in data and t-data['cancel_at']>.3 and 'move_released_at' not in data:
            data['move_released_at']=t;key('D',False)
        duration=6 if case=='precision' else (4.2 if case.startswith('follow_') or case in ('expired','skill_protection','f_recovery') else 3.)
        if t>duration:validate()
    except Exception:finish(traceback.format_exc())
handle=unreal.register_slate_post_tick_callback(tick)
