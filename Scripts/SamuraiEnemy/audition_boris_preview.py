"""Dedicated transient rendered source-animation audition, not gameplay evidence.

Each picture is naturally played from the start, stopped at its sample time, and
read from the actual PIE viewport after two rendered frames. Nothing is saved to
the level or source assets. Existing gameplay actors are hidden for this preview.
"""
import json
import os
import time
import traceback
import unreal

flags = unreal.SystemLibrary.get_command_line().lower().split()
extra_only = '-samuraiborisauditionextra' in flags
presentation_only = '-samuraiborisauditionpresentation' in flags
if extra_only and presentation_only:
    raise RuntimeError('Choose one dedicated audition set')
if not all(f in flags for f in ['-samuraiborisaudition', '-samuraienemypievalidate', '-samuraienemypiecapture']):
    raise RuntimeError('Dedicated audition flags required; this script closes its preview editor.')
ROOT = '/Game/ParagonBoris/Characters/Heroes/Boris'
PLAYER = '/Game/GhostSamurai_Bundle/GhostSamurai'
DIRECTORY = os.path.abspath(os.path.join(unreal.Paths.project_saved_dir(), 'CodexEnemy',
                                       'PresentationAudition' if presentation_only else 'Audition'))
os.makedirs(os.path.join(DIRECTORY, 'Frames'), exist_ok=True)
report = {'status': 'starting', 'scope': 'Source animation audition only; these frames are not gameplay hit validation.', 'frames': []}
choices = [(n, ROOT + '/Animations/' + n, ROOT + '/Meshes/Boris', ts) for n, ts in [
    ('RMB', [0., .10, .17, .30, .367, .50, 1.0]),
    ('Ultimate', [0., .50, .80, .867, 1.0, 1.10, 1.30, 1.60]),
    ('Primary_D', [0., .10, .167, .20, .30, .60]),
    ('Knockback_Bwd', [0., .067, .133, .20, .30, .45]),
    ('Knockback_Fwd', [0., .067, .133, .20, .30, .45])]]
choices += [(n, PLAYER + '/Katana/Apose/Hit/Inplace/' + n, PLAYER + '/Character/Mesh/SK_GhostSamurai', [0., .067, .133, .20, .30, .45])
            for n in ['GhostSamurai_APose_Large_Hit_1_Inplace', 'GhostSamurai_APose_Large_Hit_2_Inplace', 'GhostSamurai_APose_Large_Hit_Inplace']]
if extra_only:
    choices = [(n, ROOT + '/Animations/' + n, ROOT + '/Meshes/Boris', ts) for n, ts in [
        ('E_Forage_Ability', [0., .20, .35, .433, .50, .60, .80, 1.0, 1.40]),
        ('Q_Tracker_Ability_Success', [0., .40, .80, 1.10, 1.367, 1.50, 1.80, 2.10])]]
if presentation_only:
    choices = [(n, ROOT + '/Animations/' + n, ROOT + '/Meshes/Boris', ts) for n, ts in [
        ('Primary_C', [0., .10, .17, .233, .333, .50, .70, .966667]),
        ('Primary_D', [0., .10, .20, .30, .50, .80, 1.20, 1.766667]),
        ('RMB', [.95, 1.20, 1.50, 1.80, 2.133333]),
        ('Jump_Land', [0., .083333, .166667]),
        ('Jump_Land_Recovery', [0., .20, .50, .90, 1.50, 3., 6.40]),
        ('Ultimate', [1.10, 1.30, 1.60, 1.90, 2.333333])]]
tasks = [(n, path, mesh, t) for n, path, mesh, times in choices for t in times]
levels = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
editor = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem)
actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
stage, index, settle = 'load', 0, 0
world = pc = subject = component = camera = None
current = None
actual_position = 0.
started = time.monotonic()
handle = None


def xyz(v):
    return [float(v.x), float(v.y), float(v.z)]


def finish(error=None):
    global handle
    if handle is not None:
        unreal.unregister_slate_post_tick_callback(handle)
        handle = None
    report['status'] = 'failed' if error else 'complete'
    if error:
        report['error'] = error
        unreal.log_error(error)
    with open(os.path.join(DIRECTORY, 'boris-audition-presentation.json' if presentation_only else
                           'boris-audition-extra.json' if extra_only else 'boris-audition-preview.json'), 'w', encoding='utf-8') as stream:
        json.dump(report, stream, ensure_ascii=False, indent=2)
    levels.editor_request_end_play()
    unreal.SystemLibrary.quit_editor()


def tick(dt):
    global stage, index, settle, world, pc, subject, component, camera, current, actual_position
    try:
        if time.monotonic() - started > 240.:
            raise RuntimeError('Source preview timed out at ' + stage)
        if stage == 'load':
            if not levels.load_level('/Game/SamuraiEnemy/Maps/L_BorisCombatArena'):
                raise RuntimeError('Missing Boris arena')
            subject = actors.spawn_actor_from_class(unreal.SkeletalMeshActor, unreal.Vector(350, 0, 2), unreal.Rotator(pitch=0., yaw=-90., roll=0.))
            subject.set_editor_property('tags', ['BorisAuditionSubject'])
            subject.set_actor_enable_collision(False)
            position, target = unreal.Vector(1050, -440, 230), unreal.Vector(350, 0, 145)
            camera = actors.spawn_actor_from_class(unreal.CameraActor, position, unreal.MathLibrary.find_look_at_rotation(position, target))
            camera.set_editor_property('tags', ['BorisAuditionCamera'])
            camera.get_component_by_class(unreal.CameraComponent).set_field_of_view(45.)
            stage = 'begin'
            return
        if stage == 'begin':
            levels.editor_request_begin_play()
            stage = 'wait'
            return
        if stage == 'wait':
            world = editor.get_game_world()
            if not world:
                return
            pc = unreal.GameplayStatics.get_player_controller(world, 0)
            subjects = unreal.GameplayStatics.get_all_actors_with_tag(world, 'BorisAuditionSubject')
            cameras = unreal.GameplayStatics.get_all_actors_with_tag(world, 'BorisAuditionCamera')
            if not pc or not subjects or not cameras:
                return
            subject, camera = subjects[0], cameras[0]
            rotation = subject.get_actor_rotation()
            if abs(rotation.pitch) > .1 or abs(rotation.roll) > .1 or abs(rotation.yaw + 90.) > .1:
                raise RuntimeError('Audition subject must stand upright with yaw -90: ' + str(rotation))
            component = subject.get_component_by_class(unreal.SkeletalMeshComponent)
            component.set_editor_property('visibility_based_anim_tick_option', unreal.VisibilityBasedAnimTickOption.ALWAYS_TICK_POSE_AND_REFRESH_BONES)
            for enemy in unreal.GameplayStatics.get_all_actors_of_class(world, unreal.SamuraiEnemyCharacter):
                enemy.set_ai_enabled(False)
                enemy.set_actor_hidden_in_game(True)
            player = unreal.GameplayStatics.get_player_pawn(world, 0)
            if player:
                player.set_actor_hidden_in_game(True)
            pc.set_view_target_with_blend(camera, 0.)
            unreal.SystemLibrary.execute_console_command(world, 'showhud', pc)
            unreal.SystemLibrary.execute_console_command(world, 'LevelEditor.ToggleImmersive', pc)
            stage = 'next'
            return
        if stage == 'next':
            if index >= len(tasks):
                finish()
                return
            name, path, mesh_path, goal = tasks[index]
            clip, mesh = unreal.load_asset(path), unreal.load_asset(mesh_path)
            if not clip or not mesh:
                raise RuntimeError('Missing preview asset ' + path)
            length = float(clip.get_editor_property('sequence_length'))
            current = (name, path, min(goal, max(0., length - .001)))
            component.set_skeletal_mesh_asset(mesh)
            component.set_animation_mode(unreal.AnimationMode.ANIMATION_SINGLE_NODE)
            component.play_animation(clip, False)
            component.set_play_rate(0.)
            settle = 0
            stage = 'warm'
            return
        if stage == 'warm':
            # Evaluate a newly loaded source at zero before playback. This keeps
            # setup hitches out of the sampled time and makes the zero frame real.
            settle += 1
            if settle < 3:
                return
            if current[2] <= .0001:
                actual_position = float(component.get_position())
                component.stop()
                settle = 0
                stage = 'capture'
                return
            component.set_play_rate(.5)
            stage = 'play'
            return
        if stage == 'play':
            if component.get_position() + .0001 < current[2]:
                return
            actual_position = float(component.get_position())
            component.stop()
            settle = 0
            stage = 'capture'
            return
        if stage == 'capture':
            settle += 1
            if settle < 3:
                return
            name, path, goal = current
            filename = os.path.join(DIRECTORY, 'Frames', '%02d_%s_%04d.png' % (index, name, round(goal * 1000)))
            if not unreal.SamuraiEnemyAssetLibrary.capture_pie_viewport(pc, filename):
                raise RuntimeError('Actual viewport readback failed')
            bones = [b for b in ['root', 'pelvis', 'head', 'hand_l', 'hand_r', 'foot_l', 'foot_r'] if component.does_socket_exist(b)]
            report['frames'].append({'name': name, 'source': path, 'requested_source_time': goal,
                                     'actual_source_time': actual_position, 'image': filename,
                                     'stage_actor_rotation': str(subject.get_actor_rotation()),
                                     'world_bones': {b: xyz(component.get_socket_location(b)) for b in bones}})
            unreal.log('BORIS_AUDITION_FRAME ' + str(index) + ' ' + name + ' ' + str(actual_position))
            index += 1
            stage = 'next'
    except Exception:
        finish(traceback.format_exc())


handle = unreal.register_slate_post_tick_callback(tick)
unreal.log('BORIS_AUDITION_PREVIEW_REGISTERED')
