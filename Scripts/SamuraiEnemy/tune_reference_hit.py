"""Versioned project-owned reaction assets. Never modify the vendor clips/skeletons."""
import datetime, json, shutil, traceback
from pathlib import Path
import unreal

flags = unreal.SystemLibrary.get_command_line().lower().split()
assert all(x in flags for x in ('-samuraiapplyenemyassets', '-samuraiapplyplayerimpact', '-samuraiapplyreferencehit'))
root = '/Game/SamuraiEnemy/Boris'
tag, version = 'SamuraiReferenceHit', 'full_pose_recoil_v1'
out = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_saved_dir()))/'CodexEnemy'
content = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_content_dir()))
backup = out/'ReferenceHitBackups'/datetime.datetime.now().strftime('%Y%m%d-%H%M%S')
report = dict(status='starting', backups=[], changed=[])

def prepare(asset):
    assert asset and asset.get_path_name().startswith(root+'/')
    if unreal.EditorAssetLibrary.get_metadata_tag(asset, tag) == version:
        return False
    src = content/(asset.get_path_name().split('.')[0].removeprefix('/Game/')+'.uasset')
    dst = backup/src.relative_to(content)
    dst.parent.mkdir(parents=True, exist_ok=True)
    shutil.copy2(src, dst)
    report['backups'].append(str(dst))
    return True

def save(asset):
    unreal.EditorAssetLibrary.set_metadata_tag(asset, tag, version)
    assert unreal.EditorAssetLibrary.save_loaded_asset(asset, False)
    report['changed'].append(asset.get_path_name())

try:
    light = unreal.load_asset(root+'/Montages/AM_Player_BorisLightHit')
    clip = unreal.load_asset('/Game/GhostSamurai_Bundle/GhostSamurai/Katana/Apose/Hit/Inplace/GhostSamurai_APose_Hit_F_Inplace')
    if prepare(light):
        assert unreal.SamuraiEnemyAssetLibrary.configure_player_light_hit(light, clip)
        save(light)
    for suffix in ('Probe', 'DoubleClaw', 'HeavyClaw', 'LowGrab', 'Pounce', 'LeapSlam', 'MarchingFlurry'):
        move = unreal.load_asset(root+'/DA_Boris_'+suffix)
        if not prepare(move):
            continue
        move.set_editor_property('hit_radius_padding', 20.)
        if suffix in ('Probe', 'DoubleClaw', 'MarchingFlurry'):
            for k,v in dict(player_light_hit_montage=light, player_light_hit_recoil_distance=100.,
                            player_light_hit_recoil_seconds=.32, impact_hit_pause_seconds=.075,
                            impact_hit_pause_multiplier=.08, impact_camera_strength=1.15).items():
                move.set_editor_property(k,v)
        if suffix == 'HeavyClaw':
            for k,v in dict(impact_reaction_montage=unreal.load_asset(root+'/Montages/AM_Player_BorisHeavyHit'),
                            impact_reaction_seconds=.55, impact_knockback_distance=120., impact_knockback_seconds=.35).items():
                move.set_editor_property(k,v)
        save(move)
    assert abs(light.sequence_length-clip.sequence_length/1.35)<.001
    report.update(status='complete', full_clip=clip.get_path_name(), source_length=clip.sequence_length,
                  montage_length=light.sequence_length, recoil_cm=100, recoil_seconds=.32, radius_padding_cm=20)
except Exception:
    report.update(status='failed', error=traceback.format_exc())
    raise
finally:
    (out/'reference-hit-tuning.json').write_text(json.dumps(report,ensure_ascii=False,indent=2),encoding='utf-8')
