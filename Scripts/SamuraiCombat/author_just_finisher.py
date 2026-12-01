"""Author owned fourth-strike and Boris stun assets from audited vendor motion.

Requires compiled Light4/JustStun fields. Default mode reports existing assets;
writing requires -SamuraiApplyJustAssets -SamuraiApplyEnemyAssets. Vendor clips
and skeletons are read-only. Existing destination packages are backed up.
"""
import datetime
import json
from pathlib import Path
import shutil
import traceback
import unreal

FLAGS = unreal.SystemLibrary.get_command_line().lower().split()
APPLY = '-samuraiapplyjustassets' in FLAGS
VERSION = 'sp02_rising_cut_v1'
TAG = 'SamuraiJustFinisherVersion'
FACING_TAG = 'SamuraiJustFinisherFacingVersion'
FACING_VERSION = 'target_windup_v1'
SOURCE = '/Game/GhostSamurai_Bundle/GhostSamurai/Katana/Apose/Attack/Root/GhostSamurai_APose_SPAttack02_Root'
COPY = '/Game/SamuraiCombat/Animations/A_Light4_Root'
MONTAGE = '/Game/SamuraiCombat/Montages/AM_Light4'
COMBAT_CONFIG = '/Game/SamuraiCombat/DA_SamuraiCombatConfig'
ENEMY_CONFIG = '/Game/SamuraiEnemy/Boris/DA_BorisEnemy'
STUN = '/Game/SamuraiEnemy/Boris/Montages/AM_Boris_JustStun'
ACTIVE, RECOVERY = 1.10, 1.35
HIT_START, HIT_END = 1.125, 1.250
RATE, DAMAGE, STUN_SECONDS = 1.25, 60., 1.1
PROJECT = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()))
OUT = PROJECT / 'Saved/CodexCombat'
BACKUP = OUT / 'JustFinisherBackups' / datetime.datetime.now().strftime('%Y%m%d-%H%M%S-%f')
REPORT = {'status': 'started', 'apply_requested': APPLY, 'version': VERSION, 'backups': [], 'changed': []}
lib = unreal.EditorAssetLibrary

def require(condition, message):
    if not condition:
        raise RuntimeError(message)

def path(obj):
    return obj.get_path_name().split('.')[0] if obj else None

def done(obj):
    return bool(obj) and lib.get_metadata_tag(obj, TAG) == VERSION

def backup(obj):
    require(path(obj).startswith(('/Game/SamuraiCombat/', '/Game/SamuraiEnemy/')), 'Not an owned destination')
    base = PROJECT / 'Content' / path(obj).removeprefix('/Game/')
    for suffix in ('.uasset', '.uexp', '.ubulk'):
        source = base.with_suffix(suffix)
        if source.is_file():
            destination = BACKUP / source.relative_to(PROJECT / 'Content')
            destination.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(source, destination)
            REPORT['backups'].append(str(destination))

def props(obj, values):
    obj.modify()
    for key, value in values.items():
        obj.set_editor_property(key, value)

def save(obj):
    require(path(obj).startswith(('/Game/SamuraiCombat/', '/Game/SamuraiEnemy/')), 'Refusing to save a vendor asset')
    lib.set_metadata_tag(obj, TAG, VERSION)
    require(lib.save_loaded_asset(obj, False), 'Save failed: ' + path(obj))
    REPORT['changed'].append(path(obj))

def montage(asset_path, clip):
    obj = unreal.load_asset(asset_path) if lib.does_asset_exist(asset_path) else None
    if obj:
        require(isinstance(obj, unreal.AnimMontage), 'Expected AnimMontage: ' + asset_path)
        if not done(obj):
            backup(obj)
        return obj
    factory = unreal.AnimMontageFactory()
    factory.set_editor_property('source_animation', clip)
    factory.set_editor_property('target_skeleton', clip.get_editor_property('skeleton'))
    folder, name = asset_path.rsplit('/', 1)
    obj = unreal.AssetToolsHelpers.get_asset_tools().create_asset(name, folder, unreal.AnimMontage, factory)
    require(obj is not None, 'Cannot create ' + asset_path)
    return obj

def blends(obj, intro, outro):
    for key, duration in (('blend_in', intro), ('blend_out', outro)):
        value = obj.get_editor_property(key)
        value.set_editor_property('blend_time', duration)
        obj.set_editor_property(key, value)

def timeline(obj):
    result = []
    for event in unreal.AnimationLibrary.get_animation_notify_events(obj):
        notify, state = event.get_editor_property('notify'), event.get_editor_property('notify_state_class')
        row = {'time': float(unreal.AnimationLibrary.get_anim_notify_event_trigger_time(event)),
               'duration': float(unreal.AnimationLibrary.get_anim_notify_event_duration(event))}
        if notify and isinstance(notify, unreal.SamuraiActionPhaseNotify):
            row['phase'] = str(notify.get_editor_property('phase'))
        if state and isinstance(state, unreal.SamuraiHitWindowNotifyState):
            row['group'] = str(state.get_editor_property('hit_group'))
        result.append(row)
    return result

try:
    require(not APPLY or '-samuraiapplyenemyassets' in FLAGS, 'Enemy montage authoring also requires -SamuraiApplyEnemyAssets')
    scout = json.loads((OUT / 'just-finisher-scout.json').read_text(encoding='utf-8'))
    require(scout['status'] == 'passed', 'Run the read-only scout first')
    measured = next(c for c in scout['clips'] if c['path'].split('.')[0] == SOURCE)
    sweep = [r for r in measured['samples'] if HIT_START <= r['time'] <= HIT_END]
    require(max(r['blade_tip_component_cm'][2] for r in sweep) - min(r['blade_tip_component_cm'][2] for r in sweep) > 180.,
            'Measured rising cut does not match the authored hit interval')
    require(max(sweep, key=lambda r:r.get('tip_speed_cm_s', 0.))['tip_speed_cm_s'] > 6000., 'Measured primary strike is missing')
    source = unreal.load_asset(SOURCE)
    stun_source = unreal.load_asset('/Game/ParagonBoris/Characters/Heroes/Boris/Animations/Stun_Start')
    config, enemy = unreal.load_asset(COMBAT_CONFIG), unreal.load_asset(ENEMY_CONFIG)
    require(isinstance(source, unreal.AnimSequence) and stun_source and config and enemy, 'Required source/config assets are missing')
    length = float(source.get_editor_property('sequence_length'))
    require(abs(length - measured['duration']) < .001 and abs(length - 2.633333) < .001, 'Source length changed since audit')
    require(not stun_source.get_editor_property('enable_root_motion'), 'Boris Just stun must not introduce displacement')
    REPORT.update(source=SOURCE, source_seconds=length, root_end_delta_cm=measured['root_end_delta_cm'],
                  authored_source_timeline={'active': ACTIVE, 'hit': [HIT_START, HIT_END], 'recovery': RECOVERY, 'end': length},
                  rationale='Raw 120 Hz samples show a forward charged rising sweep: blade tip climbs over 180 cm during 1.125–1.250 s, peak speed near 1.183 s. Full source motion is retained.')
    if APPLY:
        root = unreal.load_asset(COPY) if lib.does_asset_exist(COPY) else None
        if root:
            require(isinstance(root, unreal.AnimSequence) and root.get_editor_property('skeleton') == source.get_editor_property('skeleton'), 'Existing fourth-strike copy is incompatible')
        if not done(root):
            if root:
                backup(root)
            else:
                root = lib.duplicate_asset(SOURCE, COPY)
            require(root is not None, 'Cannot copy source animation')
            props(root, {'enable_root_motion': True, 'root_motion_root_lock': unreal.RootMotionRootLock.ANIM_FIRST_FRAME,
                         'force_root_lock': False, 'rate_scale': 1.})
            save(root)
        attack = montage(MONTAGE, root)
        if not done(attack):
            props(attack, {'enable_auto_blend_out': False, 'rate_scale': 1.})
            tracks = list(attack.get_editor_property('slot_anim_tracks'))
            require(len(tracks) == 1, 'Fourth strike requires a single FullBody slot')
            tracks[0].set_editor_property('slot_name', 'FullBody')
            track = tracks[0].get_editor_property('anim_track')
            segments = list(track.get_editor_property('anim_segments'))
            require(len(segments) == 1, 'Fourth strike requires one full source segment')
            # The factory already creates one complete source segment. Its time
            # fields are read-only through Python in this engine build; validate
            # them rather than relying on a reflected setter or changing length.
            segment = segments[0]
            require(abs(float(segment.get_editor_property('start_pos'))) < .0001
                    and abs(float(segment.get_editor_property('anim_start_time'))) < .0001
                    and abs(float(segment.get_editor_property('anim_end_time')) - length) < .001
                    and abs(float(segment.get_editor_property('anim_play_rate')) - 1.) < .0001
                    and int(segment.get_editor_property('looping_count')) == 1,
                    'Existing fourth-strike segment is not the complete unscaled source')
            segment.set_editor_property('anim_reference', root)
            track.set_editor_property('anim_segments', segments)
            tracks[0].set_editor_property('anim_track', track)
            attack.set_editor_property('slot_anim_tracks', tracks)
            blends(attack, .08, .12)
            unreal.AnimationLibrary.remove_all_animation_notify_tracks(attack)
            for label, time, phase in (('01 Active', ACTIVE, unreal.SamuraiActionPhase.ACTIVE),
                                       ('02 Recovery', RECOVERY, unreal.SamuraiActionPhase.RECOVERY),
                                       ('03 End', length-.0001, unreal.SamuraiActionPhase.NONE)):
                unreal.AnimationLibrary.add_animation_notify_track(attack, label, unreal.LinearColor(1., .35, .15, 1.))
                notify = unreal.AnimationLibrary.add_animation_notify_event(attack, label, time, unreal.SamuraiActionPhaseNotify)
                require(notify is not None, 'Cannot author phase marker ' + label)
                notify.set_editor_property('phase', phase)
            unreal.AnimationLibrary.add_animation_notify_track(attack, '04 Hit', unreal.LinearColor(1., .75, .1, 1.))
            state = unreal.AnimationLibrary.add_animation_notify_state_event(attack, '04 Hit', HIT_START, HIT_END-HIT_START, unreal.SamuraiHitWindowNotifyState)
            require(state is not None, 'Cannot author Just finisher hit window')
            state.set_editor_property('hit_group', 'JustFinisher')
            state.set_editor_property('damage_multiplier', 1.)
            save(attack)
        actions = list(config.get_editor_property('actions'))
        matching = [a for a in actions if a.get_editor_property('id') == unreal.SamuraiActionId.LIGHT4]
        require(len(matching) <= 1, 'Duplicate Light4 definitions')
        if not done(config) or lib.get_metadata_tag(config, FACING_TAG) != FACING_VERSION:
            backup(config)
            action = matching[0] if matching else unreal.new_object(unreal.SamuraiActionConfig, outer=config)
            props(action, {'id': unreal.SamuraiActionId.LIGHT4, 'layer': unreal.SamuraiActionLayer.BASIC, 'enabled': True,
                           'animation': root, 'montage': attack, 'animation_play_rate': RATE, 'damage': DAMAGE,
                           'windup_duration': ACTIVE, 'active_duration': RECOVERY-ACTIVE, 'recovery_duration': length-RECOVERY,
                           'scan_weapon': True, 'use_montage_hit_windows': True, 'require_animation_root_motion': True,
                           'allow_movement': False, 'allow_recovery_move_cancel': True, 'blend_in': .08, 'blend_out': .12,
                           'max_windup_turn_degrees': 180., 'windup_turn_rate': 540., 'windup_steer_fraction': .8})
            if not matching:
                actions.append(action)
            config.set_editor_property('actions', actions)
            lib.set_metadata_tag(config, FACING_TAG, FACING_VERSION)
            save(config)
        reaction = montage(STUN, stun_source)
        if not done(reaction):
            source_length = float(stun_source.get_editor_property('sequence_length'))
            require(unreal.SamuraiEnemyAssetLibrary.configure_montage(reaction, [stun_source], [0.], [source_length], [source_length/STUN_SECONDS]), 'Cannot configure Boris Just stun')
            props(reaction, {'enable_auto_blend_out': False, 'rate_scale': 1., 'blend_out_trigger_time': 0.})
            blends(reaction, .045, .12)
            save(reaction)
        if not done(enemy):
            backup(enemy)
            props(enemy, {'just_stun_montage': reaction, 'just_stun_seconds': STUN_SECONDS})
            save(enemy)
        REPORT.update(attack_montage=path(attack), timeline=timeline(attack), stun_montage=path(reaction),
                      stun_seconds=float(enemy.get_editor_property('just_stun_seconds')), damage=DAMAGE, animation_play_rate=RATE)
    REPORT['status'] = 'passed' if APPLY else 'inspected'
except Exception:
    REPORT.update(status='failed', error=traceback.format_exc())
    raise
finally:
    OUT.mkdir(parents=True, exist_ok=True)
    (OUT / 'just-finisher-assets.json').write_text(json.dumps(REPORT, ensure_ascii=False, indent=2), encoding='utf-8')
    unreal.log('Just finisher asset report: ' + str(OUT / 'just-finisher-assets.json'))
