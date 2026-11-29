"""
Disables collision on all Flower and Grass foliage actors in BOTH Lvl_Farm and Lvl_Combat
so players and zombies can walk cleanly through flowers without getting blocked.
"""
import unreal

LEVELS = [
    "/Game/Dev_Blueprint/Maps/Lvl_Farm",
    "/Game/Dev_Blueprint/Maps/Lvl_Combat",
]

level_sub = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
actor_sub = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)

for level_path in LEVELS:
    if not level_sub.load_level(level_path):
        unreal.log_error(f"[FLOWER_COLL] Failed to load {level_path}")
        continue

    changed = 0
    for actor in actor_sub.get_all_level_actors():
        if not isinstance(actor, unreal.StaticMeshActor):
            continue
        label = actor.get_actor_label().lower()
        comp = actor.static_mesh_component
        mesh_name = comp.static_mesh.get_name().lower() if comp and comp.static_mesh else ""
        if "flower" in label or "flower" in mesh_name or "grass" in label or "grass" in mesh_name:
            comp.set_collision_enabled(unreal.CollisionEnabled.NO_COLLISION)
            comp.set_editor_property("can_character_step_up_on", unreal.CanBeCharacterBase.ECB_NO)
            changed += 1

    level_sub.save_current_level()
    unreal.log_warning(f"[FLOWER_COLL] {level_path}: set NoCollision on {changed} flower/grass actors and saved.")
