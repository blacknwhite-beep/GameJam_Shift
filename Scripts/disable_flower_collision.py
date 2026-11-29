"""
Disables collision completely on all Flower, Grass, Plant, Weed, and Shrub foliage/actors
in BOTH Lvl_Farm and Lvl_Combat (StaticMeshActors, Blueprint actors, InstancedFoliageActors,
and the underlying StaticMesh assets themselves) so players and zombies never get stuck on them.
"""
import unreal

LEVELS = [
    "/Game/Dev_Blueprint/Maps/Lvl_Farm",
    "/Game/Dev_Blueprint/Maps/Lvl_Combat",
]

KEYWORDS = (
    "flower",
    "grass",
    "daisy",
    "tulip",
    "poppy",
    "clover",
    "wildflower",
    "sunflower",
    "lavender",
    "fern",
    "weed",
    "petal",
    "blossom",
    "dandelion",
    "bush",
    "shrub",
    "foliage",
    "plant",
    "herb",
    "reed",
    "cattail",
    "lily",
)

# Never strip collision from solid gameplay / building / terrain / tree meshes
EXCLUDE_KEYWORDS = (
    "barn",
    "house",
    "fence",
    "wall",
    "floor",
    "terrain",
    "ground",
    "road",
    "rock",
    "stone",
    "tree",
    "trunk",
    "log",
    "stump",
    "crate",
    "barrel",
    "plot",
    "crop",
    "bed",
    "shop",
    "grave",
    "pond",
    "water",
    "silo",
    "tractor",
    "truck",
    "car",
    "windmill",
    "well",
    "bridge",
    "gate",
    "post",
    "sign",
)


def is_flower_like(name_str: str) -> bool:
    low = name_str.lower()
    if any(ex in low for ex in EXCLUDE_KEYWORDS):
        return False
    return any(kw in low for kw in KEYWORDS)


def disable_comp_collision(comp):
    try:
        comp.modify()
    except Exception:
        pass
    try:
        comp.set_collision_profile_name("NoCollision")
    except Exception:
        pass
    try:
        comp.set_collision_enabled(unreal.CollisionEnabled.NO_COLLISION)
    except Exception:
        pass
    try:
        comp.set_collision_response_to_all_channels(unreal.CollisionResponseType.ECR_IGNORE)
    except Exception:
        pass
    try:
        comp.set_editor_property("can_character_step_up_on", unreal.CanBeCharacterBase.ECB_NO)
    except Exception:
        pass
    try:
        comp.set_generate_overlap_events(False)
    except Exception:
        pass


level_sub = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
actor_sub = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
sm_sub = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)

stripped_meshes = set()

for level_path in LEVELS:
    if not level_sub.load_level(level_path):
        unreal.log_error(f"[FLOWER_COLL] Failed to load {level_path}")
        continue

    changed_comps = 0
    unique_mesh_names = set()

    for actor in actor_sub.get_all_level_actors():
        actor_label = actor.get_actor_label()
        actor_class = actor.get_class().get_name()

        comps = actor.get_components_by_class(unreal.StaticMeshComponent)
        for comp in comps:
            mesh = comp.static_mesh
            mesh_name = mesh.get_name() if mesh else ""
            mesh_path = mesh.get_path_name() if mesh else ""
            if mesh_name:
                unique_mesh_names.add(f"{actor_class}::{mesh_name}")

            if is_flower_like(actor_label) or is_flower_like(mesh_name) or is_flower_like(mesh_path):
                disable_comp_collision(comp)
                changed_comps += 1

                if mesh and mesh_path not in stripped_meshes:
                    try:
                        sm_sub.remove_collisions(mesh)
                        unreal.EditorAssetLibrary.save_loaded_asset(mesh)
                        stripped_meshes.add(mesh_path)
                        unreal.log_warning(f"[FLOWER_COLL] Stripped StaticMesh collision asset: {mesh_path}")
                    except Exception as exc:
                        unreal.log_warning(f"[FLOWER_COLL] Could not strip mesh asset {mesh_path}: {exc}")

    level_sub.save_current_level()
    unreal.log_warning(f"[FLOWER_COLL] {level_path}: disabled collision on {changed_comps} components and saved.")
    unreal.log_warning(f"[FLOWER_COLL] {level_path} unique meshes: {sorted(unique_mesh_names)}")
