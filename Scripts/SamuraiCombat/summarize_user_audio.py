"""Collect this build's real-contact checks and inspect captured mixer output."""
import array
import hashlib
import json
import math
from pathlib import Path
import sys
import wave

project = Path(__file__).resolve().parents[2]
out = project / 'Saved/CodexEnemy'
tests = json.loads((out / 'user-audio-validation.json').read_text(encoding='utf-8'))
assets = json.loads((out / 'user-audio-assets.json').read_text(encoding='utf-8'))
assert tests['status'] == assets['status'] == 'passed', 'Complete asset import and PIE checks first.'
assert {case['case'] for case in tests['cases']} == {
    'light_combo', 'whiff', 'early_cancel', 'block', 'precision', 'skill', 'tap', 'shift_dodge', 'ctrl_toggle'
}, 'Run the complete nine-case audio/input suite before producing its delivery summary.'
silent_cases = {'early_cancel', 'shift_dodge', 'ctrl_toggle'}
captures = []
for case in tests['cases']:
    path = out / 'AudioCaptures' / ('user_audio_' + case['case'] + '.wav')
    if case['case'] in silent_cases and not path.exists():
        assert all(value == 0 for value in case['final_counts'].values())
        captures.append({'case': case['case'], 'path': None, 'seconds': 0,
                         'peak_linear': 0, 'clipped_samples': 0,
                         'note': 'No audio sources were triggered; the mixer has no rendered buffers to export.'})
        continue
    with wave.open(str(path), 'rb') as wav:
        assert wav.getsampwidth() == 2, 'Expected engine PCM16 recording: ' + str(path)
        frames, rate, channels = wav.getnframes(), wav.getframerate(), wav.getnchannels()
        samples = array.array('h', wav.readframes(frames))
    if sys.byteorder != 'little':
        samples.byteswap()
    # The mixer can sleep between sounds and export only active buffers, rather
    # than the full wall-clock interval of the scenario.
    assert samples and frames > rate * .1, 'Recording is incomplete: ' + str(path)
    peak = max(abs(v) for v in samples) / 32768.
    rms = math.sqrt(sum(float(v) * v for v in samples) / len(samples)) / 32768.
    clipped = sum(abs(v) >= 32767 for v in samples)
    if case['case'] not in silent_cases:
        assert peak > .001, 'Expected combat sound but captured silence: ' + str(path)
    assert clipped / len(samples) < .001, 'Excessive clipped mixer samples: ' + str(path)
    captures.append({'case': case['case'], 'path': str(path), 'seconds': frames / rate,
                     'channels': channels, 'sample_rate': rate, 'peak_linear': peak,
                     'rms_dbfs': 20 * math.log10(rms) if rms > 0 else None,
                     'clipped_samples': clipped, 'sample_count': len(samples),
                     'sha256': hashlib.sha256(path.read_bytes()).hexdigest()})
dll = project / 'Binaries/Win64/UnrealEditor-bigbighdemo.dll'
summary = {'status': 'passed', 'scenarios': len(tests['cases']), 'checks': len(tests['checks']),
           'failures': tests['failures'], 'dll_sha256': hashlib.sha256(dll.read_bytes()).hexdigest(),
           'asset_report': str(out / 'user-audio-assets.json'),
           'contact_report': str(out / 'user-audio-validation.json'), 'mixer_captures': captures,
           'scope': 'Shared metal sound with louder RMB success, mapped LeftShift dodge and Ctrl run/walk, real combat contacts and rendered mixer output.'}
summary['total_checks'] = len(tests['checks'])
(out / 'tap-audio-shift-summary.json').write_text(json.dumps(summary, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')
print(json.dumps({'status': summary['status'], 'scenarios': summary['scenarios'], 'checks': summary['checks'],
                  'captures': [{k: r[k] for k in ('case', 'seconds', 'peak_linear', 'clipped_samples')} for r in captures]}, indent=2))
