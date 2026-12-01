"""Rendered navigation + layered pose fixture; real mapped guard and actual montage contacts."""
import json, math, time, traceback
from pathlib import Path
import unreal
assert '-samuraiborismovingvalidate' in unreal.SystemLibrary.get_command_line().lower()
out=Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_saved_dir()))/'CodexEnemy'
images=out/('MovingCombo-'+str(int(time.time())));images.mkdir(exist_ok=True)
report={'rows':[],'checks':[],'captures':[]}
level=unreal.get_editor_subsystem(unreal.LevelEditorSubsystem);editor=unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem)
world=pc=player=enemy=attack=move=ai=None
stage='begin';handle=None;started=time.monotonic();start=0.;last=-1.;captured=set();immersive=False
origin=None;recovery_start=None;recovery_until=None;seen_groups=set()
def xyz(v):return [float(v.x),float(v.y),float(v.z)]
def name(e):return str(e).split('.')[-1].split(':')[0].strip('<>').upper().replace('_','')
def check(v,label,**kw):report['checks'].append(dict(passed=bool(v),label=label,**kw))
def key(k,down):unreal.SystemLibrary.execute_console_command(world,'Input.'+('+key ' if down else '-key ')+k,pc)
def capture(label):
    if label in captured:return
    f=images/(label+'.png')
    if unreal.SamuraiEnemyAssetLibrary.capture_pie_viewport(pc,str(f)):
        captured.add(label);report['captures'].append(dict(label=label,file=str(f),row=len(report['rows'])-1))
def finish(error=None):
    global handle
    if handle is not None:unreal.unregister_slate_post_tick_callback(handle);handle=None
    if world:key('RightMouseButton',False)
    if immersive:unreal.SystemLibrary.execute_console_command(world,'LevelEditor.ToggleImmersive',pc)
    report['error']=error;report['failures']=sum(not c['passed'] for c in report['checks']);report['status']='failed' if error or report['failures'] else 'passed'
    (out/'boris-moving-combo.json').write_text(json.dumps(report,indent=2),encoding='utf-8')
    level.editor_request_end_play();unreal.SystemLibrary.quit_editor()
def validate():
    rows=report['rows'];playing=[r for r in rows if r['source']>=0]
    walking=[r for r in playing if r['speed']>60 and r['source']>.15]
    check(len(walking)>20 and max(r['jog_weight'] for r in walking)>.9,'Lower body continues real navigation jog during upper-body montage',samples=len(walking))
    check(max(math.dist(r['enemy'][:2],origin[:2]) for r in playing)>350,'Combo physically closes over 3.5m from the current pounce trigger band')
    check(max(r['source'] for r in playing)>5.7 and attack.completed_attack_count==1,'All ten timed swings complete naturally')
    left_hits=[g for g in seen_groups if int(g.removeprefix('Flurry'))%2==1];right_hits=[g for g in seen_groups if int(g.removeprefix('Flurry'))%2==0]
    check(attack.contact_count>=5 and left_hits and right_hits and player.combat.block_hit_count==attack.contact_count,'Both claws make independent real blockable contacts while advancing',groups=sorted(seen_groups),contacts=int(attack.contact_count))
    check(player.combat_attributes.get_editor_property('health').get_editor_property('current_value')==100,'Held guard absorbs the entire advancing combo')
    recovery=[r for r in rows if r['state']=='RECOVER']
    check(recovery and any(r['speed']>60 and r['tactic']=='ORBIT' for r in recovery),'Post-combo waiting time now contains actual orbit locomotion')
    expected=float(move.post_attack_recovery_seconds+enemy.config.between_attacks)
    check(recovery_until is not None and abs((recovery_until-recovery_start)-expected)<.08,'Recovery movement preserves the original cooldown duration',expected=expected,actual=None if recovery_until is None else recovery_until-recovery_start)
    check({'Advance','Close','Recovery'}.issubset(captured),'Advance, close-range exchange and recovery orbit are captured')
    finish()
def tick(dt):
    global world,pc,player,enemy,attack,move,ai,stage,start,last,origin,immersive,recovery_start,recovery_until
    try:
        if time.monotonic()-started>160:raise RuntimeError('Timeout '+stage)
        if stage=='begin':level.editor_request_begin_play();stage='wait';return
        if stage=='wait':
            world=editor.get_game_world()
            if not world:return
            player=unreal.GameplayStatics.get_player_pawn(world,0);pc=unreal.GameplayStatics.get_player_controller(world,0)
            enemies=unreal.GameplayStatics.get_all_actors_of_class(world,unreal.SamuraiEnemyCharacter)
            if not pc or not player or len(enemies)!=1:return
            enemy=enemies[0];enemy.set_ai_enabled(False);attack=enemy.attacks;ai=enemy.get_controller()
            move=unreal.load_asset('/Game/SamuraiEnemy/Boris/DA_Boris_MarchingFlurry')
            # Fixture-only in-memory selection constraint; never save the asset.
            enemy.config.set_editor_property('moves',[move]);move.set_editor_property('cooldown',999.)
            e=enemy.get_actor_location();p=player.get_actor_location()
            player.set_actor_location(unreal.Vector(e.x-600,e.y,p.z),False,True)
            player.set_actor_rotation(unreal.Rotator(yaw=0),True);enemy.set_actor_rotation(unreal.Rotator(yaw=180),True)
            pc.set_control_rotation(unreal.Rotator(pitch=-8,yaw=0))
            if pc.get_viewport_size()[1]<400:unreal.SystemLibrary.execute_console_command(world,'LevelEditor.ToggleImmersive',pc);immersive=True
            key('RightMouseButton',True);start=float(unreal.GameplayStatics.get_time_seconds(world));stage='settle';return
        t=float(unreal.GameplayStatics.get_time_seconds(world))
        if t<=last:return
        last=t
        if stage=='settle':
            if t-start<1:return
            origin=xyz(enemy.get_actor_location());enemy.set_ai_enabled(True)
            check(enemy.try_start_move(move,player),'Starts rootless upper-body combo from 600cm')
            check(attack.get_parry_window_count()==10,'Ten independently editable precision windows')
            for i in range(10):
                a,b=attack.get_parry_window_bounds(False,i),attack.get_parry_window_bounds(True,i)
                check(a is not None and b is not None and abs((b[-1]-b[-2])-1.5*(a[-1]-a[-2]))<.00001,'Tap window remains 1.5x precision for strike '+str(i+1))
            start=t;stage='play';return
        anim=enemy.mesh.get_anim_instance()
        row=dict(time=t-start,source=float(attack.get_source_time()),enemy=xyz(enemy.get_actor_location()),player=xyz(player.get_actor_location()),
            speed=float(enemy.get_velocity().length()),jog_weight=float(anim.current_jog_weight),gait=float(anim.normalized_gait_phase),
            state=name(enemy.state),tactic=name(ai.combat_state),contacts=int(attack.contact_count),
            hand_l=xyz(enemy.mesh.get_socket_location('hand_l')),hand_r=xyz(enemy.mesh.get_socket_location('hand_r')),
            foot_l=xyz(enemy.mesh.get_socket_location('foot_l')),foot_r=xyz(enemy.mesh.get_socket_location('foot_r')))
        report['rows'].append(row)
        if row['contacts']:seen_groups.add(str(attack.last_contact_group))
        if row['source']>.65 and row['speed']>100:capture('Advance')
        if row['contacts']>=2:capture('Close')
        if row['state']=='RECOVER':
            if recovery_start is None:recovery_start=t;recovery_until=float(enemy.attack_recovery_until)
            if row['speed']>80:capture('Recovery')
        if t-start>7.6:validate()
    except Exception:finish(traceback.format_exc())
handle=unreal.register_slate_post_tick_callback(tick)
