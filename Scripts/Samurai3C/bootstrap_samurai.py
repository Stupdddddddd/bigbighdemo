"""Create the Samurai movement playground after compiling the native module.

Run in UnrealEditor-Cmd with PythonScriptPlugin and EditorScriptingUtilities enabled.
Only /Game/Samurai3C and actors with our exact labels are authored. Existing maps
are never regenerated, so subsequent runs preserve user additions and edits.
"""
import hashlib
import json
import math
import os
import traceback

import unreal

PACKAGE_ROOT = "/Game/Samurai3C"
TEMPLATE_MAP = "/Game/ThirdPerson/Lvl_ThirdPerson"
PLAYGROUND_MAP = PACKAGE_ROOT + "/Maps/L_SamuraiMovement"
CHARACTER_BP = PACKAGE_ROOT + "/Blueprints/BP_SamuraiCharacter"
GAMEMODE_BP = PACKAGE_ROOT + "/Blueprints/BP_SamuraiGameMode"
OWNED_TAG = "Samurai3C_Bootstrap"
PROJECT_DIR = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
CONTENT_DIR = os.path.join(PROJECT_DIR, "Content")
OUTPUT_DIR = os.path.join(PROJECT_DIR, "Saved", "Codex3C")
os.makedirs(OUTPUT_DIR, exist_ok=True)

report = {"status": "running", "map": PLAYGROUND_MAP, "blueprints": [],
          "authored_actors": [], "warnings": [], "checks": {}}
USE_BOUNDS_FALLBACK = False
placement_geometry = []


def vec(value):
    return {"x": float(value.x), "y": float(value.y), "z": float(value.z)}


def template_hashes():
    """Prove the original World Partition map and its actor packages are untouched."""
    result = {}
    source_paths = [os.path.join(CONTENT_DIR, "ThirdPerson", "Lvl_ThirdPerson.umap")]
    for kind in ["__ExternalActors__", "__ExternalObjects__"]:
        root = os.path.join(CONTENT_DIR, kind, "ThirdPerson", "Lvl_ThirdPerson")
        for directory, _, files in os.walk(root):
            source_paths.extend(os.path.join(directory, name) for name in files)
    for path in source_paths:
        if os.path.isfile(path):
            with open(path, "rb") as stream:
                result[os.path.relpath(path, CONTENT_DIR)] = hashlib.sha256(stream.read()).hexdigest()
    return result


def require_class(path):
    cls = unreal.load_class(None, path)
    if cls is None:
        raise RuntimeError("Native class is missing; compile the project first: " + path)
    return cls


def ensure_blueprint(package_path, parent):
    library = unreal.EditorAssetLibrary
    if library.does_asset_exist(package_path):
        bp = library.load_asset(package_path)
        if not isinstance(bp, unreal.Blueprint):
            raise RuntimeError("Refusing to replace non-Blueprint asset: " + package_path)
        existing_class = bp.generated_class()
        if existing_class is None or not unreal.MathLibrary.class_is_child_of(existing_class, parent):
            raise RuntimeError("Existing Blueprint has a different parent: " + package_path)
    else:
        directory, name = package_path.rsplit("/", 1)
        library.make_directory(directory)
        factory = unreal.BlueprintFactory()
        factory.set_editor_property("parent_class", parent)
        bp = unreal.AssetToolsHelpers.get_asset_tools().create_asset(name, directory, unreal.Blueprint, factory)
        if bp is None:
            raise RuntimeError("Blueprint creation failed: " + package_path)
    unreal.BlueprintEditorLibrary.compile_blueprint(bp)
    generated = bp.generated_class()
    if generated is None:
        raise RuntimeError("Blueprint has no generated class: " + package_path)
    report["blueprints"].append({"path": package_path, "parent": parent.get_path_name(),
                                  "class": generated.get_path_name()})
    return bp, generated


def get_hit(raw):
    # Bool-return + OutHit bindings differ between UE Python versions.
    if raw is None or raw is False:
        return None
    if isinstance(raw, (tuple, list)):
        for item in raw:
            if isinstance(item, unreal.HitResult):
                return item
        return None
    return raw if isinstance(raw, unreal.HitResult) else None


def bounds_trace(start, end, ignored):
    """Conservative segment/AABB query for headless editor worlds without physics.

    Cube/plane top faces are accepted as floors. Curved and sloping meshes are
    only obstacles, never accepted as a placement surface from their bounds.
    """
    nearest = None
    for item in placement_geometry:
        if item["actor"] in ignored:
            continue
        near, far = 0.0, 1.0
        normal = unreal.Vector(0, 0, 0)
        valid = True
        for axis in ["x", "y", "z"]:
            a, b = getattr(start, axis), getattr(end, axis)
            lower = getattr(item["origin"], axis) - getattr(item["extent"], axis)
            upper = getattr(item["origin"], axis) + getattr(item["extent"], axis)
            delta = b - a
            if abs(delta) < 0.00001:
                if a < lower or a > upper:
                    valid = False
                    break
                continue
            t1, t2 = (lower - a) / delta, (upper - a) / delta
            sign = -1.0
            if t1 > t2:
                t1, t2 = t2, t1
                sign = 1.0
            if t1 > near:
                near = t1
                normal = unreal.Vector(sign if axis == "x" else 0,
                                       sign if axis == "y" else 0,
                                       sign if axis == "z" else 0)
            far = min(far, t2)
            if near > far:
                valid = False
                break
        if valid and far >= 0 and near <= 1 and (nearest is None or near < nearest["time"]):
            point = unreal.Vector(start.x + (end.x - start.x) * near,
                                  start.y + (end.y - start.y) * near,
                                  start.z + (end.z - start.z) * near)
            nearest = {"point": point, "normal": normal, "actor": item["actor"],
                       "time": near, "safe_floor": item["safe_floor"]}
    return nearest


def trace(start, end, ignored):
    if USE_BOUNDS_FALLBACK:
        return bounds_trace(start, end, ignored)
    raw = unreal.SystemLibrary.line_trace_single(
        world, start, end, unreal.TraceTypeQuery.ECC_VISIBILITY, False,
        ignored, unreal.DrawDebugTrace.NONE, True)
    hit = get_hit(raw)
    if len(report.setdefault("trace_debug", [])) < 3:
        report["trace_debug"].append({"start": vec(start), "end": vec(end), "raw": str(raw),
                                       "tuple": str(hit.to_tuple()) if hit is not None else None})
    if hit is None:
        return None
    # NativeBreakFunc is exposed as the struct's to_tuple(), not GameplayStatics.
    values = hit.to_tuple()
    if not values[0]:
        return None
    return {"point": values[5], "normal": values[7], "actor": values[9], "safe_floor": True}


def local_position(forward, right, z):
    return unreal.Vector(spawn_location.x + forward * forward_vector.x + right * right_vector.x,
                         spawn_location.y + forward * forward_vector.y + right * right_vector.y,
                         z)


def owned_actor(label, cls, position, rotation=unreal.Rotator()):
    matches = [a for a in actor_subsystem.get_all_level_actors() if a.get_actor_label() == label]
    if len(matches) > 1:
        raise RuntimeError("Duplicate actor labels make authoring ambiguous: " + label)
    if matches:
        actor = matches[0]
        if OWNED_TAG not in [str(tag) for tag in actor.tags]:
            raise RuntimeError("Refusing to edit user actor with reserved label: " + label)
        # Preserve user placement on reruns; only update our content properties below.
    else:
        actor = actor_subsystem.spawn_actor_from_class(cls, position, rotation)
        if actor is None:
            raise RuntimeError("Failed to spawn actor: " + label)
        actor.set_actor_label(label)
        actor.tags = list(actor.tags) + [unreal.Name(OWNED_TAG)]
        actor.set_folder_path("Samurai3C")
    actor.modify()
    return actor


def record_actor(actor, purpose):
    report["authored_actors"].append({"label": actor.get_actor_label(),
                                      "class": actor.get_class().get_path_name(),
                                      "position": vec(actor.get_actor_location()), "purpose": purpose})


def ground_position(forward, right, placed, min_separation=230.0):
    """Find a flat point near a preferred offset with clear upper-body access."""
    for extra_forward, extra_right in [(0, 0), (-180, 0), (180, 0), (0, -180), (0, 180),
                                       (-300, -180), (-300, 180), (300, -180), (300, 180)]:
        candidate = local_position(forward + extra_forward, right + extra_right, floor_z)
        if math.hypot(candidate.x - spawn_location.x, candidate.y - spawn_location.y) < 330:
            continue
        if any(math.hypot(candidate.x - p.x, candidate.y - p.y) < min_separation for p in placed):
            continue
        result = trace(unreal.Vector(candidate.x, candidate.y, floor_z + 450),
                       unreal.Vector(candidate.x, candidate.y, floor_z - 450), ignored_actors)
        if (not result or not result["safe_floor"] or result["normal"].z < 0.94
                or abs(result["point"].z - floor_z) > 250):
            continue
        point = result["point"]
        eye = unreal.Vector(spawn_location.x, spawn_location.y, floor_z + 140)
        target_eye = unreal.Vector(point.x, point.y, point.z + 140)
        if trace(eye, target_eye, ignored_actors) is not None:
            continue
        # Check the volume across the body area; floor contact is intentionally omitted.
        blocked = False
        for dx, dy in [(65, 0), (-65, 0), (0, 65), (0, -65)]:
            if trace(target_eye, unreal.Vector(point.x + dx, point.y + dy, point.z + 140), ignored_actors):
                blocked = True
                break
        if not blocked:
            return unreal.Vector(point.x, point.y, point.z + 2)
    return None


def make_obstacle(label, position, scale, mesh_path):
    actor = owned_actor(label, unreal.StaticMeshActor, position)
    component = actor.static_mesh_component
    component.set_static_mesh(unreal.load_asset(mesh_path))
    component.set_collision_profile_name("BlockAll")
    actor.set_actor_scale3d(scale)
    prototype_material = unreal.load_asset("/Game/LevelPrototyping/Materials/MI_PrototypeGrid_Gray")
    if prototype_material:
        component.set_material(0, prototype_material)
    record_actor(actor, "Camera collision / occlusion exercise")
    return actor


def make_sign(label, position, text, size):
    # Python Rotator positional ordering differs from the C++ Pitch/Yaw/Roll ctor.
    facing = unreal.Rotator(pitch=0.0, yaw=spawn_yaw + 180.0, roll=0.0)
    actor = owned_actor(label, unreal.TextRenderActor, position, facing)
    actor.set_actor_rotation(facing, False)
    component = actor.get_component_by_class(unreal.TextRenderComponent)
    component.set_text(text)
    component.set_world_size(size)
    component.set_horizontal_alignment(unreal.HorizTextAligment.EHTA_CENTER)
    component.set_text_render_color(unreal.Color(205, 235, 246, 255))
    component.set_collision_enabled(unreal.CollisionEnabled.NO_COLLISION)
    record_actor(actor, "Movement playground instructions")


source_before = template_hashes()
try:
    character_native = require_class("/Script/bigbighdemo.SamuraiCharacter")
    gamemode_native = require_class("/Script/bigbighdemo.SamuraiGameMode")
    focus_native = require_class("/Script/bigbighdemo.SamuraiFocusTarget")
    character_bp, character_class = ensure_blueprint(CHARACTER_BP, character_native)
    gamemode_bp, gamemode_class = ensure_blueprint(GAMEMODE_BP, gamemode_native)
    gamemode_bp.modify()
    gamemode_defaults = unreal.get_default_object(gamemode_class)
    gamemode_defaults.modify()
    gamemode_defaults.set_editor_property("default_pawn_class", character_class)
    for bp in [character_bp, gamemode_bp]:
        if not unreal.EditorAssetLibrary.save_loaded_asset(bp, False):
            raise RuntimeError("Failed to save Blueprint " + bp.get_path_name())

    level_subsystem = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    actor_subsystem = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    map_exists = unreal.EditorAssetLibrary.does_asset_exist(PLAYGROUND_MAP)
    unreal.EditorAssetLibrary.make_directory(PACKAGE_ROOT + "/Maps")
    if map_exists:
        success = level_subsystem.load_level(PLAYGROUND_MAP)
    else:
        success = level_subsystem.new_level_from_template(PLAYGROUND_MAP, TEMPLATE_MAP)
    if not success:
        raise RuntimeError("Could not open/create movement map via LevelEditorSubsystem")
    report["created_map"] = not map_exists
    world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
    world_settings = world.get_world_settings()
    world_settings.modify()
    world_settings.set_editor_property("default_game_mode", gamemode_class)

    level_actors = list(actor_subsystem.get_all_level_actors())
    report["loaded_actor_snapshot"] = [{"label": a.get_actor_label(), "class": a.get_class().get_name(),
                                       "location": vec(a.get_actor_location()),
                                       "bounds": str(a.get_actor_bounds(False))} for a in level_actors]
    for actor in level_actors:
        if isinstance(actor, unreal.StaticMeshActor):
            component = actor.static_mesh_component
            if component.get_collision_enabled() == unreal.CollisionEnabled.NO_COLLISION:
                continue
            origin, extent = actor.get_actor_bounds(False)
            mesh = component.get_editor_property("static_mesh")
            mesh_name = mesh.get_name() if mesh else ""
            rotation = actor.get_actor_rotation()
            yaw_from_axis = rotation.yaw - round(rotation.yaw / 90.0) * 90.0
            axis_aligned = abs(rotation.pitch) < 0.01 and abs(rotation.roll) < 0.01 and abs(yaw_from_axis) < 0.01
            placement_geometry.append({"actor": actor, "origin": origin, "extent": extent,
                                       "safe_floor": axis_aligned and (mesh_name in ["Cube", "SM_Cube", "Plane", "SM_Plane"] or actor.get_actor_label() == "Floor")})
    starts = sorted([a for a in level_actors if isinstance(a, unreal.PlayerStart)], key=lambda a: a.get_actor_label())
    if not starts:
        raise RuntimeError("Template map has no loaded PlayerStart; refusing guessed placement")
    player_start = starts[0]
    spawn_location = player_start.get_actor_location()
    spawn_yaw = player_start.get_actor_rotation().yaw
    radians = math.radians(spawn_yaw)
    forward_vector = unreal.Vector(math.cos(radians), math.sin(radians), 0)
    right_vector = unreal.Vector(-math.sin(radians), math.cos(radians), 0)
    ignored_actors = [a for a in level_actors if isinstance(a, unreal.PlayerStart) or
                      OWNED_TAG in [str(tag) for tag in a.tags]]
    floor_hit = trace(unreal.Vector(spawn_location.x, spawn_location.y, spawn_location.z + 50),
                      unreal.Vector(spawn_location.x, spawn_location.y, spawn_location.z - 1200), ignored_actors)
    if floor_hit is None:
        USE_BOUNDS_FALLBACK = True
        report["placement_mode"] = "Conservative loaded-static-mesh AABB placement; commandlet has no physics scene"
        floor_hit = trace(unreal.Vector(spawn_location.x, spawn_location.y, spawn_location.z + 50),
                          unreal.Vector(spawn_location.x, spawn_location.y, spawn_location.z - 1200), ignored_actors)
    else:
        report["placement_mode"] = "Physics visibility traces"
    if floor_hit is None:
        raise RuntimeError("No collision ground under PlayerStart; check World Partition actor loading")
    # The template starts on the central platform. Move only its unmodified spawn
    # into a verified clear floor lane in our copied map, so all three targets are
    # initially readable. Tagged or user-moved starts are left alone on reruns.
    if (OWNED_TAG not in [str(tag) for tag in player_start.tags]
            and abs(spawn_location.x) < 1 and abs(spawn_location.y) < 1):
        for sx, sy in [(-1100, -800), (-1000, -950), (-1100, 800)]:
            candidate_hit = trace(unreal.Vector(sx, sy, 600), unreal.Vector(sx, sy, -400), ignored_actors)
            if not candidate_hit or not candidate_hit["safe_floor"] or candidate_hit["normal"].z < 0.99:
                continue
            base = candidate_hit["point"]
            # Require a full 220 cm clear horizontal footprint above the floor.
            clearance_ok = True
            for item in placement_geometry:
                o, e = item["origin"], item["extent"]
                if o.z + e.z > base.z + 10 and o.z - e.z < base.z + 200:
                    if abs(sx - o.x) < e.x + 110 and abs(sy - o.y) < e.y + 110:
                        clearance_ok = False
                        break
            if clearance_ok:
                old_spawn = vec(spawn_location)
                spawn_location = unreal.Vector(sx, sy, base.z + 96)
                player_start.modify()
                player_start.set_actor_location(spawn_location, False, True)
                player_start.tags = list(player_start.tags) + [unreal.Name(OWNED_TAG)]
                report["player_start_relocated"] = {"from": old_spawn, "to": vec(spawn_location)}
                floor_hit = candidate_hit
                break
    floor_z = floor_hit["point"].z
    report["player_start"] = {"position": vec(spawn_location), "yaw": spawn_yaw, "floor_z": floor_z}

    placed_targets = []
    for index, (forward, right) in enumerate([(650, 0), (800, -400), (800, 400)], 1):
        label = "Samurai3C_Focus_%02d" % index
        existing = next((a for a in level_actors if a.get_actor_label() == label), None)
        position = existing.get_actor_location() if existing else ground_position(forward, right, placed_targets)
        if position is None:
            raise RuntimeError("Could not find a safe, visible position for " + label)
        target = owned_actor(label, focus_native, position)
        target.set_editor_property("focus_offset", unreal.Vector(0, 0, 130))
        target.set_editor_property("framing_radius", 90.0)
        target.set_editor_property("can_focus", True)
        placed_targets.append(target.get_actor_location())
        ignored_actors.append(target)
        record_actor(target, "Non-combat focus / screen-direction switching")

    # Use separate side lanes; never obstruct the initial camera, spawn, or focus targets.
    for index, (forward, right) in enumerate([(250, -760), (250, 760)], 1):
        base = ground_position(forward, right, placed_targets, min_separation=300)
        if base:
            obstacle = make_obstacle("Samurai3C_CameraPillar_%02d" % index,
                                     unreal.Vector(base.x, base.y, base.z + 150),
                                     unreal.Vector(0.6, 0.6, 3.0), "/Engine/BasicShapes/Cylinder")
            ignored_actors.append(obstacle)
        else:
            report["warnings"].append("Skipped optional camera pillar %d: no safe flat point" % index)
    back_wall = ground_position(-650, 450, placed_targets, min_separation=350)
    if back_wall:
        wall = make_obstacle("Samurai3C_CameraBackWall",
                             unreal.Vector(back_wall.x, back_wall.y, back_wall.z + 150),
                             unreal.Vector(0.3, 5.0, 3.0), "/Engine/BasicShapes/Cube")
        wall.set_actor_rotation(unreal.Rotator(0, spawn_yaw, 0), False)
        ignored_actors.append(wall)
    else:
        report["warnings"].append("Skipped optional back wall; template already provides collision walls")

    make_sign("Samurai3C_Title", local_position(300, -380, floor_z + 220), "SAMURAI / MOVEMENT STUDY", 22)
    make_sign("Samurai3C_Controls", local_position(300, -380, floor_z + 175),
              "WASD Move   Mouse Look   Shift Sprint\nCtrl Walk   Space Jump   MMB Focus\nQ/E Switch   R Recenter   F1 Debug", 12)

    if not level_subsystem.save_current_level():
        raise RuntimeError("Could not save movement map and external actors")
    current_actors = list(actor_subsystem.get_all_level_actors())
    focus_count = sum(1 for a in current_actors if a.get_actor_label().startswith("Samurai3C_Focus_"))
    report["checks"] = {
        "source_template_unchanged": source_before == template_hashes(),
        "default_game_mode": world_settings.get_editor_property("default_game_mode").get_path_name(),
        "default_pawn": unreal.get_default_object(gamemode_class).get_editor_property("default_pawn_class").get_path_name(),
        "focus_target_count": focus_count,
        "loaded_actor_count": len(current_actors),
        "template_source_file_count": len(source_before),
    }
    if not report["checks"]["source_template_unchanged"] or focus_count != 3:
        raise RuntimeError("Playground verification failed")
    report["status"] = "complete"
    with open(os.path.join(OUTPUT_DIR, "asset-manifest.json"), "w", encoding="utf-8") as stream:
        json.dump({"map": PLAYGROUND_MAP, "character": CHARACTER_BP, "game_mode": GAMEMODE_BP,
                   "vendor_root": "/Game/GhostSamurai_Bundle", "source_template": TEMPLATE_MAP}, stream, indent=2)
    unreal.log("SAMURAI_BOOTSTRAP_OK " + PLAYGROUND_MAP)
except Exception:
    report["status"] = "failed"
    report["error"] = traceback.format_exc()
    raise
finally:
    with open(os.path.join(OUTPUT_DIR, "bootstrap-verify.json"), "w", encoding="utf-8") as stream:
        json.dump(report, stream, indent=2, ensure_ascii=False)
