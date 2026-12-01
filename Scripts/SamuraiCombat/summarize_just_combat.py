"""Summarize finished 60/30 Hz Just evidence; standard-library Python, no UE writes.

Run only after both validation processes finish. Report freshness is checked
against the current DLL/build log; this is file evidence, not a module-load trace.
Only recordings referenced by those completed runs qualify as current evidence.
Other WAVs in their audio folders are measured but explicitly marked separately.
"""
from array import array
from datetime import datetime, timezone
import hashlib
import json
import math
from pathlib import Path
import sys
import wave

ROOT = Path(__file__).resolve().parents[2]
OUT = ROOT / 'Saved/CodexEnemy/just-combat-summary.json'


def require(condition, message):
    if not condition:
        raise RuntimeError(message)


def evidence(path):
    path = Path(path).resolve()
    digest = hashlib.sha256()
    with path.open('rb') as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b''):
            digest.update(chunk)
    stat = path.stat()
    return {'file': str(path.relative_to(ROOT)), 'bytes': stat.st_size,
            'modified_utc': datetime.fromtimestamp(stat.st_mtime, timezone.utc).isoformat(),
            'sha256': digest.hexdigest()}


def analyze_wav(path):
    """Measure interleaved signed PCM16 mixer output without loading it all at once."""
    result = evidence(path)
    with wave.open(str(path), 'rb') as stream:
        require(stream.getsampwidth() == 2 and stream.getcomptype() == 'NONE',
                'Expected uncompressed PCM16 mixer output: ' + str(path))
        channels, rate, frames = stream.getnchannels(), stream.getframerate(), stream.getnframes()
        require(channels > 0 and rate > 0 and frames > 0, 'Empty WAV: ' + str(path))
        count = peak = clipped = sum_squares = 0
        while raw := stream.readframes(65536):
            values = array('h')
            values.frombytes(raw)
            if sys.byteorder != 'little':
                values.byteswap()
            count += len(values)
            for value in values:
                peak = max(peak, abs(value))
                sum_squares += value * value
                clipped += value in (-32768, 32767)
        require(count == frames * channels, 'Truncated WAV: ' + str(path))
    rms = math.sqrt(sum_squares / count) / 32768.
    result.update(channels=channels, sample_rate_hz=rate, bits_per_sample=16,
                  duration_seconds=frames / rate, sample_count=count,
                  peak_pcm16=peak, peak_linear=peak / 32768., rms_linear=rms,
                  peak_dbfs=20 * math.log10(peak / 32768.) if peak else None,
                  rms_dbfs=20 * math.log10(rms) if rms else None,
                  clipped_samples=clipped, clipped_sample_fraction=clipped / count,
                  non_silent=peak > 0)
    return result


def load_report(path):
    data = json.loads(path.read_text(encoding='utf-8-sig'))
    require(data.get('status') == 'passed' and not data.get('error'), 'Unfinished/failed report: ' + str(path))
    return data


def main():
    result = {'created_utc': datetime.now(timezone.utc).isoformat(), 'status': 'failed',
              'reports': [], 'assets': [], 'audio': [], 'warnings': [],
              'evidence_limit': 'Current DLL SHA-256 plus completed-report/build timestamps; no claim of a module-load trace.'}
    try:
        dll = ROOT / 'Binaries/Win64/UnrealEditor-bigbighdemo.dll'
        build = ROOT / 'Saved/CodexCombat/just-combat-build.log'
        result['dll'] = evidence(dll)
        build_text = build.read_text(encoding='utf-8-sig', errors='replace')
        results = [line.strip() for line in build_text.splitlines() if line.strip().startswith('Result:')]
        require(results and results[-1] == 'Result: Succeeded', 'Latest Just build did not succeed')
        require(build.stat().st_mtime >= dll.stat().st_mtime, 'Build evidence predates current DLL')
        result['build'] = dict(evidence(build), result=results[-1])
        current_audio, audio_times = set(), {}
        for fps in (60, 30):
            path = ROOT / f'Saved/CodexEnemy/just-combat-{fps}.json'
            data = load_report(path)
            require(path.stat().st_mtime > max(dll.stat().st_mtime, build.stat().st_mtime),
                    'Validation predates current DLL/build: ' + str(path))
            checks, cases = data.get('checks', []), data.get('cases', [])
            require(data.get('fps') == fps and checks and cases, 'Missing frame-rate/cases/checks: ' + str(path))
            require(data.get('failures') == 0 and all(row.get('passed') is True for row in checks),
                    'Validation contains a failed assertion: ' + str(path))
            result['reports'].append(dict(evidence(path), fps=fps, checks=len(checks),
                                         cases=[case['case'] for case in cases], failures=0))
            for record in data.get('audio_captures', []):
                audio = Path(record['file']).resolve()
                require(audio.is_relative_to(ROOT / f'Saved/CodexEnemy/JustAudio{fps}'),
                        'Mixer recording outside expected folder: ' + str(audio))
                require(dll.stat().st_mtime < audio.stat().st_mtime <= path.stat().st_mtime + 1.,
                        'Stale/newer-than-report recording: ' + str(audio))
                current_audio.add(audio)
                audio_times[audio] = {'fps': fps, 'case': record['case']}
        coverage = set().union(*(set(row['cases']) for row in result['reports']))
        result['case_coverage'] = sorted(coverage)
        result['total_checks'] = sum(row['checks'] for row in result['reports'])
        require(current_audio, 'No actual mixer recordings referenced by completed reports')
        for name in ('mid_just', 'high_complete'):
            require(any(record['case'] == name for record in audio_times.values()), 'Missing core Just audio: ' + name)
        for relative in ('Saved/CodexEnemy/just-audio-energy-assets.json',
                         'Saved/CodexCombat/just-finisher-assets.json'):
            path = ROOT / relative
            data = load_report(path)
            result['assets'].append(dict(evidence(path), report=data))
        audio_paths = set().union(*(set((ROOT / f'Saved/CodexEnemy/JustAudio{fps}').glob('*.wav')) for fps in (60, 30)))
        audio_issues = []
        for path in sorted(audio_paths):
            row = analyze_wav(path)
            row['referenced_by_current_report'] = path.resolve() in current_audio
            if row['referenced_by_current_report']:
                row.update(audio_times[path.resolve()])
                if not row['non_silent'] or row['clipped_samples']:
                    audio_issues.append(row['file'])
            else:
                result['warnings'].append('Measured recording not used as current validation evidence: ' + row['file'])
            result['audio'].append(row)
        result['audio_assessment'] = {
            'current_recordings': len(current_audio), 'all_measured_recordings': len(result['audio']),
            'clipping_definition': 'PCM16 samples exactly at -32768 or +32767; listening is still needed to assess sound quality.',
            'issues': audio_issues}
        require(not audio_issues, 'Silent or full-scale-clipped current mixer output: ' + ', '.join(audio_issues))
        result.update(status='passed', failures=0)
    except (OSError, ValueError, KeyError, TypeError, RuntimeError, EOFError, wave.Error) as error:
        result.update(error=str(error), failures=1)
    OUT.parent.mkdir(parents=True, exist_ok=True)
    OUT.write_text(json.dumps(result, ensure_ascii=False, indent=2, allow_nan=False), encoding='utf-8')
    print(json.dumps({'status': result['status'], 'file': str(OUT), 'checks': result.get('total_checks', 0),
                      'audio_files': len(result['audio']), 'error': result.get('error')}, ensure_ascii=False))
    return 0 if result['status'] == 'passed' else 1


if __name__ == '__main__':
    raise SystemExit(main())
