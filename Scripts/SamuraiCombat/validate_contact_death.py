"""Rendered PIE: input clocks, real Boris contacts, roll immunity, death and level reload.
Fixture edits are in-memory only. Every scenario gets a fresh PIE world.
"""
import json,time,traceback
from pathlib import Path
import unreal
flags=unreal.SystemLibrary.get_command_line().lower().split()
assert '-samuraicontactvalidate' in flags
CASES=next((s.split('=',1)[1].split('+') for s in flags if s.startswith('-contactcases=')),
 ['clocks','left_contact','right_contact','left_after','right_after','left_before','right_before','left_early','right_early','left_late','right_late','roll_front','roll_back','roll_left','roll_right','roll_tail','toggle','defeat','victory'])
out=Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_saved_dir()))/'CodexEnemy'
images=out/'Contact';images.mkdir(exist_ok=True)
level=unreal.get_editor_subsystem(unreal.LevelEditorSubsystem);editor=unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem)
report={'checks':[],'cases':[]};stage='begin';idx=0;case='';data={};handle=None;started=time.monotonic();last=-1
world=pc=player=enemy=combat=mode=move=None
A=unreal.SamuraiActionId
invulnerable_tag=unreal.GameplayTag()
invulnerable_tag.import_text('(TagName="State.Invulnerable")')
def enum(v):return str(v).split('.')[-1].split(':')[0].strip('<>').upper().replace('_','')
def health(p):return p.get_health() if isinstance(p,unreal.SamuraiEnemyCharacter) else p.combat_attributes.get_editor_property('health').get_editor_property('current_value')
def check(ok,label,**kw):report['checks'].append(dict(case=case,passed=bool(ok),label=label,**kw))
def key(k,down):unreal.SystemLibrary.execute_console_command(world,'Input.'+('+' if down else '-')+'key '+k,pc)
def capture(label):
    path=images/(case+'_'+label+'.png')
    check(unreal.SamuraiEnemyAssetLibrary.capture_pie_viewport(pc,str(path),True),'Captures '+label+' with actual Slate UI',file=str(path))
def finish(error=None):
    global handle
    if handle is not None:unreal.unregister_slate_post_tick_callback(handle);handle=None
    if move:move.set_editor_property('damage',data.get('base_damage',12.))
    report.update(error=error,failures=sum(not c['passed'] for c in report['checks']))
    report['status']='failed' if error or report['failures'] else 'passed'
    (out/'contact-validation.json').write_text(json.dumps(report,indent=2),encoding='utf-8')
    level.editor_request_end_play();unreal.SystemLibrary.quit_editor()
def end_case():
    global idx,stage
    move.set_editor_property('damage',data['base_damage'])
    report['cases'].append(data);level.editor_request_end_play();idx+=1;stage='wait_stop'
    (out/'contact-validation.json').write_text(json.dumps(dict(report,status='running'),indent=2),encoding='utf-8')
def press(now):
    data['press']=now
    accepted=combat.request_light_attack() if case.startswith('left') else combat.request_action(A.BLOCK)
    if not case.endswith('_late'):
        check(accepted,'Defense input accepted at requested contact time')
        check(combat.is_precision_input_window_open() if case.startswith('left') else combat.is_tap_parry_window_open(),'Input window opens immediately, including windup')
def tick(dt):
    global world,pc,player,enemy,combat,mode,move,case,data,last,stage,idx
    try:
        if time.monotonic()-started>420:raise RuntimeError('Timeout '+case+' '+stage)
        if stage=='wait_stop':
            if editor.get_game_world():return
            if idx>=len(CASES):finish();return
            stage='begin';return
        if stage=='begin':
            case=CASES[idx];data={'case':case,'rows':[]}
            level.editor_request_begin_play();stage='wait';return
        if stage=='wait':
            world=editor.get_game_world()
            if not world:return
            pc=unreal.GameplayStatics.get_player_controller(world,0);player=unreal.GameplayStatics.get_player_pawn(world,0)
            enemies=unreal.GameplayStatics.get_all_actors_of_class(world,unreal.SamuraiEnemyCharacter)
            if not pc or not player or len(enemies)!=1:return
            enemy=enemies[0];enemy.set_ai_enabled(False);combat=player.combat;mode=unreal.GameplayStatics.get_game_mode(world)
            mode.set_editor_property('enable_battle_results',case in ('defeat','victory'))
            move=unreal.load_asset('/Game/SamuraiEnemy/Boris/DA_Boris_Probe');data['base_damage']=move.damage
            e=enemy.get_actor_location();p=player.get_actor_location()
            player.set_actor_location(unreal.Vector(e.x-160,e.y,p.z),False,True)
            player.set_actor_rotation(unreal.Rotator(yaw=0),True);enemy.set_actor_rotation(unreal.Rotator(yaw=180),True);pc.set_control_rotation(unreal.Rotator(pitch=-8,yaw=0))
            if case.startswith('left') or case=='clocks':combat.request_action(A.BLOCK)
            if pc.get_viewport_size()[1]<400:unreal.SystemLibrary.execute_console_command(world,'LevelEditor.ToggleImmersive',pc)
            data['start']=unreal.GameplayStatics.get_time_seconds(world);last=-1;stage='settle';return
        if stage in ('reload','await_ui'):
            if stage=='reload' and time.monotonic()-data['reload_started']>6:raise RuntimeError('Replay button did not reload the level')
            newworld=editor.get_game_world()
            if not newworld:return
            newpawn=unreal.GameplayStatics.get_player_pawn(newworld,0)
            newmode=unreal.GameplayStatics.get_game_mode(newworld)
            if not newpawn or not newmode or newpawn==player or newmode.battle_resolved:return
            fresh=unreal.GameplayStatics.get_all_actors_of_class(newworld,unreal.SamuraiEnemyCharacter)
            if not fresh:return
            fresh[0].set_ai_enabled(False)
            check(health(newpawn)==100 and health(fresh[0])==1500,'Replay reloads full player and Boris health')
            check(not newpawn.playing_death and not newmode.result_widget,'Replay clears death and result widgets')
            check(newpawn.energy.get_energy()==0 and abs(unreal.GameplayStatics.get_global_time_dilation(newworld)-1)<.001,'Replay restores energy and world time')
            newpc=unreal.GameplayStatics.get_player_controller(newworld,0)
            check(not newpc.show_mouse_cursor and newpawn.combat.can_move(),'Replay restores mouse capture and gameplay input')
            check(newpawn.combat.request_action(A.DODGE),'Fresh player can perform an action after replay')
            end_case();return
        now=unreal.GameplayStatics.get_time_seconds(world);rt=unreal.GameplayStatics.get_real_time_seconds(world)
        if now<=last:return
        step=now-last if last>=0 else 0;last=now
        if stage=='settle':
            data['stable']=data.get('stable',0)+1 if 0<step<.08 else 0
            if now-data['start']<.8 or data['stable']<20:return
            if case=='clocks':
                check(abs(combat.get_precision_parry_window_seconds()-5/60)<.002,'Left window is five frames at 60Hz')
                check(abs(combat.get_tap_parry_window_seconds()-10/60)<.002,'Right window is ten frames at 60Hz')
                check(combat.request_action(A.PARRY) and combat.is_precision_input_window_open(),'LMB window opens on activation')
            elif case.startswith('roll'):
                direction={'roll_front':unreal.Vector(1,0,0),'roll_back':unreal.Vector(-1,0,0),'roll_left':unreal.Vector(0,-1,0),'roll_right':unreal.Vector(0,1,0),'roll_tail':unreal.Vector(0,1,0)}[case]
                loc=player.get_actor_location();data['anchor']=[loc.x,loc.y,loc.z]
                check(combat.request_action(A.DODGE,direction),'Directional roll starts')
                data['immediate_invulnerable']=player.ability_system.has_matching_gameplay_tag(invulnerable_tag)
            elif case=='toggle':key('LeftControl',True)
            elif case=='victory':
                # Actual damage path, raised only in the transient player action definition.
                action=combat.get_action_config(A.LIGHT1);data['light_damage']=action.damage;action.set_editor_property('damage',2000.)
                player.set_actor_location(unreal.Vector(enemy.get_actor_location().x-112,enemy.get_actor_location().y,player.get_actor_location().z),False,True)
                check(combat.request_action(A.LIGHT1),'Lethal player swing starts')
            else:
                if case=='defeat':move.set_editor_property('damage',200.)
                check(enemy.try_start_move(move,player),'Starts an authored Boris attack')
                if case.endswith('_early'):press(now)
            data['start']=now;data['real_start']=rt;stage='play';return
        t=now-data['start'];r=rt-data['real_start'];attack=enemy.attacks
        if case.startswith(('left_','right_')):
            if case.endswith('_before') and 'press' not in data and t>=(.45 if case.startswith('left') else .38):press(now)
            if attack.last_contact_detected_at>=data['start'] and 'detected' not in data:data['detected']=attack.last_contact_detected_at
            delay=.018 if case.endswith('_after') else (.10 if case.endswith('_late') else 0.)
            if not case.endswith('_early') and 'press' not in data and 'detected' in data and now>=data['detected']+delay:press(now)
            if t>1.65:
                parries=combat.precision_defense_count if case.startswith('left') else combat.tap_parry_count
                expected=case.endswith(('_contact','_after','_before'))
                check(parries==(1 if expected else 0),'Contact-time defense succeeds; early/late input does not parry',parries=parries,press=data.get('press'),detected=data.get('detected'))
                check(attack.contact_count==1,'One physical strike resolves exactly one contact')
                if expected:check(health(player)==100,'Contact-time parry prevents health damage')
                if case.endswith('_late'):
                    check((combat.block_hit_count==1 if case.startswith('left') else health(player)<100),'Late input does not undo already resolved contact')
                if case.endswith('_before'):check(abs(attack.last_contact_resolved_at-attack.last_contact_detected_at)<.001,'Already-open parry evaluates immediately at contact without shrinking its window')
                else:check(.03<=attack.last_contact_resolved_at-attack.last_contact_detected_at<=.075,'Contact grace stays short and bounded',seconds=attack.last_contact_resolved_at-attack.last_contact_detected_at)
                end_case();return
        elif case=='clocks':
            if t>=.12 and not data.get('right'):
                check(not combat.is_precision_input_window_open(),'LMB input window expires without waiting for animation active phase')
                combat.release_action(A.BLOCK);combat.cancel_current_action();combat.request_action(A.BLOCK);data['right']=now;data['serial']=combat.action_serial
                check(combat.is_tap_parry_window_open(),'RMB window opens on activation')
                combat.release_action(A.BLOCK);combat.request_action(A.BLOCK)
                check(combat.action_serial==data['serial'],'Rapid RMB repress reuses the protected animation')
            if 'right' in data and now-data['right']>.19:
                check(not combat.is_tap_parry_window_open(),'RMB window expires at its original deadline despite rapid repress')
                end_case();return
        elif case.startswith('roll'):
            inv=player.ability_system.has_matching_gameplay_tag(invulnerable_tag)
            data['rows'].append(dict(t=t,phase=enum(combat.current_phase),action=enum(combat.current_action),invulnerable=inv))
            if case=='roll_tail':
                # Keep the real roll pose/timeline but anchor the capsule so a
                # real fist overlap reaches the final invincible frames.
                player.set_actor_location(unreal.Vector(*data['anchor']),False,True)
                if t>=.30 and not data.get('attack_started'):
                    data['attack_started']=True;check(enemy.try_start_move(move,player),'Starts real attack near roll exit')
                if combat.current_action!=A.DODGE and 'ended' not in data:data['ended']=now
                if t>1.6:
                    check(attack.contact_count==1 and health(player)==100,'A physical overlap during roll never becomes damage after roll ends')
                    check(0<data.get('ended',0)-attack.last_contact_detected_at<.07,'Contact is in the final protected roll frames',contact=attack.last_contact_detected_at,end=data.get('ended'))
                    check(abs(attack.last_contact_resolved_at-attack.last_contact_detected_at)<.001,'Invincible contact is consumed immediately without delayed damage')
                    end_case()
                return
            if combat.current_action!=A.DODGE:
                rows=[x for x in data['rows'] if x['action']=='DODGE']
                check(data['immediate_invulnerable'] and all(x['invulnerable'] for x in rows),'Invulnerable from activation through recovery')
                check({'WINDUP','ACTIVE','RECOVERY'}<=set(x['phase'] for x in rows),'Samples all three roll phases')
                check(not inv,'Invulnerability clears after roll completion')
                check(.79<=t<=.93,'Roll has a slower complete duration',seconds=t)
                end_case();return
        elif case=='toggle':
            if t>.06 and not data.get('released'):
                key('LeftControl',False);data['released']=True
            if t>.16 and not data.get('walk'):
                check(player.sprint_held and abs(player.get_desired_max_speed()-player.sprint_speed)<.01,'First CTRL press keeps sprint after key release')
                key('LeftControl',True);data['walk']=True
            if t>.24 and not data.get('released2'):key('LeftControl',False);data['released2']=True
            if t>.36:
                check(not player.sprint_held and player.walk_toggled and player.get_desired_max_speed()<300,'Second CTRL press keeps walking after key release')
                end_case();return
        elif case in ('defeat','victory'):
            if mode.battle_resolved and 'resolved' not in data:
                data['resolved']=rt;check(mode.player_won==(case=='victory'),'Correct victory or defeat result')
                if case=='victory':combat.get_action_config(A.LIGHT1).set_editor_property('damage',data['light_damage'])
                else:
                    check(player.playing_death and player.death_montage is not None,'Lethal enemy damage starts the full death animation')
                    data['death_initial']=player.mesh.get_anim_instance().montage_get_position(player.death_montage)
                check(not combat.request_action(A.DODGE) and not combat.can_move(),'Result prevents combat and movement input')
            if 'resolved' in data and rt-data['resolved']>3.7:
                check(mode.result_widget is not None and mode.result_widget.is_in_viewport() and pc.show_mouse_cursor,'Result presents the interactive replay widget and mouse cursor')
                pp=player.samurai_camera.get_editor_property('post_process_settings')
                check(pp.get_editor_property('override_color_saturation') and pp.get_editor_property('color_saturation').x<.01,'Whole scene is fully desaturated')
                if case=='defeat':
                    pos=player.mesh.get_anim_instance().montage_get_position(player.death_montage)
                    check(pos>3.2 and pos>data['death_initial']+2.5,'Death plays completely and holds its final pose',position=pos)
                capture('Result')
                move.set_editor_property('damage',data['base_damage'])
                if '-samuraicontactui' in flags:
                    (out/'contact-ui-ready.json').write_text(json.dumps(dict(case=case,ready=True)),encoding='utf-8')
                    stage='await_ui'
                else:
                    check(unreal.SamuraiEnemyAssetLibrary.click_pie_replay_button(pc),'Actual replay button accepts Slate mouse down/up')
                    data['reload_started']=time.monotonic()
                    (out/'contact-validation.json').write_text(json.dumps(dict(report,status='running')),encoding='utf-8')
                    stage='reload'
                return
            if t>7 and 'resolved' not in data:raise RuntimeError('Lethal contact did not resolve '+case)
    except Exception:finish(traceback.format_exc())
handle=unreal.register_slate_post_tick_callback(tick)
