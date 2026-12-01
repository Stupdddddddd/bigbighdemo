"""Unforced real-input orbit response and bone-anchor regression in authored PIE."""
import json, math, time, traceback
from pathlib import Path
import unreal

flags=unreal.SystemLibrary.get_command_line().lower().split()
assert '-samuraiborisadaptive' in flags
CASE=next((v.split('=')[1] for v in flags if v.startswith('-adaptivecase=')),'close')
CAPTURE='-samuraienemypiecapture' in flags
out=Path(unreal.Paths.project_saved_dir())/'CodexEnemy'
images=out/('Adaptive-'+CASE+('-capture-'+str(int(time.time())) if CAPTURE else ''))
images.mkdir(exist_ok=True)
report=dict(status='starting',case=CASE,frames=[],inputs=[],checks=[],orbits=[],captures=[])
level=unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
editor=unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem)
world=pc=player=enemy=ai=None
stage='load';held=set();previous=-1.;started=time.monotonic();handle=None
orbit=None;neutral_done=False;stimulus=None;response=None;attack_after=None;last_capture=-1.
immersive=False

def xyz(v):return [float(v.x),float(v.y),float(v.z)]
def en(v):return str(v).split('.')[-1].split(':')[0].strip('<>').upper().replace('_','')
def key(name,down):
    if down==(name in held):return
    unreal.SystemLibrary.execute_console_command(world,'Input.'+('+key ' if down else '-key ')+name,pc)
    (held.add if down else held.remove)(name)
    report['inputs'].append(dict(time=unreal.GameplayStatics.get_time_seconds(world),key=name,down=down))
def check(ok,label,**kw):report['checks'].append(dict(passed=bool(ok),label=label,**kw))
def finish(error=None):
    global handle
    if handle is not None:unreal.unregister_slate_post_tick_callback(handle);handle=None
    for k in list(held):key(k,False)
    if immersive:unreal.SystemLibrary.execute_console_command(world,'LevelEditor.ToggleImmersive',pc)
    report.update(error=error,failures=sum(not c['passed'] for c in report['checks']))
    report['status']='failed' if error or report['failures'] else 'passed'
    (out/('boris-adaptive-'+CASE+('-capture' if CAPTURE else '')+'.json')).write_text(json.dumps(report,indent=2),encoding='utf-8')
    level.editor_request_end_play();unreal.SystemLibrary.quit_editor()
def validate():
    rows=report['frames']
    check(neutral_done,'A complete neutral orbit lasts at least five seconds and actually travels over six metres')
    check(max(r['anchor_error'] for r in rows)<.01,'The camera/reticle target is the current evaluated chest bone throughout moving attacks')
    check(max(r['bar_anchor_error'] for r in rows)<.01,'Health anchor follows current head plus 45cm, never actor aggregate bounds')
    check(player.combat_attributes.get_editor_property('health').get_editor_property('current_value')>0 and not enemy.is_dead(),'Both actors survive the real input sequence')
    if CASE!='showcase':
        expected='OrbitPlayerClosed' if CASE=='close' else 'OrbitPlayerRetreated'
        check(stimulus is not None and response is not None and response['reason']==expected,'Voluntary player movement interrupts the current orbit',stimulus=stimulus,response=response)
        check(attack_after is not None,'Autonomous legal attack follows the movement response',attack=attack_after)
        if stimulus and response:
            eligible=next((r['time'] for r in rows if r['time']>=stimulus['time'] and
                (CASE=='retreat' or r['distance']<=float(enemy.config.orbit_close_response_distance))),None)
            check(eligible is not None and response['time']-eligible<.65,'Response begins within 0.65s of entering the close band / sustained retreat',delay=None if eligible is None else response['time']-eligible)
    else:
        slams=[r for r in rows if r['move']=='DA_Boris_LeapSlam']
        check(bool(slams) and max(r['enemy'][2] for r in slams)-min(r['enemy'][2] for r in slams)>210.,'Autonomous Ultimate uses actual capsule ascent and descent')
        check(any(r['source']>2.20 for r in slams),'Ultimate preserves its full authored recovery tail')
        check(any(r['ended_move']=='DA_Boris_LeapSlam' and r['end_reason']=='COMPLETED' for r in rows),'Ultimate finishes naturally after the full montage, including capture hitches')
    finish()

def tick(dt):
    global stage,world,pc,player,enemy,ai,previous,orbit,neutral_done,stimulus,response,attack_after,last_capture,immersive
    try:
        if time.monotonic()-started>210:raise RuntimeError('Wall deadline '+stage)
        if stage=='load':
            if editor.get_editor_world().get_name()!='L_BorisCombatArena':level.load_level('/Game/SamuraiEnemy/Maps/L_BorisCombatArena')
            stage='begin';return
        if stage=='begin':level.editor_request_begin_play();stage='wait';return
        if stage=='wait':
            world=editor.get_game_world()
            if not world:return
            pc=unreal.GameplayStatics.get_player_controller(world,0);player=unreal.GameplayStatics.get_player_pawn(world,0)
            enemies=unreal.GameplayStatics.get_all_actors_of_class(world,unreal.SamuraiEnemyCharacter)
            if not pc or not player or len(enemies)!=1:return
            enemy=enemies[0];ai=enemy.get_controller()
            if CAPTURE and pc.get_viewport_size()[1]<400:
                unreal.SystemLibrary.execute_console_command(world,'LevelEditor.ToggleImmersive',pc);immersive=True
            key('RightMouseButton',True);stage='play';return
        t=float(unreal.GameplayStatics.get_time_seconds(world))
        if t<=previous+.000001:return
        previous=t
        key('MiddleMouseButton',.5<=t<.60)
        p,e=player.get_actor_location(),enemy.get_actor_location()
        move=enemy.attacks.get_current_move()
        chest=enemy.mesh.get_socket_location('spine_03');head=enemy.mesh.get_socket_location('head')+unreal.Vector(0,0,45)
        bound,extent=enemy.get_actor_bounds(False)
        r=dict(time=t,state=en(ai.combat_state),reason=str(ai.last_transition_reason),exit=str(ai.last_strafe_exit_reason),
            distance=math.dist(xyz(p)[:2],xyz(e)[:2]),player=xyz(p),enemy=xyz(e),player_velocity=xyz(player.get_velocity()),
            player_input=[float(player.move_input.x),float(player.move_input.y)],speed=float(enemy.get_velocity().length()),
            move=move.get_name() if move else None,serial=int(enemy.attacks.attack_serial),source=float(enemy.attacks.get_source_time()),
            ended_move=enemy.attacks.last_ended_move.get_name() if enemy.attacks.last_ended_move else None,end_reason=en(enemy.attacks.last_end_reason),
            movement=en(enemy.character_movement.movement_mode),nav=en(ai.get_move_status()),
            anchor=xyz(enemy.get_focus_point()),head_anchor=xyz(enemy.get_health_bar_point()),
            anchor_error=(player.samurai_camera.get_focus_point()-chest).length() if player.samurai_camera.get_focus_target()==enemy else 0.,
            bar_anchor_error=(enemy.get_health_bar_point()-head).length(),old_bounds_anchor=xyz(bound+unreal.Vector(0,0,min(extent.z*.2,80.))))
        report['frames'].append(r)
        if r['state']=='ORBIT':
            if orbit is None:orbit=dict(start=t,travel=0.,last=xyz(e))
            orbit['travel']+=math.dist(orbit['last'][:2],xyz(e)[:2]);orbit['last']=xyz(e)
            if CASE!='showcase' and neutral_done and stimulus is None and t-orbit['start']>.30:
                stimulus=dict(time=t,distance=r['distance'],orbit_started=orbit['start']);report['stimulus']=stimulus
                key('W' if CASE=='close' else 'S',True)
        elif orbit is not None:
            orbit['end']=t;orbit['duration']=t-orbit['start'];orbit['reason']=r['exit'];report['orbits'].append(orbit)
            if orbit['duration']>=4.90 and orbit['travel']>600:neutral_done=True
            if stimulus and response is None:
                response=dict(time=t,reason=r['exit'],state=r['state'],distance=r['distance']);report['response']=response
            orbit=None
        if response and attack_after is None and r['move']:
            attack_after=dict(time=t,move=r['move'],distance=r['distance'],nav=r['nav']);report['attack_after']=attack_after
            key('W',False);key('S',False)
        if CAPTURE and r['move']=='DA_Boris_LeapSlam' and t-last_capture>=.095:
            f=images/('frame_%05d.png'%len(report['captures']))
            if unreal.SamuraiEnemyAssetLibrary.capture_pie_viewport(pc,str(f)):
                report['captures'].append(dict(time=t,source=r['source'],file=str(f),row=len(report['frames'])-1));last_capture=t
        if (CASE=='showcase' and t>=45) or (attack_after and t-attack_after['time']>=4):validate();return
        if t>70:raise RuntimeError('Required natural orbit/response did not occur')
    except Exception:finish(traceback.format_exc())
handle=unreal.register_slate_post_tick_callback(tick)
