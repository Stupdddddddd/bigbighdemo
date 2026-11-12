"""Original-map PIE test using live keyboard/mouse mappings, without fixture overrides.

Run through RunRootMotionPIEValidation.ps1 in its own unattended editor.
This script starts PIE, injects three LMB presses and F, checks capsule travel
against each authored root track, writes JSON/screenshots, and closes that editor.
It never saves assets or changes animation, movement, collision, or pawn position.
"""
import unreal, json, math, os, time, traceback

if '-samurairootmotionpievalidate' not in unreal.SystemLibrary.get_command_line().lower().split():
    raise RuntimeError('Use RunRootMotionPIEValidation.ps1: this test closes its own editor when finished.')

directory = os.path.join(unreal.Paths.project_saved_dir(), 'CodexCombat')
output = os.path.join(directory, 'root-motion-pie.json')
captures = os.path.join(directory, 'RootMotionPIE')
os.makedirs(captures, exist_ok=True)
report = {'status':'starting', 'method':'Original map PIE + Input.+key (F, LeftMouseButton); no gameplay fixture overrides',
          'samples':[], 'checks':[], 'actions':[], 'captures':[], 'sessions':[]}
level = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
editor = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem)
started = time.monotonic()
stage = 0
stage_time = 0
index = 0
action_seen = False
handle = None
world = pc = pawn = combat = anim = None
tests = [(unreal.SamuraiActionId.LIGHT1, 'LeftMouseButton', 'Light1'),
         (unreal.SamuraiActionId.LIGHT2, 'LeftMouseButton', 'Light2'),
         (unreal.SamuraiActionId.LIGHT3, 'LeftMouseButton', 'Light3'),
         (unreal.SamuraiActionId.SKILL, 'F', 'Skill')]

def xyz(v): return [v.x,v.y,v.z]
def check(ok, text): report['checks'].append({'passed':bool(ok),'name':text})
def command(text): unreal.SystemLibrary.execute_console_command(world,text,pc)
def save():
    with open(output,'w',encoding='utf-8') as f: json.dump(report,f,ensure_ascii=False,indent=2)
def capture(label):
    path = os.path.abspath(os.path.join(captures,label+'.png'))
    command('Shot filename="'+path+'" -nosuffix')
    report['captures'].append(path)
def finish():
    global handle
    if handle: unreal.unregister_slate_post_tick_callback(handle); handle=None
    save()
    level.editor_request_end_play()
    unreal.SystemLibrary.quit_editor()
def tick(dt):
    global stage,stage_time,index,action_seen,world,pc,pawn,combat,anim
    try:
        if time.monotonic()-started > 120: raise RuntimeError('PIE timeout at stage '+str(stage))
        if stage == 8:
            if not level.is_in_play_in_editor(): stage=0
            return
        if stage == 0:
            level.editor_request_begin_play(); stage=1; return
        if stage == 1:
            world=editor.get_game_world()
            if not world: return
            pc=unreal.GameplayStatics.get_player_controller(world,0)
            pawn=unreal.GameplayStatics.get_player_pawn(world,0)
            if not pc or not pawn: return
            combat=pawn.get_component_by_class(unreal.SamuraiCombatComponent)
            anim=pawn.mesh.get_anim_instance()
            report.update({'pawn':pawn.get_path_name(), 'pawn_class':pawn.get_class().get_path_name(),
                           'world':world.get_path_name(), 'anim_class':anim.get_class().get_path_name(),
                           'root_motion_mode':str(anim.get_editor_property('root_motion_mode')),
                           'role':str(pawn.get_local_role()), 'config':combat.config.get_path_name(),
                           'initial_position':xyz(pawn.get_actor_location())})
            report['sessions'].append({'starts_with':tests[index][2], 'spawn':xyz(pawn.get_actor_location()),
                                       'note':'Fresh PIE from original PlayerStart, to avoid accumulating travel into the training targets'})
            check(anim.get_editor_property('root_motion_mode')==unreal.RootMotionMode.ROOT_MOTION_FROM_MONTAGES_ONLY,
                  'Actual PIE AnimInstance extracts montage Root Motion')
            check(pawn.get_local_role()==unreal.NetRole.ROLE_AUTHORITY, 'Actual PIE pawn has standalone authority')
            stage_time=unreal.GameplayStatics.get_time_seconds(world); stage=2; save(); return
        now=unreal.GameplayStatics.get_time_seconds(world)
        action=combat.get_current_action()
        ability=combat.get_active_ability()
        montage=anim.get_current_active_montage()
        report['samples'].append({'time':now,'stage':stage,'position':xyz(pawn.get_actor_location()),
                                  'velocity':xyz(pawn.get_velocity()),'action':str(action),
                                  'phase':str(combat.get_current_phase()),
                                  'montage':montage.get_path_name() if montage else None,
                                  'montage_time':ability.get_montage_position() if ability else None})
        elapsed=now-stage_time
        if stage==2 and elapsed>1:
            capture('00_before_'+tests[index][2]); stage=3; stage_time=now
        elif stage==3 and elapsed>.15:
            action_id,key,label=tests[index]
            config=combat.get_action_config(action_id)
            clip=config.get_editor_property('animation')
            length=float(clip.get_editor_property('sequence_length'))
            root0=unreal.AnimationLibrary.get_bone_pose_for_time(clip,'root',0,False).translation
            root1=unreal.AnimationLibrary.get_bone_pose_for_time(clip,'root',length,False).translation
            local_delta=root1-root0
            # Mesh relative yaw is -90 degrees; include current actor facing.
            yaw=math.radians(pawn.get_actor_rotation().yaw + pawn.mesh.get_editor_property('relative_rotation').yaw)
            expected=[math.cos(yaw)*local_delta.x-math.sin(yaw)*local_delta.y,
                      math.sin(yaw)*local_delta.x+math.cos(yaw)*local_delta.y]
            report['actions'].append({'action':label,'key':key,'start':xyz(pawn.get_actor_location()),
                                      'clip':clip.get_path_name(),'montage':config.get_editor_property('montage').get_path_name(),
                                      'expected_delta_xy_cm':expected,'started_at':now})
            check(clip.get_editor_property('enable_root_motion') and config.get_editor_property('require_animation_root_motion'),
                  label+' actual config requires an enabled Root Motion clip')
            command('Input.+key '+key)
            action_seen=False; stage=4; stage_time=now
        elif stage in [4,5]:
            action_id,key,label=tests[index]
            if action==action_id: action_seen=True
            if stage==4 and elapsed>.1:
                command('Input.-key '+key); stage=5
            if stage==5 and action_seen and action==unreal.SamuraiActionId.NONE and elapsed>.4:
                # Wait for montage blend out before comparing final capsule endpoint.
                stage=6; stage_time=now
            if elapsed>5: raise RuntimeError(label+' did not start/end through '+key)
        elif stage==6 and elapsed>.22:
            row=report['actions'][-1]
            end=xyz(pawn.get_actor_location())
            actual=[end[i]-row['start'][i] for i in range(2)]
            error=math.dist(actual,row['expected_delta_xy_cm'])
            row.update({'end':end,'actual_delta_xy_cm':actual,'distance_cm':math.hypot(*actual),'endpoint_error_cm':error})
            check(error<max(15,math.hypot(*row['expected_delta_xy_cm'])*.07),
                  row['action']+' live key input moves capsule along authored root track')
            check(anim.get_current_active_montage() is None, row['action']+' montage cleaned up after completion')
            capture('%02d_after_%s'%(index+1,row['action']))
            index+=1
            stage=7 if index==len(tests) else 3
            if index==3:
                # End/restart PIE normally. All actors and original collisions are
                # recreated by the original map, with no test teleport or overrides.
                stage=8
                level.editor_request_end_play()
            stage_time=now; save()
        elif stage==7 and elapsed>1:
            for path in report['captures']: check(os.path.isfile(path) and os.path.getsize(path)>1024, 'Rendered PIE capture '+os.path.basename(path))
            report['failures']=sum(not c['passed'] for c in report['checks'])
            report['status']='passed' if report['failures']==0 else 'failed'
            finish()
    except Exception:
        report['status']='failed'; report['error']=traceback.format_exc(); unreal.log_error(report['error']); finish()

handle=unreal.register_slate_post_tick_callback(tick)
unreal.log('SAMURAI_ROOT_MOTION_PIE validation registered')
