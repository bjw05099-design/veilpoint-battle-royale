"""Author opaque first-person finishes and the shared metric surface texture."""

import runpy
import struct
from pathlib import Path

import unreal


DIRECTORY = "/Game/Materials/Equipment"
FINISHES = {
    "M_VPEquipmentMetal": ((.075, .081, .087), .44, .82),
    "M_VPEquipmentPolymer": ((.036, .039, .043), .67, 0.),
    "M_VPEquipmentLaminate": ((.30, .142, .065), .49, 0.),
}
SURFACES = {
    "M_VPEquipmentMetal": (8., "r", .18, .18),
    "M_VPEquipmentPolymer": (10., "g", .24, .16),
}


def import_surface(assets, tools):
    recipe = runpy.run_path(str(Path(__file__).with_name("build-equipment-surface.py")))
    source = recipe["create"](Path(unreal.Paths.project_saved_dir()).resolve() / "Veilpoint" / "EquipmentTextures")
    size = recipe["SIZE"]
    # Reimported textures can still be building their runtime mips during authoring.
    with source.open("rb") as stream:
        header = stream.read(24)
    if (len(header) != 24 or header[12:16] != b"IHDR"
            or struct.unpack(">II", header[16:24]) != (size, size)):
        raise RuntimeError(f"Equipment surface source must be {size} x {size}: {source}")
    name = source.stem
    path = f"{DIRECTORY}/{name}.{name}"
    if assets.does_asset_exist(path) and not isinstance(assets.load_asset(path), unreal.Texture2D):
        raise RuntimeError(f"Equipment surface path is occupied by another asset type: {path}")
    task = unreal.AssetImportTask()
    task.set_editor_property("filename", str(source))
    task.set_editor_property("destination_path", DIRECTORY)
    task.set_editor_property("destination_name", name)
    task.set_editor_property("factory", unreal.TextureFactory())
    task.set_editor_property("automated", True)
    task.set_editor_property("replace_existing", True)
    task.set_editor_property("replace_existing_settings", False)
    task.set_editor_property("save", False)
    tools.import_asset_tasks([task])
    if list(task.imported_object_paths) != [path]:
        raise RuntimeError(f"Equipment surface import did not return {path}")
    texture = assets.load_asset(path)
    if not isinstance(texture, unreal.Texture2D):
        raise RuntimeError(f"Equipment surface import did not produce a Texture2D: {path}")
    texture.set_editor_property("srgb", False)
    texture.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_MASKS)
    texture.set_editor_property("address_x", unreal.TextureAddress.TA_WRAP)
    texture.set_editor_property("address_y", unreal.TextureAddress.TA_WRAP)
    texture.set_editor_property("mip_gen_settings", unreal.TextureMipGenSettings.TMGS_SIMPLE_AVERAGE)
    if not assets.save_loaded_asset(texture):
        raise RuntimeError(f"Could not save equipment surface: {path}")
    return texture


def author_equipment_finishes():
    assets = unreal.EditorAssetLibrary
    graph = unreal.MaterialEditingLibrary
    tools = unreal.AssetToolsHelpers.get_asset_tools()
    materials = {}
    for name in FINISHES:
        path = f"{DIRECTORY}/{name}"
        materials[name] = assets.load_asset(path) if assets.does_asset_exist(path) else None
        if materials[name] is not None and not isinstance(materials[name], unreal.Material):
            raise RuntimeError(f"Equipment finish path is occupied by another asset type: {path}")

    texture = import_surface(assets, tools)
    projection = runpy.run_path(str(Path(__file__).with_name("ue5-metric-surface.py")))["project_texture"]
    for name, (color, roughness, metallic) in FINISHES.items():
        material = materials[name] or tools.create_asset(name, DIRECTORY, unreal.Material, unreal.MaterialFactoryNew())
        if not material:
            raise RuntimeError(f"Could not create equipment finish: {name}")

        def node(kind, **properties):
            expression = graph.create_material_expression(material, kind)
            for key, value in properties.items():
                expression.set_editor_property(key, value)
            return expression

        def connect(source, target, pin, output=""):
            if not graph.connect_material_expressions(source, output, target, pin):
                raise RuntimeError(f"Could not wire equipment finish: {name} {pin}")

        def vary(mask, channel, midpoint, span):
            alpha = node(unreal.MaterialExpressionComponentMask, **{c: c == channel for c in "rgba"})
            connect(mask, alpha, "")
            result = node(unreal.MaterialExpressionLinearInterpolate, const_a=midpoint - span, const_b=midpoint + span)
            connect(alpha, result, "Alpha")
            return result

        graph.delete_all_material_expressions(material)
        tint = node(unreal.MaterialExpressionConstant3Vector, constant=unreal.LinearColor(*color, 1.))
        metal = node(unreal.MaterialExpressionConstant, r=metallic)
        if name in SURFACES:
            tile_cm, channel, contrast, roughness_span = SURFACES[name]
            scale = node(unreal.MaterialExpressionVectorParameter, parameter_name="EquipmentAxisScale",
                         default_value=unreal.LinearColor(1., 1., 1., 0.), use_custom_primitive_data=True,
                         primitive_data_index=0)
            tile = node(unreal.MaterialExpressionConstant, r=tile_cm)
            mask = projection(graph, node, texture, "EquipmentSurface", scale, tile)
            base = node(unreal.MaterialExpressionMultiply)
            connect(tint, base, "A")
            connect(vary(mask, channel, 1., contrast), base, "B")
            rough = vary(mask, "b", roughness, roughness_span)
        else:
            base = tint
            rough = node(unreal.MaterialExpressionConstant, r=roughness)
        outputs = ((base, unreal.MaterialProperty.MP_BASE_COLOR),
                   (rough, unreal.MaterialProperty.MP_ROUGHNESS),
                   (metal, unreal.MaterialProperty.MP_METALLIC))
        if not all(graph.connect_material_property(node, "", prop) for node, prop in outputs):
            raise RuntimeError(f"Could not connect PBR outputs for {name}")
        graph.layout_material_expressions(material)
        graph.recompile_material(material)
        if not assets.save_loaded_asset(material):
            raise RuntimeError(f"Could not save equipment finish: {name}")


if __name__ == "__main__":
    author_equipment_finishes()
