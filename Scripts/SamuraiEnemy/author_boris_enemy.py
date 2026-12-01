"""Author Boris enemy assets after compiling the native module.

Pass -SamuraiApplyEnemyAssets to create missing project-owned assets. Existing
assets and hand-edited timelines are preserved. Vendor assets and maps are never
modified. Report: Saved/CodexEnemy/boris-assets.json.
"""
import json
import os
import traceback
import unreal

APPLY = '-samuraiapplyenemyassets' in unreal.SystemLibrary.get_command_line().lower().split()
REPAIR_HEAVY = '-samurairepairheavymove' in unreal.SystemLibrary.get_command_line().lower().split()
ROOT = '/Game/SamuraiEnemy/Boris'
VENDOR = '/Game/ParagonBoris/Characters/Heroes/Boris/Animations/'
OUT = os.path.join(unreal.Paths.project_saved_dir(), 'CodexEnemy', 'boris-assets.json')
REPORT = {'status': 'started', 'apply_requested': APPLY, 'repair_heavy_requested': REPAIR_HEAVY, 'assets': [], 'moves': []}


def require(ok, message):
    if not ok:
        raise RuntimeError(message)


def native(name):
    cls = unreal.load_class(None, '/Script/bigbighdemo.' + name)
    require(cls is not None, 'Compile native class first: ' + name)
    return cls


def save(asset):
    require(unreal.EditorAssetLibrary.save_loaded_asset(asset, False), 'Save failed: ' + asset.get_path_name())


def load_clip(name):
    clip = unreal.load_asset(VENDOR + name)
    require(isinstance(clip, unreal.AnimSequence), 'Missing source ' + name)
    require(clip.get_editor_property('additive_anim_type') == unreal.AdditiveAnimationType.AAT_NONE,
            'FullBody source must be non-additive: ' + name)
    return clip


def make_data(name, cls):
    path = ROOT + '/' + name
    asset = unreal.load_asset(path) if unreal.EditorAssetLibrary.does_asset_exist(path) else None
    created = asset is None
    if created:
        factory = unreal.DataAssetFactory()
        factory.set_editor_property('data_asset_class', cls)
        asset = unreal.AssetToolsHelpers.get_asset_tools().create_asset(name, ROOT, cls, factory)
    require(asset is not None and asset.get_class() == cls, 'Incompatible existing data asset ' + path)
    REPORT['assets'].append({'path': path, 'created': created})
    return asset, created


def snapshot(montage):
    rows = []
    for event in unreal.AnimationLibrary.get_animation_notify_events(montage):
        state = event.get_editor_property('notify_state_class')
        if state is None:
            continue
        row = {'class': state.get_class().get_name(),
               'start': float(unreal.AnimationLibrary.get_anim_notify_event_trigger_time(event)),
               'duration': float(unreal.AnimationLibrary.get_anim_notify_event_duration(event))}
        if row['class'] == 'SamuraiEnemyHitWindow':
            row.update({'group': str(state.get_editor_property('hit_group')),
                        'socket': str(state.get_editor_property('socket_name')),
                        'radius': float(state.get_editor_property('radius'))})
        rows.append(row)
    return rows


def make_montage(name, parts, windows=(), parries=(), auto_blend=True, blend_in=.1, blend_out=.16):
    """parts: (clip, source start, source end or None, segment rate).

    Timing is in montage seconds. Segment play rates author visible anticipation
    without fabricating root motion or a timer disconnected from the animation.
    """
    path = ROOT + '/Montages/' + name
    montage = unreal.load_asset(path) if unreal.EditorAssetLibrary.does_asset_exist(path) else None
    created = montage is None
    if created:
        first = load_clip(parts[0][0])
        factory = unreal.AnimMontageFactory()
        factory.set_editor_property('source_animation', first)
        factory.set_editor_property('target_skeleton', first.get_editor_property('skeleton'))
        montage = unreal.AssetToolsHelpers.get_asset_tools().create_asset(name, ROOT + '/Montages', unreal.AnimMontage, factory)
        require(montage is not None, 'Could not create ' + path)
        clips, starts, ends, rates, cursor = [], [], [], [], 0.
        for clip_name, start, end, rate in parts:
            clip = load_clip(clip_name)
            length = float(clip.get_editor_property('sequence_length'))
            end = length if end is None else end
            require(0 <= start < end <= length + .0001 and rate > 0, 'Invalid segment: ' + clip_name)
            clips.append(clip)
            starts.append(start)
            ends.append(end)
            rates.append(rate)
            cursor += (end - start) / rate
        require(unreal.SamuraiEnemyAssetLibrary.configure_montage(montage, clips, starts, ends, rates),
                'Native montage segment authoring failed: ' + name)
        montage.set_editor_property('enable_auto_blend_out', auto_blend)
        for prop, value in [('blend_in', blend_in), ('blend_out', blend_out)]:
            blend = montage.get_editor_property(prop)
            blend.set_editor_property('blend_time', value)
            montage.set_editor_property(prop, blend)
        if windows:
            for label, color in [('01 Hit - Palm', unreal.LinearColor(1., .25, .1, 1.)),
                                 ('02 Hit - Claw', unreal.LinearColor(1., .5, .15, 1.)),
                                 ('03 Precision Parry', unreal.LinearColor(.15, .9, 1., 1.))]:
                unreal.AnimationLibrary.add_animation_notify_track(montage, label, color)
        for start, end, group, hand in windows:
            require(0 <= start < end < cursor, 'Invalid hit interval for ' + name)
            # Physical palm and claw-tip volumes share one per-strike hit group.
            # No radius is enlarged to compensate for a missed animation contact.
            for track_name, socket, radius in [('01 Hit - Palm', 'hand_' + hand, 18.),
                                              ('02 Hit - Claw', 'FX_Trail_' + hand.upper() + '_02', 10.)]:
                state = unreal.AnimationLibrary.add_animation_notify_state_event(
                    montage, track_name, start, end - start, HIT_CLASS)
                require(state is not None, 'Hit notify creation failed')
                state.set_editor_property('hit_group', group)
                state.set_editor_property('socket_name', socket)
                state.set_editor_property('radius', radius)
                state.set_editor_property('damage_multiplier', 1.)
        for start, end in parries:
            require(0 <= start < end < cursor, 'Invalid precision interval for ' + name)
            require(unreal.AnimationLibrary.add_animation_notify_state_event(
                montage, '03 Precision Parry', start, end - start, PARRY_CLASS) is not None,
                'Precision notify creation failed')
        save(montage)
        require(abs(float(montage.get_editor_property('sequence_length')) - cursor) < .001,
                'Montage length did not match authored segments: ' + name)
    require(isinstance(montage, unreal.AnimMontage), 'Incompatible existing montage ' + path)
    REPORT['assets'].append({'path': path, 'created': created, 'length': float(montage.get_editor_property('sequence_length')),
                             'notifies': snapshot(montage)})
    return montage


def repair_initial_heavy(montage):
    """Narrow, explicit migration of this task's initial D prototype to right C.

    Source pose geometry places C's descending right palm inside a human capsule;
    D is a high lateral arc. No claim is made that the initial D failed in PIE.
    Existing hand-edited timelines are rejected rather than silently overwritten.
    """
    if not REPAIR_HEAVY:
        return False
    tracks = list(montage.get_editor_property('slot_anim_tracks'))
    require(len(tracks) == 1, 'Heavy repair expects one original slot')
    segments = list(tracks[0].get_editor_property('anim_track').get_editor_property('anim_segments'))
    names = [s.get_editor_property('anim_reference').get_name() for s in segments]
    if names == ['Primary_C', 'Primary_C', 'Primary_C']:
        return False
    require(names == ['Primary_D', 'Primary_D'], 'Heavy repair refuses an edited source montage')
    states = [e.get_editor_property('notify_state_class') for e in unreal.AnimationLibrary.get_animation_notify_events(montage)]
    hits = [s for s in states if s and s.get_class().get_name() == 'SamuraiEnemyHitWindow']
    require(len(states) == 3 and len(hits) == 2
            and {str(s.get_editor_property('socket_name')) for s in hits} == {'hand_l', 'FX_Trail_L_02'}
            and all(str(s.get_editor_property('hit_group')) == 'HeavyLeft' for s in hits),
            'Heavy repair refuses edited hit windows')
    for row in snapshot(montage):
        expected_start = .10 / .14 + (.03 if row['class'] == 'SamuraiEnemyHitWindow' else .025)
        expected_duration = .15 if row['class'] == 'SamuraiEnemyHitWindow' else .11
        require(abs(row['start'] - expected_start) < .0001 and abs(row['duration'] - expected_duration) < .0001,
                'Heavy repair refuses edited notify timing')
    clip = load_clip('Primary_C')
    require(unreal.SamuraiEnemyAssetLibrary.configure_montage(
        montage, [clip, clip, clip], [0., .10, .30], [.10, .30, float(clip.get_editor_property('sequence_length'))], [.14, 1., .65]),
        'Could not repair heavy segments')
    for state in hits:
        socket = str(state.get_editor_property('socket_name'))
        state.set_editor_property('socket_name', 'hand_r' if socket == 'hand_l' else 'FX_Trail_R_02')
        state.set_editor_property('hit_group', 'HeavyRight')
    save(montage)
    REPORT['heavy_repair'] = {'source': 'Primary_D to Primary_C', 'basis': 'Source skeletal-pose geometry',
                              'radius_unchanged': True, 'length': float(montage.get_editor_property('sequence_length')),
                              'notifies': snapshot(montage)}
    for row in REPORT['assets']:
        if row['path'] == ROOT + '/Montages/AM_Boris_HeavyClaw':
            row.update(repaired_initial_prototype=True, length=REPORT['heavy_repair']['length'], notifies=snapshot(montage))
    return True


try:
    required = [ROOT + '/DA_BorisEnemy', ROOT + '/BP_BorisEnemy', ROOT + '/DA_Boris_Probe',
                ROOT + '/DA_Boris_DoubleClaw', ROOT + '/DA_Boris_HeavyClaw']
    if APPLY:
        MOVE_CLASS = native('SamuraiEnemyMove')
        CONFIG_CLASS = native('SamuraiEnemyConfig')
        ENEMY_CLASS = native('SamuraiEnemyCharacter')
        HIT_CLASS = native('SamuraiEnemyHitWindow')
        PARRY_CLASS = native('SamuraiEnemyPrecisionParryWindow')
        unreal.EditorAssetLibrary.make_directory(ROOT + '/Montages')

        # 30 Hz source-pose audit: A contacts with right palm/claw around .22-.27s;
        # B with left around .15-.20s; C right descending palm around .17-.23s.
        # The first .12s of A takes .50 montage seconds; C's first .10s takes .714s.
        # The second combo strike has a faster, distinct rhythm after A's follow-through.
        probe = make_montage('AM_Boris_Probe', [('Primary_A', 0., .12, .24), ('Primary_A', .12, None, 1.)],
                             [(.56, .70, 'Right', 'r')], [(.555, .66)])
        combo_start = .50 + (.55 - .12)
        combo_second_start = combo_start + .10 / .30
        combo = make_montage('AM_Boris_DoubleClaw',
            [('Primary_A', 0., .12, .24), ('Primary_A', .12, .55, 1.),
             ('Primary_B', 0., .10, .30), ('Primary_B', .10, None, 1.)],
            [(.56, .70, 'Right', 'r'), (combo_second_start + .02, combo_second_start + .17, 'Left', 'l')],
            [(.555, .66), (combo_second_start + .015, combo_second_start + .12)])
        heavy_base = .10 / .14
        heavy = make_montage('AM_Boris_HeavyClaw', [('Primary_C', 0., .10, .14), ('Primary_C', .10, .30, 1.), ('Primary_C', .30, None, .65)],
                            [(heavy_base + .03, heavy_base + .18, 'HeavyRight', 'r')],
                            [(heavy_base + .025, heavy_base + .135)])
        repaired_heavy = repair_initial_heavy(heavy)

        definitions = [
            ('DA_Boris_Probe', '试探右爪', probe, 12., 220., 3., 1.6, .42,
             '单次右爪。前摇约0.6秒，短后摇，用于近距离试探；弹反窗口在蒙太奇03轨道。'),
            ('DA_Boris_DoubleClaw', '双爪连击', combo, 10., 195., 1.5, 4.0, .42,
             '右爪接左爪，两击独立去重、独立精准弹反窗口；首次弹反会中断整套连击。'),
            ('DA_Boris_HeavyClaw', '蓄势重爪', heavy, 24., 180., 1., 5.0, .58,
             '右爪长蓄势后快速下劈；较短有效距离、长后摇，提供识破节奏与反击机会。')]
        moves = []
        for name, display, montage, damage, max_range, weight, cooldown, tracking, notes in definitions:
            move, created = make_data(name, MOVE_CLASS)
            if created:
                for prop, value in [('display_name', display), ('design_notes', notes), ('montage', montage),
                                    ('damage', damage), ('play_rate', 1.), ('min_range', 0.), ('max_range', max_range),
                                    ('weight', weight), ('cooldown', cooldown), ('tracking_end_time', tracking)]:
                    move.set_editor_property(prop, value)
                save(move)
            elif repaired_heavy and name == 'DA_Boris_HeavyClaw':
                move.set_editor_property('design_notes', notes)
                save(move)
            moves.append(move)
            REPORT['moves'].append({'path': move.get_path_name(), 'created': created, 'montage': montage.get_path_name()})

        hit = make_montage('AM_Boris_Hit', [('Stun_Start', 0., .48, 1.)], blend_in=.06, blend_out=.13)
        parry = make_montage('AM_Boris_Parried', [('Stun_Start', 0., None, 1.)], blend_in=.045, blend_out=.15)
        death = make_montage('AM_Boris_Death', [('Death', 0., None, 1.)], auto_blend=False, blend_in=.1)
        config, config_created = make_data('DA_BorisEnemy', CONFIG_CLASS)
        if config_created:
            for prop, value in [('display_name', 'Boris · 铁爪守卫'), ('max_health', 300.), ('moves', moves),
                                ('hit_reaction', hit), ('parry_reaction', parry), ('death_montage', death),
                                ('orbit_distance', 150.), ('between_attacks', .7), ('parry_stagger_seconds', 1.5)]:
                config.set_editor_property(prop, value)
            save(config)
        elif REPAIR_HEAVY:
            orbit = float(config.get_editor_property('orbit_distance'))
            require(abs(orbit - 180.) < .001 or abs(orbit - 150.) < .001,
                    'Heavy setup repair refuses an edited orbit distance')
            if abs(orbit - 180.) < .001:
                config.set_editor_property('orbit_distance', 150.)
                save(config)
                REPORT['orbit_repair'] = {'old_cm': 180., 'new_cm': 150.}
        bp_path = ROOT + '/BP_BorisEnemy'
        bp = unreal.load_asset(bp_path) if unreal.EditorAssetLibrary.does_asset_exist(bp_path) else None
        bp_created = bp is None
        if bp_created:
            factory = unreal.BlueprintFactory()
            factory.set_editor_property('parent_class', ENEMY_CLASS)
            bp = unreal.AssetToolsHelpers.get_asset_tools().create_asset('BP_BorisEnemy', ROOT, unreal.Blueprint, factory)
            require(bp is not None, 'Enemy Blueprint creation failed')
            unreal.BlueprintEditorLibrary.compile_blueprint(bp)
            cdo = unreal.get_default_object(bp.generated_class())
            cdo.set_editor_property('config', config)
            save(bp)
        require(isinstance(bp, unreal.Blueprint) and unreal.MathLibrary.class_is_child_of(bp.generated_class(), ENEMY_CLASS),
                'Existing BP_BorisEnemy has incompatible parent')
        REPORT['assets'].append({'path': bp_path, 'created': bp_created})
        REPORT['status'] = 'complete'
    else:
        REPORT['assets'] = [{'path': p, 'exists': unreal.EditorAssetLibrary.does_asset_exist(p)} for p in required]
        REPORT['status'] = 'audit_complete'
    unreal.log('SAMURAI_BORIS_ASSETS_' + REPORT['status'].upper())
except Exception:
    REPORT['status'] = 'failed'
    REPORT['error'] = traceback.format_exc()
    raise
finally:
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    with open(OUT, 'w', encoding='utf-8') as stream:
        json.dump(REPORT, stream, ensure_ascii=False, indent=2)
