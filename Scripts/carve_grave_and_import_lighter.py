"""
1. Creates SM_FarmTerrain_WithGrave (identical to SM_FarmTerrain with an exact 260x160 cm
   watertight rectangular cutout at (-700, -4020) behind the Red Barn) and assigns it to
   the terrain actor in /Game/Dev_Blueprint/Maps/Lvl_Farm so the 6ft grave pit is a TRUE
   205 cm (~6.7 ft) deep hole in the ground!
2. Imports Lighter_01_M73 (lighter_01_lod0.fbx + 4 PBR textures) into
   /Game/Dev_Blueprint/Tools/Lighter/ with wired M_Lighter PBR material.
"""
import math
import os
import unreal

ENV_DIR = "/Game/Dev_Blueprint/Maps/Farm_Environment"
FARM_LEVEL = "/Game/Dev_Blueprint/Maps/Lvl_Farm"
LIGHTER_SRC = r"C:\UnrealProjects\GameJam_Shift_2026\Scripts\LighterImport\Lighter_01_M73"
LIGHTER_DEST = "/Game/Dev_Blueprint/Tools/Lighter"

HALF_SIZE = 30000.0
GRID = 241
POND_X, POND_Y, POND_R, POND_DEPTH = -2600.0, 2600.0, 950.0, 170.0

# Exact grave opening behind the Red Barn (center X=-700, Y=-4020, size 260x150 cm)
GRAVE_X0, GRAVE_X1 = -830.0, -570.0
GRAVE_Y0, GRAVE_Y1 = -4095.0, -3945.0

asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
eal = unreal.EditorAssetLibrary
mel = unreal.MaterialEditingLibrary


def log(msg):
    unreal.log_warning(f"[GRAVE+LIGHTER] {msg}")


def smoothstep(t):
    t = max(0.0, min(1.0, t))
    return t * t * (3.0 - 2.0 * t)


def hill_mask(x, y):
    dx = max(0.0, abs(x) - 3200.0)
    dy = max(0.0, abs(y) - 3600.0)
    return smoothstep(math.hypot(dx, dy) / 9000.0)


def terrain_height(x, y):
    m = hill_mask(x, y)
    hills = 2600.0 * m * (0.62 + 0.24 * math.sin(x * 0.00023 + 0.8) + 0.14 * math.cos(y * 0.00031 + 0.3))
    roll = 240.0 * m * math.sin(x * 0.0009 + 1.1) * math.sin(y * 0.0011 + 0.4)
    h = max(0.0, hills + roll)
    r = math.hypot(x - POND_X, y - POND_Y)
    if r < POND_R:
        h -= POND_DEPTH * smoothstep(1.0 - r / POND_R)
    return h


def build_farm_terrain_with_grave():
    mat = unreal.load_asset(f"{ENV_DIR}/M_FarmTerrain")
    if not mat:
        raise RuntimeError("Missing M_FarmTerrain")

    path = f"{ENV_DIR}/SM_FarmTerrain_WithGrave"
    if eal.does_asset_exist(path):
        eal.delete_asset(path)

    mesh = eal.duplicate_asset("/Engine/BasicShapes/Plane", path)
    mesh.set_editor_property("static_materials", [unreal.StaticMaterial(material_interface=mat, material_slot_name="Terrain")])

    step = (2.0 * HALF_SIZE) / (GRID - 1)  # 250.0 cm
    xs = [-HALF_SIZE + i * step for i in range(GRID)]
    ys = [-HALF_SIZE + j * step for j in range(GRID)]

    # Find grid indices closest to GRAVE_X0 (-830 -> idx 117 at -750, idx 116 at -1000)
    # Snap 2 adjacent X lines to (GRAVE_X0, GRAVE_X1) and 2 adjacent Y lines to (GRAVE_Y0, GRAVE_Y1)
    gx_i = min(range(GRID - 1), key=lambda i: abs(xs[i] - GRAVE_X0))
    gy_j = min(range(GRID - 1), key=lambda j: abs(ys[j] - GRAVE_Y0))
    xs[gx_i] = GRAVE_X0
    xs[gx_i + 1] = GRAVE_X1
    ys[gy_j] = GRAVE_Y0
    ys[gy_j + 1] = GRAVE_Y1

    log(f"Carving watertight grave hole at grid cell ({gx_i}, {gy_j}): X=[{xs[gx_i]}..{xs[gx_i+1]}], Y=[{ys[gy_j]}..{ys[gy_j+1]}]")

    desc = mesh.create_static_mesh_description()
    pg = desc.create_polygon_group()
    desc.set_polygon_group_material_slot_name(pg, "Terrain")

    vis = []
    for j in range(GRID):
        row = []
        y = ys[j]
        for i in range(GRID):
            x = xs[i]
            vid = desc.create_vertex()
            desc.set_vertex_position(vid, unreal.Vector(x, y, terrain_height(x, y)))
            vi = desc.create_vertex_instance(vid)
            desc.set_vertex_instance_uv(vi, unreal.Vector2D(x / 400.0, y / 400.0), 0)
            row.append(vi)
        vis.append(row)

    for j in range(GRID - 1):
        for i in range(GRID - 1):
            if i == gx_i and j == gy_j:
                continue  # Leave open 260x150 cm grave cutout right behind the barn!
            a, b = vis[j][i], vis[j][i + 1]
            c, d = vis[j + 1][i], vis[j + 1][i + 1]
            desc.create_triangle(pg, [a, c, b])
            desc.create_triangle(pg, [b, c, d])

    sm_sub = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
    if sm_sub:
        settings = sm_sub.get_lod_build_settings(mesh, 0)
        settings.set_editor_property("recompute_normals", True)
        settings.set_editor_property("recompute_tangents", True)
        sm_sub.set_lod_build_settings(mesh, 0, settings)

    mesh.build_from_static_mesh_descriptions([desc], False, False)

    body = mesh.get_editor_property("body_setup")
    if body:
        body.set_editor_property("collision_trace_flag", unreal.CollisionTraceFlag.CTF_USE_COMPLEX_AS_SIMPLE)

    eal.save_loaded_asset(mesh)
    log(f"Saved {path}")

    # Assign SM_FarmTerrain_WithGrave to the terrain actor in Lvl_Farm
    level_sub = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    actor_sub = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    if level_sub.load_level(FARM_LEVEL):
        replaced = 0
        for actor in actor_sub.get_all_level_actors():
            if isinstance(actor, unreal.StaticMeshActor):
                comp = actor.static_mesh_component
                cur_mesh = comp.static_mesh
                if cur_mesh and ("SM_FarmTerrain" in cur_mesh.get_name()):
                    comp.set_static_mesh(mesh)
                    comp.set_material(0, mat)
                    replaced += 1
                    log(f"Assigned SM_FarmTerrain_WithGrave to {actor.get_actor_label()} in Lvl_Farm")
        level_sub.save_current_level()
        log(f"Saved Lvl_Farm (replaced {replaced} terrain actors)")


def import_lighter_assets():
    tex_files = [
        ("Lighter_01_Base_color.png", "T_Lighter_BaseColor", True),
        ("Lighter_01_Metallic.png",   "T_Lighter_Metallic",  False),
        ("Lighter_01_Roughness.png",  "T_Lighter_Roughness", False),
        ("Lighter_01_Mixed_AO.png",   "T_Lighter_AO",        False),
    ]

    tex_factory = unreal.TextureFactory()
    tex_tasks = []
    for fname, asset_name, is_srgb in tex_files:
        src = os.path.join(LIGHTER_SRC, "textures", fname)
        t = unreal.AssetImportTask()
        t.filename = src
        t.destination_path = LIGHTER_DEST
        t.destination_name = asset_name
        t.factory = tex_factory
        t.replace_existing = True
        t.automated = True
        t.save = False
        tex_tasks.append(t)

    asset_tools.import_asset_tasks(tex_tasks)

    loaded_tex = {}
    for fname, asset_name, is_srgb in tex_files:
        obj = unreal.load_object(None, f"{LIGHTER_DEST}/{asset_name}.{asset_name}")
        if obj:
            obj.set_editor_property("srgb", is_srgb)
            if not is_srgb:
                obj.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_MASKS)
            eal.save_loaded_asset(obj)
            loaded_tex[asset_name] = obj

    # Build PBR Material M_Lighter
    mat_path = f"{LIGHTER_DEST}/M_Lighter"
    if eal.does_asset_exist(mat_path):
        eal.delete_asset(mat_path)
    mat = asset_tools.create_asset("M_Lighter", LIGHTER_DEST, unreal.Material, unreal.MaterialFactoryNew())

    def add_tex(tex_obj, prop, y, sampler_type=None):
        if not tex_obj:
            return
        node = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSample, -420, y)
        node.set_editor_property("texture", tex_obj)
        if sampler_type is not None:
            node.set_editor_property("sampler_type", sampler_type)
        mel.connect_material_property(node, "RGB" if prop == unreal.MaterialProperty.MP_BASE_COLOR else "R", prop)

    add_tex(loaded_tex.get("T_Lighter_BaseColor"), unreal.MaterialProperty.MP_BASE_COLOR, -240, unreal.MaterialSamplerType.SAMPLERTYPE_COLOR)
    add_tex(loaded_tex.get("T_Lighter_Metallic"),  unreal.MaterialProperty.MP_METALLIC,   -40,  unreal.MaterialSamplerType.SAMPLERTYPE_MASKS)
    add_tex(loaded_tex.get("T_Lighter_Roughness"), unreal.MaterialProperty.MP_ROUGHNESS,  140,  unreal.MaterialSamplerType.SAMPLERTYPE_MASKS)
    add_tex(loaded_tex.get("T_Lighter_AO"),        unreal.MaterialProperty.MP_AMBIENT_OCCLUSION, 320, unreal.MaterialSamplerType.SAMPLERTYPE_MASKS)

    mel.recompile_material(mat)
    eal.save_loaded_asset(mat)

    # Import lighter_01_lod0.fbx as SM_Lighter
    fbx_path = os.path.join(LIGHTER_SRC, "source", "lighter_01_lod0.fbx")
    opts = unreal.FbxImportUI()
    opts.import_mesh = True
    opts.import_as_skeletal = False
    opts.import_materials = False
    opts.import_textures = False
    opts.static_mesh_import_data.set_editor_property("combine_meshes", True)
    opts.static_mesh_import_data.set_editor_property("auto_generate_collision", False)

    sm_task = unreal.AssetImportTask()
    sm_task.filename = fbx_path
    sm_task.destination_path = LIGHTER_DEST
    sm_task.destination_name = "SM_Lighter"
    sm_task.factory = unreal.FbxFactory()
    sm_task.replace_existing = True
    sm_task.automated = True
    sm_task.save = True
    sm_task.options = opts

    asset_tools.import_asset_tasks([sm_task])

    sm = unreal.load_object(None, f"{LIGHTER_DEST}/SM_Lighter.SM_Lighter")
    if sm:
        num_mats = len(sm.get_editor_property("static_materials"))
        for idx in range(max(1, num_mats)):
            sm.set_material(idx, mat)
        eal.save_loaded_asset(sm)
        bb = sm.get_bounding_box()
        size = bb.max - bb.min
        log(f"Imported SM_Lighter: min={bb.min} max={bb.max} size=({size.x:.2f}, {size.y:.2f}, {size.z:.2f})")
    else:
        log("ERROR: Failed to load SM_Lighter")


build_farm_terrain_with_grave()
import_lighter_assets()
log("DONE!")
