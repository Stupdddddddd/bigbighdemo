"""Opt-in owned assets for energy tiers, precision close-up and smooth Recall exit."""
import datetime,json,shutil,traceback
from pathlib import Path
import unreal
flags=unreal.SystemLibrary.get_command_line().lower().split()
assert all(x in flags for x in ('-samuraiapplyenergy','-samuraiapplyenemyassets','-samuraiapplyborisbalance'))
ROOT='/Game/SamuraiCombat/Energy';TAG='SamuraiEnergy';VERSION='tiers_recall_blade_v1'
saved=Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_saved_dir()))/'CodexEnemy'
content=Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_content_dir()))
backup=saved/'EnergyBackups'/datetime.datetime.now().strftime('%Y%m%d-%H%M%S')
report={'status':'starting','changed':[],'backups':[],'materials':[]}
def done(a):return unreal.EditorAssetLibrary.get_metadata_tag(a,TAG)==VERSION
def back(a):
    src=content/(a.get_path_name().split('.')[0].removeprefix('/Game/')+'.uasset')
    if src.exists():
        dest=backup/src.relative_to(content);dest.parent.mkdir(parents=True,exist_ok=True);shutil.copy2(src,dest);report['backups'].append(str(dest))
def save(a):
    assert a.get_path_name().startswith(('/Game/SamuraiCombat/','/Game/SamuraiEnemy/'))
    unreal.EditorAssetLibrary.set_metadata_tag(a,TAG,VERSION)
    assert unreal.EditorAssetLibrary.save_loaded_asset(a,False)
    report['changed'].append(a.get_path_name())
def props(a,values):
    a.modify()
    for k,v in values.items():a.set_editor_property(k,v)
def glow_material(source,index):
    path=ROOT+'/Materials/M_EnergyKatana_'+str(index)
    a=unreal.load_asset(path) if unreal.EditorAssetLibrary.does_asset_exist(path) else unreal.EditorAssetLibrary.duplicate_asset(source.get_path_name().split('.')[0],path)
    assert a
    if not done(a):
        back(a);lib=unreal.MaterialEditingLibrary
        def node(cls,x,y):return lib.create_material_expression(a,cls,x,y)
        def link(s,p,t,q):assert lib.connect_material_expressions(s,p,t,q)
        # Preserve the original surface, roughness and specular. Only the blade
        # beyond local Y=14cm emits; handle/guard keep the original material.
        pos=node(unreal.MaterialExpressionPreSkinnedPosition,-1300,500)
        axis=node(unreal.MaterialExpressionComponentMask,-1100,500)
        props(axis,{'r':False,'g':True,'b':False,'a':False});link(pos,'',axis,'')
        subtract=node(unreal.MaterialExpressionSubtract,-900,500);props(subtract,{'const_b':14.});link(axis,'',subtract,'A')
        scale=node(unreal.MaterialExpressionMultiply,-700,500);props(scale,{'const_b':.125});link(subtract,'',scale,'A')
        mask=node(unreal.MaterialExpressionSaturate,-500,500);link(scale,'',mask,'')
        energy=node(unreal.MaterialExpressionScalarParameter,-900,700);props(energy,{'parameter_name':'EnergyEmission','default_value':0.})
        color=node(unreal.MaterialExpressionVectorParameter,-900,850);props(color,{'parameter_name':'EnergyColor','default_value':unreal.LinearColor(1,.008,.012,1)})
        tinted=node(unreal.MaterialExpressionMultiply,-500,750);link(energy,'',tinted,'A');link(color,'',tinted,'B')
        emission=node(unreal.MaterialExpressionMultiply,-200,600);link(mask,'',emission,'A');link(tinted,'',emission,'B')
        assert lib.connect_material_property(emission,'',unreal.MaterialProperty.MP_EMISSIVE_COLOR)
        lib.recompile_material(a);save(a)
    # UE 5.8's shader generator exposes PreSkinnedPosition only in the vertex
    # stage. Pass it through a vertex interpolator before the pixel emissive mask.
    if unreal.EditorAssetLibrary.get_metadata_tag(a,'SamuraiEnergyVertexMask')!='v1':
        back(a);lib=unreal.MaterialEditingLibrary;nodes=lib.get_material_expressions(a)
        pos=next(n for n in nodes if isinstance(n,unreal.MaterialExpressionPreSkinnedPosition))
        axis=next(n for n in nodes if isinstance(n,unreal.MaterialExpressionComponentMask) and pos in lib.get_inputs_for_material_expression(a,n))
        interp=lib.create_material_expression(a,unreal.MaterialExpressionVertexInterpolator,-1200,500)
        assert lib.connect_material_expressions(pos,'',interp,'VS')
        assert lib.connect_material_expressions(interp,'',axis,'')
        unreal.EditorAssetLibrary.set_metadata_tag(a,'SamuraiEnergyVertexMask','v1')
        lib.recompile_material(a);save(a)
    report['materials'].append(a.get_path_name());return a
try:
    unreal.EditorAssetLibrary.make_directory(ROOT+'/Materials')
    mesh=unreal.load_asset('/Game/GhostSamurai_Bundle/GhostSamurai/Weapon/Mesh/Katana/SM_Katana01')
    materials=[glow_material(s.get_editor_property('material_interface'),i) for i,s in enumerate(mesh.get_editor_property('static_materials'))]
    path=ROOT+'/DA_SamuraiEnergy'
    config=unreal.load_asset(path) if unreal.EditorAssetLibrary.does_asset_exist(path) else None
    if not config:
        factory=unreal.DataAssetFactory();factory.set_editor_property('data_asset_class',unreal.SamuraiEnergyConfig)
        config=unreal.AssetToolsHelpers.get_asset_tools().create_asset('DA_SamuraiEnergy',ROOT,unreal.SamuraiEnergyConfig,factory)
    if not done(config):
        back(config);props(config,{'maximum':100.,'initial_energy':0.,'light_hit_gain':4.,
            'just_light_hit_gain_multiplier':2.,'just_hit_pause_seconds':.13,'just_hit_pause_rate':.04,
            'guard_drain_per_second':4.,'block_hit_cost':12.,'attack_speed_multiplier':1.25,'high_damage_multiplier':1.25,'high_incoming_damage_multiplier':1.25,
            'blade_materials':materials,'ribbon_material':unreal.load_asset('/Game/SamuraiCombat/Feedback/Materials/M_CounterRibbon')})
        save(config)
    # Separate migration: do not re-author existing blade graphs or historical
    # Boris reactions merely to add the current Just settings.
    if unreal.EditorAssetLibrary.get_metadata_tag(config,'SamuraiEnergyJust')!='hit_confirm_v1':
        back(config);props(config,{'just_light_hit_gain_multiplier':2.,'just_hit_pause_seconds':.13,'just_hit_pause_rate':.04})
        unreal.EditorAssetLibrary.set_metadata_tag(config,'SamuraiEnergyJust','hit_confirm_v1');save(config)
    combat=unreal.load_asset('/Game/SamuraiCombat/DA_SamuraiCombatConfig')
    if not done(combat):back(combat);props(combat,{'precision_hold_seconds':.24});save(combat)
    stand=unreal.load_asset('/Game/SamuraiEnemy/Boris/Montages/AM_Boris_TapParryStandUp')
    if not done(stand):
        back(stand);clip=unreal.load_asset('/Game/ParagonBoris/Characters/Heroes/Boris/Animations/Recall')
        # Match the exact held pose (source 1.34), gently accelerate through
        # the rise, then ease into the upright pose instead of a constant fast reverse.
        assert unreal.SamuraiEnemyAssetLibrary.configure_montage(stand,[clip]*3,[1.15,.82,.56],[1.34,1.15,.82],[-.19/.14,-.33/.22,-.26/.20])
        tracks=list(stand.get_editor_property('slot_anim_tracks'));tracks[0].set_editor_property('slot_name','ComboDeflection')
        props(stand,{'slot_anim_tracks':tracks,'enable_auto_blend_out':True,'blend_out_trigger_time':0.})
        for key,seconds in [('blend_in',.10),('blend_out',.16)]:
            blend=stand.get_editor_property(key);blend.set_editor_property('blend_time',seconds);stand.set_editor_property(key,blend)
        save(stand)
    flurry=unreal.load_asset('/Game/SamuraiEnemy/Boris/DA_Boris_MarchingFlurry')
    if not done(flurry):back(flurry);props(flurry,{'combo_deflection_seconds':.20,'combo_deflection_distance':20.,'combo_deflection_lean_degrees':14.});save(flurry)
    report.update(status='complete',energy_config=config.get_path_name(),stand_seconds=float(stand.get_editor_property('sequence_length')),
                  precision_hold=float(combat.precision_hold_seconds),combo_deflection_seconds=float(flurry.combo_deflection_seconds))
except Exception:report.update(status='failed',error=traceback.format_exc());raise
finally:(saved/'energy-asset-authoring.json').write_text(json.dumps(report,indent=2),encoding='utf-8')
