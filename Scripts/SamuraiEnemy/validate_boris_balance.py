"""Real PIE contacts, CMC travel, GAS health, animation poses and rendered effects.
Fixtures only position actors/select moves; damage and parries go through gameplay.
"""
import json, math, time, traceback
from pathlib import Path
import unreal
flags=unreal.SystemLibrary.get_command_line().lower().split()
assert '-samuraiborisbalancevalidate' in flags
NAMES=['Probe','DoubleClaw','MarchingFlurry','HeavyClaw','LowGrab','Pounce','LeapSlam']
CASES=next((s.split('=',1)[1].split('+') for s in flags if s.startswith('-balancecases=')),
           [kind+'_'+n.lower() for kind in ('block','damage') for n in NAMES]+['tap','slash','whiff','windows'])
FPS=int(next((s.split('=',1)[1] for s in flags if s.startswith('-balancefps=')),'60'))
out=Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_saved_dir()))/'CodexEnemy'
images=out/('Balance-'+str(FPS));images.mkdir(exist_ok=True)
report={'fps':FPS,'cases':[],'checks':[],'captures':[]};case='';idx=0;stage='begin';handle=None;started=time.monotonic();last=-1.
level=unreal.get_editor_subsystem(unreal.LevelEditorSubsystem);editor=unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem)
world=pc=player=enemy=attack=combat=feedback=ai=move=None;data={};start=0.;original_moves=None
def xyz(v):return [float(v.x),float(v.y),float(v.z)]
def health(actor):return float(actor.get_health()) if isinstance(actor,unreal.SamuraiEnemyCharacter) else float(actor.combat_attributes.get_editor_property('health').get_editor_property('current_value'))
def enum(e):return str(e).split('.')[-1].split(':')[0].strip('<>').upper().replace('_','')
def check(ok,label,**values):report['checks'].append(dict(case=case,passed=bool(ok),label=label,**values))
def capture(label):
    label=case+'_'+label
    if FPS!=60 or any(c['label']==label for c in report['captures']):return
    path=images/(label+'.png')
    if unreal.SamuraiEnemyAssetLibrary.capture_pie_viewport(pc,str(path)):report['captures'].append(dict(label=label,file=str(path)))
def finish(error=None):
    global handle
    if handle is not None:unreal.unregister_slate_post_tick_callback(handle);handle=None
    report.update(error=error,failures=sum(not c['passed'] for c in report['checks']))
    report['status']='failed' if error or report['failures'] else 'passed'
    (out/('boris-balance-validation-'+str(FPS)+'.json')).write_text(json.dumps(report,indent=2),encoding='utf-8')
    level.editor_request_end_play();unreal.SystemLibrary.quit_editor()
def end_case():
    global idx,stage
    enemy.config.set_editor_property('moves',original_moves)
    report['cases'].append(data)
    (out/('boris-balance-validation-'+str(FPS)+'.json')).write_text(json.dumps(dict(report,status='running'),indent=2),encoding='utf-8')
    unreal.log('BALANCE_CASE_DONE '+case)
    level.editor_request_end_play();idx+=1;stage='wait_stop'
def validate():
    rows=data['rows']
    check(abs(combat.get_precision_parry_window_seconds()-5/60)<.0001,'LMB five frames at 60 Hz')
    check(abs(combat.get_tap_parry_window_seconds()-10/60)<.0001,'RMB ten frames at 60 Hz')
    hud=pc.get_hud();w,h=pc.get_viewport_size();pos=hud.player_health_panel_position;size=hud.player_health_panel_size
    check(0<=pos.x<40 and pos.y>h*.7 and pos.x+size.x<w and pos.y+size.y<=h,'Health HUD occupies bottom-left safe area')
    if case.startswith(('block_','damage_')):
        check(attack.contact_count>=1,'Authored move actually contacts player')
        expected=100*1.2**NAMES.index(data['move'])
        check('travel' in data and abs(data.get('travel',0)-expected)<max(15,expected*.12),'Physical first recoil matches ranked distance',expected_cm=expected,actual_cm=data.get('travel'))
        check(data.get('locked_seen',False),'Input remains locked while physical recoil/flight owns the player')
        if case.startswith('block_'):
            check(health(player)==100 and combat.block_hit_count>=1 and combat.tap_parry_count==0,'Held guard absorbs hit without accidental tap')
            check(any(r['visuals']>0 for r in rows) and feedback.guard_spark_scale>=5,'Large guard spark geometry is emitted by real contact')
        else:check(health(player)<100,'Real GAS damage earns reaction')
        if data['move']!='Probe':
            check(attack.attack_end_count==1,'One finished attack is observed by AI')
            check(move.cooldown-.65<=ai.get_move_cooldown_remaining(move)<=move.cooldown,'Full special cooldown starts after attack end',remaining=ai.get_move_cooldown_remaining(move),cooldown=float(move.cooldown))
    elif case.startswith('tap'):
        check(combat.tap_parry_count==1 and health(player)==100,'Real RMB contact deflects without damage')
        contact=data.get('contact',100)
        kneel=[r for r in rows if contact+.2<=r['t']<contact+.95]
        check(kneel and all(r['paralyzed'] and not r['attacking'] for r in kneel),'Boss remains paralyzed for the one-second hold')
        stand=next((r['t'] for r in rows if r['standing']),None)
        check(stand is not None and .98<=stand-contact<=1.06,'Standing begins one second after the confirmed parry',delay=None if stand is None else stand-contact)
        check(kneel and max(r['pelvis'] for r in kneel)<55,'Recall produces a full-body kneeling pose')
        upright=[r for r in rows if contact+1.72<r['t']<contact+2.0]
        check(upright and min(r['pelvis'] for r in upright)>70 and not enemy.tap_parry_paralyzed,'Boss returns upright and clears paralysis')
        if case=='tap_skill':check(health(enemy)<1500,'Real F skill damage does not replace the earned paralysis with shorter hit stun')
        if case=='tap_heavyclaw':check(abs(ai.get_move_cooldown_remaining(move)-(move.cooldown-(rows[-1]['t']-contact)))<.12,'Interrupted special also retains cooldown from the parry boundary')
    elif case=='slash':
        cuts=data.get('cuts',[])
        check(len(cuts)>=3 and health(enemy)<1500,'Three real sword contacts create slashes')
        check(len({c['action'] for c in cuts})>=3,'All three light-combo directions are exercised')
        if len(cuts)>=3:check(abs(sum(a*b for a,b in zip(cuts[0]['direction'],cuts[1]['direction'])))<.7,'Alternating sword cuts have visibly different orientations')
        check(all(c['bone'] not in ('','None','root') and c['anchor_distance']<30 for c in cuts),'Slashes attach near contacted body bones')
        check(player.weapon_impact.active_slash_count==0,'Transient slash geometry expires completely')
    elif case=='whiff':check(player.weapon_impact.slash_count==0 and health(enemy)==1500,'A sword miss creates no enemy slash')
    elif case=='windows':
        open_rows=[r for r in rows if r['tap_open']]
        check(open_rows and abs(open_rows[-1]['t']-open_rows[0]['t']-10/60)<.05,'Runtime tap window lasts ten frames from actual guard activation')
        check(not any(r['tap_open'] for r in rows if r['t']>.30),'Held guard never reopens the tap window')
    end_case()
def tick(dt):
    global idx,case,stage,world,pc,player,enemy,attack,combat,feedback,ai,move,data,start,last,original_moves
    try:
        if time.monotonic()-started>330:raise RuntimeError('Timeout '+case+' '+stage)
        if stage=='wait_stop':
            if editor.get_game_world():return
            if idx>=len(CASES):finish();return
            stage='begin';return
        if stage=='begin':level.editor_request_begin_play();stage='wait';return
        if stage=='wait':
            world=editor.get_game_world()
            if not world:return
            pc=unreal.GameplayStatics.get_player_controller(world,0);player=unreal.GameplayStatics.get_player_pawn(world,0)
            enemies=unreal.GameplayStatics.get_all_actors_of_class(world,unreal.SamuraiEnemyCharacter)
            if not pc or not player or len(enemies)!=1:return
            case=CASES[idx];enemy=enemies[0];enemy.set_ai_enabled(False);attack=enemy.attacks;ai=enemy.get_controller();combat=player.combat;feedback=player.incoming_hit_feedback
            original_moves=list(enemy.config.moves);data={'case':case,'rows':[],'cuts':[]};last=-1.
            check(health(enemy)==1500 and enemy.config.max_health==1500,'Boris spawns with fivefold real health')
            name=next((n for n in NAMES if case.endswith('_'+n.lower())),'Probe');data['move']=name
            move=unreal.load_asset('/Game/SamuraiEnemy/Boris/DA_Boris_'+name)
            enemy.config.set_editor_property('moves',[move] if case.startswith(('block_','damage_')) or case=='tap_heavyclaw' else [])
            distance=600 if name=='Pounce' else (112 if name=='MarchingFlurry' else 160)
            if case in ('slash','whiff'):distance=120 if case=='slash' else 700
            e=enemy.get_actor_location();p=player.get_actor_location()
            player.set_actor_location(unreal.Vector(e.x-distance,e.y,p.z),False,True)
            player.set_actor_rotation(unreal.Rotator(yaw=0),True);enemy.set_actor_rotation(unreal.Rotator(yaw=180),True);pc.set_control_rotation(unreal.Rotator(pitch=-8,yaw=0))
            if pc.get_viewport_size()[1]<400:unreal.SystemLibrary.execute_console_command(world,'LevelEditor.ToggleImmersive',pc)
            if case.startswith('block_'):combat.request_action(unreal.SamuraiActionId.BLOCK)
            start=float(unreal.GameplayStatics.get_time_seconds(world));stage='settle';return
        now=float(unreal.GameplayStatics.get_time_seconds(world))
        if now<=last:return
        step_seconds=now-last if last>=0 else 0.
        last=now
        if stage=='settle':
            data['stable_frames']=data.get('stable_frames',0)+1 if 0<step_seconds<.08 else 0
            if now-start<.8 or data['stable_frames']<20:return
            if case in ('slash','whiff'):check(combat.request_light_attack(),'Player starts real light combo')
            elif case=='windows':combat.request_action(unreal.SamuraiActionId.BLOCK)
            else:
                if case.startswith(('block_','damage_')) or case=='tap_heavyclaw':enemy.set_ai_enabled(True)
                check(enemy.try_start_move(move,player),'Starts authored enemy move')
            start=now;stage='play';return
        t=now-start;source=float(attack.get_source_time())
        if case.startswith('tap') and source>=(.56 if data['move']=='HeavyClaw' else .40) and not data.get('tap_requested'):
            data['tap_requested']=True;combat.request_action(unreal.SamuraiActionId.BLOCK)
        if attack.contact_count and 'contact' not in data:
            data['contact']=t;data['origin']=xyz(player.get_actor_location())
        if case=='tap_skill' and enemy.tap_parry_paralyzed and 'contact' in data and t-data['contact']>.12 and not data.get('skill_requested'):
            combat.release_action(unreal.SamuraiActionId.BLOCK)
            data['skill_requested']=combat.request_action(unreal.SamuraiActionId.SKILL)
        locked=combat.is_block_recoil_active() or feedback.is_light_hit_recoil_active() or feedback.strong_hit_reaction_active or enum(feedback.knockdown_state)=='AIRBORNE'
        if locked:data['locked_seen']=not combat.can_move()
        if 'contact' in data and data.get('locked_seen') and not locked and 'travel' not in data:data['travel']=math.dist(data['origin'][:2],xyz(player.get_actor_location())[:2])
        if attack.attack_end_count and 'ended' not in data:data['ended']=t
        impact=player.weapon_impact
        if impact.slash_count>len(data['cuts']):
            point=impact.last_slash_point;bone=impact.last_slash_bone
            data['cuts'].append(dict(action=enum(combat.get_current_action()),direction=xyz(impact.last_slash_direction),bone=str(bone),anchor_distance=(point-enemy.mesh.get_socket_location(bone)).length()))
            data['slash_at']=t
        if case=='slash' and enum(combat.get_current_phase())=='RECOVERY' and enum(combat.get_current_action()) in ('LIGHT1','LIGHT2'):
            action=enum(combat.get_current_action())
            if not data.get('queued_'+action):data['queued_'+action]=True;combat.request_light_attack()
        row=dict(t=t,source=source,health=health(player),enemy_health=health(enemy),visuals=int(feedback.active_visual_count),
                 paralyzed=bool(enemy.tap_parry_paralyzed),standing=bool(enemy.tap_parry_standing_up),attacking=attack.is_attacking(),
                 pelvis=float(enemy.mesh.get_socket_location('pelvis').z-enemy.mesh.get_world_location().z),
                 tap_open=combat.is_tap_parry_window_open(),locked=locked,player=xyz(player.get_actor_location()),enemy=xyz(enemy.get_actor_location()),
                 fist=xyz(enemy.mesh.get_socket_location('hand_r')),ground_impacts=int(attack.ground_impact_count))
        data['rows'].append(row)
        if case.startswith('block_') and 'contact' in data and .025<t-data['contact']<.09:capture('Sparks')
        if case.startswith('tap') and 'contact' in data:
            if .3<t-data['contact']<.7:capture('Kneel')
            if 1.15<t-data['contact']<1.3:capture('StandUp')
        if case=='slash' and 'slash_at' in data and .02<t-data['slash_at']<.08:capture('Cut'+str(len(data['cuts'])))
        if case.startswith(('block_','damage_')):done='ended' in data and t-data['ended']>.35 and 'travel' in data
        else:done=t>(3.2 if case.startswith('tap') else (3 if case in ('slash','whiff') else .7))
        if done or t>11:validate()
    except Exception:finish(traceback.format_exc())
handle=unreal.register_slate_post_tick_callback(tick)
