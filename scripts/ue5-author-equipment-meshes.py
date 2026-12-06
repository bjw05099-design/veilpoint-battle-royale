"""Import the original laminate artwork for the native first-person view."""

import hashlib
import json
from pathlib import Path

import unreal


DIRECTORY = "/Game/Equipment/FirstPerson"
MESH = "SM_VPAKMLaminate"
TEXTURE = "T_VPAKMLaminateBaseColor"
MATERIAL = "M_VPAKMLaminate"


def import_task(source, factory, options=None):
    task = unreal.AssetImportTask()
    task.set_editor_property("filename", str(source))
    task.set_editor_property("destination_path", DIRECTORY)
    task.set_editor_property("destination_name", source.stem)
    task.set_editor_property("automated", True)
    task.set_editor_property("replace_existing", True)
    task.set_editor_property("replace_existing_settings", True)
    task.set_editor_property("save", False)
    task.set_editor_property("factory", factory)
    if options is not None:
        task.set_editor_property("options", options)
    return task


def mesh_import_options():
    options = unreal.FbxImportUI()
    options.set_editor_property("import_mesh", True)
    options.set_editor_property("import_as_skeletal", False)
    options.set_editor_property("import_materials", False)
    options.set_editor_property("import_textures", False)
    options.set_editor_property("automated_import_should_detect_type", False)
    options.set_editor_property("mesh_type_to_import", unreal.FBXImportType.FBXIT_STATIC_MESH)
    settings = options.get_editor_property("static_mesh_import_data")
    settings.set_editor_property("auto_generate_collision", False)
    settings.set_editor_property("generate_lightmap_u_vs", False)
    settings.set_editor_property("build_nanite", False)
    settings.set_editor_property("transform_vertex_to_absolute", True)
    settings.set_editor_property("convert_scene", False)
    settings.set_editor_property("convert_scene_unit", True)
    settings.set_editor_property("import_uniform_scale", 1.)
    settings.set_editor_property("import_translation", unreal.Vector(0., 0., 0.))
    settings.set_editor_property("import_rotation", unreal.Rotator(0., 0., 0.))
    settings.set_editor_property("normal_import_method", unreal.FBXNormalImportMethod.FBXNIM_IMPORT_NORMALS)
    return options


def verify_mesh(mesh, manifest):
    bounds = mesh.get_bounding_box()
    actual = [[edge.x, edge.y, edge.z] for edge in (bounds.min, bounds.max)]
    if any(abs(value - expected) > .05 for edge, target in zip(actual, manifest["boundsCm"], strict=True)
           for value, expected in zip(edge, target, strict=True)):
        raise RuntimeError(f"Laminate lost its first-person origin, axes or units: {actual}")
    editor = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
    if (mesh.get_num_triangles(0) != manifest["triangles"]
            or editor.get_num_uv_channels(mesh, 0) < 1
            or editor.get_number_materials(mesh) != 1
            or editor.get_simple_collision_count(mesh) != 0):
        raise RuntimeError("Laminate requires its original triangles, UVs, one finish and zero collision hulls")


def author_akm_laminate():
    source = Path(__file__).resolve().parents[1] / "Unreal" / "Veilpoint" / "ContentSource" / "EquipmentLaminate"
    manifest = json.loads((source / "unreal-source.json").read_text(encoding="utf-8"))
    fbx, png = source / f"{MESH}.fbx", source / f"{TEXTURE}.png"
    if manifest.get("schema") != "veilpoint-equipment-unreal-source-v1":
        raise RuntimeError("Unknown equipment source receipt")
    for path in (fbx, png):
        data = path.read_bytes()
        if manifest["files"][path.name] != {"bytes": len(data), "sha256": hashlib.sha256(data).hexdigest()}:
            raise RuntimeError(f"Equipment source differs from its Blender export receipt: {path.name}")

    assets = unreal.EditorAssetLibrary
    tools = unreal.AssetToolsHelpers.get_asset_tools()
    for name, asset_type in ((MESH, unreal.StaticMesh), (TEXTURE, unreal.Texture2D), (MATERIAL, unreal.Material)):
        target = f"{DIRECTORY}/{name}"
        if assets.does_asset_exist(target) and not isinstance(assets.load_asset(target), asset_type):
            raise RuntimeError(f"Equipment asset path is occupied by another asset type: {target}")

    mesh_task = import_task(fbx, unreal.FbxFactory(), mesh_import_options())
    texture_task = import_task(png, unreal.TextureFactory())
    tools.import_asset_tasks([mesh_task, texture_task])
    mesh_path = f"{DIRECTORY}/{MESH}.{MESH}"
    texture_path = f"{DIRECTORY}/{TEXTURE}.{TEXTURE}"
    if list(mesh_task.imported_object_paths) != [mesh_path] or list(texture_task.imported_object_paths) != [texture_path]:
        raise RuntimeError("Equipment import did not produce exactly the expected mesh and texture")
    mesh, texture = assets.load_asset(mesh_path), assets.load_asset(texture_path)
    if not isinstance(mesh, unreal.StaticMesh) or not isinstance(texture, unreal.Texture2D):
        raise RuntimeError("Equipment import returned the wrong asset types")
    verify_mesh(mesh, manifest)
    if [texture.blueprint_get_size_x(), texture.blueprint_get_size_y()] != manifest["baseColorSize"]:
        raise RuntimeError("Laminate texture resolution changed during import")
    texture.set_editor_property("srgb", True)
    texture.set_editor_property("address_x", unreal.TextureAddress.TA_CLAMP)
    texture.set_editor_property("address_y", unreal.TextureAddress.TA_CLAMP)

    target = f"{DIRECTORY}/{MATERIAL}"
    material = (assets.load_asset(target) if assets.does_asset_exist(target)
                else tools.create_asset(MATERIAL, DIRECTORY, unreal.Material, unreal.MaterialFactoryNew()))
    if not material:
        raise RuntimeError(f"Could not author equipment finish: {target}")
    graph = unreal.MaterialEditingLibrary
    graph.delete_all_material_expressions(material)
    base = graph.create_material_expression(material, unreal.MaterialExpressionTextureSampleParameter2D, -350, 0)
    base.set_editor_property("parameter_name", "LaminateBaseColor")
    base.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_COLOR)
    base.set_editor_property("texture", texture)
    roughness = graph.create_material_expression(material, unreal.MaterialExpressionConstant, -350, 195)
    roughness.set_editor_property("r", .58)
    if (not graph.connect_material_property(base, "RGB", unreal.MaterialProperty.MP_BASE_COLOR)
            or not graph.connect_material_property(roughness, "", unreal.MaterialProperty.MP_ROUGHNESS)):
        raise RuntimeError(f"Could not wire laminate base color and roughness: {target}")
    graph.recompile_material(material)
    mesh.set_material(0, material)
    for asset in (texture, material, mesh):
        if not assets.save_loaded_asset(asset):
            raise RuntimeError(f"Could not save equipment asset: {asset.get_path_name()}")
    unreal.log(f"[VEILPOINT] Saved {mesh_path} with {manifest['triangles']} triangles and original laminate texture")


if __name__ == "__main__":
    author_akm_laminate()
