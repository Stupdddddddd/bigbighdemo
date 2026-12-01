"""Read-only source inspection and WAV export for the slam presentation."""
import json
from pathlib import Path
import unreal
out=Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_saved_dir()))/'CodexEnemy/SlamImpactAudit'
out.mkdir(parents=True,exist_ok=True)
report={'particles':[],'clips':[],'sounds':[]}
def prop(o,p):
    try:return str(o.get_editor_property(p))
    except Exception:return None
root='/Game/ParagonBoris/FX/Particles/Boris/Abilities/Ultimate/FX/'
for name in ['P_ImpactBlast','Proto/Proto_P_Boris_GroundHit','Proto/Proto_P_Boris_DownHit']:
    p=unreal.load_asset(root+name);r={'path':p.get_path_name(),'bounds':prop(p,'fixed_relative_bounding_box'),'emitters':[]}
    r['native_audit']=json.loads(unreal.SamuraiEnemyAssetLibrary.audit_particle_trail_template(p))
    report['particles'].append(r)
for name in ['Stun_Start','Knockback_Bwd','HitReact_Front']:
    clip=unreal.load_asset('/Game/ParagonBoris/Characters/Heroes/Boris/Animations/'+name)
    report['clips'].append({'name':name,'length':clip.sequence_length,'additive':prop(clip,'additive_anim_type'),'root':prop(clip,'enable_root_motion')})
for name in ['Boris_Ability_Ultimate_Enemy_010','Boris_Ability_Ultimate_Self_010','Boris_Ability_ScoredCrit_010']:
    sound=unreal.load_asset('/Game/ParagonBoris/Audio/Wavs/'+name)
    row={'name':name,'duration':prop(sound,'duration')}
    task=unreal.AssetExportTask();task.object=sound;task.filename=str(out/(name+'.wav'));task.automated=True;task.prompt=False;task.replace_identical=True
    task.exporter=unreal.SoundExporterWAV();row['exported']=unreal.Exporter.run_asset_export_task(task);report['sounds'].append(row)
(out/'audit.json').write_text(json.dumps(report,indent=2),encoding='utf-8')
