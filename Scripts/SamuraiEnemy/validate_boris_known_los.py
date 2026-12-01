"""Deliberate PIE-only occlusion fixture; not a natural-combat sample.

Only mapped player keys and a temporary owned cube are changed. The cube is
destroyed on every exit; no map, AI, health or character transforms are edited.
"""
import json
import math
import os
import time
import traceback
import unreal

if '-samuraiborisknownlos' not in unreal.SystemLibrary.get_command_line().lower().split():
    raise RuntimeError('Run through RunBorisKnownLOSValidation.ps1 in a dedicated editor.')
MAP = '/Game/SamuraiEnemy/Maps/L_BorisCombatArena'
OUT = os.path.join(unreal.Paths.project_saved_dir(),'CodexEnemy','boris-known-los.json')
report = dict(status='starting',fixture='Intentional temporary BlockAll cube in PIE only; not natural combat',
              frames=[],inputs=[],checks=[])
level = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
editor = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem)
world = pc = player = enemy = ai = wall = None
handle = None
held = set()
stage = 'load'
wall_start = time.monotonic()
previous_time = -1.
lock_release = None
occluded_at = removed_at = None


def enum(v):
    return str(v).split('.')[-1].split(':')[0].strip('<>').upper().replace('_','')


def xyz(v):
    return [float(v.x),float(v.y),float(v.z)]


def now():
    return float(unreal.GameplayStatics.get_time_seconds(world))


def key(name,down):
    if down == (name in held):
        return
    unreal.SystemLibrary.execute_console_command(world,'Input.'+('+key ' if down else '-key ')+name,pc)
    (held.add if down else held.remove)(name)
    report['inputs'].append(dict(time=now(),key=name,pressed=down))


def row():
    p,e = xyz(player.get_actor_location()),xyz(enemy.get_actor_location())
    return dict(time=now(),stage=stage,player=p,enemy=e,distance=math.dist(p[:2],e[:2]),
                actual_los=bool(ai.line_of_sight_to(player)),visible=ai.is_combat_target_visible(),
                encounter=enum(ai.encounter_state),combat=enum(ai.combat_state),reason=str(ai.last_transition_reason),
                last_seen=xyz(ai.last_seen_location),last_seen_time=float(ai.last_seen_time),
                tracks_actor=bool(ai.nav_tracks_actor),nav=enum(ai.get_move_status()),nav_goal=xyz(ai.nav_goal),
                attacking=enemy.attacks.is_attacking(),target_is_player=ai.get_combat_target()==player,
                input_x=float(player.move_input.x),can_move=player.combat.can_move(),
                player_velocity=xyz(player.get_velocity()))


def make_wall(sample):
    global wall
    p,e = sample['player'],sample['enemy']
    yaw = math.degrees(math.atan2(p[1]-e[1],p[0]-e[0]))
    transform = unreal.Transform(location=unreal.Vector((p[0]+e[0])*.5,(p[1]+e[1])*.5,250.),
        rotation=unreal.Rotator(yaw=yaw),scale=unreal.Vector(.4,8.,5.))
    # UE5.8 marks these two UFunctions BlueprintInternalUseOnly, so automatic
    # Python glue omits them. UObject.call_method is the engine's exposed API
    # for reflected methods without glue; the explicit world stays PIE.
    gameplay = unreal.GameplayStatics.get_default_object()
    wall = gameplay.call_method('BeginDeferredActorSpawnFromClass',args=(world,unreal.StaticMeshActor.static_class(),transform,
        unreal.SpawnActorCollisionHandlingMethod.ALWAYS_SPAWN))
    if not wall:
        raise RuntimeError('PIE fixture cube spawn failed')
    wall.static_mesh_component.set_mobility(unreal.ComponentMobility.MOVABLE)
    wall.static_mesh_component.set_static_mesh(unreal.load_asset('/Engine/BasicShapes/Cube'))
    wall.static_mesh_component.set_collision_profile_name('BlockAll')
    gameplay.call_method('FinishSpawningActor',args=(wall,transform))
    report['fixture_spawn'] = dict(time=sample['time'],path=wall.get_path_name(),
        dimensions_cm=[40.,800.,500.],center=xyz(wall.get_actor_location()),before=sample)
    if 'UEDPIE' not in wall.get_path_name():
        raise RuntimeError('Spawned fixture did not belong to a PIE world')


def destroy_wall():
    global wall
    if wall is not None:
        wall.destroy_actor()
        report['fixture_destroyed'] = not unreal.SystemLibrary.is_valid(wall)
        wall = None


def check(value,label,**details):
    report['checks'].append(dict(passed=bool(value),label=label,**details))


def validate():
    rows = report['frames']
    # The sample at removed_at was taken before destroy_wall in that callback.
    blocked = [r for r in rows if occluded_at is not None and occluded_at <= r['time'] <= removed_at]
    stable = [r for r in blocked if r['time'] >= occluded_at+.12]
    recovered = [r for r in rows if r['time'] > removed_at]
    anchor = blocked[0]['last_seen'] if blocked else [0.,0.,0.]
    drift = max((math.dist(r['last_seen'],anchor) for r in stable),default=float('inf'))
    seen_time = blocked[0]['last_seen_time'] if blocked else -1.
    time_drift = max((abs(r['last_seen_time']-seen_time) for r in stable),default=float('inf'))
    travel = math.dist(blocked[0]['player'][:2],blocked[-1]['player'][:2]) if blocked else 0.
    release = next((r['time'] for r in blocked if not r['tracks_actor'] and not r['visible']),None)
    reacquire = next((r['time'] for r in recovered if r['actual_los'] and r['visible'] and r['encounter']=='ENGAGED'),None)
    before = report['fixture_spawn']['before']
    check(before['actual_los'] and before['encounter']=='ENGAGED' and before['combat']=='APPROACH'
          and before['distance']>700.,'Fixture begins only after real sight acquisition and a distant autonomous Approach')
    check(len(stable)>=10 and all(not r['actual_los'] for r in blocked),
          'A real BlockAll wall continuously removes UE line of sight for the intended interval')
    check(release is not None and release-occluded_at<=.12 and all(not r['tracks_actor'] and not r['visible'] for r in stable),
          'Actor-goal pursuit is released within the perception/Think response bound during true occlusion',release_delay=None if release is None else release-occluded_at)
    check(travel>40. and any(r['input_x']>.4 and r['can_move'] for r in blocked),
          'Mapped D is genuinely consumed and moves the hidden player',actual_player_travel=travel)
    check(drift<=1. and time_drift<=.0001,'LastSeen position and timestamp stay frozen while the hidden player moves',
          maximum_drift_cm=drift,maximum_timestamp_drift=time_drift)
    check(reacquire is not None and reacquire-removed_at<=.25,
          'Removing only the owned wall restores actual sight and engagement promptly',reacquire_delay=None if reacquire is None else reacquire-removed_at)
    check(any(r['target_is_player'] and r['actual_los'] and r['encounter']=='ENGAGED'
              and (r['attacking'] or (r['tracks_actor'] and r['nav']=='MOVING')) for r in recovered),
          'The same living player is autonomously pursued or attacked after reacquisition')
    finish()


def finish(error=None):
    global handle
    if handle is not None:
        unreal.unregister_slate_post_tick_callback(handle)
        handle = None
    try:
        if world and pc:
            for name in list(held):
                key(name,False)
    finally:
        destroy_wall()
    if error:
        report['error'] = error
    report['inputs_released'] = not held
    report['failures'] = sum(not c['passed'] for c in report['checks'])
    report['status'] = 'failed' if error or report['failures'] else 'passed'
    report['wall_seconds'] = time.monotonic()-wall_start
    os.makedirs(os.path.dirname(OUT),exist_ok=True)
    with open(OUT,'w',encoding='utf-8') as stream:
        json.dump(report,stream,indent=2)
    level.editor_request_end_play()
    unreal.SystemLibrary.quit_editor()


def tick(delta):
    global stage,world,pc,player,enemy,ai,previous_time,lock_release,occluded_at,removed_at
    try:
        if time.monotonic()-wall_start>155.:
            raise RuntimeError('Dedicated LOS fixture exceeded wall deadline at '+stage)
        if stage=='load':
            current = editor.get_editor_world()
            if (not current or current.get_name()!='L_BorisCombatArena') and not level.load_level(MAP):
                raise RuntimeError('Authored arena missing')
            stage='begin'
            return
        if stage=='begin':
            level.editor_request_begin_play();stage='wait'
            return
        if stage=='wait':
            world=editor.get_game_world()
            if not world:return
            pc,player=unreal.GameplayStatics.get_player_controller(world,0),unreal.GameplayStatics.get_player_pawn(world,0)
            enemies=unreal.GameplayStatics.get_all_actors_of_class(world,unreal.SamuraiEnemyCharacter)
            if not pc or not player or len(enemies)!=1:return
            enemy=enemies[0];ai=enemy.get_controller()
            if not isinstance(ai,unreal.SamuraiEnemyAIController):return
            key('RightMouseButton',True);stage='acquire'
            return
        t=now()
        if t<=previous_time+.00001:return
        previous_time=t
        if t>=.5 and lock_release is None:
            key('MiddleMouseButton',True);lock_release=t+.08
        elif lock_release is not None and t>=lock_release:
            key('MiddleMouseButton',False)
        sample=row();report['frames'].append(sample)
        if stage=='acquire' and sample['encounter']=='ENGAGED' and sample['combat']=='APPROACH' and sample['distance']>700.:
            make_wall(sample);stage='block'
        elif stage=='block' and not sample['actual_los']:
            if occluded_at is None:
                occluded_at=t;report['first_occluded_at']=t;key('D',True)
            elif t-occluded_at>=1.:
                key('D',False);destroy_wall();removed_at=t;report['removed_at']=t;stage='recover'
        elif stage=='recover' and t-removed_at>=2.:
            validate();return
        if t>=15.:
            raise RuntimeError('LOS fixture did not complete within 15 simulated seconds at '+stage)
    except Exception:
        error=traceback.format_exc();unreal.log_error(error);finish(error)


handle=unreal.register_slate_post_tick_callback(tick)
