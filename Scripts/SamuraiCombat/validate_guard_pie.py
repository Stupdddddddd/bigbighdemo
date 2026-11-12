"""Exercise guard through original-map PIE, actual input mappings and practice sweeps.

This test owns its dedicated unattended editor. No RequestAction/ApplyGE/TryDefend
calls, pawn teleport, animation overrides, collision changes, or fixture actors.
The authoritative gameplay run takes no screenshots. Optional independent
Precision/Lift/Apex/Slam capture runs end after the selected rendered frame so GPU
readback cannot invalidate a later launch/slam collision window.
"""
import unreal, json, math, os, time, traceback

if '-samuraiguardpievalidate' not in unreal.SystemLibrary.get_command_line().lower().split():
    raise RuntimeError('Use RunGuardPIEValidation.ps1; this test closes its own editor.')

capture_mode = 'none'
for arg in unreal.SystemLibrary.get_command_line().lower().split():
    if arg.startswith('-samuraiguardpiecapture='): capture_mode = arg.split('=',1)[1]
if capture_mode not in ('none','precision','lift','apex','slam'):
    raise RuntimeError('Capture must be Precision, Lift, Apex or Slam.')
directory = os.path.join(unreal.Paths.project_saved_dir(), 'CodexCombat')
output = os.path.join(directory, 'guard-pie'+('' if capture_mode=='none' else '-capture-'+capture_mode)+'.json')
captures = os.path.join(directory, 'GuardPIE')
os.makedirs(captures, exist_ok=True)
report = {'status':'starting', 'method':'Original map PIE; Input.+key/-key RMB,WASD,T,LMB; native practice-target collision sweep and GAS damage',
          'scope':'uninterrupted gameplay validation' if capture_mode=='none' else 'independent '+capture_mode+' visual capture only; gameplay proof is guard-pie.json',
          'capture_mode':capture_mode,'checks':[], 'samples':[], 'events':[], 'directions':[], 'captures':[]}
level = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
editor = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem)
started = time.monotonic()
stage = 'begin'
stage_time = 0.0
handle = None
world = pc = pawn = combat = anim = camera = manager = target = None
held_keys = set()
releases = {}
direction_keys = ['W','S','D','A']
direction_index = 0
direction_start = None
direction_axis = None
direction_saw_move = False
direction_kept_guard = True
guard_serial = 0
initial_health = 0.0
initial_block_hits = initial_precision = initial_counter = 0
block_attack_serial = 0
block_seen_at = 0.0
hold_samples = []
hold_started_at = None
parry_seen = False
counter_started = None
counter_camera_start = None
max_precision_weight = max_counter_weight = 0.0
min_hold_fov = 180.0
max_counter_fov = max_counter_lag = 0.0
base_fov = 0.0
skill_target_health = 0.0
practice_disabled = False
immersive_toggled = False
counter_serial = -1
counter_protected = True
counter_recovery_seen = False
counter_spam_batches = 0
last_spam_time = -1.0
spam_keys = ['W','LeftMouseButton','F','LeftAlt','SpaceBar','RightMouseButton']
spam_input_observed = False
protected_move_gate = True
max_counter_root_z = 0.0
max_target_root_z = 0.0
target_start_z = 0.0
initial_launches = initial_slams = initial_landings = 0
initial_slam_hit_stops = initial_slam_feedbacks = 0
air_camera_samples = []
max_impulse = max_impulse_translation = max_impulse_rotation = 0.0
hold_camera_start = None
max_hold_camera_translation = 0.0
counter_max_no_input_travel = 0.0
counter_no_input_start = None
montage_source_segments = {}

def xyz(v): return [v.x,v.y,v.z]
def distance2(a,b): return math.hypot(a.x-b.x,a.y-b.y)
def angle_delta(a,b): return (a-b+180.0)%360.0-180.0

def source_time(montage,position):
    """Map the played montage position to its authored animation source seconds."""
    if not montage or position is None: return None
    path=montage.get_path_name()
    if path not in montage_source_segments:
        segments=[]
        for track in montage.get_editor_property('slot_anim_tracks'):
            if str(track.get_editor_property('slot_name'))!='FullBody': continue
            for segment in track.get_editor_property('anim_track').get_editor_property('anim_segments'):
                segments.append({name:float(segment.get_editor_property(name)) for name in
                                 ('start_pos','anim_start_time','anim_end_time','anim_play_rate','looping_count')})
        montage_source_segments[path]=segments
    for segment in montage_source_segments[path]:
        rate=segment['anim_play_rate']; length=segment['anim_end_time']-segment['anim_start_time']
        if abs(rate)<.00001 or length<=0: continue
        elapsed=(position-segment['start_pos'])*abs(rate)
        if 0<=elapsed<=length*segment['looping_count']+.0001:
            progress=min(elapsed%length,length)
            if abs(elapsed-length*segment['looping_count'])<.0001: progress=length
            return segment['anim_start_time']+progress if rate>0 else segment['anim_end_time']-progress
    return None

def sample_camera_motion(current,previous):
    """Measure final rendered motion; separate camera adjustment from capsule travel."""
    if previous is None: return
    dt=current['real_time']-previous['real_time']
    if dt<=.000001: return
    camera_delta=[a-b for a,b in zip(current['camera_position'],previous['camera_position'])]
    pawn_delta=[a-b for a,b in zip(current['position'],previous['position'])]
    relative_delta=[a-b for a,b in zip(camera_delta,pawn_delta)]
    length=lambda values: math.sqrt(sum(v*v for v in values))
    pitch_delta=angle_delta(current['camera_pitch'],previous['camera_pitch'])
    yaw_delta=angle_delta(current['camera_yaw'],previous['camera_yaw'])
    current.update({'camera_sample_delta_seconds':dt,'camera_world_step_cm':length(camera_delta),
                    'capsule_world_step_cm':length(pawn_delta),'camera_relative_step_cm':length(relative_delta),
                    'camera_relative_velocity_cm_s':[v/dt for v in relative_delta],
                    'camera_relative_speed_cm_s':length(relative_delta)/dt,
                    'camera_local_step_cm':math.dist(current['camera_local_cm'],previous['camera_local_cm']),
                    'camera_pitch_rate_deg_s':pitch_delta/dt,'camera_yaw_rate_deg_s':yaw_delta/dt,
                    'camera_angular_speed_deg_s':math.hypot(pitch_delta,yaw_delta)/dt})

def validate_counter_camera():
    """Assert the shot using final camera transforms, not only requested offsets."""
    active=[s for s in report['samples'] if s['stage']=='aerial_counter' and s['counter_skill']]
    lift=[s for s in active if s['source_time_seconds'] is not None and .46<=s['source_time_seconds']<=.58
          and s['target_launches']>initial_launches]
    slam=[s for s in active if s['source_time_seconds'] is not None and 1.28<=s['source_time_seconds']<=1.48]
    lift_details=[{'source_seconds':s['source_time_seconds'],'local_cm':s['camera_local_cm'],
                   'height_above_takeoff_ground_cm':s['camera_height_above_counter_ground_cm'],
                   'height_above_current_feet_cm':s['camera_height_above_feet_cm'],
                   'pitch':s['camera_pitch'],'yaw':s['camera_yaw'],'obstructed':s['camera_obstructed'],
                   'lift_weight':s['aerial_lift_weight'],'shot_blend':s['aerial_shot_blend']} for s in lift]
    check(len(lift)>=2 and all(s['camera_height_above_counter_ground_cm']>10 and s['camera_local_cm'][2]<0 for s in lift),
          'Confirmed launch uses an actual camera above the takeoff ground and below the player capsule centre',samples=lift_details)
    check(len(lift)>=2 and all(s['camera_local_cm'][0]<0 and s['camera_local_cm'][1]>0 for s in lift),
          'Actual lift camera occupies the player right-rear quadrant',samples=len(lift))
    check(len(lift)>=2 and all(s['camera_pitch']>3 for s in lift),
          'Actual lift camera looks upward, rather than only translating its composition pivot',pitch_degrees=[s['camera_pitch'] for s in lift])
    check(len(slam)>=2 and len(lift)>=2 and min(s['camera_pitch'] for s in slam)<-3
          and max(s['camera_pitch'] for s in lift)-min(s['camera_pitch'] for s in slam)>8,
          'The low upward lift view transitions into a downward view of the slam',
          slam_pitch_degrees=[s['camera_pitch'] for s in slam],source_seconds=[s['source_time_seconds'] for s in slam])
    transition=[s for s in report['samples'] if s['stage'] in ('precision_hold','aerial_counter','finish_blend')
                and 'camera_sample_delta_seconds' in s]
    measured=[s for s in transition if .008<=s['camera_sample_delta_seconds']<=.06]
    gaps=[{'real_time':s['real_time'],'delta_seconds':s['camera_sample_delta_seconds'],
           'source_seconds':s['source_time_seconds'],'stage':s['stage']} for s in transition
          if not .008<=s['camera_sample_delta_seconds']<=.06]
    max_angular=max((s['camera_angular_speed_deg_s'] for s in measured),default=0.)
    max_relative=max((s['camera_relative_speed_cm_s'] for s in measured),default=0.)
    check(len(measured)>=10 and max_angular<=260,
          'Actual precision-to-lift-to-slam-to-free camera rotation remains below 260 degrees per second',
          max_degrees_per_second=max_angular,measured_intervals=len(measured),excluded_interval_count=len(gaps))
    check(len(transition)>=10 and all(abs(s['camera_roll'])<.01 for s in transition),
          'Final rendered camera has zero roll throughout precision, aerial transitions and return')
    # Relative translation is evidence for visual review, not an arbitrary speed
    # limit. Subtracting capsule travel avoids flagging natural root-motion motion.
    boundaries={}
    for label,lo,hi in [('lift_entry',.36,.46),('lift',.46,.58),('apex',.68,.82),('slam_transition',.78,1.28),('slam',1.28,1.48)]:
        rows=[s for s in active if s['source_time_seconds'] is not None and lo<=s['source_time_seconds']<=hi]
        boundaries[label]={'samples':len(rows),'max_relative_speed_cm_s':max((s.get('camera_relative_speed_cm_s',0.) for s in rows),default=0.),
                           'max_angular_speed_deg_s':max((s.get('camera_angular_speed_deg_s',0.) for s in rows),default=0.),
                           'first':rows[0] if rows else None,'last':rows[-1] if rows else None}
    report['counter_camera_review']={'lift_samples':lift_details,'phase_boundaries':boundaries,
        'rotation_limit_degrees_per_second':260.,'measured_interval_range_seconds':[.008,.06],
        'max_measured_angular_speed_deg_s':max_angular,'max_measured_capsule_relative_speed_cm_s':max_relative,
        'excluded_intervals':gaps,'relative_translation_assertion':'recorded for visual review; no guessed speed limit',
        'manual_look_scope':'not exercised in this input-lock run; requires a separate real look-input run'}

def validate_slam_feedback():
    """Inspect the single genuine slam; no direct damage or presentation calls."""
    rows=[s for s in report['samples'] if s['stage'] in ('aerial_counter','finish_blend')]
    before=[s for s in rows if s['target_slams']==initial_slams]
    contact=next((s for s in rows if s['target_slams']>initial_slams),None)
    stopped=[s for s in rows if s['slam_hit_stop_active']]
    settings=report['slam_feedback_settings']
    check(bool(before) and all(not s['slam_hit_stop_active'] and s['slam_hit_stop_count']==initial_slam_hit_stops
          and s['slam_feedback_count']==initial_slam_feedbacks and s['slam_push_in_weight']<.0001 for s in before),
          'Slam feedback remains off before an actual accepted slam hit, including the descent stage')
    damage=float(before[-1]['target_health']-contact['target_health']) if before and contact else 0.
    check(contact is not None and damage>0 and combat.slam_hit_stop_count==initial_slam_hit_stops+1
          and camera.slam_feedback_count==initial_slam_feedbacks+1
          and all(s['slam_hit_stop_count']<=initial_slam_hit_stops+1 and s['slam_feedback_count']<=initial_slam_feedbacks+1 for s in rows),
          'One real damaging slam produces exactly one hit-stop and one camera impact',
          actual_slam_damage=damage,hit_stops=combat.slam_hit_stop_count-initial_slam_hit_stops,
          camera_impacts=camera.slam_feedback_count-initial_slam_feedbacks)
    details={'settings':settings,'actual_slam_damage':damage,'hit_stop_samples':len(stopped),
             'whiff_scope':'separate native validation covers a complete miss; this PIE checks the no-contact descent before its genuine hit'}
    if stopped:
        first,last=stopped[0],stopped[-1]
        prior=next((s for s in reversed(rows) if s['real_time']<first['real_time']),None)
        resumed=next((s for s in rows if s['real_time']>last['real_time'] and not s['slam_hit_stop_active']),None)
        montage_times=[s['montage_time'] for s in stopped if s['montage_time'] is not None]
        montage_drift=max(montage_times)-min(montage_times) if montage_times else None
        player_drift=max(math.dist(s['position'],first['position']) for s in stopped)
        target_drift=max(math.dist(s['target_position'],first['target_position']) for s in stopped)
        check(len(stopped)>=2 and len(montage_times)==len(stopped) and montage_drift is not None and montage_drift<=.005
              and player_drift<=2 and target_drift<=2,
              'Short slam hit-stop nearly freezes the actual montage and both actor positions',
              samples=len(stopped),montage_drift_seconds=montage_drift,player_drift_cm=player_drift,target_drift_cm=target_drift)
        observed_min=last['real_time']-first['real_time']
        observed_max=resumed['real_time']-prior['real_time'] if resumed and prior else None
        frame_margin=max((s.get('camera_sample_delta_seconds',0.) for s in stopped),default=0.)
        expected=settings['hit_stop_seconds']
        check(prior is not None and resumed is not None and observed_min<=expected+.005
              and observed_max>=expected-.005 and observed_max<=expected+2*frame_margin+.025,
              'Slam hit-stop releases within a short measured real-time interval',
              configured_seconds=expected,observed_duration_lower_seconds=observed_min,observed_duration_upper_seconds=observed_max)
        base_player=prior['player_time_dilation'] if prior else 1.
        base_target=prior['target_time_dilation'] if prior else 1.
        scale=settings['time_scale']
        check(resumed is not None and all(abs(s['player_time_dilation']-base_player*scale)<.0001
              and abs(s['target_time_dilation']-base_target*scale)<.0001 for s in stopped)
              and abs(resumed['player_time_dilation']-base_player)<.0001
              and abs(resumed['target_time_dilation']-base_target)<.0001,
              'Hit-stop applies its local time scale to both actors and restores their previous scales')
        after=[s for s in rows if resumed and resumed['real_time']+.06<=s['real_time']<=resumed['real_time']+.22
               and s['counter_skill'] and s['montage_time'] is not None]
        check(bool(after) and last['montage_time'] is not None and max(s['montage_time'] for s in after)-last['montage_time']>.03,
              'The actual counter montage resumes advancing after slam hit-stop')
        eye_travel=max(math.dist(s['camera_position'],first['camera_position']) for s in stopped)
        pitch,yaw=math.radians(first['camera_pitch']),math.radians(first['camera_yaw'])
        forward=[math.cos(pitch)*math.cos(yaw),math.cos(pitch)*math.sin(yaw),math.sin(pitch)]
        eye_delta=[a-b for a,b in zip(last['camera_position'],first['camera_position'])]
        details.update({'duration_lower_seconds':observed_min,'duration_upper_seconds':observed_max,
                        'montage_drift_seconds':montage_drift,'player_drift_cm':player_drift,'target_drift_cm':target_drift,
                        'actual_camera_travel_during_stop_cm':eye_travel,
                        'camera_forward_projection_during_stop_cm':sum(a*b for a,b in zip(eye_delta,forward)),
                        'camera_translation_note':'Actual view also continues its aerial crane transition; this projection is not attributed wholly to push-in.'})
    else:
        check(False,'The real damaging slam must expose an observable short hit-stop')
        eye_travel=0.
    impact=[s for s in rows if contact and s['real_time']>=contact['real_time']]
    maximum_push=max((s['slam_push_in_weight'] for s in impact),default=0.)
    maximum_distance=max((s['slam_push_in_effective_distance_cm'] for s in impact),default=0.)
    maximum_translation=max((math.sqrt(sum(v*v for v in s['impulse_offset'])) for s in impact),default=0.)
    maximum_rotation=max((max(abs(v) for v in s['impulse_rotation']) for s in impact),default=0.)
    check(maximum_push>.8 and 1<maximum_distance<=settings['push_in_distance_cm']+.1 and eye_travel>.5,
          'Confirmed slam creates a bounded push-in while the actual camera keeps moving through actor hit-stop',
          peak_weight=maximum_push,peak_effective_distance_cm=maximum_distance,actual_camera_travel_cm=eye_travel)
    check(0<maximum_translation<=settings['impulse_translation_cm']+.1 and 0<maximum_rotation<=settings['impulse_rotation_degrees']+.01
          and all(abs(s['camera_roll'])<.01 for s in impact),
          'Slam impact translation and rotation remain small and never add roll',
          peak_translation_cm=maximum_translation,peak_rotation_degrees=maximum_rotation)
    peak_index=max(range(len(impact)),key=lambda i:impact[i]['slam_push_in_weight']) if impact else 0
    recovery=impact[peak_index:]
    intermediate=[s for s in recovery if .01<s['slam_push_in_weight']<.99]
    expected_end=settings['push_in_attack_seconds']+settings['push_in_hold_seconds']+settings['push_in_recovery_seconds']
    zero=next((s for s in recovery if s['slam_push_in_weight']<.001),None)
    check(len(intermediate)>=3 and all(b['slam_push_in_weight']<=a['slam_push_in_weight']+.0001 for a,b in zip(recovery,recovery[1:]))
          and zero is not None and zero['real_time']-contact['real_time']<=expected_end+.1
          and camera.slam_push_in_weight<.001 and camera.slam_push_in_effective_distance<.01 and not combat.is_slam_hit_stop_active(),
          'Slam push-in recovers smoothly once and leaves no residual camera or hit-stop state',
          intermediate_recovery_samples=len(intermediate),real_seconds_to_zero=zero['real_time']-contact['real_time'] if zero and contact else None)
    details.update({'peak_push_weight':maximum_push,'peak_effective_push_cm':maximum_distance,
                    'peak_impulse_translation_cm':maximum_translation,'peak_impulse_rotation_degrees':maximum_rotation,
                    'impact_sample':contact,'hit_stop_first_sample':stopped[0] if stopped else None,
                    'hit_stop_last_sample':stopped[-1] if stopped else None})
    report['slam_feedback_review']=details
def check(ok,name,**details): report['checks'].append(dict(passed=bool(ok), name=name, **details))
def command(text): unreal.SystemLibrary.execute_console_command(world,text,pc)
def now(): return unreal.GameplayStatics.get_time_seconds(world)
def real_now(): return unreal.GameplayStatics.get_real_time_seconds(world)
def health(): return float(pawn.combat_attributes.get_editor_property('health').get_editor_property('current_value'))
def set_key(key,on):
    if on and key not in held_keys:
        command('Input.+key '+key); held_keys.add(key)
    elif not on and key in held_keys:
        command('Input.-key '+key); held_keys.remove(key)
def pulse(key,duration=.08):
    set_key(key,True); releases[key]=now()+duration
def stop_movement():
    for key in direction_keys: set_key(key,False)
def stop_spam():
    for key in spam_keys:
        set_key(key,False); releases.pop(key,None)

def reaction():
    return target.get_component_by_class(unreal.SamuraiAirborneReactionComponent) if target else None

def framing(point):
    """Project a world point through the actual rendered horizontal-FOV camera."""
    origin=manager.get_camera_location(); rot=manager.get_camera_rotation()
    pitch=math.radians(rot.pitch); yaw=math.radians(rot.yaw)
    cp,sp,cy,sy=math.cos(pitch),math.sin(pitch),math.cos(yaw),math.sin(yaw)
    forward=(cp*cy,cp*sy,sp); right=(-sy,cy,0.0); up=(-sp*cy,-sp*sy,cp)
    delta=(point.x-origin.x,point.y-origin.y,point.z-origin.z)
    dot=lambda axis: sum(a*b for a,b in zip(delta,axis))
    depth=dot(forward); width,height=pc.get_viewport_size()
    aspect=width/height if width>0 and height>0 else camera.aspect_ratio
    tan_h=math.tan(math.radians(manager.get_fov_angle()*.5)); tan_v=tan_h/aspect
    x=dot(right)/max(.001,depth*tan_h); y=dot(up)/max(.001,depth*tan_v)
    return {'x':x,'y':y,'depth':depth,'inside':depth>1 and abs(x)<=1.08 and abs(y)<=1.08}
def move_stage(name):
    global stage,stage_time
    stage=name; stage_time=now()
    report['events'].append({'stage':stage,'time':stage_time,'real_time':real_now(),'position':xyz(pawn.get_actor_location())})
def save():
    with open(output,'w',encoding='utf-8') as f: json.dump(report,f,ensure_ascii=False,indent=2)
def capture(label):
    if capture_mode=='none': raise RuntimeError('Uninterrupted gameplay validation cannot request a screenshot')
    path=os.path.abspath(os.path.join(captures,label+'.png'))
    if os.path.isfile(path): os.remove(path)
    command('Shot filename="'+path+'" -nosuffix')
    report['captures'].append(path)
def finish():
    global handle
    if handle: unreal.unregister_slate_post_tick_callback(handle); handle=None
    if world and pc:
        for key in list(held_keys): set_key(key,False)
        if immersive_toggled: command('LevelEditor.ToggleImmersive')
    save(); level.editor_request_end_play(); unreal.SystemLibrary.quit_editor()
def begin_direction():
    global direction_start,direction_axis,direction_saw_move,direction_kept_guard
    key=direction_keys[direction_index]
    yaw=math.radians(camera.get_view_yaw())
    f=(math.cos(yaw),math.sin(yaw)); r=(-math.sin(yaw),math.cos(yaw))
    direction_axis={'W':f,'S':(-f[0],-f[1]),'D':r,'A':(-r[0],-r[1])}[key]
    direction_start=pawn.get_actor_location()
    direction_saw_move=False; direction_kept_guard=True
    set_key(key,True); move_stage('guard_move')
def sample():
    ability=combat.get_active_ability()
    montage=anim.get_current_active_montage()
    airborne=reaction(); impulse=camera.combat_impulse_rotation
    position=pawn.get_actor_location(); camera_position=manager.get_camera_location()
    camera_rotation=manager.get_camera_rotation(); actor_rotation=pawn.get_actor_rotation()
    yaw=math.radians(actor_rotation.yaw); delta=camera_position-position
    local=[delta.x*math.cos(yaw)+delta.y*math.sin(yaw),-delta.x*math.sin(yaw)+delta.y*math.cos(yaw),delta.z]
    half_height=pawn.capsule_component.get_scaled_capsule_half_height()
    montage_time=ability.get_montage_position() if ability else None
    return {'time':now(),'real_time':real_now(),'stage':stage,'position':xyz(pawn.get_actor_location()),
            'velocity':xyz(pawn.get_velocity()),'action':str(combat.get_current_action()),'phase':str(combat.get_current_phase()),
            'locomotion':str(anim.locomotion_state),'anim_guarding':bool(anim.guarding),'health':health(),
            'montage':montage.get_path_name() if montage else None,
            'montage_time':montage_time,'source_time_seconds':source_time(montage,montage_time),
            'block_hits':combat.block_hit_count,'precision_count':combat.precision_defense_count,'counter_count':combat.counter_skill_count,
            'holding':combat.is_precision_defense_holding(),'counter_skill':combat.is_counter_skill(),
            'slam_hit_stop_active':combat.is_slam_hit_stop_active(),'slam_hit_stop_count':combat.slam_hit_stop_count,
            'player_time_dilation':pawn.custom_time_dilation,'target_time_dilation':target.custom_time_dilation if target else None,
            'slam_feedback_count':camera.slam_feedback_count,'slam_push_in_weight':camera.slam_push_in_weight,
            'slam_push_in_effective_distance_cm':camera.slam_push_in_effective_distance,
            'practice_phase':str(target.practice_attack_phase) if target else None,
            'practice_serial':target.practice_attack_serial if target else None,
            'camera_position':xyz(camera_position),'camera_local_cm':local,'pawn_yaw':actor_rotation.yaw,
            'capsule_half_height_cm':half_height,'camera_height_above_feet_cm':local[2]+half_height,
            'camera_height_above_counter_ground_cm':camera_position.z-counter_started.z+half_height if counter_started is not None else None,
            'camera_pitch':camera_rotation.pitch,'camera_yaw':camera_rotation.yaw,
            'camera_roll':camera_rotation.roll,'fov':manager.get_fov_angle(),
            'camera_body_distance_cm':camera.camera_body_distance,'camera_obstructed':camera.camera_obstructed,
            'precision_weight':camera.precision_defense_weight,'counter_weight':camera.aerial_counter_weight,
            'aerial_launch_weight':camera.aerial_launch_weight,'aerial_descent_weight':camera.aerial_descent_weight,
            'aerial_lift_weight':camera.aerial_lift_weight,'aerial_shot_blend':camera.aerial_shot_blend,
            'aerial_timeline_time':camera.aerial_timeline_time,'aerial_desired_local_offset':xyz(camera.aerial_desired_local_offset),
            'aerial_stage':str(camera.aerial_camera_stage),'composition_centre':xyz(camera.combat_composition_centre),
            'composition_distance_cm':camera.combat_desired_distance,
            'impulse_strength':camera.combat_impulse_strength,'impulse_offset':xyz(camera.combat_impulse_offset),
            'impulse_rotation':[impulse.pitch,impulse.yaw,impulse.roll],
            'counter_camera_lag_cm':camera.counter_camera_lag,'camera_mode':str(camera.combat_camera_mode),
            'target_position':xyz(target.get_actor_location()) if target else None,
            'target_health':target.get_health() if target else None,
            'target_airborne':airborne.is_airborne() if airborne else False,
            'target_reaction_state':str(airborne.state) if airborne else None,
            'target_launches':airborne.launch_count if airborne else 0,'target_slams':airborne.slam_count if airborne else 0,
            'target_landings':airborne.landing_count if airborne else 0,'target_peak_height':airborne.peak_height if airborne else 0,
            'held_keys':sorted(held_keys),'move_input':[pawn.move_input.x,pawn.move_input.y],
            'can_move':combat.can_move(),'action_serial':combat.action_serial}
def tick(dt):
    global world,pc,pawn,combat,anim,camera,manager,target,stage,stage_time,guard_serial,direction_index
    global direction_saw_move,direction_kept_guard,initial_health,initial_block_hits,initial_precision,initial_counter
    global block_attack_serial,block_seen_at,hold_started_at,parry_seen,counter_started,counter_camera_start
    global max_precision_weight,max_counter_weight,min_hold_fov,max_counter_fov,max_counter_lag,base_fov,skill_target_health,practice_disabled
    global immersive_toggled
    global counter_serial,counter_protected,counter_recovery_seen,counter_spam_batches,last_spam_time,spam_input_observed,protected_move_gate
    global max_counter_root_z,max_target_root_z,target_start_z,initial_launches,initial_slams,initial_landings
    global initial_slam_hit_stops,initial_slam_feedbacks
    global max_impulse,max_impulse_translation,max_impulse_rotation,hold_camera_start,max_hold_camera_translation
    global counter_max_no_input_travel,counter_no_input_start
    try:
        if time.monotonic()-started>150: raise RuntimeError('PIE timeout at '+stage)
        if stage=='begin':
            level.editor_request_begin_play(); stage='waiting_pawn'; return
        if stage=='waiting_pawn':
            world=editor.get_game_world()
            if not world: return
            pc=unreal.GameplayStatics.get_player_controller(world,0)
            pawn=unreal.GameplayStatics.get_player_pawn(world,0)
            if not pc or not pawn: return
            combat=pawn.get_component_by_class(unreal.SamuraiCombatComponent)
            anim=pawn.mesh.get_anim_instance()
            camera=pawn.get_component_by_class(unreal.SamuraiCameraComponent)
            manager=unreal.GameplayStatics.get_player_camera_manager(world,0)
            # Expand only this test editor's embedded viewport for usable full-body
            # captures; restore it on shutdown and never alter gameplay framing.
            command('LevelEditor.ToggleImmersive'); immersive_toggled=True
            initial_health=health()
            initial_block_hits=combat.block_hit_count; initial_precision=combat.precision_defense_count; initial_counter=combat.counter_skill_count
            initial_slam_hit_stops=combat.slam_hit_stop_count; initial_slam_feedbacks=camera.slam_feedback_count
            counter_config=combat.get_action_config(unreal.SamuraiActionId.COUNTER)
            report['slam_feedback_settings']={'hit_stop_seconds':counter_config.counter_slam_hit_stop_seconds,
                'time_scale':counter_config.counter_slam_time_scale,'push_in_distance_cm':camera.slam_push_in_distance,
                'push_in_attack_seconds':camera.slam_push_in_attack_seconds,'push_in_hold_seconds':camera.slam_push_in_hold_seconds,
                'push_in_recovery_seconds':camera.slam_push_in_recovery_seconds,
                'impulse_translation_cm':camera.slam_impact_translation,'impulse_rotation_degrees':camera.slam_impact_rotation}
            targets=list(unreal.GameplayStatics.get_all_actors_of_class(world,unreal.SamuraiTrainingTarget))
            report.update({'world':world.get_path_name(),'pawn':pawn.get_path_name(),'pawn_class':pawn.get_class().get_path_name(),
                           'anim_class':anim.get_class().get_path_name(),'config':combat.config.get_path_name(),
                           'initial_position':xyz(pawn.get_actor_location()),'initial_health':initial_health,
                           'targets':[{'name':t.get_name(),'position':xyz(t.get_actor_location()),'practice_enabled':t.is_guard_practice_enabled()} for t in targets]})
            check(bool(targets) and all(not t.is_guard_practice_enabled() for t in targets),'Practice attacks are disabled in the original map until T')
            move_stage('warmup'); save(); return
        t=now(); rt=real_now()
        for key,deadline in list(releases.items()):
            if t>=deadline: set_key(key,False); del releases[key]
        s=sample()
        sample_camera_motion(s,report['samples'][-1] if report['samples'] else None)
        report['samples'].append(s)
        if stage in ('parry_input','precision_hold'):
            max_impulse=max(max_impulse,s['impulse_strength'])
            max_impulse_translation=max(max_impulse_translation,math.sqrt(sum(v*v for v in s['impulse_offset'])))
            max_impulse_rotation=max(max_impulse_rotation,max(abs(v) for v in s['impulse_rotation']))
        elapsed=t-stage_time
        if elapsed>12 and stage not in ['approach']: raise RuntimeError('Stage did not complete: '+stage)
        if stage=='warmup' and elapsed>.8:
            base_fov=manager.get_fov_angle(); set_key('RightMouseButton',True); move_stage('guard_idle')
        elif stage=='guard_idle' and elapsed>.25:
            check(combat.is_guarding() and combat.get_current_action()==unreal.SamuraiActionId.BLOCK,'Actual RMB starts held Block')
            check(str(anim.locomotion_state)=='GuardIdle' and bool(anim.guarding),'Held idle uses native DefenseL guard pose')
            guard_serial=combat.action_serial
            begin_direction()
        elif stage=='guard_move':
            direction_kept_guard &= combat.get_current_action()==unreal.SamuraiActionId.BLOCK and combat.action_serial==guard_serial and combat.is_guarding()
            if str(anim.locomotion_state)=='GuardMove' and bool(anim.guarding): direction_saw_move=True
            if elapsed>.55:
                set_key(direction_keys[direction_index],False); move_stage('guard_brake')
        elif stage=='guard_brake' and elapsed>.22:
            end=pawn.get_actor_location(); delta=(end.x-direction_start.x,end.y-direction_start.y)
            along=delta[0]*direction_axis[0]+delta[1]*direction_axis[1]
            across=delta[0]*-direction_axis[1]+delta[1]*direction_axis[0]
            key=direction_keys[direction_index]
            report['directions'].append({'key':key,'start':xyz(direction_start),'end':xyz(end),'along_cm':along,'across_cm':across})
            check(direction_kept_guard and combat.action_serial==guard_serial,key+' movement never cancels or restarts held Block')
            check(direction_saw_move and along>35 and abs(across)<20,key+' uses GuardMove and moves the real capsule in the requested direction',along_cm=along,across_cm=across)
            direction_index+=1
            if direction_index<len(direction_keys): begin_direction()
            else: pulse('T'); move_stage('practice_enable')
        elif stage=='practice_enable' and elapsed>.16:
            targets=list(unreal.GameplayStatics.get_all_actors_of_class(world,unreal.SamuraiTrainingTarget))
            enabled=[a for a in targets if a.is_guard_practice_enabled()]
            check(len(enabled)==1,'Actual T input enables exactly one original training target')
            if len(enabled)!=1: raise RuntimeError('No unique T-selected practice target')
            target=enabled[0]
            airborne=reaction()
            initial_launches=airborne.launch_count if airborne else 0
            initial_slams=airborne.slam_count if airborne else 0
            initial_landings=airborne.landing_count if airborne else 0
            target_start_z=target.get_actor_location().z
            report['practice_target']=target.get_path_name(); move_stage('approach')
        elif stage=='approach':
            position=pawn.get_actor_location(); goal=target.get_actor_location()
            # Visual-only takes approach a little closer through the same WASD
            # input, away from the uppercut's reach edge. The full gameplay test
            # retains its original 285cm fixture and every damage assertion.
            approach_distance=260 if capture_mode!='none' else 285
            if distance2(position,goal)<=approach_distance:
                stop_movement(); move_stage('receive_block')
            else:
                if elapsed>12: raise RuntimeError('Could not reach practice target through WASD')
                dx,dy=goal.x-position.x,goal.y-position.y; size=math.hypot(dx,dy)
                yaw=math.radians(camera.get_view_yaw())
                f=(dx*math.cos(yaw)+dy*math.sin(yaw))/size
                r=(-dx*math.sin(yaw)+dy*math.cos(yaw))/size
                desired=set()
                if abs(f)>.35: desired.add('W' if f>0 else 'S')
                if abs(r)>.35: desired.add('D' if r>0 else 'A')
                for key in direction_keys: set_key(key,key in desired)
        elif stage=='receive_block':
            if combat.block_hit_count>initial_block_hits:
                block_seen_at=t; block_attack_serial=target.practice_attack_serial
                hit_montage=combat.get_guard_hit_montage()
                check(health()==initial_health,'Real practice sweep is blocked without losing Health')
                check(hit_montage is not None and anim.montage_is_playing(hit_montage),'Real blocked impact starts GuardReaction montage')
                report['block_hit_montage']=hit_montage.get_path_name() if hit_montage else None
                check(combat.is_guarding(),'Blocked-hit feedback preserves the foreground Block action')
                move_stage('block_reaction_capture')
        elif stage=='block_reaction_capture' and elapsed>.07:
            move_stage('wait_next_windup')
        elif stage=='wait_next_windup':
            if target.practice_attack_phase==unreal.SamuraiPracticeAttackPhase.WINDUP and target.practice_attack_serial>block_attack_serial:
                move_stage('time_parry')
        elif stage=='time_parry' and elapsed>.45:
            pulse('LeftMouseButton'); move_stage('parry_input')
        elif stage=='parry_input':
            parry_seen |= combat.get_current_action()==unreal.SamuraiActionId.PARRY
            if combat.is_precision_defense_holding():
                check(parry_seen,'RMB plus actual LMB replaces held guard with Parry')
                check(combat.precision_defense_count==initial_precision+1,'The real practice attack produces exactly one precision defense')
                check(health()==initial_health,'Precision defense prevents the incoming real GAS damage')
                hold_started_at=rt; hold_samples.append(s)
                hold_camera_start=manager.get_camera_location()
                skill_target_health=target.get_health()
                set_key('RightMouseButton',False)
                report['events'].append({'event':'RMB released during confirmed precision hold','time':t,'real_time':rt})
                move_stage('precision_hold')
        elif stage=='precision_hold':
            max_precision_weight=max(max_precision_weight,camera.precision_defense_weight)
            min_hold_fov=min(min_hold_fov,manager.get_fov_angle())
            max_hold_camera_translation=max(max_hold_camera_translation,math.dist(xyz(manager.get_camera_location()),xyz(hold_camera_start)))
            if combat.is_precision_defense_holding():
                hold_samples.append(s)
                if capture_mode=='precision' and rt-hold_started_at>.10 and camera.precision_defense_weight>.7:
                    check(camera.camera_body_distance>camera.character_hide_distance,'Precision framing remains outside player-body concealment distance')
                    capture('03_precision_contact'); move_stage('capture_finish'); return
            if combat.is_counter_skill():
                check(combat.counter_skill_count==initial_counter+1,'Counter Skill activates once even though RMB was released')
                check(combat.get_current_action()==unreal.SamuraiActionId.COUNTER,'Automatic follow-up uses the dedicated aerial Counter action')
                montage=anim.get_current_active_montage()
                report['counter_montage']=montage.get_path_name() if montage else None
                hold_positions=[v['position'] for v in hold_samples]
                hold_times=[v['montage_time'] for v in hold_samples if v['montage_time'] is not None]
                hold_motion=max(math.dist(p,hold_positions[0]) for p in hold_positions)
                observed_hold=hold_samples[-1]['real_time']-hold_samples[0]['real_time']
                check(len(hold_times)>2 and max(hold_times)-min(hold_times)<.001 and hold_motion<.1,
                      'Precision hold freezes montage progression and capsule while camera continues',observed_seconds=observed_hold,capsule_drift_cm=hold_motion)
                check(max_precision_weight>.7 and max_hold_camera_translation>3 and 76<min_hold_fov<87,
                      'Precision defense changes actual camera position with restrained FOV',camera_translation_cm=max_hold_camera_translation,min_fov=min_hold_fov)
                check(max_impulse>.001 and 0<max_impulse_translation<4 and 0<max_impulse_rotation<1,
                      'Precision defense produces a restrained translational and rotational impulse',translation_cm=max_impulse_translation,rotation_degrees=max_impulse_rotation)
                counter_started=pawn.get_actor_location(); counter_camera_start=manager.get_camera_location()
                counter_serial=combat.action_serial
                counter_no_input_start=pawn.get_actor_location()
                report['counter_start']=xyz(counter_started); move_stage('aerial_counter')
        elif stage=='aerial_counter':
            max_counter_weight=max(max_counter_weight,camera.aerial_counter_weight)
            max_counter_fov=max(max_counter_fov,manager.get_fov_angle())
            if camera.aerial_counter_weight>.8: max_counter_lag=max(max_counter_lag,camera.counter_camera_lag)
            root_z=pawn.get_actor_location().z-counter_started.z
            max_counter_root_z=max(max_counter_root_z,root_z)
            max_target_root_z=max(max_target_root_z,target.get_actor_location().z-target_start_z)
            phase=combat.get_current_phase(); is_counter=combat.is_counter_skill()
            ability=combat.get_active_ability(); montage_time=ability.get_montage_position() if ability else -1
            if not counter_recovery_seen:
                counter_protected &= is_counter and combat.action_serial==counter_serial
                if is_counter and phase==unreal.SamuraiActionPhase.RECOVERY: counter_recovery_seen=True
                elif is_counter:
                    protected_move_gate &= not combat.can_move()
                    spam_input_observed |= pawn.move_input.x*pawn.move_input.x+pawn.move_input.y*pawn.move_input.y>.001
                    # Real mapped presses exercise all interruption layers. Stop well
                    # before authored Recovery so a legitimate cancel is not a failure.
                    if .08<montage_time<.95 and t-last_spam_time>.16:
                        for key in spam_keys: pulse(key,.055)
                        counter_spam_batches+=1; last_spam_time=t
                        report['events'].append({'event':'protected counter actual-input spam','time':t,'montage_time':montage_time,'keys':spam_keys[:]})
            if montage_time>=1.02 or not is_counter: stop_spam()
            if pawn.move_input.x*pawn.move_input.x+pawn.move_input.y*pawn.move_input.y<.0001:
                if counter_no_input_start is None: counter_no_input_start=pawn.get_actor_location()
                counter_max_no_input_travel=max(counter_max_no_input_travel,math.dist(xyz(pawn.get_actor_location()),xyz(counter_no_input_start)))
            else: counter_no_input_start=None
            if not practice_disabled and elapsed>.1:
                # Stop further drill attacks through the real T mapping once this
                # counter has begun. Target collision/damage remain unchanged.
                pulse('T'); practice_disabled=True
            airborne=reaction()
            if is_counter and root_z>60 and camera.aerial_launch_weight>.75:
                player_view=framing(pawn.get_actor_location())
                enemy_view=framing(target.get_actor_location()+unreal.Vector(0,0,80))
                air_camera_samples.append({'time':t,'root_z':root_z,'player':player_view,'target':enemy_view,
                                           'fov':s['fov'],'roll':s['camera_roll']})
            source_seconds=s['source_time_seconds']
            if capture_mode=='lift' and airborne and airborne.launch_count>initial_launches and source_seconds is not None and .46<=source_seconds<=.58:
                check(airborne.is_airborne(),'Lift image follows the actual launch collision in source interval 0.46-0.58s')
                report['capture_request_camera_sample']=s
                capture('04_counter_lift'); move_stage('capture_finish'); return
            if capture_mode=='apex' and airborne and airborne.launch_count>initial_launches and root_z>240 and montage_time>.66:
                check(airborne.is_airborne(),'Apex image follows a confirmed real uppercut hit and target launch')
                capture('04_counter_apex'); move_stage('capture_finish'); return
            if capture_mode=='slam' and airborne and airborne.slam_count>initial_slams and s['slam_hit_stop_count']>initial_slam_hit_stops and s['slam_feedback_count']>initial_slam_feedbacks and s['slam_push_in_weight']>.98:
                check(max_counter_root_z>200,'Slam impact image follows the real jump, damaging slam and active push-in')
                report['capture_request_camera_sample']=s
                capture('05_counter_slam_impact'); move_stage('capture_finish'); return
            if combat.get_current_action()==unreal.SamuraiActionId.NONE and elapsed>.5:
                if capture_mode!='none': raise RuntimeError('Requested capture event never occurred: '+capture_mode)
                travel=distance2(pawn.get_actor_location(),counter_started)
                camera_travel=distance2(manager.get_camera_location(),counter_camera_start)
                report.update({'counter_distance_cm':travel,'counter_camera_distance_cm':camera_travel,
                               'max_precision_weight':max_precision_weight,'min_hold_fov':min_hold_fov,
                               'max_counter_weight':max_counter_weight,'max_counter_fov':max_counter_fov,'max_counter_camera_lag_cm':max_counter_lag,
                               'target_health_before_counter':skill_target_health,'target_health_after_counter':target.get_health(),
                               'max_counter_root_z_cm':max_counter_root_z,'max_target_root_z_cm':max_target_root_z,
                               'counter_no_input_travel_cm':counter_max_no_input_travel,'protected_spam_batches':counter_spam_batches,
                               'air_camera_samples':air_camera_samples})
                check(travel>50 and max_counter_root_z>200 and counter_max_no_input_travel>5,
                      'Aerial Counter root motion moves the capsule horizontally and over 200cm vertically, including without movement input',distance_cm=travel,max_root_z_cm=max_counter_root_z,no_input_travel_cm=counter_max_no_input_travel)
                check(counter_protected and counter_recovery_seen and counter_spam_batches>=3 and spam_input_observed and protected_move_gate,
                      'Real W/LMB/F/Alt/Space/RMB presses cannot cancel Counter Windup or Active',spam_batches=counter_spam_batches,movement_input_observed=spam_input_observed)
                check(airborne and airborne.launch_count==initial_launches+1 and airborne.slam_count==initial_slams+1,
                      'Confirmed collision groups launch and slam the original target exactly once',launches=airborne.launch_count if airborne else 0,slams=airborne.slam_count if airborne else 0)
                check(airborne and max_target_root_z>200 and airborne.landing_count==initial_landings+1 and not airborne.is_airborne(),
                      'Enemy physically rises and lands through the swept reaction component',max_target_root_z_cm=max_target_root_z,landings=airborne.landing_count if airborne else 0)
                check(abs(root_z)<12 and pawn.character_movement.is_moving_on_ground(),'Player capsule returns to ground movement after aerial root motion',final_root_z_cm=root_z)
                check(max_counter_weight>.8 and camera_travel>30,'Aerial camera follows actual capsule translation',camera_travel_cm=camera_travel)
                check(len(air_camera_samples)>=3 and all(v['player']['inside'] and v['target']['inside'] for v in air_camera_samples),
                      'Airborne composition retains both player and target in the rendered camera frustum',samples=len(air_camera_samples))
                check(all(math.isfinite(v['fov']) and 55<=v['fov']<=110 and abs(v['roll'])<.01 for v in air_camera_samples),
                      'Airborne camera has finite restrained FOV and zero roll')
                check(target.get_health()<skill_target_health,'Automatic counter physically hits and damages the original training target')
                check(not target.is_guard_practice_enabled(),'Actual T disables further practice swings after this counter begins')
                move_stage('finish_blend')
        elif stage=='finish_blend' and elapsed>.3 and (not camera.is_combat_presentation_active() or elapsed>1.5):
            validate_counter_camera()
            validate_slam_feedback()
            check(combat.precision_defense_count==initial_precision+1 and combat.counter_skill_count==initial_counter+1,'One incoming precision-defense hit produces one automatic Counter only')
            check(health()==initial_health,'Guard and precision-defense practice sequence preserves player Health')
            check(not combat.is_guarding() and not combat.is_precision_defense_holding() and not combat.is_counter_skill(),'Released guard and completed counter leave no defensive state behind')
            check(not camera.is_combat_presentation_active() and camera.precision_defense_weight<.02 and camera.aerial_counter_weight<.02 and camera.aerial_launch_weight<.02,'Combat camera returns to ordinary framing after the counter')
            report['camera_cleanup_seconds_after_action']=elapsed
            check(not report['captures'],'Gameplay verification completed without screenshot readback across hit windows')
            report['failures']=sum(not c['passed'] for c in report['checks'])
            report['status']='passed' if report['failures']==0 else 'failed'
            finish()
        elif stage=='capture_finish' and elapsed>.25:
            stop_spam()
            check(len(report['captures'])==1,'Independent capture pass requested only its selected frame')
            for path in report['captures']: check(os.path.isfile(path) and os.path.getsize(path)>1024,'Rendered original-map screenshot '+os.path.basename(path))
            report['failures']=sum(not c['passed'] for c in report['checks'])
            report['status']='passed' if report['failures']==0 else 'failed'
            finish()
    except Exception:
        report['status']='failed'; report['error']=traceback.format_exc(); unreal.log_error(report['error']); finish()

handle=unreal.register_slate_post_tick_callback(tick)
unreal.log('SAMURAI_GUARD_PIE validation registered')
