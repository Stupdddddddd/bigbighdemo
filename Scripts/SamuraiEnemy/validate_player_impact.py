"""Real PIE enemy contacts and physics; public action requests exercise the same input arbiter.
Each scenario starts a fresh PIE world. No damage, defense, landing or reaction is injected.
"""
import json,math,time,traceback
from pathlib import Path
import unreal
flags=unreal.SystemLibrary.get_command_line().lower().split()
assert '-samuraiplayerimpactvalidate' in flags
CASES=next((s.split('=',1)[1].split('+') for s in flags if s.startswith('-impactcases=')),
    ['light_idle','light_dodge','light_attack','light_block','light_jump','light_skill','light_move','light_parry','light_combo','light_wall',
     'ground_dodge','ground_attack','ground_block','ground_jump','ground_skill','ground_move',
     'air_dodge_early','air_dodge','air_attack','air_block','air_skill','air_move','air_jump',
     'recoil_dodge','recoil_attack','recoil_jump','recoil_skill','recoil_block','recoil_parry','slam_recoil_dodge','strong_recoil_dodge',
     'block_move','block_release_move','block_lock','block_chain','block_chain_lock','block_counter','slam_track'])
out=Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_saved_dir()))/'CodexEnemy'
images=out/'PlayerImpact';images.mkdir(exist_ok=True)
report={'cases':[],'checks':[],'captures':[]};index=0;stage='begin';handle=None;started=time.monotonic();last=-1.
level=unreal.get_editor_subsystem(unreal.LevelEditorSubsystem);editor=unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem)
world=pc=player=enemy=attack=combat=feedback=camera=move=None
data={};keys={};start=0.;setup=0.;contact_at=None;land_at=None;requested_at=None;cancel_at=None;request_ok=None;case=''
def xyz(v):return [float(v.x),float(v.y),float(v.z)]
def projected_bodies():
    manager=unreal.GameplayStatics.get_player_camera_manager(world,0)
    origin=manager.get_camera_location();rot=manager.get_camera_rotation()
    forward=xyz(unreal.MathLibrary.get_forward_vector(rot));right=xyz(unreal.MathLibrary.get_right_vector(rot));up=xyz(unreal.MathLibrary.get_up_vector(rot))
    width,height=pc.get_viewport_size();tan_h=math.tan(math.radians(manager.get_fov_angle()*.5));tan_v=tan_h/(width/height)
    result=[]
    for subject in (player,enemy):
        for bone in ('head','hand_l','hand_r','foot_l','foot_r'):
            delta=xyz(subject.mesh.get_socket_location(bone)-origin)
            dot=lambda axis:sum(a*b for a,b in zip(delta,axis))
            depth=dot(forward)
            result.append([dot(right)/max(.001,depth*tan_h),dot(up)/max(.001,depth*tan_v),depth])
    return result
def name(e):return str(e).split('.')[-1].split(':')[0].strip('<>').upper().replace('_','')
def check(v,label,**kw):report['checks'].append(dict(case=case,passed=bool(v),label=label,**kw))
def key(k,down):
    if keys.get(k,False)==down:return
    keys[k]=down;unreal.SystemLibrary.execute_console_command(world,'Input.'+('+key ' if down else '-key ')+k,pc)
def capture(label):
    label=case+'_'+label
    if any(c['label']==label for c in report['captures']):return
    f=images/(label+'.png')
    if unreal.SamuraiEnemyAssetLibrary.capture_pie_viewport(pc,str(f)):report['captures'].append(dict(label=label,file=str(f)))
def finish(error=None):
    global handle
    if handle is not None:unreal.unregister_slate_post_tick_callback(handle);handle=None
    report.update(error=error,failures=sum(not c['passed'] for c in report['checks']))
    report['status']='failed' if error or report['failures'] else 'passed'
    (out/'player-impact-validation.json').write_text(json.dumps(report,indent=2),encoding='utf-8')
    level.editor_request_end_play();unreal.SystemLibrary.quit_editor()
def end_case():
    global index,stage,world
    if case.startswith('reach_'):move.set_editor_property('hit_radius_padding',data.pop('original_padding'))
    if case=='strong_recoil_dodge':move.set_editor_property('knocks_player_down',data.pop('original_knockdown'))
    if case in ('block_chain','block_chain_lock','block_counter','light_combo'):
        enemy.config.set_editor_property('moves',data.pop('original_moves'))
        move.set_editor_property('cooldown',data.pop('original_cooldown'))
    data.update(request_ok=request_ok,contact_at=contact_at,land_at=land_at,requested_at=requested_at,cancel_at=cancel_at)
    report['cases'].append(data)
    (out/'player-impact-validation.json').write_text(json.dumps(dict(report,status='running'),indent=2),encoding='utf-8')
    unreal.log('PLAYER_IMPACT_CASE_DONE '+case)
    for k in list(keys):key(k,False)
    player.set_movement_input(unreal.Vector2D(0,0))
    level.editor_request_end_play();index+=1;stage='wait_stop';world=None
def request(suffix):
    if suffix=='move':player.set_movement_input(unreal.Vector2D(0,1));return True
    if suffix=='attack':return combat.request_light_attack()
    if suffix=='parry' and case=='light_parry':
        combat.request_action(unreal.SamuraiActionId.BLOCK)
        return combat.request_light_attack()
    action={'dodge':unreal.SamuraiActionId.DODGE,'block':unreal.SamuraiActionId.BLOCK,
            'jump':unreal.SamuraiActionId.JUMP,'skill':unreal.SamuraiActionId.SKILL,'parry':unreal.SamuraiActionId.PARRY}[suffix]
    return combat.request_action(action,unreal.Vector(-1,0,0))
def validate():
    rows=data['rows'];lastrow=rows[-1]
    check(attack.attack_serial==1,'One real authored enemy attack')
    hud=pc.get_hud();width,height=pc.get_viewport_size()
    check(abs(float(hud.player_health_fraction)-lastrow['health']/100)<.001,'Player health bar follows the real GAS health attribute')
    pos=hud.player_health_panel_position;size=hud.player_health_panel_size
    check(0<=pos.x<40 and pos.y>height*.7 and pos.x+size.x<=width and pos.y+size.y<=height,'Health bar remains inside the bottom-left viewport corner')
    if case.startswith('light_'):
        check(feedback.light_hit_reaction_count>=1 and data.get('observed_light',False),'Actual damage plays the full-body light reaction')
        check(feedback.strong_hit_reaction_count==0 and feedback.knockdown_count==0,'Ordinary hit remains distinct from heavy stun and knockdown')
        check(data.get('observed_light_pose',False),'Light-hit montage is evaluated on the player mesh')
        check(feedback.light_hit_recoil_count>=1,'Actual grounded damage starts swept physical recoil')
        protected=[r for r in rows if r['light_recoil']]
        check(protected and all(not r['can_move'] and r['action']=='NONE' for r in protected),'No locomotion, attack, dodge, jump or defense takes over during light recoil')
        check(feedback.receiver_hit_stop_count>=1 and feedback.receiver_hit_stop_count==feedback.receiver_hit_stop_restore_count and not feedback.receiver_hit_stop_active,'Receiver reaction montage slows and restores without leaving a stale rate')
        check(any(r['receiver_pause'] and 0<r['receiver_rate']<.2 for r in rows),'Receiver hit pause is observable on the actual montage instance')
        check(any(r['hit_pause'] for r in rows) and feedback.hit_stop_count==feedback.hit_stop_restore_count,'Attacker hit pause is observable and completely restores')
        check(max(r['shake_cm'] for r in rows)>1.4 and camera.incoming_hit_feedback_count>=1,'Real damage produces a clear bounded camera impulse')
        check(max(r['visuals'] for r in rows)>0 and feedback.sound_request_count>=1,'Confirmed contact triggers visible impact particles and sound')
        if '-samuraiimpactaudiovalidate' in flags:
            check(any(r['audio'] for r in rows),'The impact actually plays through the live audio device')
        if case in ('light_idle','light_combo','light_wall'):
            check(not feedback.light_hit_reaction_active and feedback.light_hit_cancel_count==0,'Without a new action the complete light reaction finishes naturally')
            length=move.player_light_hit_montage.sequence_length
            check(max(r['light_position'] for r in rows)>=length-.07,'The full source reaction reaches its authored tail, not a trimmed torso twitch')
            if case=='light_combo':check(feedback.light_hit_reaction_count>=3,'Moving combo pursues the recoiling player and makes repeated real contacts')
            elif case=='light_wall':check(10<data.get('light_retreat',0)<60,'Capsule sweep truncates recoil against a real wall without tunnelling',distance=data.get('light_retreat'))
            else:check(abs(data.get('light_retreat',0)-100)<8,'Unopposed light recoil visibly displaces the capsule by one metre',distance=data.get('light_retreat'))
        else:
            check(request_ok and feedback.light_hit_cancel_count==1,'One buffered action resumes after protected recoil')
            end=data.get('light_recoil_end')
            check(end is not None and cancel_at is not None and end<=cancel_at<=end+.12,'Pre-input resolves only after recoil, without a second press',end=end,resumed=cancel_at)
            check(cancel_at is not None and cancel_at-requested_at>=.30,'No action prematurely truncates the pushback')
            check(abs(data.get('light_retreat',0)-100)<15,'Queued input preserves the complete physical retreat',distance=data.get('light_retreat'))
    elif case.startswith('reach_'):
        check(attack.contact_count<=1,'Expanded geometry still consumes each hit group only once')
        if 'far' in case:check(attack.contact_count==0,'A clearly out-of-reach attack still misses')
        if 'wall' in case:check(attack.contact_count==0,'Expanded fist volume still cannot damage through a real wall')
        data['contacts']=int(attack.contact_count)
    elif case.startswith('ground_'):
        check(feedback.knockdown_count==1 and feedback.knockdown_landing_count==1 and land_at is not None,'Actual launch and CMC landing precede grounded cancellation')
        check(request_ok and feedback.knockdown_cancel_count==1,'Grounded reaction is cancelled by the requested action')
        delay=None if cancel_at is None else cancel_at-land_at
        if case=='ground_dodge':check(delay is not None and delay<.055,'Dodge cancels immediately at the grounded input',delay=delay)
        else:check(delay is not None and .14<=delay<=.31,'Other inputs wait for the short landing protection, then resolve without a second press',delay=delay)
        check(not feedback.is_incoming_knockdown_active(),'No orphan down/get-up animation remains')
    elif case.startswith('air_'):
        check(feedback.knockdown_count==1 and data.get('requested_airborne',False),'Requested recovery during real launched airborne state')
        check(request_ok and feedback.knockdown_cancel_count==1 and feedback.knockdown_landing_count==1,'Buffered airborne input is consumed only after real CMC landing')
        airborne=[r for r in rows if r['knockdown']=='AIRBORNE']
        check(airborne and all(r['action']=='NONE' for r in airborne),'No input replaces the airborne hit reaction')
        check(cancel_at is not None and land_at is not None and cancel_at>=land_at,'Recovery never precedes landing')
        delay=None if cancel_at is None or land_at is None else cancel_at-land_at
        if case.startswith('air_dodge'):
            check(delay is not None and delay<.065,'Pre-input dodge resolves immediately after landing')
            check(abs(data.get('recovery_blend',0)-.14)<.001,'Recovery dodge uses a short eased pose blend without delaying gameplay')
            check(abs(data.get('cancel_height',999))<3,'Dodge recovery begins on the ground')
            check(any(r['action']=='DODGE' and r['phase']=='ACTIVE' for r in rows),'Recovery reaches the original dodge active phase')
        else:check(delay is not None and .14<=delay<=.32,'Other queued actions retain the short grounded protection',delay=delay)
        check(not feedback.is_incoming_knockdown_active(),'Recovery releases the land/down/get-up presentation')
        check(not lastrow['falling'],'Ordinary CMC gravity lands the recovered character')
    elif 'recoil_' in case:
        check(request_ok and data.get('recoil_end_at') is not None,'Recoil accepts one buffered action request')
        locked=[r for r in rows if r['locked_recoil'] and requested_at is not None and r['time']>=requested_at]
        check(locked and all(r['serial']==data['recoil_serial'] for r in locked),'No new gameplay action starts while physical recoil owns the player')
        check(data.get('resumed_at') is not None and 0<=data['resumed_at']-data['recoil_end_at']<.12,'Buffered action resolves once recoil finishes without a second press')
        if case!='strong_recoil_dodge':
            expected=float(move.block_recoil_distance)
            check(abs(data.get('recoil_end_retreat',0)-expected)<6,'Recoil completes its authored distance before the buffered action',distance=data.get('recoil_end_retreat'))
        else:check(feedback.strong_hit_reaction_count==1 and not feedback.strong_hit_reaction_active,'Strong recoil also releases its buffered action naturally')
        if case=='recoil_block':check(data.get('buffered_tap_seen',False),'A fresh queued right press starts its tap window after the recoil')
    elif case.startswith('block_'):
        check(combat.block_hit_count>=(5 if case in ('block_chain','block_chain_lock') else (2 if case=='block_counter' else 1)) and combat.tap_parry_count==0 and lastrow['health']==100,'Ordinary blocks without tap or damage',blocks=int(combat.block_hit_count))
        if case not in ('block_chain','block_chain_lock','block_counter','light_combo'):check(abs(data.get('recoil_end_retreat',0)-float(move.block_recoil_distance))<8,'Forward movement cannot shorten the authored recoil',retreat=data.get('recoil_end_retreat'))
        check(any(r['recoil'] and not r['can_move'] for r in rows),'Normal movement stays locked while the swept recoil owns velocity')
        check(15<max(r['guard_push'] for r in rows)<=22.01 and max(r['guard_weight'] for r in rows)>.75,'Guard contact produces the smaller bounded camera push-in')
        close=[r for r in rows if r['guard_weight']>.8]
        check(close and any(r['guard_frame'][2]<-1 for r in close),'Smoothed composition gently shifts toward the player chest')
        if case in ('block_lock','block_chain_lock'):
            check(camera.get_focus_target()==enemy and max(abs(r['control_yaw']-r['view_yaw']) for r in rows)<.01,'Locked guard preserves target and uses normal focus tracking without an extra control-rotation offset')
        elif case!='block_counter':check(max(abs(r['control_yaw']) for r in rows)<.1,'Free guard presentation never steers control yaw')
        check(lastrow['guard_weight']==0 and not combat.is_block_recoil_active(),'Camera and recoil settle completely')
        rates=[abs(b['guard_push']-a['guard_push'])/(b['time']-a['time']) for a,b in zip(rows,rows[1:])]
        frame_rates=[math.dist(a['guard_frame'],b['guard_frame'])/(b['time']-a['time']) for a,b in zip(rows,rows[1:])]
        check(max(rates)<200,'Push-in speed remains smooth on entry, exit and retrigger',max_cm_per_second=max(rates))
        check(max(frame_rates)<65,'Guard framing does not jump with raw capsule recoil',max_cm_per_second=max(frame_rates))
        check(all(math.isfinite(v) for r in rows for v in r['eye']),'Rendered camera transform remains finite')
        if case in ('block_chain','block_chain_lock'):check(attack.completed_attack_count==1 and camera.guard_impact_count>=5,'Repeated real combo impacts retrigger continuous framing')
        if case in ('block_chain','block_chain_lock'):
            stable=[r for r in rows if r['blocks']>=2 and 0<=r['source']<5.8]
            spread=max(r['guard_push'] for r in stable)-min(r['guard_push'] for r in stable) if stable else 999
            check(stable and spread<.8,'Continuous blocks hold one stable push-in without a pulse per hit',spread_cm=spread)
        framed=[p for r in rows if r['guard_weight']>.95 and r['time']>contact_at+.3 and r['source']>=0 for p in r['bodies']]
        if case!='block_counter':check(framed and all(p[2]>0 and abs(p[0])<1 and abs(p[1])<1 for p in framed),'Player and Boris attack silhouettes remain in the rendered frame',max_edge=max((max(abs(p[0]),abs(p[1])) for p in framed),default=999))
        if case=='block_counter':check(combat.precision_defense_count==1 and combat.counter_skill_count==1,'Real ordinary guard hands off to left precision and Counter')
    else:
        tracking=[r for r in rows if r['source']>=.2 and r['source']<=1.15]
        check(max(abs(r['enemy'][1]-data['enemy_start'][1]) for r in tracking)>70,'Slam physically follows the moving target during flight')
        check(max(r['enemy'][2]-data['enemy_start'][2] for r in rows)>220,'Authored vertical jump remains intact')
        locked=[r for r in rows if r['committed'] and r['source']>=.95]
        check(len(locked)>3 and max(math.dist(r['tracked'],locked[0]['tracked']) for r in locked)<.01,'Late target motion cannot redirect the committed slam')
        check(attack.ground_impact_count==1 and 1.23<=attack.last_ground_impact_source_time<=1.43,'Fist-floor contact still triggers exactly one impact at the correct source pose')
        check(math.dist(xyz(attack.last_ground_impact_point)[:2],xyz(attack.last_ground_fist_point)[:2])<.01,'Ground VFX and gameplay remain centred under the fist')
        check(attack.aerial_tracking_distance<=450.1 and attack.completed_attack_count==1,'Horizontal correction is bounded and the full slam completes')
        check(any(r['target_ignored'] for r in tracking) and not lastrow['target_ignored'],'Aerial target collision exception is scoped to this attack and restored')
    end_case()
def tick(dt):
    global world,pc,player,enemy,attack,combat,feedback,camera,move,stage,start,setup,last,index,data,keys,case,contact_at,land_at,requested_at,cancel_at,request_ok
    try:
        if time.monotonic()-started>300:raise RuntimeError('Timeout '+case+' '+stage)
        if stage=='wait_stop':
            if editor.get_game_world():return
            if index>=len(CASES):finish();return
            stage='begin';return
        if stage=='begin':level.editor_request_begin_play();stage='wait';return
        if stage=='wait':
            world=editor.get_game_world()
            if not world:return
            pc=unreal.GameplayStatics.get_player_controller(world,0);player=unreal.GameplayStatics.get_player_pawn(world,0)
            enemies=unreal.GameplayStatics.get_all_actors_of_class(world,unreal.SamuraiEnemyCharacter)
            if not pc or not player or len(enemies)!=1:return
            case=CASES[index];data={'case':case,'rows':[]};keys={};last=-1.
            contact_at=land_at=requested_at=cancel_at=request_ok=None
            enemy=enemies[0];enemy.set_ai_enabled(False);attack=enemy.attacks;combat=player.combat;feedback=player.incoming_hit_feedback;camera=player.samurai_camera
            move_name='LeapSlam' if case.startswith(('ground_','air_')) or case in ('slam_track','slam_recoil_dodge','strong_recoil_dodge') else ('MarchingFlurry' if case in ('block_chain','block_chain_lock','block_counter','light_combo') else 'Probe')
            move=unreal.load_asset('/Game/SamuraiEnemy/Boris/DA_Boris_'+move_name)
            e=enemy.get_actor_location();p=player.get_actor_location();distance=112 if case in ('block_chain','block_chain_lock','block_counter','light_combo') else 160
            if case.startswith('reach_'):
                distance=500 if 'far' in case else (160 if 'wall' in case else float(case.split('_')[1]))
                data['original_padding']=float(move.hit_radius_padding)
                move.set_editor_property('hit_radius_padding',0. if case.endswith('base') else 20.)
            if case=='strong_recoil_dodge':
                # Exercise the configured grounded-recoil route with the real
                # sweep/animation; restore the unsaved flag at the end of PIE.
                data['original_knockdown']=bool(move.knocks_player_down)
                assert move.impact_reaction_montage,'The fixture requires an authored grounded reaction montage'
                move.set_editor_property('knocks_player_down',False)
            if case in ('block_chain','block_chain_lock','block_counter','light_combo'):
                data['original_moves']=list(enemy.config.moves);data['original_cooldown']=float(move.cooldown)
                enemy.config.set_editor_property('moves',[move]);move.set_editor_property('cooldown',999.)
            player.set_actor_location(unreal.Vector(e.x-distance,e.y,p.z),False,True)
            if case in ('light_wall','reach_wall'):
                transform=unreal.Transform(location=player.get_actor_location()+unreal.Vector(80 if case=='reach_wall' else -80,0,0),scale=unreal.Vector(.15,3,2.5))
                gameplay=unreal.GameplayStatics.get_default_object()
                wall=gameplay.call_method('BeginDeferredActorSpawnFromClass',args=(world,unreal.StaticMeshActor.static_class(),transform,unreal.SpawnActorCollisionHandlingMethod.ALWAYS_SPAWN))
                wall.static_mesh_component.set_mobility(unreal.ComponentMobility.MOVABLE)
                wall.static_mesh_component.set_static_mesh(unreal.load_asset('/Engine/BasicShapes/Cube'))
                wall.static_mesh_component.set_collision_profile_name('BlockAll')
                gameplay.call_method('FinishSpawningActor',args=(wall,transform))
                assert 'UEDPIE' in wall.get_path_name()
            player.set_actor_rotation(unreal.Rotator(yaw=0),True);enemy.set_actor_rotation(unreal.Rotator(yaw=180),True)
            pc.set_control_rotation(unreal.Rotator(pitch=-8,yaw=0))
            if pc.get_viewport_size()[1]<400:unreal.SystemLibrary.execute_console_command(world,'LevelEditor.ToggleImmersive',pc)
            if case.startswith('block_'):key('RightMouseButton',True)
            if case.startswith('recoil_') or case=='slam_recoil_dodge':combat.request_action(unreal.SamuraiActionId.BLOCK)
            if case in ('block_lock','block_chain_lock'):camera.set_focus_target(enemy)
            setup=float(unreal.GameplayStatics.get_time_seconds(world));stage='settle';return
        now=float(unreal.GameplayStatics.get_time_seconds(world))
        if now<=last:return
        step_seconds=now-last if last>=0 else 0.
        last=now
        if stage=='settle':
            # Let initial shader/asset warm-up finish before timing combat.
            data['stable_frames']=data.get('stable_frames',0)+1 if 0<step_seconds<.08 else 0
            if now-setup<.8 or data['stable_frames']<20:return
            data['enemy_start']=xyz(enemy.get_actor_location());data['player_start']=xyz(player.get_actor_location())
            data['baseline_centre_z']=float(camera.combat_composition_centre.z-player.get_actor_location().z)
            if case in ('block_chain','block_chain_lock','block_counter','light_combo'):enemy.set_ai_enabled(True)
            check(enemy.try_start_move(move,player),'Starts the saved authored move')
            start=now;stage='play';return
        t=now-start;source=float(attack.get_source_time());ground=name(feedback.knockdown_state)
        if attack.contact_count and contact_at is None:
            contact_at=t;data['contact_player']=xyz(player.get_actor_location())
        if feedback.light_hit_reaction_active:
            data['observed_light']=True
            data['observed_light_pose']=bool(move.player_light_hit_montage and player.mesh.get_anim_instance().montage_is_playing(move.player_light_hit_montage))
        if case.startswith('light_') and case not in ('light_idle','light_combo','light_wall') and feedback.light_hit_reaction_active and requested_at is None:
            requested_at=t;request_ok=request(case.removeprefix('light_'))
        if case.startswith('light_') and requested_at is not None and feedback.light_hit_cancel_count and cancel_at is None:cancel_at=t
        if case.startswith('light_') and contact_at is not None and not feedback.is_light_hit_recoil_active() and 'light_recoil_end' not in data:
            data['light_recoil_end']=t;data['light_retreat']=math.dist(data['contact_player'][:2],xyz(player.get_actor_location())[:2])
        if case.startswith('ground_') and ground=='GROUNDED' and land_at is None:
            land_at=t;requested_at=t;request_ok=request(case.removeprefix('ground_'))
        if case.startswith('air_') and ground=='AIRBORNE' and requested_at is None and (case!='air_dodge' or t-contact_at>=.12):
            if case=='air_dodge':capture('BeforeRecovery')
            requested_at=t;data['requested_airborne']=True
            request_ok=request('dodge' if case.startswith('air_dodge') else case.removeprefix('air_'))
        if case.startswith('air_') and feedback.knockdown_landing_count and land_at is None:land_at=t
        if case.startswith(('ground_','air_')) and feedback.knockdown_cancel_count and cancel_at is None:
            cancel_at=t;data['cancel_height']=float(player.get_actor_location().z-data['player_start'][2])
            if case.startswith('air_dodge') and combat.get_active_ability():
                montage=combat.get_active_ability().get_action_montage()
                data['recovery_blend']=float(montage.get_editor_property('blend_in').get_editor_property('blend_time'))
        locked_recoil=combat.is_block_recoil_active() or feedback.strong_hit_reaction_active
        if 'recoil_' in case and locked_recoil and requested_at is None:
            data['recoil_serial']=int(combat.action_serial);requested_at=t
            suffix=case.rsplit('_',1)[1]
            if suffix!='parry':
                key('RightMouseButton',False);combat.release_action(unreal.SamuraiActionId.BLOCK)
            request_ok=request(suffix)
        if 'recoil_' in case and requested_at is not None and not locked_recoil:
            if 'recoil_end_at' not in data:
                data['recoil_end_at']=t;data['recoil_end_retreat']=math.dist(data['contact_player'][:2],xyz(player.get_actor_location())[:2])
            if int(combat.action_serial)>data['recoil_serial'] and 'resumed_at' not in data:data['resumed_at']=t
            if case=='recoil_block' and combat.is_tap_parry_window_open():data['buffered_tap_seen']=True
        if case=='block_counter' and combat.block_hit_count>=2 and source>=1.92 and requested_at is None:
            key('LeftMouseButton',True);requested_at=t
        if case=='block_counter' and combat.precision_defense_count:key('LeftMouseButton',False)
        if case.startswith('block_') and case not in ('block_chain','block_chain_lock','block_counter','light_combo') and combat.block_hit_count and requested_at is None:
            requested_at=t;player.set_movement_input(unreal.Vector2D(0,1))
            if case=='block_release_move':key('RightMouseButton',False)
        if case.startswith('block_') and case not in ('block_chain','block_chain_lock','block_counter','light_combo') and requested_at is not None and not combat.is_block_recoil_active() and 'recoil_end_retreat' not in data:
            data['recoil_end_retreat']=data['contact_player'][0]-float(player.get_actor_location().x)
            player.set_movement_input(unreal.Vector2D(0,0))
        if case=='slam_track':
            player.set_movement_input(unreal.Vector2D(1 if .20<=source<.80 else (-1 if .98<=source<1.15 else 0),0))
        row=dict(time=t,source=source,player=xyz(player.get_actor_location()),enemy=xyz(enemy.get_actor_location()),
            health=float(player.combat_attributes.get_editor_property('health').get_editor_property('current_value')),
            action=name(combat.get_current_action()),phase=name(combat.get_current_phase()),light=bool(feedback.light_hit_reaction_active),
            light_pose=bool(move.player_light_hit_montage and player.mesh.get_anim_instance().montage_is_playing(move.player_light_hit_montage)),
            knockdown=name(feedback.knockdown_state),recoil=combat.is_block_recoil_active(),can_move=combat.can_move(),
            guard_weight=float(camera.guard_impact_weight),guard_push=float(camera.guard_impact_effective_push_in),
            centre_z=float(camera.combat_composition_centre.z-player.get_actor_location().z),control_yaw=float(pc.get_control_rotation().yaw),
            tracked=xyz(attack.aerial_tracked_target),committed=bool(attack.aerial_target_committed))
        row.update(ground_impacts=int(attack.ground_impact_count),fist=xyz(enemy.mesh.get_socket_location('hand_r')),
                   target_ignored=player in enemy.capsule_component.copy_array_of_move_ignore_actors(),
                   falling=player.character_movement.is_falling(),guard_frame=xyz(camera.guard_impact_framing_offset),
                   eye=xyz(unreal.GameplayStatics.get_player_camera_manager(world,0).get_camera_location()),view_yaw=float(camera.get_view_yaw()),
                   blocks=int(combat.block_hit_count),bodies=projected_bodies() if case.startswith('block_') else [],
                   fit_extra=float(camera.guard_impact_fit_extra),serial=int(combat.action_serial),locked_recoil=bool(locked_recoil))
        reaction=move.player_light_hit_montage
        row.update(light_recoil=feedback.is_light_hit_recoil_active(),receiver_pause=bool(feedback.receiver_hit_stop_active),
                   hit_pause=bool(feedback.hit_stop_active),receiver_rate=player.mesh.get_anim_instance().montage_get_play_rate(reaction) if reaction else 1.,
                   light_position=player.mesh.get_anim_instance().montage_get_position(reaction) if reaction else -1.,
                   shake_cm=camera.incoming_hit_offset.length(),visuals=int(feedback.active_visual_count),audio=bool(feedback.audio_playing))
        data['rows'].append(row)
        if case=='light_idle' and contact_at and .04<t-contact_at<.12:capture('Reaction')
        if case=='light_idle' and contact_at and .25<t-contact_at<.34:capture('Retreat')
        if case=='light_idle' and contact_at and .72<t-contact_at<.79:capture('Recovery')
        if case=='light_idle' and t>2.5:capture('HealthBar')
        if case=='block_move' and row['guard_weight']>.8:capture('GuardClose')
        if case in ('block_chain','block_chain_lock') and 3.0<source<3.2:capture('GuardPlateau')
        if case=='slam_track' and .65<source<.85:capture('Tracking')
        if case=='slam_track' and attack.ground_impact_count:capture('Impact')
        if case.startswith('air_dodge') and cancel_at and .06<t-cancel_at<.14:capture('RecoveryBlend')
        if case=='air_dodge' and cancel_at and .16<t-cancel_at<.24:capture('AfterRecovery')
        done=(t>3.3 if case=='slam_track' else (t>9.5 if case in ('block_chain','block_chain_lock','block_counter','light_combo') else (t>3.6 if case.startswith('air_') else (cancel_at is not None and t-cancel_at>.65 if case.startswith('ground_') else t>2.8))))
        if 'recoil_' in case:done=t>4.5
        if case.startswith('air_'):done=t>5
        if done or t>11:validate()
    except Exception:finish(traceback.format_exc())
handle=unreal.register_slate_post_tick_callback(tick)
