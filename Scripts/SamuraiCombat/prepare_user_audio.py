"""Decode the three requested combat recordings without changing their originals.

Run with an ordinary Python interpreter before import_user_audio.py. Uses the
project's existing FFmpeg, or --ffmpeg/PATH. Only leading silence longer than
20 ms is shortened, retaining 10 ms before the first sample above -50 dBFS.
No normalization, channel conversion, resampling, or trailing trim is applied.
"""

import argparse
from array import array
from datetime import datetime, timezone
import hashlib
import json
import math
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import wave


VERSION = 1
PROJECT = Path(__file__).resolve().parents[2]
OUTPUT = PROJECT / 'SourceAssets/CombatAudio/User'
MANIFEST = OUTPUT / 'user-audio-manifest.json'
ASSET_ROOT = '/Game/SamuraiCombat/Feedback/Audio/User'
RECORDINGS = (
    ('hitting-a-metal-object.mp3', 'SW_GuardMetal'),
    ('sword-saber-swing-in-the-air.mp3', 'SW_LightSwing'),
    ('instant-cut.mp3', 'SW_SwordCut'),
)


def sha256(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def decibels(value):
    return round(20.0 * math.log10(value / 32768.0), 4) if value else None


def inspect_pcm(data, channels, sample_rate):
    samples = array('h', data)
    if sys.byteorder != 'little':
        samples.byteswap()
    peak = max(abs(value) for value in samples)
    rms = math.sqrt(sum(value * value for value in samples) / len(samples))
    threshold = 32768.0 * math.pow(10.0, -50.0 / 20.0)
    first_audible = next((i // channels for i, value in enumerate(samples)
                          if abs(value) >= threshold), 0)
    return {
        'frames': len(samples) // channels,
        'duration_seconds': len(samples) / (channels * sample_rate),
        'peak_dbfs': decibels(peak),
        'rms_dbfs': decibels(rms),
        'leading_silence_frames': first_audible,
    }


def write_owned(path, data):
    """Back up a previously generated file only when its bytes would change."""
    if path.exists():
        if path.read_bytes() == data:
            return
        stamp = datetime.now(timezone.utc).strftime('%Y%m%dT%H%M%S%fZ')
        backup = PROJECT / 'Saved/CodexEnemy/UserAudioBackups' / stamp / path.name
        backup.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(path, backup)
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(data)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source-dir', type=Path,
                        default=Path('C:/Users/19271/Downloads'))
    parser.add_argument('--ffmpeg', type=Path)
    args = parser.parse_args()
    bundled = PROJECT / 'Saved/CodexMediaTools/imageio_ffmpeg/binaries/ffmpeg-win-x86_64-v9.0.2.exe'
    ffmpeg = args.ffmpeg or (bundled if bundled.exists() else shutil.which('ffmpeg'))
    if not ffmpeg:
        raise RuntimeError('FFmpeg not found. Pass --ffmpeg with an existing executable.')
    OUTPUT.mkdir(parents=True, exist_ok=True)
    entries = []
    for source_name, asset_name in RECORDINGS:
        source = (args.source_dir / source_name).resolve(strict=True)
        original_hash = sha256(source)
        with tempfile.TemporaryDirectory(prefix='user-audio-', dir=OUTPUT) as temporary:
            decoded = Path(temporary) / 'decoded.wav'
            result = subprocess.run([
                str(ffmpeg), '-hide_banner', '-loglevel', 'error', '-y',
                '-i', str(source), '-map', '0:a:0', '-vn',
                '-c:a', 'pcm_s16le', str(decoded),
            ], capture_output=True, text=True)
            if result.returncode:
                raise RuntimeError('FFmpeg failed for {}: {}'.format(source, result.stderr))
            with wave.open(str(decoded), 'rb') as wav:
                channels = wav.getnchannels()
                sample_rate = wav.getframerate()
                if wav.getsampwidth() != 2 or wav.getcomptype() != 'NONE':
                    raise RuntimeError('Expected uncompressed PCM16 WAV: ' + str(decoded))
                data = wav.readframes(wav.getnframes())
            before = inspect_pcm(data, channels, sample_rate)
            leading = before['leading_silence_frames']
            trim = max(0, leading - round(sample_rate * 0.010)) if leading > sample_rate * 0.020 else 0
            data = data[trim * channels * 2:]
            prepared = Path(temporary) / (asset_name + '.wav')
            with wave.open(str(prepared), 'wb') as wav:
                wav.setnchannels(channels)
                wav.setsampwidth(2)
                wav.setframerate(sample_rate)
                wav.writeframes(data)
            destination = OUTPUT / prepared.name
            write_owned(destination, prepared.read_bytes())
        # Keep source bytes with the project so reimport never depends on Downloads.
        archived_source = OUTPUT / 'Originals' / source_name
        write_owned(archived_source, source.read_bytes())
        if sha256(source) != original_hash:
            raise RuntimeError('Source recording changed during preparation: ' + str(source))
        after = inspect_pcm(data, channels, sample_rate)
        entries.append({
            'asset_path': ASSET_ROOT + '/' + asset_name,
            'source_filename': source_name,
            'original_source_path': source.as_posix(),
            'archived_source_path': archived_source.relative_to(PROJECT).as_posix(),
            'source_sha256': original_hash,
            'wav_path': destination.relative_to(PROJECT).as_posix(),
            'wav_sha256': sha256(destination),
            'sample_rate': sample_rate,
            'channels': channels,
            'sample_width_bytes': 2,
            'decoded_duration_seconds': before['duration_seconds'],
            'leading_trim_seconds': trim / sample_rate,
            'duration_seconds': after['duration_seconds'],
            'frames': after['frames'],
            'peak_dbfs': after['peak_dbfs'],
            'rms_dbfs': after['rms_dbfs'],
        })
    report = {
        'schema_version': VERSION,
        'processing': 'PCM16 decode; leading silence >20 ms shortened with 10 ms preroll; no gain/resampling/channel/tail changes',
        'recordings': entries,
    }
    write_owned(MANIFEST, (json.dumps(report, indent=2, ensure_ascii=False) + '\n').encode('utf-8'))
    print(json.dumps(report, indent=2, ensure_ascii=False))


if __name__ == '__main__':
    main()
