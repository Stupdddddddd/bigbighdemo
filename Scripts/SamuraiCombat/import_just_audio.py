"""Reuse two Siegfried confirmation recordings and migrate owned Just settings.

Run inside bigbighdemo's UE Python commandlet with -SamuraiApplyJustAssets.
Only the two standalone SoundWave packages are read from the reference project.
They are staged under matching package paths in this project, then duplicated
into SamuraiCombat's owned namespace. The reference project is never written.
Without the flag this script inspects and reports, but does not change assets.
"""
from datetime import datetime, timezone
import hashlib
import json
from pathlib import Path
import shutil
import traceback
import unreal

VERSION = 'hit_confirm_v1'
APPLY = '-samuraiapplyjustassets' in unreal.SystemLibrary.get_command_line().lower().split()
PROJECT = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())).resolve()
CONTENT = PROJECT / 'Content'
REFERENCE = Path('D:/UNREAL PROJECT/GrandBlueFantasyDemo').resolve()
ARCHIVE = PROJECT / 'SourceAssets/CombatAudio/JustReference'
OUT = PROJECT / 'Saved/CodexEnemy'
REPORT_FILE = OUT / 'just-audio-energy-assets.json'
STAMP = datetime.now(timezone.utc).strftime('%Y%m%dT%H%M%S%fZ')
BACKUPS = OUT / 'JustAssetBackups' / STAMP
LIB = unreal.EditorAssetLibrary
ENTRIES = (
    ('SW_pl1100_ui_combo_success', 'SW_JustSuccess'),
    ('SW_pl1100_ui_combo_success_finish', 'SW_JustFinish'),
)
OWNED_ROOT = '/Game/SamuraiCombat/Feedback/Audio/Just'
STAGING_ROOT = '/Game/SiegfriedRebuild/Audio'
ENERGY_PATH = '/Game/SamuraiCombat/Energy/DA_SamuraiEnergy'
ENERGY_VALUES = {'just_light_hit_gain_multiplier': 2., 'just_hit_pause_seconds': .13, 'just_hit_pause_rate': .04}
REPORT = {'status': 'started', 'version': VERSION, 'apply_requested': APPLY, 'assets': [], 'backups': []}


def require(value, message):
    if not value:
        raise RuntimeError(message)


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def package_file(package):
    require(package.startswith('/Game/'), 'Only project content packages are writable: ' + package)
    result = (CONTENT / (package.removeprefix('/Game/') + '.uasset')).resolve()
    require(result.is_relative_to(CONTENT), 'Package escapes project content: ' + package)
    return result


def backup(package):
    stem = package_file(package).with_suffix('')
    for ext in ('.uasset', '.uexp', '.ubulk'):
        path = stem.with_suffix(ext)
        if path.is_file():
            target = BACKUPS / path.relative_to(CONTENT)
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(path, target)
            REPORT['backups'].append(str(target))


def inspect_sound(asset, record):
    require(isinstance(asset, unreal.SoundWave), 'Expected standalone SoundWave: ' + record['owned_path'])
    record.update(duration=float(asset.get_editor_property('duration')),
                  channels=int(asset.get_editor_property('num_channels')),
                  looping=bool(asset.get_editor_property('looping')))
    require(abs(record['duration'] - 1.182667) < .01 and record['channels'] == 2,
            'Unexpected reference recording duration/channels: ' + record['owned_path'])
    require(not record['looping'], 'Just confirmation must be a one-shot.')


def main():
    require((PROJECT / 'bigbighdemo.uproject').is_file(), 'Run this in the destination bigbighdemo project.')
    require(REFERENCE != PROJECT and (REFERENCE / 'GrandBlueFantasyDemo.uproject').is_file(), 'Reference project missing or invalid.')
    archives = []
    for source_name, owned_name in ENTRIES:
        source_package = STAGING_ROOT + '/' + source_name
        source_file = REFERENCE / 'Content/SiegfriedRebuild/Audio' / (source_name + '.uasset')
        require(source_file.is_file(), 'Missing reference recording: ' + str(source_file))
        source_hash = digest(source_file)
        owned_path = OWNED_ROOT + '/' + owned_name
        record = {'source_file': str(source_file), 'source_sha256': source_hash,
                  'staging_path': source_package, 'owned_path': owned_path, 'action': 'inspect'}
        REPORT['assets'].append(record)
        existing = unreal.load_asset(owned_path) if LIB.does_asset_exist(owned_path) else None
        unchanged = existing is not None and LIB.get_metadata_tag(existing, 'SamuraiJustAudioSourceSHA256') == source_hash
        if existing is not None:
            require(isinstance(existing, unreal.SoundWave), 'Refusing to replace non-SoundWave: ' + owned_path)
            require(unchanged, 'Existing owned recording has different or unknown provenance; preserve it: ' + owned_path)
        if not APPLY:
            record['action'] = 'unchanged' if unchanged else 'would_duplicate'
            if existing:
                inspect_sound(existing, record)
            continue

        ARCHIVE.mkdir(parents=True, exist_ok=True)
        archive_file = ARCHIVE / (source_name + '_' + source_hash[:12] + '.uasset')
        if archive_file.exists():
            require(digest(archive_file) == source_hash, 'Archived reference hash mismatch: ' + str(archive_file))
        else:
            shutil.copy2(source_file, archive_file)
        archives.append({'source_file': str(source_file), 'source_sha256': source_hash,
                         'archive': str(archive_file.relative_to(PROJECT)), 'owned_path': owned_path})

        if not existing:
            stage_file = package_file(source_package)
            if stage_file.exists():
                require(digest(stage_file) == source_hash, 'Refusing to overwrite a different staging package: ' + str(stage_file))
            else:
                stage_file.parent.mkdir(parents=True, exist_ok=True)
                shutil.copy2(source_file, stage_file)
            # These two packages have no external content dependencies. Scan only
            # their destination directory, without loading the reference project.
            unreal.AssetRegistryHelpers.get_asset_registry().scan_paths_synchronous([STAGING_ROOT], force_rescan=True)
            staged = unreal.load_asset(source_package)
            require(isinstance(staged, unreal.SoundWave), 'Staged reference recording failed to load: ' + source_package)
            LIB.make_directory(OWNED_ROOT)
            existing = LIB.duplicate_asset(source_package, owned_path)
            require(isinstance(existing, unreal.SoundWave), 'Could not duplicate recording: ' + owned_path)
            record['action'] = 'duplicated'
        else:
            record['action'] = 'unchanged'

        if (LIB.get_metadata_tag(existing, 'SamuraiJustAudioVersion') != VERSION
                or existing.get_editor_property('looping')):
            backup(owned_path)
            existing.set_editor_property('looping', False)
            LIB.set_metadata_tag(existing, 'SamuraiJustAudioVersion', VERSION)
            LIB.set_metadata_tag(existing, 'SamuraiJustAudioSourceSHA256', source_hash)
            LIB.set_metadata_tag(existing, 'SamuraiJustAudioSourcePackage', source_package)
            require(LIB.save_loaded_asset(existing, only_if_is_dirty=False), 'Could not save owned Just sound.')
        inspect_sound(existing, record)
        require(digest(source_file) == source_hash, 'Reference file changed during import; investigate before continuing.')

    energy = unreal.load_asset(ENERGY_PATH)
    require(isinstance(energy, unreal.SamuraiEnergyConfig), 'Missing owned energy config; author its base assets first.')
    migrate = LIB.get_metadata_tag(energy, 'SamuraiEnergyJust') != VERSION
    REPORT['energy'] = {'path': ENERGY_PATH, 'action': 'would_migrate' if migrate else 'unchanged'}
    if APPLY and migrate:
        backup(ENERGY_PATH)
        energy.modify()
        for name, value in ENERGY_VALUES.items():
            energy.set_editor_property(name, value)
        LIB.set_metadata_tag(energy, 'SamuraiEnergyJust', VERSION)
        require(LIB.save_loaded_asset(energy, only_if_is_dirty=False), 'Could not save Just energy settings.')
        REPORT['energy']['action'] = 'migrated'
    REPORT['energy']['settings'] = {key: float(energy.get_editor_property(key)) for key in ENERGY_VALUES}
    REPORT['energy']['parry_rewards'] = 'Precision fills live ASC MaxEnergy; tap adds live MaxEnergy / 3. Legacy fixed gains are unused.'
    if APPLY:
        (ARCHIVE / 'manifest.json').write_text(json.dumps({'version': VERSION, 'recordings': archives}, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')
    REPORT['status'] = 'passed' if APPLY else 'inspected'


try:
    main()
except Exception:
    REPORT['status'] = 'failed'
    REPORT['error'] = traceback.format_exc()
    unreal.log_error(REPORT['error'])
    raise
finally:
    OUT.mkdir(parents=True, exist_ok=True)
    REPORT_FILE.write_text(json.dumps(REPORT, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')
    unreal.log('Just audio / energy migration: ' + str(REPORT_FILE))
