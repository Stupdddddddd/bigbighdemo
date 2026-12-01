"""Rebuild navigation only in this task's dedicated Boris arena after SupportedAgents setup."""
import unreal
import os
import json
import traceback

out = os.path.join(unreal.Paths.project_saved_dir(), 'CodexEnemy', 'enemy-navigation-build.json')
report = {'status': 'started'}
try:
    if '-samuraicreateenemyarena' not in unreal.SystemLibrary.get_command_line().lower().split():
        raise RuntimeError('Explicit authoring flag required')
    if not unreal.EditorLevelLibrary.load_level('/Game/SamuraiEnemy/Maps/L_BorisCombatArena'):
        raise RuntimeError('Boris arena missing')
    world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
    actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    bounds = [a for a in actors.get_all_level_actors() if isinstance(a, unreal.NavMeshBoundsVolume)]
    if len(bounds) != 1:
        raise RuntimeError('Expected one authored navigation bound')
    if not unreal.SamuraiEnemyAssetLibrary.build_arena_navigation(world, bounds[0]):
        raise RuntimeError('Navigation build or navigability check failed')
    navs = [a for a in actors.get_all_level_actors() if isinstance(a, unreal.RecastNavMesh)]
    for nav in navs:
        nav.set_editor_property('runtime_generation', unreal.RuntimeGenerationType.DYNAMIC)
    if not unreal.EditorLevelLibrary.save_current_level():
        raise RuntimeError('Could not save rebuilt navigation')
    report.update(status='complete', data=[{'name': a.get_name(), 'radius': a.get_editor_property('agent_radius'),
                                          'height': a.get_editor_property('agent_height')} for a in navs])
except Exception:
    report.update(status='failed', error=traceback.format_exc())
    raise
finally:
    with open(out, 'w', encoding='utf-8') as stream:
        json.dump(report, stream, indent=2)
