"""Set the existing energy asset to one initial cell, preserving all other tuning."""
from datetime import datetime, timezone
import hashlib
import json
from pathlib import Path
import shutil
import traceback
import unreal

ROOT = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())).resolve()
OUT = ROOT / 'Saved/CodexCombat'
PACKAGE = '/Game/SamuraiCombat/Energy/DA_SamuraiEnergy'
TAG, VERSION = 'SamuraiInitialEnergy', 'one_cell_finisher_armor_v1'
APPLY = '-samuraiapplyfinisherarmor' in unreal.SystemLibrary.get_command_line().lower().split()
report = dict(status='started', apply_requested=APPLY, package=PACKAGE, backups=[])

try:
    assert (ROOT / 'bigbighdemo.uproject').is_file()
    assert hasattr(unreal.SamuraiCombatComponent, 'is_just_finisher_hyper_armor_active'), 'Compile the finisher armor module first'
    asset = unreal.load_asset(PACKAGE)
    assert isinstance(asset, unreal.SamuraiEnergyConfig)
    fields = ('maximum', 'light_hit_gain', 'just_light_hit_gain_multiplier',
              'high_finisher_hit_stop_seconds', 'guard_drain_per_second', 'block_hit_cost',
              'attack_speed_multiplier', 'high_damage_multiplier', 'high_incoming_damage_multiplier')
    preserved = {name: float(asset.get_editor_property(name)) for name in fields}
    before = float(asset.initial_energy)
    desired = float(asset.maximum) / 3.
    report.update(before=before, desired=desired, preserved=preserved)
    if APPLY and unreal.EditorAssetLibrary.get_metadata_tag(asset, TAG) != VERSION:
        source = ROOT / 'Content/SamuraiCombat/Energy/DA_SamuraiEnergy.uasset'
        backup_dir = OUT / 'FinisherArmorBackups' / datetime.now(timezone.utc).strftime('%Y%m%dT%H%M%S%fZ')
        backup_dir.mkdir(parents=True, exist_ok=True)
        for suffix in ('.uasset', '.uexp', '.ubulk'):
            file = source.with_suffix(suffix)
            if file.is_file():
                backup = backup_dir / file.name
                shutil.copy2(file, backup)
                digest = hashlib.sha256(file.read_bytes()).hexdigest()
                assert hashlib.sha256(backup.read_bytes()).hexdigest() == digest
                report['backups'].append(dict(file=str(backup), sha256=digest))
        asset.modify()
        asset.set_editor_property('initial_energy', desired)
        unreal.EditorAssetLibrary.set_metadata_tag(asset, TAG, VERSION)
        assert unreal.EditorAssetLibrary.save_loaded_asset(asset, only_if_is_dirty=False)
        report['migrated'] = True
    else:
        report['migrated'] = False
    report['after'] = float(asset.initial_energy)
    assert preserved == {name: float(asset.get_editor_property(name)) for name in fields}
    if APPLY:
        assert abs(report['after'] - desired) < .0001, 'The existing initial energy was customized; inspect it before overwriting'
    report['status'] = 'passed' if APPLY else 'inspected'
except Exception:
    report.update(status='failed', error=traceback.format_exc())
    unreal.log_error(report['error'])
    raise
finally:
    OUT.mkdir(parents=True, exist_ok=True)
    (OUT / 'finisher-armor-energy.json').write_text(json.dumps(report, ensure_ascii=False, indent=2), encoding='utf-8')
