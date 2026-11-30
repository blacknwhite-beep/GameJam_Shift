"""
Fixes world collisions and map boundaries in BOTH Lvl_Farm and Lvl_Combat:
1. Adds 4 invisible solid perimeter walls around the actual terrain footprint.
2. Ensures all Hay Bales and Silo actors are solid (BlockAll + QueryAndPhysics).
3. Ensures all Tree actors use BlockAll + QueryAndPhysics.

Run with the project-standard editor Python invocation:
  UnrealEditor-Cmd.exe <uproject> -ExecutePythonScript="<this file>" -nopause -unattended -nosplash -nosound
"""

import unreal

FARM_LEVEL = "/Game/Dev_Blueprint/Maps/Lvl_Farm"
COMBAT_LEVEL = "/Game/Dev_Blueprint/Maps/Lvl_Combat"
LEVELS = [FARM_LEVEL, COMBAT_LEVEL]

# Explicit actor labels used by the map-generation scripts. Keeping these here
# prevents a renamed Combat ground mesh from silently disabling boundary walls.
TERRAIN_ACTOR_LABELS = {
    FARM_LEVEL: ("Farm_Terrain_RollingHills", "Farm_Terrain_FlatFallback"),
    COMBAT_LEVEL: ("Combat_Ground_Asphalt", "Farm_Terrain_RollingHills"),
}

level_sub = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
actor_sub = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
cube_mesh = unreal.load_asset("/Engine/BasicShapes/Cube")


def make_solid_comp(comp):
    """Apply and verify solid collision. Returns True only when both setters succeed."""
    if not comp:
        return False
    try:
        comp.modify()
        comp.set_collision_profile_name("BlockAll")
        comp.set_collision_enabled(unreal.CollisionEnabled.QUERY_AND_PHYSICS)
        return True
    except Exception as exc:
        unreal.log_error(f"[WORLD_COLL] Failed to make {comp.get_name()} solid: {exc}")
        return False


failures = []

for level_path in LEVELS:
    level_failures = []
    try:
        if not level_sub.load_level(level_path):
            raise RuntimeError("load_level returned False")
    except Exception as exc:
        message = f"{level_path}: failed to load: {exc}"
        unreal.log_error(f"[WORLD_COLL] {message}")
        failures.append(message)
        continue

    # Remove any previously generated perimeter walls so this script is idempotent.
    for actor in list(actor_sub.get_all_level_actors()):
        if actor and actor.get_actor_label().startswith("WorldBoundary_"):
            actor_sub.destroy_actor(actor)

    terrain_origin = None
    terrain_extent = None
    hay_silo_fixed = 0
    trees_fixed = 0

    expected_terrain_labels = TERRAIN_ACTOR_LABELS[level_path]
    for actor in actor_sub.get_all_level_actors():
        if not actor:
            continue
        label = actor.get_actor_label()
        low_label = label.lower()

        comps = actor.get_components_by_class(unreal.StaticMeshComponent)
        for comp in comps:
            mesh = comp.static_mesh
            if not mesh:
                continue
            low_mesh = mesh.get_name().lower()

            if label in expected_terrain_labels:
                origin, extent = actor.get_actor_bounds(False)
                terrain_origin = origin
                terrain_extent = extent

            if any(k in low_label or k in low_mesh for k in ("hay", "bale", "silo")):
                if make_solid_comp(comp):
                    hay_silo_fixed += 1
                else:
                    level_failures.append(f"could not make hay/silo component solid: {label}/{comp.get_name()}")

            if "tree" in low_mesh or "tree" in low_label:
                if make_solid_comp(comp):
                    trees_fixed += 1
                else:
                    level_failures.append(f"could not make tree component solid: {label}/{comp.get_name()}")

    if terrain_origin is None or terrain_extent is None:
        level_failures.append("terrain bounds not found for perimeter walls")
    elif not cube_mesh:
        level_failures.append("Engine cube mesh missing; cannot spawn perimeter walls")
    else:
        inset = 140.0
        half_x = max(1200.0, float(terrain_extent.x) - inset)
        half_y = max(1200.0, float(terrain_extent.y) - inset)
        wall_thickness = 200.0
        wall_height = 2400.0
        wall_z = float(terrain_origin.z) + 800.0
        ox = float(terrain_origin.x)
        oy = float(terrain_origin.y)

        wall_defs = [
            ("WorldBoundary_North", unreal.Vector(ox, oy + half_y, wall_z), unreal.Vector((half_x * 2.0 + 400.0) / 100.0, wall_thickness / 100.0, wall_height / 100.0)),
            ("WorldBoundary_South", unreal.Vector(ox, oy - half_y, wall_z), unreal.Vector((half_x * 2.0 + 400.0) / 100.0, wall_thickness / 100.0, wall_height / 100.0)),
            ("WorldBoundary_East", unreal.Vector(ox + half_x, oy, wall_z), unreal.Vector(wall_thickness / 100.0, (half_y * 2.0 + 400.0) / 100.0, wall_height / 100.0)),
            ("WorldBoundary_West", unreal.Vector(ox - half_x, oy, wall_z), unreal.Vector(wall_thickness / 100.0, (half_y * 2.0 + 400.0) / 100.0, wall_height / 100.0)),
        ]

        for name, loc, scale in wall_defs:
            wall = actor_sub.spawn_actor_from_object(cube_mesh, loc, unreal.Rotator(0, 0, 0))
            if not wall:
                level_failures.append(f"failed to spawn {name}")
                continue
            wall.set_actor_label(name)
            wall.set_actor_hidden_in_game(True)
            smc = wall.static_mesh_component
            smc.set_static_mesh(cube_mesh)
            wall.set_actor_scale3d(scale)
            smc.set_cast_shadow(False)
            smc.set_visibility(False, True)
            if not make_solid_comp(smc):
                level_failures.append(f"failed to make {name} solid")

        unreal.log_warning(
            f"[WORLD_COLL] {level_path}: spawned 4 perimeter walls "
            f"(origin=({ox:.0f},{oy:.0f}), halfX={half_x:.0f}, halfY={half_y:.0f})."
        )

    try:
        saved = level_sub.save_current_level()
        if not saved:
            level_failures.append("save_current_level returned False")
    except Exception as exc:
        level_failures.append(f"save_current_level raised: {exc}")

    if level_failures:
        for failure in level_failures:
            unreal.log_error(f"[WORLD_COLL] {level_path}: {failure}")
            failures.append(f"{level_path}: {failure}")
    else:
        unreal.log_warning(
            f"[WORLD_COLL] {level_path}: fixed {hay_silo_fixed} hay/silo comps, "
            f"{trees_fixed} tree comps, saved."
        )

if failures:
    raise RuntimeError("World collision/bounds fix failed: " + " | ".join(failures))

unreal.log_warning("[WORLD_COLL] COMPLETE: both levels fixed and saved successfully.")
