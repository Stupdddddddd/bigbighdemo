"""Create the separate, editable Boris combat arena once; preserve existing maps on reruns.
Run with -SamuraiCreateEnemyArena after author_boris_enemy.py.
"""
import json
import os
import traceback
import unreal

MAP = '/Game/SamuraiEnemy/Maps/L_BorisCombatArena'
OUT = os.path.join(unreal.Paths.project_saved_dir(), 'CodexEnemy', 'enemy-arena.json')
report = {'status': 'started', 'map': MAP}

def require(value, message):
    if not value:
        raise RuntimeError(message)
    return value

try:
    require('-samuraicreateenemyarena' in unreal.SystemLibrary.get_command_line().lower().split(), 'Explicit -SamuraiCreateEnemyArena required')
    repairing = '-samurairepairenemyarena' in unreal.SystemLibrary.get_command_line().lower().split()
    if repairing:
        previous = json.load(open(OUT, encoding='utf-8')) if os.path.exists(OUT) else {}
        require(previous.get('status') == 'failed' and previous.get('map') == MAP,
                'Repair only accepts an unfinished arena created by this script')
    if unreal.EditorAssetLibrary.does_asset_exist(MAP) and not repairing:
        report['status'] = 'preserved_existing'
    else:
        unreal.EditorAssetLibrary.make_directory('/Game/SamuraiEnemy/Maps')
        if repairing:
            require(unreal.EditorLevelLibrary.load_level(MAP), 'Could not load unfinished arena')
        else:
            require(unreal.EditorLevelLibrary.new_level(MAP), 'Could not create arena')
        actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
        if repairing:
            require(not any(isinstance(a, (unreal.StaticMeshActor, unreal.PlayerStart, unreal.NavMeshBoundsVolume))
                            for a in actors.get_all_level_actors()),
                    'Unfinished arena unexpectedly contains saved gameplay geometry; preserve it for inspection')
        world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
        cube = require(unreal.load_asset('/Engine/BasicShapes/Cube'), 'Missing engine cube')
        floor_mat = unreal.load_asset('/Game/LevelPrototyping/Materials/MI_PrototypeGrid_Gray')

        def block(label, location, scale):
            actor = actors.spawn_actor_from_class(unreal.StaticMeshActor, unreal.Vector(*location))
            require(actor, 'Could not spawn ' + label)
            actor.set_actor_label(label)
            component = actor.static_mesh_component
            component.set_static_mesh(cube)
            component.set_mobility(unreal.ComponentMobility.STATIC)
            component.set_collision_profile_name('BlockAll')
            if floor_mat:
                component.set_material(0, floor_mat)
            actor.set_actor_scale3d(unreal.Vector(*scale))
            return actor

        block('BorisArena_Floor', (0,0,-30), (46,46,.6))
        for name, pos, size in [
            ('North', (0,2300,110), (46,.4,2.8)), ('South', (0,-2300,110), (46,.4,2.8)),
            ('East', (2300,0,110), (.4,46,2.8)), ('West', (-2300,0,110), (.4,46,2.8))]:
            block('BorisArena_Boundary_'+name, pos, size)
        # Two genuine pathing / line-of-sight obstacles leave a wide central duel area.
        block('BorisArena_Cover_West', (-650,700,125), (2.4,4,2.5))
        block('BorisArena_Cover_East', (650,-700,125), (2.4,4,2.5))
        player = actors.spawn_actor_from_class(unreal.PlayerStart, unreal.Vector(-650,0,96), unreal.Rotator(0,0,0))
        player.set_actor_label('BorisArena_PlayerStart')
        enemy_class = require(unreal.load_class(None, '/Game/SamuraiEnemy/Boris/BP_BorisEnemy.BP_BorisEnemy_C'), 'Author BP_BorisEnemy first')
        enemy = actors.spawn_actor_from_class(enemy_class, unreal.Vector(350,0,110), unreal.Rotator(0,180,0))
        enemy.set_actor_label('Boris_01_Edit_Config_For_Tuning')
        enemy.set_editor_property('config', require(unreal.load_asset('/Game/SamuraiEnemy/Boris/DA_BorisEnemy'), 'Enemy config missing'))

        light = actors.spawn_actor_from_class(unreal.DirectionalLight, unreal.Vector(0,0,800), unreal.Rotator(-48,-35,0))
        light.set_actor_label('BorisArena_Sun')
        light.light_component.set_editor_property('intensity', 5.0)
        light.light_component.set_editor_property('light_color', unreal.Color(255,240,218,255))
        light.light_component.set_mobility(unreal.ComponentMobility.MOVABLE)
        sky = actors.spawn_actor_from_class(unreal.SkyLight, unreal.Vector(0,0,700))
        sky.light_component.set_mobility(unreal.ComponentMobility.MOVABLE)
        sky.light_component.set_editor_property('real_time_capture', True)
        sky.light_component.set_editor_property('intensity', 1.0)
        actors.spawn_actor_from_class(unreal.SkyAtmosphere, unreal.Vector())
        fog = actors.spawn_actor_from_class(unreal.ExponentialHeightFog, unreal.Vector(0,0,-200))
        fog.component.set_editor_property('fog_density', .006)

        volume = actors.spawn_actor_from_class(unreal.NavMeshBoundsVolume, unreal.Vector(0,0,180))
        require(volume, 'Could not create navigation bounds')
        volume.set_actor_label('BorisArena_NavigationBounds')
        # Actor factory supplies the canonical 200cm cube brush.
        volume.set_actor_scale3d(unreal.Vector(22,22,4))
        origin, extent = volume.get_actor_bounds(False)
        require(extent.x > 2000 and extent.y > 2000, 'Navigation bounds brush is empty')
        require(unreal.SamuraiEnemyAssetLibrary.build_arena_navigation(world, volume), 'Could not initialize Recast navigation data')
        for nav in actors.get_all_level_actors():
            if isinstance(nav, unreal.RecastNavMesh):
                nav.set_editor_property('runtime_generation', unreal.RuntimeGenerationType.DYNAMIC)
        world.get_world_settings().set_editor_property('default_game_mode', unreal.load_class(None, '/Script/bigbighdemo.SamuraiGameMode'))
        unreal.SystemLibrary.execute_console_command(world, 'RebuildNavigation')
        require(unreal.EditorLevelLibrary.save_current_level(), 'Could not save arena')
        report.update(status='complete', enemy_location=[350,0,110], player_location=[-650,0,96],
                      nav_extent=[extent.x,extent.y,extent.z], navigation='Dynamic Recast, real capsule path following')
except Exception:
    report.update(status='failed', error=traceback.format_exc())
    raise
finally:
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    with open(OUT, 'w', encoding='utf-8') as stream:
        json.dump(report, stream, ensure_ascii=False, indent=2)
