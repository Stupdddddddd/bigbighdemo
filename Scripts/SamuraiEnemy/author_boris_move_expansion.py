"""Append two visually auditioned Boris moves and short reaction montages.

Requires -SamuraiApplyBorisMoveExpansion -SamuraiApplyEnemyAssets to write.
Existing assets/timelines remain authoritative; source assets and maps are never
changed. The existing move array keeps its order; new moves are appended once.
Only an unset TapParryReaction and the known .22s stock recovery are migrated.
Source evidence: Saved/CodexEnemy/Audition, upright rendered frames + 60Hz poses.
"""
import datetime
import json
import os
import shutil
import traceback
import unreal

FLAGS = unreal.SystemLibrary.get_command_line().lower().split()
APPLY = '-samuraiapplyborismoveexpansion' in FLAGS
ROOT = '/Game/SamuraiEnemy/Boris'
VENDOR = '/Game/ParagonBoris/Characters/Heroes/Boris/Animations/'
PLAYER = '/Game/GhostSamurai_Bundle/GhostSamurai/Katana/Apose/Hit/Inplace/'
DIRECTORY = os.path.join(unreal.Paths.project_saved_dir(), 'CodexEnemy')
OUTPUT = os.path.join(DIRECTORY, 'boris-move-expansion.json')
BACKUP = os.path.join(DIRECTORY, 'MoveExpansionBackups', datetime.datetime.now(datetime.timezone.utc).strftime('%Y%m%d-%H%M%S-%f'))
REPORT = {'status': 'starting', 'apply_requested': APPLY, 'assets': [], 'moves': [], 'changes': [], 'backups': []}
TOOLS = unreal.AssetToolsHelpers.get_asset_tools()


def require(ok, message):
    if not ok:
        raise RuntimeError(message)


def path(asset):
    return asset.get_path_name() if asset else None


def load_clip(source):
    clip = unreal.load_asset(source)
    require(isinstance(clip, unreal.AnimSequence), 'Missing source animation: ' + source)
    require(clip.get_editor_property('additive_anim_type') == unreal.AdditiveAnimationType.AAT_NONE,
            'FullBody montage requires a non-additive source: ' + source)
    require(not clip.get_editor_property('enable_root_motion'), 'In-place source required: ' + source)
    return clip


def save(asset):
    require(path(asset).startswith(ROOT + '/'), 'Writes restricted to owned Boris assets')
    require(unreal.EditorAssetLibrary.save_loaded_asset(asset, False), 'Save failed: ' + path(asset))


def backup(asset):
    package = path(asset).split('.')[0]
    if package in REPORT['backups']:
        return
    require(package.startswith(ROOT + '/'), 'Backup outside owned Boris assets')
    source = os.path.join(unreal.Paths.project_content_dir(), package[len('/Game/'):]) + '.uasset'
    destination = os.path.join(BACKUP, package[len(ROOT) + 1:]) + '.uasset'
    require(os.path.isfile(source), 'Expected saved package: ' + source)
    os.makedirs(os.path.dirname(destination), exist_ok=True)
    shutil.copy2(source, destination)
    REPORT['backups'].append(package)


def notify_snapshot(montage):
    rows = []
    for event in unreal.AnimationLibrary.get_animation_notify_events(montage):
        state = event.get_editor_property('notify_state_class')
        if not state:
            continue
        row = {'class': state.get_class().get_name(),
               'start': float(unreal.AnimationLibrary.get_anim_notify_event_trigger_time(event)),
               'duration': float(unreal.AnimationLibrary.get_anim_notify_event_duration(event))}
        if isinstance(state, unreal.SamuraiEnemyHitWindow):
            row.update(group=str(state.get_editor_property('hit_group')),
                       socket=str(state.get_editor_property('socket_name')),
                       radius=float(state.get_editor_property('radius')))
        rows.append(row)
    return rows


def montage(name, parts, hit=None, parry=None, blend_in=.08, blend_out=.12):
    """parts=(absolute source path,start,end,rate); all window times are montage seconds."""
    package = ROOT + '/Montages/' + name
    asset = unreal.load_asset(package) if unreal.EditorAssetLibrary.does_asset_exist(package) else None
    created = asset is None
    if created:
        clips = [load_clip(source) for source, _, _, _ in parts]
        factory = unreal.AnimMontageFactory()
        factory.set_editor_property('source_animation', clips[0])
        factory.set_editor_property('target_skeleton', clips[0].get_editor_property('skeleton'))
        asset = TOOLS.create_asset(name, ROOT + '/Montages', unreal.AnimMontage, factory)
        require(asset is not None, 'Montage creation failed: ' + package)
        starts, ends, rates = ([part[i] for part in parts] for i in [1, 2, 3])
        length = sum((end - start) / rate for start, end, rate in zip(starts, ends, rates))
        require(unreal.SamuraiEnemyAssetLibrary.configure_montage(asset, clips, starts, ends, rates),
                'Native montage authoring failed: ' + name)
        asset.set_editor_property('enable_auto_blend_out', True)
        for property_name, seconds in [('blend_in', blend_in), ('blend_out', blend_out)]:
            blend = asset.get_editor_property(property_name)
            blend.set_editor_property('blend_time', seconds)
            asset.set_editor_property(property_name, blend)
        if hit:
            for label, color in [('01 Hit - Palm', unreal.LinearColor(1., .25, .1, 1.)),
                                 ('02 Hit - Claw', unreal.LinearColor(1., .5, .15, 1.)),
                                 ('03 Precision Parry', unreal.LinearColor(.15, .9, 1., 1.))]:
                unreal.AnimationLibrary.add_animation_notify_track(asset, label, color)
            start, end, group = hit
            require(0 <= start < end < length, 'Invalid hit window: ' + name)
            # Both chosen clips strike with the left palm. Two physical volumes
            # share one strike ID; idle hand proximity never becomes a second hit.
            for track, socket, radius in [('01 Hit - Palm', 'hand_l', 18.),
                                          ('02 Hit - Claw', 'FX_Trail_L_02', 10.)]:
                notify = unreal.AnimationLibrary.add_animation_notify_state_event(
                    asset, track, start, end - start, unreal.SamuraiEnemyHitWindow)
                require(notify is not None, 'Hit notify creation failed: ' + name)
                for prop, value in [('hit_group', group), ('socket_name', socket),
                                    ('radius', radius), ('damage_multiplier', 1.)]:
                    notify.set_editor_property(prop, value)
            start, end = parry
            require(0 <= start < end < length, 'Invalid parry window: ' + name)
            require(unreal.AnimationLibrary.add_animation_notify_state_event(
                asset, '03 Precision Parry', start, end - start,
                unreal.SamuraiEnemyPrecisionParryWindow) is not None, 'Parry notify creation failed: ' + name)
        save(asset)
        require(abs(float(asset.get_editor_property('sequence_length')) - length) < .001,
                'Unexpected montage length: ' + name)
    require(isinstance(asset, unreal.AnimMontage), 'Existing asset has wrong class: ' + package)
    REPORT['assets'].append({'path': path(asset), 'created': created,
                             'length': float(asset.get_editor_property('sequence_length')),
                             'notifies': notify_snapshot(asset)})
    return asset


def move(name, values):
    package = ROOT + '/' + name
    asset = unreal.load_asset(package) if unreal.EditorAssetLibrary.does_asset_exist(package) else None
    created = asset is None
    if created:
        factory = unreal.DataAssetFactory()
        factory.set_editor_property('data_asset_class', unreal.SamuraiEnemyMove)
        asset = TOOLS.create_asset(name, ROOT, unreal.SamuraiEnemyMove, factory)
        require(asset is not None, 'Move creation failed: ' + name)
        for prop, value in values.items():
            asset.set_editor_property(prop, value)
        save(asset)
    require(isinstance(asset, unreal.SamuraiEnemyMove), 'Existing asset has wrong class: ' + package)
    row = {'path': path(asset), 'created': created}
    for prop in values:
        value = asset.get_editor_property(prop)
        row[prop] = path(value) if isinstance(value, unreal.Object) else str(value) if isinstance(value, unreal.Text) else value
    REPORT['moves'].append(row)
    return asset


try:
    config = unreal.load_asset(ROOT + '/DA_BorisEnemy')
    require(isinstance(config, unreal.SamuraiEnemyConfig), 'Existing Boris config required')
    original_moves = list(config.get_editor_property('moves'))
    REPORT['original_moves'] = [path(m) for m in original_moves]
    if APPLY:
        require('-samuraiapplyenemyassets' in FLAGS, 'Native authoring also requires -SamuraiApplyEnemyAssets')
        # Preflight all immutable source clips before creating or modifying packages.
        for source in [VENDOR + 'RMB', VENDOR + 'E_Forage_Ability', VENDOR + 'Stun_Start',
                       PLAYER + 'GhostSamurai_APose_Large_Hit_Inplace']:
            load_clip(source)
        require(len(original_moves) >= 3 and [m.get_name() for m in original_moves[:3]] ==
                ['DA_Boris_Probe', 'DA_Boris_DoubleClaw', 'DA_Boris_HeavyClaw'],
                'Original three-move order changed; refusing to rearrange designer configuration')
        # Short ground recoil: aerial Knockback clips were visually rejected.
        tap = montage('AM_Boris_TapRecoil', [(VENDOR + 'Stun_Start', 0., .36, 1.2)],
                      blend_in=.04, blend_out=.08)
        player_hit = montage('AM_Player_BorisHeavyHit',
                             [(PLAYER + 'GhostSamurai_APose_Large_Hit_Inplace', 0., .45, 1.)],
                             blend_in=.03, blend_out=.08)
        # RMB: readable crouch/rise, natural-speed descending claw and landing.
        # 60Hz source hand_l contacts at .350-.367 -> montage .590-.607.
        slam = montage('AM_Boris_LeapSlam', [(VENDOR + 'RMB', 0., .08, .25),
                                           (VENDOR + 'RMB', .08, .95, 1.)],
                       hit=(.52, .68, 'LeapSlamLeft'), parry=(.515, .64), blend_in=.08, blend_out=.12)
        # E_Forage: a complete low reaching grab and return, not its idle tail.
        # Source hand_l .433-.600 -> montage .533-.700 at the audited 160cm spacing.
        grab = montage('AM_Boris_LowGrab', [(VENDOR + 'E_Forage_Ability', 0., .20, 2. / 3.),
                                          (VENDOR + 'E_Forage_Ability', .20, .95, 1.)],
                       hit=(.48, .72, 'LowGrabLeft'), parry=(.475, .65), blend_in=.08, blend_out=.12)
        slam_move = move('DA_Boris_LeapSlam', {
            'display_name': '跃起重砸', 'montage': slam, 'damage': 30., 'play_rate': 1.,
            'min_range': 0., 'max_range': 175., 'weight': .65, 'cooldown': 5., 'tracking_end_time': .40,
            'impact_reaction_montage': player_hit, 'impact_reaction_seconds': .45,
            'impact_knockback_distance': 65., 'impact_knockback_seconds': .20,
            'impact_hit_pause_seconds': .09, 'impact_hit_pause_multiplier': .12, 'impact_camera_strength': 1.6,
            'design_notes': 'RMB原动作：屈膝跃起，左掌斜向落砸，落地收身。单击去重；真人比例胶囊160cm静态姿态审计接触约蒙太奇.59-.607秒，实战以骨骼扫掠为准。只有未防御的真实伤害触发玩家后仰、65cm碰撞推退和.09秒命中降速；其余时段正常播放。'})
        grab_move = move('DA_Boris_LowGrab', {
            'display_name': '探身掏爪', 'montage': grab, 'damage': 14., 'play_rate': 1.,
            'min_range': 0., 'max_range': 175., 'weight': 1.8, 'cooldown': 2.2, 'tracking_end_time': .36,
            'design_notes': 'E_Forage原动作：下蹲探身左爪掏抓，随即收手站稳。独立单击及弹反窗口；真人比例胶囊160cm静态姿态审计接触约蒙太奇.533-.70秒，实战仍以掌/爪真实扫掠为准。短收招用于持续近身压迫。'})
        updated_moves = original_moves[:]
        for new_move in [slam_move, grab_move]:
            if new_move not in updated_moves:
                updated_moves.append(new_move)
        config_changes = []
        if updated_moves != original_moves:
            config_changes.append(('moves', updated_moves))
        current_tap = config.get_editor_property('tap_parry_reaction')
        if current_tap is None:
            config_changes.append(('tap_parry_reaction', tap))
        elif current_tap != tap:
            REPORT['changes'].append({'property': 'tap_parry_reaction', 'status': 'preserved_custom_value', 'value': path(current_tap)})
        if (current_tap is None or current_tap == tap) and abs(float(config.get_editor_property('tap_parry_recovery_seconds')) - .22) < .0002:
            config_changes.append(('tap_parry_recovery_seconds', .30))
        if config_changes:
            backup(config)
            for prop, value in config_changes:
                config.set_editor_property(prop, value)
                REPORT['changes'].append({'property': prop, 'status': 'applied'})
            save(config)
        REPORT['backup_directory'] = os.path.abspath(BACKUP) if REPORT['backups'] else None
    REPORT['resulting_moves'] = [path(m) for m in config.get_editor_property('moves')]
    REPORT['tap_reaction'] = path(config.get_editor_property('tap_parry_reaction'))
    REPORT['tap_recovery_seconds'] = float(config.get_editor_property('tap_parry_recovery_seconds'))
    REPORT['status'] = 'complete' if APPLY else 'audit_complete'
    unreal.log('SAMURAI_BORIS_MOVE_EXPANSION_' + REPORT['status'].upper())
except Exception:
    REPORT.update(status='failed', error=traceback.format_exc())
    raise
finally:
    os.makedirs(DIRECTORY, exist_ok=True)
    with open(OUTPUT, 'w', encoding='utf-8') as stream:
        json.dump(REPORT, stream, ensure_ascii=False, indent=2)
