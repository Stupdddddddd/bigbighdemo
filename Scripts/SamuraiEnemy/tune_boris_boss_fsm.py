"""Versioned, explicit migration of the five owned Boris moves to Boss FSM data.

Only newly introduced tactical role/follow-up/recovery fields are authored.
Damage, cooldowns, range, root tracks and notify windows remain authoritative.
Writes require -SamuraiApplyEnemyAssets -SamuraiApplyBorisBossFSM.
"""
import datetime
import json
import os
import shutil
import traceback
import unreal

FLAGS = unreal.SystemLibrary.get_command_line().lower().split()
APPLY = '-samuraiapplyborisbossfsm' in FLAGS
ROOT = '/Game/SamuraiEnemy/Boris'
TAG = 'SamuraiBorisBossFSM'
VERSION = 'legal_range_roles_followups_recovery_v1'
DIRECTORY = os.path.join(unreal.Paths.project_saved_dir(), 'CodexEnemy')
BACKUP = os.path.join(DIRECTORY, 'BossFSMBackups', datetime.datetime.now(datetime.timezone.utc).strftime('%Y%m%d-%H%M%S-%f'))
REPORT = {'status': 'starting', 'apply_requested': APPLY, 'version': VERSION, 'moves': [], 'backups': []}
DEFINITIONS = {
    'Probe': ('PRESSURE', ['DoubleClaw', 'HeavyClaw', 'LeapSlam'], 0., False),
    'DoubleClaw': ('PRESSURE', ['HeavyClaw', 'LeapSlam'], 0., False),
    'HeavyClaw': ('FINISHER', [], .08, True),
    'LeapSlam': ('FINISHER', [], .12, True),
    'LowGrab': ('GAP_CLOSER', ['Probe', 'DoubleClaw'], .08, False)}
CONFIG_FIELDS = {'engagement_distance': 155., 'engagement_acceptance_radius': 8.,
    'orbit_minimum_seconds': .18, 'orbit_retry_seconds': .4, 'reposition_timeout_seconds': .8,
    'move_repeat_weight_multiplier': .35, 'eligible_skip_weight_bonus': .15, 'follow_up_context_seconds': 1.5}
PROTECTED = ['damage', 'play_rate', 'min_range', 'max_range', 'preferred_range', 'weight', 'cooldown',
    'uses_authored_root_motion', 'root_motion_min_forward', 'root_motion_max_forward', 'root_motion_end_forward',
    'root_motion_forward_at_first_hit', 'signature_move', 'max_ready_move_skips', 'tracking_end_time',
    'block_recoil_distance', 'block_recoil_seconds', 'impact_hit_pause_seconds', 'impact_hit_pause_multiplier',
    'impact_camera_strength', 'impact_reaction_seconds', 'impact_knockback_distance', 'impact_knockback_seconds',
    'knocks_player_down', 'knockdown_horizontal_speed', 'knockdown_vertical_speed', 'knockdown_ground_hold_seconds', 'knockdown_get_up_play_rate']
PROTECTED_REFS = ['montage', 'impact_reaction_montage', 'knockdown_air_montage', 'knockdown_land_montage', 'knockdown_get_up_montage']


def require(ok, message):
    if not ok:
        raise RuntimeError(message)


def path(asset):
    return asset.get_path_name() if asset else None


def backup(asset):
    package = path(asset).split('.')[0]
    require(package.startswith(ROOT + '/'), 'Backup restricted to owned Boris assets')
    if package in REPORT['backups']:
        return
    source = os.path.join(unreal.Paths.project_content_dir(), package[len('/Game/'):]) + '.uasset'
    destination = os.path.join(BACKUP, package[len(ROOT)+1:]) + '.uasset'
    require(os.path.isfile(source), 'Saved package required before migration: ' + source)
    os.makedirs(os.path.dirname(destination), exist_ok=True)
    shutil.copy2(source, destination)
    REPORT['backups'].append(package)


def save(asset):
    require(path(asset).startswith(ROOT + '/'), 'Cannot save outside owned Boris assets')
    require(unreal.EditorAssetLibrary.save_loaded_asset(asset, False), 'Save failed: ' + path(asset))


def protected_snapshot(move):
    result = {name: move.get_editor_property(name) for name in PROTECTED}
    result.update({name: path(move.get_editor_property(name)) for name in PROTECTED_REFS})
    montage = move.get_editor_property('montage')
    result['montage_length'] = float(montage.get_editor_property('sequence_length'))
    result['segments'] = []
    for track in montage.get_editor_property('slot_anim_tracks'):
        for part in track.get_editor_property('anim_track').get_editor_property('anim_segments'):
            result['segments'].append({'source': path(part.get_editor_property('anim_reference')),
                **{p: float(part.get_editor_property(p)) for p in ['start_pos', 'anim_start_time', 'anim_end_time', 'anim_play_rate']}})
    result['notifies'] = []
    for event in unreal.AnimationLibrary.get_animation_notify_events(montage):
        state = event.get_editor_property('notify_state_class')
        row = {'class': state.get_class().get_name() if state else str(event.get_editor_property('notify_name')),
            'start': float(unreal.AnimationLibrary.get_anim_notify_event_trigger_time(event)),
            'duration': float(unreal.AnimationLibrary.get_anim_notify_event_duration(event))}
        if isinstance(state, unreal.SamuraiEnemyHitWindow):
            v = state.get_editor_property('socket_offset')
            row.update(group=str(state.get_editor_property('hit_group')), socket=str(state.get_editor_property('socket_name')),
                       offset=[float(v.x), float(v.y), float(v.z)], radius=float(state.get_editor_property('radius')),
                       multiplier=float(state.get_editor_property('damage_multiplier')))
        result['notifies'].append(row)
    return result


try:
    config = unreal.load_asset(ROOT + '/DA_BorisEnemy')
    require(isinstance(config, unreal.SamuraiEnemyConfig), 'Existing Boris config is required')
    moves = {name: unreal.load_asset(ROOT + '/DA_Boris_' + name) for name in DEFINITIONS}
    require(all(isinstance(m, unreal.SamuraiEnemyMove) and m.montage for m in moves.values()), 'Existing five authored moves are required')
    before_order = [path(m) for m in config.get_editor_property('moves')]
    before = {name: protected_snapshot(move) for name, move in moves.items()}
    if APPLY:
        require('-samuraiapplyenemyassets' in FLAGS, 'Explicit -SamuraiApplyEnemyAssets also required')
        if unreal.EditorAssetLibrary.get_metadata_tag(config, TAG) != VERSION:
            backup(config)
        for move in moves.values():
            if unreal.EditorAssetLibrary.get_metadata_tag(move, TAG) != VERSION:
                backup(move)
    for name, move in moves.items():
        role, following, recovery, orbit = DEFINITIONS[name]
        already = unreal.EditorAssetLibrary.get_metadata_tag(move, TAG) == VERSION
        if APPLY and not already:
            # Python enum spelling is resolved from the native enum, never guessed
            # from integer values that could change when roles expand.
            role_value = getattr(unreal.SamuraiEnemyMoveRole, role)
            values = {'role': role_value, 'follow_up_moves': [moves[n] for n in following],
                'follow_up_weight_multiplier': 2., 'post_attack_recovery_seconds': recovery,
                'prefer_orbit_after_finish': orbit}
            for property_name, value in values.items():
                move.set_editor_property(property_name, value)
            require(protected_snapshot(move) == before[name], 'Migration changed protected attack data: ' + name)
            unreal.EditorAssetLibrary.set_metadata_tag(move, TAG, VERSION)
            save(move)
        REPORT['moves'].append({'move': path(move), 'already_applied': already,
            'role': str(move.get_editor_property('role')),
            'follow_ups': [path(m) for m in move.get_editor_property('follow_up_moves')],
            'follow_up_weight_multiplier': float(move.get_editor_property('follow_up_weight_multiplier')),
            'post_attack_recovery_seconds': float(move.get_editor_property('post_attack_recovery_seconds')),
            'prefer_orbit_after_finish': bool(move.get_editor_property('prefer_orbit_after_finish')),
            'protected_before': before[name], 'protected_after': protected_snapshot(move)})
        require(REPORT['moves'][-1]['protected_before'] == REPORT['moves'][-1]['protected_after'], 'Attack invariants changed: ' + name)
    REPORT['move_order_before'] = before_order
    REPORT['move_order_after'] = [path(m) for m in config.get_editor_property('moves')]
    require(REPORT['move_order_after'] == before_order, 'Config move order changed')
    REPORT['new_config_before'] = {p: float(config.get_editor_property(p)) for p in CONFIG_FIELDS}
    if APPLY and unreal.EditorAssetLibrary.get_metadata_tag(config, TAG) != VERSION:
        for prop, value in CONFIG_FIELDS.items():
            config.set_editor_property(prop, value)
        unreal.EditorAssetLibrary.set_metadata_tag(config, TAG, VERSION)
        save(config)
    REPORT['new_config_after'] = {p: float(config.get_editor_property(p)) for p in CONFIG_FIELDS}
    REPORT['backup_directory'] = os.path.abspath(BACKUP) if REPORT['backups'] else None
    REPORT['status'] = 'complete' if APPLY else 'audit_complete'
    unreal.log('BORIS_BOSS_FSM_ASSETS_' + REPORT['status'].upper())
except Exception:
    REPORT.update(status='failed', error=traceback.format_exc())
    raise
finally:
    os.makedirs(DIRECTORY, exist_ok=True)
    with open(os.path.join(DIRECTORY, 'boris-boss-fsm-assets.json'), 'w', encoding='utf-8') as stream:
        json.dump(REPORT, stream, ensure_ascii=False, indent=2)
