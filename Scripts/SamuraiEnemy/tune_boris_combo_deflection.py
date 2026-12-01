"""Opt-in, backed-up migration of the moving combo only. Never saves vendor assets."""
import datetime, json, shutil, traceback
from pathlib import Path
import unreal

flags=unreal.SystemLibrary.get_command_line().lower().split()
assert '-samuraiapplyenemyassets' in flags and '-samuraiapplycombodeflection' in flags
root='/Game/SamuraiEnemy/Boris'
out=Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_saved_dir()))/'CodexEnemy'
content=Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_content_dir()))
backup=out/'ComboDeflectionBackups'/datetime.datetime.now().strftime('%Y%m%d-%H%M%S')
tag='SamuraiComboDeflection';version='continue_next_v2'
report={'status':'starting','backups':[]}
try:
    move=unreal.load_asset(root+'/DA_Boris_MarchingFlurry')
    if unreal.EditorAssetLibrary.get_metadata_tag(move,tag)!=version:
        path=root+'/Montages/AM_Boris_ComboDeflection'
        for obj in [move,unreal.load_asset(path) if unreal.EditorAssetLibrary.does_asset_exist(path) else None]:
            if not obj:continue
            src=content/(obj.get_path_name().split('.')[0].removeprefix('/Game/')+'.uasset')
            dst=backup/src.relative_to(content);dst.parent.mkdir(parents=True,exist_ok=True)
            shutil.copy2(src,dst);report['backups'].append(str(dst))
        clip=unreal.load_asset('/Game/ParagonBoris/Characters/Heroes/Boris/Animations/Stun_Start')
        if unreal.EditorAssetLibrary.does_asset_exist(path):reaction=unreal.load_asset(path)
        else:
            factory=unreal.AnimMontageFactory();factory.source_animation=clip;factory.target_skeleton=clip.get_editor_property('skeleton')
            reaction=unreal.AssetToolsHelpers.get_asset_tools().create_asset('AM_Boris_ComboDeflection',root+'/Montages',unreal.AnimMontage,factory)
        assert unreal.SamuraiEnemyAssetLibrary.configure_combo_deflection(reaction,clip)
        for k,v in dict(continue_after_tap_parry=True,tap_continuation_times=[.6*i for i in range(1,11)],
                        combo_deflection_montage=reaction,combo_deflection_seconds=.22,combo_deflection_distance=20.,combo_deflection_lean_degrees=14.).items():
            move.set_editor_property(k,v)
        unreal.EditorAssetLibrary.set_metadata_tag(move,tag,version)
        assert unreal.EditorAssetLibrary.save_loaded_asset(reaction,False)
        assert unreal.EditorAssetLibrary.save_loaded_asset(move,False)
    assert move.continue_after_tap_parry and len(move.tap_continuation_times)==10
    assert all(not m.continue_after_tap_parry for m in unreal.load_asset(root+'/DA_BorisEnemy').moves if m!=move)
    report.update(status='complete',recovery=float(move.combo_deflection_seconds),distance=float(move.combo_deflection_distance),
                  continuation_times=list(move.tap_continuation_times),reaction=move.combo_deflection_montage.get_path_name())
except Exception:
    report.update(status='failed',error=traceback.format_exc());raise
finally:
    (out/'boris-combo-deflection-tuning.json').write_text(json.dumps(report,indent=2),encoding='utf-8')
