"""Rendered PIE: real montage contacts/GAS, energy tiers, parry slow motion and cleanup.
Only initial energy and fixture placement are injected. No synthetic rewards/damage.
"""
import json, math, time, traceback
from pathlib import Path
import unreal
flags=unreal.SystemLibrary.get_command_line().lower().split()
assert '-samuraienergyvalidate' in flags
CASES=next((s.split('=',1)[1].split('+') for s in flags if s.startswith('-energycases=')),
 ['light_low','light_mid','light_high','light_cross','light_cap','whiff','skill_low','skill_high','damage_low','damage_high','block','tap','precision_low','precision_high','precision_cancel','drain'])
out=Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_saved_dir()))/'CodexEnemy'
images=out/'Energy';images.mkdir(exist_ok=True)
level=unreal.get_editor_subsystem(unreal.LevelEditorSubsystem);editor=unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem)
cfg=unreal.load_asset('/Game/SamuraiCombat/Energy/DA_SamuraiEnergy');saved_initial=cfg.initial_energy
report={'checks':[],'cases':[],'captures':[]};stage='begin';idx=0;case='';data={};handle=None;started=time.monotonic();last=-1
world=pc=player=enemy=combat=energy=move=None
A=unreal.SamuraiActionId
def enum(v):return str(v).split('.')[-1].split(':')[0].strip('<>').upper().replace('_','')
def health(p):return p.get_health() if isinstance(p,unreal.SamuraiEnemyCharacter) else p.combat_attributes.get_editor_property('health').get_editor_property('current_value')
def xyz(v):return [v.x,v.y,v.z]
def check(ok,label,**kw):report['checks'].append(dict(case=case,passed=bool(ok),label=label,**kw))
def capture(label):
    label=case+'_'+label
    if any(c['label']==label for c in report['captures']):return
    path=images/(label+'.png')
    if unreal.SamuraiEnemyAssetLibrary.capture_pie_viewport(pc,str(path)):report['captures'].append(dict(label=label,file=str(path)))
def finish(error=None):
    global handle
    if handle is not None:unreal.unregister_slate_post_tick_callback(handle);handle=None
    cfg.set_editor_property('initial_energy',saved_initial)
    if not error:
        cases={c['case']:c for c in report['cases']}
        for action in ('skill','precision'):
            if action+'_low' in cases and action+'_high' in cases:
                low=1500-cases[action+'_low']['rows'][-1]['enemy_health'];high=1500-cases[action+'_high']['rows'][-1]['enemy_health']
                check(low>0 and abs(high-low*1.25)<.01,action+' full actual damage scales by 25%',low=low,high=high)
    report.update(error=error,failures=sum(not c['passed'] for c in report['checks']))
    report['status']='failed' if error or report['failures'] else 'passed'
    (out/'energy-validation.json').write_text(json.dumps(report,indent=2),encoding='utf-8')
    level.editor_request_end_play();unreal.SystemLibrary.quit_editor()
def end_case():
    global idx,stage
    report['cases'].append(data);level.editor_request_end_play();idx+=1;stage='wait_stop'
    (out/'energy-validation.json').write_text(json.dumps(dict(report,status='running'),indent=2),encoding='utf-8')
def validate():
    rows=data['rows'];initial=data['initial'];tier=data['tier'];high=tier==2
    check(all(0<=r['energy']<=100 for r in rows),'Energy stays within its GAS bounds')
    check(energy.trail_triangles==0,'Sword ribbon geometry expires after the attack')
    if case.startswith(('light_','skill_')):
        light=case.startswith('light_');expected=data['base_damage']*(1.25 if high else 1.)
        check(combat.damage_application_count>0,'Authored blade scan produces actual damage')
        if light:check(abs(1500-health(enemy)-expected)<.01,'Light hit uses the activation tier damage',expected=expected,actual=1500-health(enemy))
        check(any(abs(r['speed']-(1.25 if tier else 1))<.001 for r in rows if r['speed']),'Attack speed snapshots the activation tier')
        check(any(abs(r['damage']-(1.25 if high else 1))<.001 for r in rows if r['damage']),'Outgoing ability multiplier matches tier')
        check(energy.light_awards==(1 if light else 0),'Only a real light contact grants a light-hit reward')
        check(abs(energy.get_energy()-min(100,initial+(4 if light else 0)))<.01,'Confirmed hit grants four energy, clamped at maximum')
        if tier:check(max(r['trail'] for r in rows)>4 and max(r['emission'] for r in rows)>3,'Powered sword renders emissive materials and attack ribbon')
        else:check(max(r['trail'] for r in rows)==0 if case!='light_cross' else True,'Low tier has no enhanced trail')
        if case=='light_cross':check(energy.get_tier()==1 and all(r['speed']==1 for r in rows if r['speed']),'Threshold crossing does not retime the current swing')
    elif case=='whiff':check(energy.light_awards==0 and energy.get_energy()==initial and health(enemy)==1500,'Misses grant no energy or enemy damage')
    elif case.startswith('damage_'):
        check(abs(100-health(player)-move.damage*(1.25 if high else 1))<.01,'Incoming health damage receives the highest-tier risk multiplier',actual=100-health(player))
    elif case=='block':
        check(health(player)==100 and energy.block_costs==1 and combat.tap_parry_count==0,'Ordinary guard blocks damage and pays one contact cost')
        check(abs(energy.get_energy()+energy.total_guard_drain-(initial-12))<.03,'Blocked hit costs twelve, independently of held drain')
    elif case=='tap':
        check(health(player)==100 and energy.tap_awards==1 and energy.block_costs==0,'Right deflection awards once and takes no blocked-hit cost')
        check(abs(energy.get_energy()+energy.total_guard_drain-(initial+6))<.03,'Right deflection adds six energy')
        check(any(r['paralyzed'] for r in rows) and any(r['standing'] for r in rows),'Ordinary move retains Recall paralysis and stand-up')
    elif case.startswith('precision_'):
        check(energy.precision_awards==1 and energy.tap_awards==0 and energy.block_costs==0 and health(player)==100,'Left precision receives one exclusive reward with no damage')
        check(abs(energy.get_energy()+energy.total_guard_drain-min(100,initial+24))<.03,'Left precision adds twenty-four energy')
        check(min(r['dilation'] for r in rows)<.4 and max(r['clash'] for r in rows)>50,'Actual blade contact triggers slow motion and bright clash geometry')
        check(abs(rows[-1]['dilation']-1)<.0001 and not player.precision_feedback.slow_motion_active,'World time is restored after precision presentation')
        check(player.precision_feedback.contact_count==1 and player.precision_feedback.restore_count==1,'Presentation starts and restores once')
        check(max(r['camera'] for r in rows)>.45,'Precision camera visibly enters the close-up')
        if case=='precision_cancel':check(combat.counter_skill_count==0,'Cancellation restores world time without a delayed Counter')
        else:
            check(combat.counter_skill_count==1,'Precision hands off to one genuine Counter')
            hold=data.get('counter_real',999)-data.get('contact_real',0)
            check(.20<hold<.32,'Close-up hands off at the authored real-time deadline',seconds=hold)
            expected=1.25 if case=='precision_high' else 1.
            check(any(r['action']=='COUNTER' and r['damage']==expected for r in rows),'Counter uses the post-reward damage tier')
            check(health(enemy)<1500,'Derived Counter produces real damage')
            check(enemy.airborne_reaction.launch_count==1 and enemy.airborne_reaction.slam_count==1,'Accelerated Counter preserves both real launch and slam contacts')
    elif case=='drain':
        check({r['tier'] for r in rows}=={0,1,2},'Held guard traverses all three tiers')
        check(abs(energy.total_guard_drain-100)<.01 and energy.get_energy()==0,'Held guard drains to zero without underflow')
        check(combat.is_guard_defense_active(),'Zero energy preserves existing guard behavior')
        check(all('MaterialInstanceDynamic' not in r['material'] for r in rows if r['tier']==0),'Low energy restores the original sword materials')
        r0=min(rows,key=lambda r:abs(r['t']-1));r1=min(rows,key=lambda r:abs(r['t']-3))
        check(abs((r0['energy']-r1['energy'])/(r1['t']-r0['t'])-4)<.05,'Guard consumes four energy per game second')
    end_case()
def tick(dt):
    global world,pc,player,enemy,combat,energy,move,case,data,last,stage,idx
    try:
        if time.monotonic()-started>420:raise RuntimeError('Timeout '+case+' '+stage)
        if stage=='wait_stop':
            if editor.get_game_world():return
            if idx>=len(CASES):finish();return
            stage='begin';return
        if stage=='begin':
            case=CASES[idx]
            initial=100 if case=='drain' else (98 if case=='light_cap' else (31 if case=='light_cross' else (70 if case=='precision_high' else (80 if case.endswith('_high') or case=='block' else (50 if case.endswith('_mid') else 0)))))
            cfg.set_editor_property('initial_energy',float(initial));data={'case':case,'initial':initial,'tier':2 if initial>=100*2/3 else (1 if initial>=100/3 else 0),'rows':[]}
            level.editor_request_begin_play();stage='wait';return
        if stage=='wait':
            world=editor.get_game_world()
            if not world:return
            pc=unreal.GameplayStatics.get_player_controller(world,0);player=unreal.GameplayStatics.get_player_pawn(world,0)
            enemies=unreal.GameplayStatics.get_all_actors_of_class(world,unreal.SamuraiEnemyCharacter)
            if not pc or not player or len(enemies)!=1:return
            enemy=enemies[0];enemy.set_ai_enabled(False);combat=player.combat;energy=player.energy
            data['configured_hold']=float(combat.config.precision_hold_seconds)
            check(abs(data['configured_hold']-.24)<.001,'Live combat config uses the authored 0.24s precision close-up')
            move=unreal.load_asset('/Game/SamuraiEnemy/Boris/DA_Boris_Probe')
            e=enemy.get_actor_location();p=player.get_actor_location();distance=700 if case=='whiff' else (120 if case.startswith(('light_','skill_','precision_')) else 160)
            player.set_actor_location(unreal.Vector(e.x-distance,e.y,p.z),False,True)
            player.set_actor_rotation(unreal.Rotator(yaw=0),True);enemy.set_actor_rotation(unreal.Rotator(yaw=180),True);pc.set_control_rotation(unreal.Rotator(pitch=-8,yaw=0))
            if pc.get_viewport_size()[1]<400:unreal.SystemLibrary.execute_console_command(world,'LevelEditor.ToggleImmersive',pc)
            if case=='block' or case.startswith('precision_'):combat.request_action(A.BLOCK)
            data['start']=unreal.GameplayStatics.get_time_seconds(world);last=-1;stage='settle';return
        now=unreal.GameplayStatics.get_time_seconds(world);rt=unreal.GameplayStatics.get_real_time_seconds(world)
        if now<=last:return
        step=now-last if last>=0 else 0;last=now
        if stage=='settle':
            data['stable']=data.get('stable',0)+1 if 0<step<.08 else 0
            if now-data['start']<.8 or data['stable']<20:return
            if case.startswith(('light_','skill_')) or case=='whiff':
                action=A.SKILL if case.startswith('skill_') else A.LIGHT1
                data['base_damage']=combat.get_action_config(action).damage
                capture('Idle');check(combat.request_action(action),'Starts the configured player action')
            elif case=='drain':combat.request_action(A.BLOCK)
            else:check(enemy.try_start_move(move,player),'Starts an authored Boris attack')
            data['start']=now;stage='play';return
        t=now-data['start'];source=enemy.attacks.get_source_time()
        contact_detected=enemy.attacks.last_contact_detected_at>=data['start']
        if case=='tap' and contact_detected and not data.get('tap'):
            data['tap']=True;check(combat.request_action(A.BLOCK),'RMB input starts on observed physical contact')
            check(combat.is_tap_parry_window_open(),'RMB contact-time input is immediately effective')
        if case.startswith('precision_') and contact_detected and not data.get('parry'):
            data['parry']=True;check(combat.request_light_attack(),'Held RMB plus light input starts precision action')
            check(combat.is_precision_input_window_open(),'LMB contact-time input is immediately effective')
        if combat.precision_defense_count and 'contact_real' not in data:
            data['contact_real']=rt;combat.release_action(A.BLOCK)
        if combat.counter_skill_count and 'counter_real' not in data:data['counter_real']=rt
        if case=='precision_cancel' and 'contact_real' in data and rt-data['contact_real']>.08 and not data.get('cancelled'):
            data['cancelled']=True;combat.cancel_current_action()
        ability=combat.get_active_ability();anim=player.mesh.get_anim_instance();montage=ability.get_action_montage() if ability else None
        row=dict(t=t,real=rt,source=source,energy=energy.get_energy(),tier=energy.get_tier(),trail=energy.trail_triangles,emission=energy.blade_emission,
            speed=ability.get_energy_speed_multiplier() if ability else 0,damage=ability.get_energy_damage_multiplier() if ability else 0,
            rate=anim.montage_get_play_rate(montage) if montage else 0,action=enum(combat.get_current_action()),health=health(player),enemy_health=health(enemy),
            dilation=unreal.GameplayStatics.get_global_time_dilation(world),clash=player.precision_feedback.visual_triangles,camera=player.samurai_camera.precision_defense_weight,
            paralyzed=enemy.tap_parry_paralyzed,standing=enemy.tap_parry_standing_up,material=player.weapon_mesh.get_material(0).get_class().get_name())
        data['rows'].append(row)
        # Reading back the viewport can stall a frame. Capture only after a
        # confirmed contact so capture latency cannot skip the tested hit window.
        if not case.startswith('precision_') and energy.trail_triangles>4 and combat.damage_application_count:capture('Trail')
        if '-energycapture' in flags and row['clash'] and row['camera']>.5:capture('Clash')
        if case=='drain' and t>1:capture('Tier'+str(row['tier']))
        duration=26 if case=='drain' else (7 if case.startswith('precision_') else 3.5)
        if t>duration:validate()
    except Exception:finish(traceback.format_exc())
handle=unreal.register_slate_post_tick_callback(tick)
