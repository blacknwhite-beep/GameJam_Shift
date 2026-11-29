"""
Creates /Game/Dev_Blueprint/Maps/Farm_Environment/M_GraveBeaconRed:
An Unlit Translucent material with DisableDepthTest=True so the grave highlight
shines glowing red THROUGH all walls, barn, trees, and objects while carrying a body!
"""
import unreal

ENV_DIR = "/Game/Dev_Blueprint/Maps/Farm_Environment"
MAT_PATH = f"{ENV_DIR}/M_GraveBeaconRed"

asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
eal = unreal.EditorAssetLibrary
mel = unreal.MaterialEditingLibrary

if eal.does_asset_exist(MAT_PATH):
    eal.delete_asset(MAT_PATH)

mat = asset_tools.create_asset("M_GraveBeaconRed", ENV_DIR, unreal.Material, unreal.MaterialFactoryNew())
mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
mat.set_editor_property("two_sided", True)
mat.set_editor_property("disable_depth_test", True)

# Pulsing crimson-red emissive glow
emissive_col = mel.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, -420, -100)
emissive_col.set_editor_property("constant", unreal.LinearColor(2.6, 0.10, 0.08, 1.0))
mel.connect_material_property(emissive_col, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)

opacity = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -420, 120)
opacity.set_editor_property("r", 0.55)
mel.connect_material_property(opacity, "", unreal.MaterialProperty.MP_OPACITY)

mel.recompile_material(mat)
eal.save_loaded_asset(mat)
unreal.log_warning(f"[BEACON] Created see-through-walls red highlight material: {MAT_PATH}")
