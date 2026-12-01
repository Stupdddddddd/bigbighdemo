"""Isolated rendered contact fixtures: real montage, sweeps and mapped input; no forged defense/hit callbacks."""
import json,math,time,traceback
from pathlib import Path
import unreal
flags=unreal.SystemLibrary.get_command_line().lower().split()
assert '-samuraiborisslamvalidate' in flags
CASE=next(a.split('=')[1] for a in flags if a.startswith('-slamcase='))
out=Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_saved_dir()))/'CodexEnemy'
images=out/('ExchangeSlam-'+CASE+'-'+str(int(time.time())));images.mkdir(exist_ok=True)
report={'case':CASE,'fixture':'Authored arena, AI disabled and 160cm starting stance; real montage and mapped defense inputs','rows':[],'checks':[],'captures':[]}
level=unreal.get_editor_subsystem(unreal.LevelEditorSubsystem);editor=unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem)
world=pc=player=enemy=attacks=combat=feedback=move=None
stage='begin';held=set();handle=None;started=time.monotonic();start_time=0.;setup_time=0.;last_time=-1.;pressed=False;immersive=False
captures=set();contact_position=None;contact_time=None;enemy_origin=None;ground_seen_at=None
def xyz(p):return [float(p.x),float(p.y),float(p.z)]
def en(v):return str(v).split('.')[-1].split(':')[0].strip('<>').upper().replace('_','')
def key(k,down):
    if (k in held)==down:return
    unreal.SystemLibrary.execute_console_command(world,'Input.'+('+key ' if down else '-key ')+k,pc)
    (held.add if down else held.remove)(k)
def check(ok,label,**kw):report['checks'].append(dict(passed=bool(ok),label=label,**kw))
def capture(label):
    if label in captures:return
    f=images/(label+'.png')
    if unreal.SamuraiEnemyAssetLibrary.capture_pie_viewport(pc,str(f)):
        captures.add(label);report['captures'].append(dict(label=label,file=str(f),row=len(report['rows'])-1))
def finish(error=None):
    global handle
    if handle is not None:unreal.unregister_slate_post_tick_callback(handle);handle=None
    for k in list(held):key(k,False)
    if immersive:unreal.SystemLibrary.execute_console_command(world,'LevelEditor.ToggleImmersive',pc)
    report['error']=error;report['failures']=sum(not c['passed'] for c in report['checks']);report['status']='failed' if error or report['failures'] else 'passed'
    (out/('boris-exchange-slam-'+CASE+'.json')).write_text(json.dumps(report,indent=2),encoding='utf-8')
    level.editor_request_end_play();unreal.SystemLibrary.quit_editor()
def validate():
    rows=report['rows'];last=rows[-1]
    check(last['contacts']==1,'Exactly one physical fist-triggered radial contact')
    check(max(r['focus_error'] for r in rows)<.01,'Landing particles never shift the bone lock anchor')
    check(not feedback.is_incoming_knockdown_active() and not attacks.is_attacking(),'Reaction and attack execution clean up')
    if CASE in ['damage','block']:
        check(last['ground']==1,'Exactly one floor-confirmed ground impact')
        check(last['effects']==1,'A real particle component was spawned; appearance requires the captured frame review')
        check(last['sounds']==1 and any(r['audio'] for r in rows),'Heavy spatial audio actually plays')
        check(last['camera_ground']==1 and any(r['camera_offset']>.1 for r in rows if r['ground']),'Short ground camera impulse is actually evaluated')
        check(last['camera_offset']<.01,'Camera impulse fully settles')
        check('Landing' in captures,'Floor impact captured')
    else:check(last['ground']==last['effects']==last['sounds']==1,'Deflection occurs on the same physical ground contact; exactly one ground effect and sound')
    point=xyz(attacks.last_ground_impact_point);fist=xyz(attacks.last_ground_fist_point)
    check(math.dist(point[:2],fist[:2])<.01 and -25 < fist[2]-point[2] <= 12.1,'Ground feedback anchors directly under the evaluated fist at actual contact',point=point,fist=fist)
    check(1.23 <= attacks.last_ground_impact_source_time <= 1.43,'Impact occurs during the armed downstroke',source=float(attacks.last_ground_impact_source_time))
    if CASE=='damage':
        check(last['health']==70 and last['knockdowns']==last['landings']==last['getups']==last['finished']==1,'Unguarded hit deals 30 and completes airborne, down, get-up')
        check(max(r['player'][2] for r in rows)-rows[0]['player'][2]>150,'Player is powerfully launched above the floor')
        travel=max(math.dist(r['player'][:2],contact_position[:2]) for r in rows)
        check(travel>300,'Heavy slam physically throws the player over three metres radially',travel_cm=travel)
        check(feedback.get_knockdown_air_braking_scale()==1.,'Ordinary air braking is restored after landing and recovery')
        moved=next((r for r in rows if r['knockdown']=='AIRBORNE' and math.dist(r['player'][:2],contact_position[:2])>40),None)
        if moved:
            away=[contact_position[i]-point[i] for i in range(2)];delta=[moved['player'][i]-contact_position[i] for i in range(2)]
            dot=sum(a*b for a,b in zip(away,delta))/(math.hypot(*away)*math.hypot(*delta))
            check(dot>.98,'Launch is radial from the fist centre',direction_dot=dot)
        check({'Air','Down','GetUp'}.issubset(captures),'All three reaction poses captured')
    elif CASE=='block':
        retreat=max(math.dist(r['player'][:2],contact_position[:2]) for r in rows)
        check(last['health']==100 and last['blocks']==1 and last['knockdowns']==0,'Held guard preserves health and never launches player')
        check(240<retreat<260,'Block physically moves player approximately 2.5 metres',retreat_cm=retreat)
    elif CASE=='tap':
        check(last['health']==100 and last['taps']==1 and last['precision']==0,'Fresh right guard confirms Tap only')
        check(any(r['recoil_pose'] for r in rows) and 'Recoil' in captures,'Slam-specific recoil montage is visible')
        check(max(math.dist(r['enemy'][:2],enemy_origin[:2]) for r in rows)>30,'Boris visibly recoils after deflection')
    else:
        check(last['health']==100 and last['precision']==1 and last['taps']==0,'Held right plus left confirms precision only')
        check(any(r['enemy_reaction'] for r in rows) and 'Precision' in captures,'Precision keeps its existing stagger/counter presentation')
    finish()
def tick(dt):
    global stage,world,pc,player,enemy,attacks,combat,feedback,move,start_time,setup_time,last_time,pressed,immersive,contact_position,contact_time,enemy_origin,ground_seen_at
    try:
        if time.monotonic()-started>150:raise RuntimeError('Fixture timed out '+stage)
        if stage=='begin':level.editor_request_begin_play();stage='wait';return
        if stage=='wait':
            world=editor.get_game_world()
            if not world:return
            pc=unreal.GameplayStatics.get_player_controller(world,0);player=unreal.GameplayStatics.get_player_pawn(world,0)
            enemies=unreal.GameplayStatics.get_all_actors_of_class(world,unreal.SamuraiEnemyCharacter)
            if not pc or not player or len(enemies)!=1:return
            enemy=enemies[0];enemy.set_ai_enabled(False);attacks=enemy.attacks;combat=player.combat;feedback=player.incoming_hit_feedback
            move=unreal.load_asset('/Game/SamuraiEnemy/Boris/DA_Boris_LeapSlam')
            p=player.get_actor_location();e=enemy.get_actor_location()
            enemy.set_actor_rotation(unreal.Rotator(pitch=0,yaw=180,roll=0),True)
            player.set_actor_location(unreal.Vector(e.x-160,e.y,p.z),False,True)
            player.set_actor_rotation(unreal.Rotator(pitch=0,yaw=0,roll=0),True)
            pc.set_control_rotation(unreal.Rotator(pitch=-8,yaw=0,roll=0))
            if pc.get_viewport_size()[1]<400:unreal.SystemLibrary.execute_console_command(world,'LevelEditor.ToggleImmersive',pc);immersive=True
            if CASE in ['block','precision']:key('RightMouseButton',True)
            setup_time=float(unreal.GameplayStatics.get_time_seconds(world));stage='settle';return
        t=float(unreal.GameplayStatics.get_time_seconds(world))
        if t<=last_time:return
        last_time=t
        if stage=='settle':
            key('MiddleMouseButton',.2<t-setup_time<.35)
            if t-setup_time<1.:return
            enemy_origin=xyz(enemy.get_actor_location())
            check(enemy.try_start_move(move,player),'Starts the real full Ultimate montage');start_time=t;stage='play';return
        source=float(attacks.get_source_time())
        if not pressed and source>= (1.01 if CASE=='tap' else 1.04) and CASE in ['tap','precision']:
            key('RightMouseButton' if CASE=='tap' else 'LeftMouseButton',True);pressed=True
        if pressed and attacks.contact_count>0:key('LeftMouseButton',False)
        if attacks.contact_count and contact_position is None:contact_position=xyz(player.get_actor_location());contact_time=t
        camera=player.samurai_camera
        row=dict(time=t-start_time,source=source,player=xyz(player.get_actor_location()),enemy=xyz(enemy.get_actor_location()),
            health=float(player.combat_attributes.get_editor_property('health').get_editor_property('current_value')),
            contacts=int(attacks.contact_count),ground=int(attacks.ground_impact_count),effects=int(attacks.ground_effect_spawn_count),sounds=int(attacks.ground_sound_play_count),
            audio=bool(attacks.ground_audio and attacks.ground_audio.is_playing()),
            camera_ground=int(camera.enemy_ground_impact_count),camera_offset=float(camera.combat_impulse_offset.length()),
            focus_error=(camera.get_focus_point()-enemy.mesh.get_socket_location('spine_03')).length() if camera.get_focus_target()==enemy else 0,
            blocks=int(combat.block_hit_count),taps=int(combat.tap_parry_count),precision=int(combat.precision_defense_count),
            knockdowns=int(feedback.knockdown_count),landings=int(feedback.knockdown_landing_count),getups=int(feedback.knockdown_get_up_count),finished=int(feedback.knockdown_finished_count),
            knockdown=en(feedback.knockdown_state),recoil_pose=enemy.mesh.get_anim_instance().montage_is_playing(move.tap_parry_reaction_montage),
            enemy_reaction=en(enemy.state) in ['STAGGER','AIRBORNE'])
        report['rows'].append(row)
        if row['ground'] and ground_seen_at is None:ground_seen_at=t
        if ground_seen_at and t-ground_seen_at>=.05:capture('Landing')
        if CASE=='damage':
            # Let the first floor burst render before a blocking screenshot readback.
            if 'Landing' in captures and ground_seen_at and t-ground_seen_at>.12 and row['knockdown']=='AIRBORNE' and row['player'][2]>190:capture('Air')
            if row['knockdown']=='GROUNDED':capture('Down')
            if row['knockdown']=='GETTINGUP':capture('GetUp')
        if CASE=='block' and row['blocks'] and row['time']>1.8:capture('GuardRetreat')
        if CASE=='tap' and row['taps'] and row['recoil_pose']:
            if t-contact_time>=.035:capture('Deflect')
            if t-contact_time>=.30:capture('Recoil')
        if CASE=='precision' and row['precision'] and row['enemy_reaction'] and t-contact_time>=.15:capture('Precision')
        if t-start_time>7:validate()
    except Exception:finish(traceback.format_exc())
handle=unreal.register_slate_post_tick_callback(tick)
