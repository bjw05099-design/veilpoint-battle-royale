"""Import the original laminate artwork for the native first-person view."""

import hashlib
import json
import struct
from pathlib import Path

import unreal

DIRECTORY = "/Game/Equipment/FirstPerson"
MESH = "SM_VPAKMLaminate"
BASE_COLOR = "T_VPAKMLaminateBaseColor"
ROUGHNESS = "T_VPAKMLaminateRoughness"
NORMAL = "T_VPAKMLaminateNormal"
MATERIAL = "M_VPAKMLaminate"


def import_task(source, factory, options=None):
    task = unreal.AssetImportTask()
    task.set_editor_property("filename", str(source))
    task.set_editor_property("destination_path", DIRECTORY)
    task.set_editor_property("destination_name", source.stem)
    task.set_editor_property("automated", True)
    task.set_editor_property("replace_existing", True)
    task.set_editor_property("replace_existing_settings", options is not None)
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
    # Convert the FBX axes before the bounds check so the original pivot faces forward in Unreal.
    settings.set_editor_property("convert_scene", True)
    settings.set_editor_property("force_front_x_axis", False)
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


def configure_texture(texture, *, srgb, compression, flip_green=False):
    texture.set_editor_property("compression_settings", compression)
    texture.set_editor_property("srgb", srgb)
    texture.set_editor_property("flip_green_channel", flip_green)
    texture.set_editor_property("address_x", unreal.TextureAddress.TA_CLAMP)
    texture.set_editor_property("address_y", unreal.TextureAddress.TA_CLAMP)


def author_akm_laminate():
    source = Path(__file__).resolve().parents[1] / "Unreal" / "Veilpoint" / "ContentSource" / "EquipmentLaminate"
    manifest = json.loads((source / "unreal-source.json").read_text(encoding="utf-8"))
    texture_names = (BASE_COLOR, ROUGHNESS, NORMAL)
    fbx = source / f"{MESH}.fbx"
    textures = [source / f"{name}.png" for name in texture_names]
    if (manifest.get("schema") != "veilpoint-equipment-unreal-source-v3"
            or manifest.get("normalConvention") != "tangent-positive-y"):
        raise RuntimeError("Unknown equipment source receipt")
    for path in (fbx, *textures):
        data = path.read_bytes()
        if manifest["files"][path.name] != {"bytes": len(data), "sha256": hashlib.sha256(data).hexdigest()}:
            raise RuntimeError(f"Equipment source differs from its Blender export receipt: {path.name}")
        if path in textures and (len(data) < 24 or data[12:16] != b"IHDR"
                                 or list(struct.unpack(">II", data[16:24])) != manifest["textureSize"]):
            raise RuntimeError(f"Laminate texture dimensions differ from the source receipt: {path.name}")

    assets = unreal.EditorAssetLibrary
    tools = unreal.AssetToolsHelpers.get_asset_tools()
    types = [(MESH, unreal.StaticMesh)] + [(name, unreal.Texture2D) for name in texture_names]
    for name, asset_type in (*types, (MATERIAL, unreal.Material)):
        target = f"{DIRECTORY}/{name}"
        if assets.does_asset_exist(target) and not isinstance(assets.load_asset(target), asset_type):
            raise RuntimeError(f"Equipment asset path is occupied by another asset type: {target}")

    tasks = [import_task(fbx, unreal.FbxFactory(), mesh_import_options())]
    tasks.extend(import_task(path, unreal.TextureFactory()) for path in textures)
    tools.import_asset_tasks(tasks)
    imported = []
    for task, (name, asset_type) in zip(tasks, types, strict=True):
        path = f"{DIRECTORY}/{name}.{name}"
        if list(task.imported_object_paths) != [path]:
            raise RuntimeError(f"Equipment import did not return the expected asset: {path}")
        asset = assets.load_asset(path)
        if not isinstance(asset, asset_type):
            raise TypeError(f"Equipment import returned the wrong asset type: {path}")
        imported.append(asset)

    mesh, color, roughness, normal = imported
    verify_mesh(mesh, manifest)
    configure_texture(color, srgb=True, compression=unreal.TextureCompressionSettings.TC_DEFAULT)
    configure_texture(roughness, srgb=False,
                      compression=unreal.TextureCompressionSettings.TC_GRAYSCALE)
    # Blender and glTF use positive tangent Y. Unreal's normal texture uses negative Y.
    configure_texture(normal, srgb=False,
                      compression=unreal.TextureCompressionSettings.TC_NORMALMAP, flip_green=True)

    target = f"{DIRECTORY}/{MATERIAL}"
    material = (assets.load_asset(target) if assets.does_asset_exist(target)
                else tools.create_asset(MATERIAL, DIRECTORY, unreal.Material, unreal.MaterialFactoryNew()))
    if not material:
        raise RuntimeError(f"Could not author equipment finish: {target}")
    graph = unreal.MaterialEditingLibrary
    graph.delete_all_material_expressions(material)
    inputs = (
        (color, "LaminateBaseColor", unreal.MaterialSamplerType.SAMPLERTYPE_COLOR, "RGB", unreal.MaterialProperty.MP_BASE_COLOR),
        (roughness, "LaminateRoughness", unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_GRAYSCALE, "R",
         unreal.MaterialProperty.MP_ROUGHNESS),
        (normal, "LaminateNormal", unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL, "RGB", unreal.MaterialProperty.MP_NORMAL),
    )
    for index, (texture, parameter, sampler, channel, prop) in enumerate(inputs):
        node = graph.create_material_expression(material, unreal.MaterialExpressionTextureSampleParameter2D, -350, 240 * index)
        node.set_editor_property("parameter_name", parameter)
        node.set_editor_property("sampler_type", sampler)
        node.set_editor_property("texture", texture)
        if not graph.connect_material_property(node, channel, prop):
            raise RuntimeError(f"Could not wire {parameter}: {target}")
    graph.recompile_material(material)
    mesh.set_material(0, material)
    for asset in (color, roughness, normal, material, mesh):
        if not assets.save_loaded_asset(asset):
            raise RuntimeError(f"Could not save equipment asset: {asset.get_path_name()}")
    unreal.log(f"[VEILPOINT] Saved {mesh.get_path_name()} with {manifest['triangles']} triangles and three laminate maps")


if __name__ == "__main__":
    author_akm_laminate()
