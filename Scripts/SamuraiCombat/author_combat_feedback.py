"""Create owned, compact Counter feedback assets; no marketplace FX are modified.

Run in UE Python with -SamuraiApplyCombatFeedbackAssets to write assets.
Without the flag this only reports whether the runtime resource paths resolve.
"""
import json
import math
import os
import random
import struct
import traceback
import wave
import unreal

APPLY = '-samuraiapplycombatfeedbackassets' in unreal.SystemLibrary.get_command_line().lower().split()
ROOT = '/Game/SamuraiCombat/Feedback'
SAVED = os.path.join(unreal.Paths.project_saved_dir(), 'CodexCombat')
OUT = os.path.join(SAVED, 'combat-feedback-assets.json')
REPORT = {'status': 'started', 'apply_requested': APPLY, 'sample_rate': 48000,
          'audio_origin': 'Deterministic original modal/noise synthesis; no external recordings',
          'visuals': 'Depth-tested unlit vertex-color materials; no fullscreen flash, fog volume or light'}


def require(value, message):
    if not value:
        raise RuntimeError(message)


def make_material(name, ribbon):
    path = ROOT + '/Materials/' + name
    material = unreal.load_asset(path) if unreal.EditorAssetLibrary.does_asset_exist(path) else None
    if material is None:
        material = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
            name, ROOT + '/Materials', unreal.Material, unreal.MaterialFactoryNew())
    require(isinstance(material, unreal.Material), 'Expected owned Material: ' + path)
    lib = unreal.MaterialEditingLibrary
    lib.delete_all_material_expressions(material)
    material.set_editor_property('blend_mode', unreal.BlendMode.BLEND_ADDITIVE if ribbon else unreal.BlendMode.BLEND_TRANSLUCENT)
    material.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_UNLIT)
    material.set_editor_property('two_sided', True)
    material.set_editor_property('disable_depth_test', False)

    def node(cls, x, y):
        return lib.create_material_expression(material, cls, x, y)

    def link(a, output, b, pin):
        require(lib.connect_material_expressions(a, output, b, pin),
                'Material connection failed: ' + b.get_class().get_name() + '.' + (pin or '<first>'))

    color = node(unreal.MaterialExpressionVertexColor, -900, -240)
    strength = node(unreal.MaterialExpressionConstant, -900, -120)
    strength.set_editor_property('r', 2.2 if ribbon else 1.0)
    emission = node(unreal.MaterialExpressionMultiply, -620, -200)
    # VertexColor's RGB output is unnamed; the editor helper only aliases R/G/B/A.
    link(color, '', emission, 'A')
    link(strength, '', emission, 'B')
    require(lib.connect_material_property(emission, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR), 'Emissive connection failed')

    uv = node(unreal.MaterialExpressionTextureCoordinate, -1100, 180)
    twice = node(unreal.MaterialExpressionMultiply, -850, 180)
    twice.set_editor_property('const_b', 2.0)
    centered = node(unreal.MaterialExpressionSubtract, -630, 180)
    centered.set_editor_property('const_b', 1.0)
    if ribbon:
        across = node(unreal.MaterialExpressionComponentMask, -1000, 300)
        for key, value in [('r', False), ('g', True), ('b', False), ('a', False)]:
            across.set_editor_property(key, value)
        # MaterialEditingLibrary shortens the unary name "Input" to NAME_None.
        # An empty name explicitly addresses input zero in the UE editor API.
        link(uv, '', across, '')
        link(across, '', twice, 'A')
    else:
        link(uv, '', twice, 'A')
    link(twice, '', centered, 'A')
    if ribbon:
        distance = node(unreal.MaterialExpressionAbs, -400, 180)
        link(centered, '', distance, '')
    else:
        distance = node(unreal.MaterialExpressionDotProduct, -400, 180)
        link(centered, '', distance, 'A')
        link(centered, '', distance, 'B')
    inverse = node(unreal.MaterialExpressionOneMinus, -200, 180)
    link(distance, '', inverse, '')
    saturated = node(unreal.MaterialExpressionSaturate, 0, 180)
    link(inverse, '', saturated, '')
    feather = node(unreal.MaterialExpressionPower, 200, 180)
    feather.set_editor_property('const_exponent', 1.4 if ribbon else 2.0)
    link(saturated, '', feather, 'Base')
    opacity = node(unreal.MaterialExpressionMultiply, 400, 180)
    link(feather, '', opacity, 'A')
    link(color, 'A', opacity, 'B')
    require(lib.connect_material_property(opacity, '', unreal.MaterialProperty.MP_OPACITY), 'Opacity connection failed')
    lib.recompile_material(material)
    require(unreal.EditorAssetLibrary.save_loaded_asset(material, only_if_is_dirty=False), 'Could not save ' + path)
    return path


def synthesize(name, ground):
    """Short, layered mono one-shots with no loop, DC offset or clipped samples."""
    rate = 48000
    duration = .205 if ground else .180
    rng = random.Random(18072 if ground else 55031)
    samples = []
    low = mid = 0.0
    phase = 0.0
    for i in range(round(duration * rate)):
        t = i / rate
        noise = rng.uniform(-1.0, 1.0)
        low += .055 * (noise - low)
        mid += .48 * (noise - mid)
        band = mid - low
        if ground:
            # Grit has several tiny contacts, with a restrained low body underneath.
            grit = .40 * band * math.exp(-t / .030)
            for start, amp in [(.012, .16), (.027, .11), (.044, .065)]:
                if t >= start:
                    grit += amp * band * math.exp(-(t - start) / .008)
            frequency = 47.0 + 54.0 * math.exp(-t / .018)
            phase += 2.0 * math.pi * frequency / rate
            value = grit + .27 * math.sin(phase) * math.exp(-t / .040)
        else:
            # Inharmonic steel modes, a short cutting scrape, and contact bass
            # are baked into one voice so cleaving cannot stack the same layer.
            modes = [(1717., .11, .027), (2813., .075, .021), (4319., .055, .015), (6071., .030, .011)]
            metal = sum(amp * math.sin(2.0 * math.pi * freq * t) * math.exp(-t / decay)
                        for freq, amp, decay in modes)
            scrape = .40 * (noise - mid) * math.exp(-t / .012) + .22 * band * math.exp(-((t - .016) / .012) ** 2)
            frequency = 62.0 + 71.0 * math.exp(-t / .013)
            phase += 2.0 * math.pi * frequency / rate
            body = .31 * math.sin(phase) * math.exp(-t / .033)
            value = metal + scrape + body
        attack = min(1.0, t / .0008)
        tail = min(1.0, max(0.0, (duration - t) / .015))
        samples.append(math.tanh(value * 1.2) * attack * tail)
    dc = sum(samples) / len(samples)
    samples = [v - dc for v in samples]
    peak = max(abs(v) for v in samples)
    samples = [v / peak * .50 for v in samples]
    samples[0] = samples[-1] = 0.0
    filename = os.path.join(SAVED, name + '.wav')
    with wave.open(filename, 'wb') as stream:
        stream.setnchannels(1)
        stream.setsampwidth(2)
        stream.setframerate(rate)
        stream.writeframes(struct.pack('<' + 'h' * len(samples), *(round(v * 32767) for v in samples)))
    rms = math.sqrt(sum(v * v for v in samples) / len(samples))
    REPORT.setdefault('generated_audio', []).append({'name': name, 'duration_seconds': duration, 'channels': 1,
        'peak_dbfs': 20 * math.log10(max(abs(v) for v in samples)), 'rms_dbfs': 20 * math.log10(max(rms, 1.e-9)),
        'source_wav': filename})
    return filename


def import_audio(name, ground):
    filename = synthesize(name, ground)
    task = unreal.AssetImportTask()
    for key, value in [('filename', filename), ('destination_path', ROOT + '/Audio'), ('destination_name', name),
                       ('automated', True), ('replace_existing', True), ('save', True)]:
        task.set_editor_property(key, value)
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
    path = ROOT + '/Audio/' + name
    sound = unreal.load_asset(path)
    require(isinstance(sound, unreal.SoundWave), 'Missing imported SoundWave: ' + path)
    sound.set_editor_property('looping', False)
    require(unreal.EditorAssetLibrary.save_loaded_asset(sound, only_if_is_dirty=False), 'Could not save ' + path)
    return path


try:
    os.makedirs(SAVED, exist_ok=True)
    paths = [ROOT + '/Materials/M_CounterRibbon', ROOT + '/Materials/M_CounterSoftPulse',
             ROOT + '/Audio/SW_CounterMetalImpact', ROOT + '/Audio/SW_CounterGroundImpact']
    if APPLY:
        unreal.EditorAssetLibrary.make_directory(ROOT + '/Materials')
        unreal.EditorAssetLibrary.make_directory(ROOT + '/Audio')
        make_material('M_CounterRibbon', True)
        make_material('M_CounterSoftPulse', False)
        import_audio('SW_CounterMetalImpact', False)
        import_audio('SW_CounterGroundImpact', True)
        config = unreal.load_asset('/Game/SamuraiCombat/DA_SamuraiCombatConfig')
        require(config is not None, 'Missing combat configuration')
        REPORT['precision_hold_before'] = float(config.get_editor_property('precision_hold_seconds'))
        config.set_editor_property('precision_hold_seconds', .085)
        require(unreal.EditorAssetLibrary.save_loaded_asset(config, only_if_is_dirty=False), 'Could not save precision hold tuning')
        REPORT['precision_hold_after'] = float(config.get_editor_property('precision_hold_seconds'))
    REPORT['assets'] = [{'path': path, 'exists': bool(unreal.EditorAssetLibrary.does_asset_exist(path))} for path in paths]
    if APPLY:
        require(all(item['exists'] for item in REPORT['assets']), 'Not all feedback assets were created')
    REPORT['status'] = 'complete' if APPLY else 'audit_complete'
    unreal.log('SAMURAI_COMBAT_FEEDBACK_' + ('APPLY_OK' if APPLY else 'AUDIT_OK'))
except Exception:
    REPORT['status'] = 'failed'
    REPORT['error'] = traceback.format_exc()
    raise
finally:
    os.makedirs(SAVED, exist_ok=True)
    with open(OUT, 'w', encoding='utf-8') as stream:
        json.dump(REPORT, stream, ensure_ascii=False, indent=2)
