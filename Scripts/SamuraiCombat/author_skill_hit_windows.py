"""Add authored hit windows and use the matching GhostSamurai root-motion skill.

Existing phase markers and existing hit-window edits are preserved. Vendor assets
are read only; the root clip used for gameplay belongs to SamuraiCombat.
"""
import json
import os
import traceback
import unreal

OUT = os.path.join(unreal.Paths.project_saved_dir(), 'CodexCombat', 'skill-hit-window-assets.json')
REPORT = {'status': 'started', 'actions': []}
ROOT_SOURCE = '/Game/GhostSamurai_Bundle/GhostSamurai/Katana/Apose/Attack/Root/GhostSamurai_APose_SPAttack01_Root'
ROOT_COPY = '/Game/SamuraiCombat/Animations/A_Skill_Root'

try:
    window_class = unreal.load_class(None, '/Script/bigbighdemo.SamuraiHitWindowNotifyState')
    if not window_class:
        raise RuntimeError('Build SamuraiHitWindowNotifyState first')
    config = unreal.load_asset('/Game/SamuraiCombat/DA_SamuraiCombatConfig')
    source = unreal.load_asset(ROOT_SOURCE)
    unreal.EditorAssetLibrary.make_directory('/Game/SamuraiCombat/Animations')
    root_clip = unreal.load_asset(ROOT_COPY)
    if not root_clip:
        root_clip = unreal.EditorAssetLibrary.duplicate_asset(ROOT_SOURCE, ROOT_COPY)
    if not root_clip:
        raise RuntimeError('Could not create project-owned root-motion clip')
    root_clip.set_editor_property('enable_root_motion', True)
    root_clip.set_editor_property('root_motion_root_lock', unreal.RootMotionRootLock.ANIM_FIRST_FRAME)
    root_clip.set_editor_property('force_root_lock', False)
    if not unreal.EditorAssetLibrary.save_loaded_asset(root_clip, False):
        raise RuntimeError('Root-motion clip save failed')
    config.modify()
    for action in config.get_editor_property('actions'):
        action_id = action.get_editor_property('id')
        if action_id not in [unreal.SamuraiActionId.LIGHT1, unreal.SamuraiActionId.LIGHT2,
                             unreal.SamuraiActionId.LIGHT3, unreal.SamuraiActionId.SKILL]:
            continue
        action.modify()
        montage = action.get_editor_property('montage')
        if not montage:
            raise RuntimeError('A saved montage is required for '+str(action_id))
        montage.modify()
        if action_id == unreal.SamuraiActionId.SKILL:
            tracks = list(montage.get_editor_property('slot_anim_tracks'))
            if len(tracks) != 1:
                raise RuntimeError('Skill must use one FullBody track')
            anim_track = tracks[0].get_editor_property('anim_track')
            segments = list(anim_track.get_editor_property('anim_segments'))
            if len(segments) != 1:
                raise RuntimeError('Skill migration expects one original SPAttack01 segment')
            if root_clip.get_editor_property('skeleton') != montage.get_editor_property('skeleton'):
                raise RuntimeError('Root clip skeleton mismatch')
            if abs(root_clip.get_editor_property('sequence_length') - montage.get_editor_property('sequence_length')) > .001:
                raise RuntimeError('Root clip length differs; preserving phase edits requires manual mapping')
            segments[0].set_editor_property('anim_reference', root_clip)
            anim_track.set_editor_property('anim_segments', segments)
            tracks[0].set_editor_property('anim_track', anim_track)
            montage.set_editor_property('slot_anim_tracks', tracks)
            action.set_editor_property('animation', root_clip)
            action.set_editor_property('require_animation_root_motion', True)
        events = unreal.AnimationLibrary.get_animation_notify_events(montage)
        active = recovery = None
        existing_windows = []
        for event in events:
            notify = event.get_editor_property('notify')
            state = event.get_editor_property('notify_state_class')
            if notify and notify.get_class().get_name() == 'SamuraiActionPhaseNotify':
                # Use the actual trigger time. The 1ms inset also separates any
                # UE segment-boundary offset from the new native branching points.
                t = unreal.AnimationLibrary.get_anim_notify_event_trigger_time(event)
                phase = notify.get_editor_property('phase')
                if phase == unreal.SamuraiActionPhase.ACTIVE: active = t
                elif phase == unreal.SamuraiActionPhase.RECOVERY: recovery = t
            if state and state.get_class().get_name() == 'SamuraiHitWindowNotifyState':
                existing_windows.append(state)
        if active is None or recovery is None or recovery-active <= .004:
            raise RuntimeError('Missing or insufficient Active range in '+montage.get_path_name())
        created = False
        if not existing_windows:
            track_name = '04 Damage Windows'
            unreal.AnimationLibrary.add_animation_notify_track(montage, track_name, unreal.LinearColor(1,.4,.1,1))
            # Separate native branching points, while preserving the existing strike range.
            begin, end = active+.001, recovery-.001
            state = unreal.AnimationLibrary.add_animation_notify_state_event(montage, track_name, begin, end-begin, window_class)
            if not state:
                raise RuntimeError('Hit window creation failed')
            state.set_editor_property('hit_group', 'Hit1')
            state.set_editor_property('damage_multiplier', 1.0)
            created = True
        action.set_editor_property('use_montage_hit_windows', True)
        if not unreal.EditorAssetLibrary.save_loaded_asset(montage, False):
            raise RuntimeError('Montage save failed')
        REPORT['actions'].append({'action':str(action_id), 'montage':montage.get_path_name(),
                                  'active_source_range':[active,recovery], 'created_hit_window':created,
                                  'existing_hit_windows_preserved':not created,
                                  'root_motion_required':action.get_editor_property('require_animation_root_motion')})
    if not unreal.EditorAssetLibrary.save_loaded_asset(config, False):
        raise RuntimeError('Config save failed')
    REPORT['root_source'] = ROOT_SOURCE
    REPORT['root_clip'] = ROOT_COPY
    REPORT['status'] = 'complete'
    unreal.log('SAMURAI_SKILL_HIT_WINDOWS_OK')
except Exception:
    REPORT['status'] = 'failed'
    REPORT['error'] = traceback.format_exc()
    raise
finally:
    with open(OUT, 'w', encoding='utf-8') as stream:
        json.dump(REPORT, stream, ensure_ascii=False, indent=2)
