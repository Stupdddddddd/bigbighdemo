"""Import the three prepared user recordings as owned SoundWave assets.

UE Python commandlet must include -SamuraiApplyUserAudio to write assets.
Without it, only inspect existing assets and the preparation manifest. Existing
packages are copied to Saved/CodexEnemy/UserAudioBackups before replacement.
"""

from datetime import datetime, timezone
import hashlib
import json
from pathlib import Path
import shutil
import traceback
import unreal


VERSION = '1'
PROJECT = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())).resolve()
MANIFEST = PROJECT / 'SourceAssets/CombatAudio/User/user-audio-manifest.json'
REPORT_PATH = PROJECT / 'Saved/CodexEnemy/user-audio-assets.json'
ROOT = '/Game/SamuraiCombat/Feedback/Audio/User'
EXPECTED = {
    'SW_GuardMetal': 'hitting-a-metal-object.mp3',
    'SW_LightSwing': 'sword-saber-swing-in-the-air.mp3',
    'SW_SwordCut': 'instant-cut.mp3',
}
APPLY = '-samuraiapplyuseraudio' in unreal.SystemLibrary.get_command_line().lower().split()
REPORT = {'status': 'started', 'apply_requested': APPLY, 'version': VERSION, 'assets': []}


def require(condition, message):
    if not condition:
        raise RuntimeError(message)


def sha256(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def project_file(relative):
    path = (PROJECT / relative).resolve()
    require(path.is_relative_to(PROJECT / 'SourceAssets/CombatAudio/User'),
            'Manifest source must stay within owned audio directory: ' + str(path))
    require(path.is_file(), 'Missing source file: ' + str(path))
    return path


def backup_package(asset_name):
    stem = PROJECT / 'Content/SamuraiCombat/Feedback/Audio/User' / asset_name
    stamp = datetime.now(timezone.utc).strftime('%Y%m%dT%H%M%S%fZ')
    backup_dir = PROJECT / 'Saved/CodexEnemy/UserAudioBackups' / stamp
    backups = []
    for suffix in ('.uasset', '.uexp', '.ubulk'):
        package_file = stem.with_suffix(suffix)
        if package_file.exists():
            backup_dir.mkdir(parents=True, exist_ok=True)
            backup_file = backup_dir / package_file.name
            shutil.copy2(package_file, backup_file)
            backups.append(backup_file.relative_to(PROJECT).as_posix())
    return backups


def main():
    manifest = json.loads(MANIFEST.read_text(encoding='utf-8'))
    require(manifest.get('schema_version') == 1, 'Unsupported preparation manifest version')
    recordings = manifest['recordings']
    require(len(recordings) == len(EXPECTED), 'Expected exactly three requested recordings')
    seen = set()
    lib = unreal.EditorAssetLibrary
    for entry in recordings:
        path = entry['asset_path']
        name = path.rsplit('/', 1)[-1]
        require(name in EXPECTED and path == ROOT + '/' + name,
                'Unexpected destination asset: ' + path)
        require(name not in seen, 'Duplicate destination asset: ' + path)
        seen.add(name)
        require(entry['source_filename'] == EXPECTED[name], 'Unexpected source for ' + name)
        wav = project_file(entry['wav_path'])
        source = project_file(entry['archived_source_path'])
        require(sha256(wav) == entry['wav_sha256'], 'Prepared WAV hash mismatch: ' + name)
        require(sha256(source) == entry['source_sha256'], 'Original MP3 hash mismatch: ' + name)
        asset = unreal.load_asset(path) if lib.does_asset_exist(path) else None
        require(asset is None or isinstance(asset, unreal.SoundWave),
                'Refusing to replace a non-SoundWave asset: ' + path)
        unchanged = (asset is not None and
                     lib.get_metadata_tag(asset, 'UserCombatAudioVersion') == VERSION and
                     lib.get_metadata_tag(asset, 'UserCombatAudioWavSHA256') == entry['wav_sha256'] and
                     lib.get_metadata_tag(asset, 'UserCombatAudioSourceSHA256') == entry['source_sha256'])
        record = dict(entry, action='unchanged' if unchanged else 'would_import', backups=[])
        REPORT['assets'].append(record)
        if APPLY and not unchanged:
            record['backups'] = backup_package(name)
            task = unreal.AssetImportTask()
            for key, value in (
                ('filename', str(wav)), ('destination_path', ROOT),
                ('destination_name', name), ('automated', True),
                ('replace_existing', True), ('save', True),
            ):
                task.set_editor_property(key, value)
            unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
            asset = unreal.load_asset(path)
            require(isinstance(asset, unreal.SoundWave), 'Failed SoundWave import: ' + path)
            asset.set_editor_property('looping', False)
            lib.set_metadata_tag(asset, 'UserCombatAudioVersion', VERSION)
            lib.set_metadata_tag(asset, 'UserCombatAudioWavSHA256', entry['wav_sha256'])
            lib.set_metadata_tag(asset, 'UserCombatAudioSourceSHA256', entry['source_sha256'])
            lib.set_metadata_tag(asset, 'UserCombatAudioSourceFilename', entry['source_filename'])
            require(lib.save_loaded_asset(asset, only_if_is_dirty=False), 'Failed asset save: ' + path)
            record['action'] = 'imported'
        if asset is not None:
            duration = asset.get_editor_property('duration')
            record['imported_duration_seconds'] = duration
            record['imported_channels'] = asset.get_editor_property('num_channels')
            record['looping'] = asset.get_editor_property('looping')
            require(abs(duration - entry['duration_seconds']) < 0.01,
                    'Imported duration differs from prepared WAV: ' + name)
            require(record['imported_channels'] == entry['channels'],
                    'Imported channel count differs from prepared WAV: ' + name)
            require(not record['looping'], 'Combat one-shot must not loop: ' + name)
        elif APPLY:
            raise RuntimeError('Missing imported asset: ' + path)
    REPORT['status'] = 'passed' if APPLY else 'inspected'


try:
    main()
except Exception:
    REPORT['status'] = 'failed'
    REPORT['error'] = traceback.format_exc()
    unreal.log_error(REPORT['error'])
    raise
finally:
    REPORT_PATH.parent.mkdir(parents=True, exist_ok=True)
    REPORT_PATH.write_text(json.dumps(REPORT, indent=2, ensure_ascii=False) + '\n', encoding='utf-8')
    unreal.log('User audio import report: ' + str(REPORT_PATH))
