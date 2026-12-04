"""Create the three opaque materials used by the native first-person blockouts."""

import unreal


DIRECTORY = "/Game/Materials/Equipment"
FINISHES = {
    "M_VPEquipmentMetal": ((.075, .081, .087), .44, .82),
    "M_VPEquipmentPolymer": ((.036, .039, .043), .67, 0.),
    "M_VPEquipmentLaminate": ((.30, .142, .065), .49, 0.),
}


def author_equipment_finishes():
    assets = unreal.EditorAssetLibrary
    graph = unreal.MaterialEditingLibrary
    tools = unreal.AssetToolsHelpers.get_asset_tools()
    for name, (color, roughness, metallic) in FINISHES.items():
        path = f"{DIRECTORY}/{name}"
        if assets.does_asset_exist(path):
            if not isinstance(assets.load_asset(path), unreal.Material):
                raise RuntimeError(f"Equipment finish path is occupied by another asset type: {path}")
            continue
        material = tools.create_asset(name, DIRECTORY, unreal.Material, unreal.MaterialFactoryNew())
        if not material:
            raise RuntimeError(f"Could not create equipment finish: {path}")

        base = graph.create_material_expression(material, unreal.MaterialExpressionConstant3Vector, -300, 0)
        base.set_editor_property("constant", unreal.LinearColor(*color, 1.))
        rough = graph.create_material_expression(material, unreal.MaterialExpressionConstant, -300, 120)
        rough.set_editor_property("r", roughness)
        metal = graph.create_material_expression(material, unreal.MaterialExpressionConstant, -300, 240)
        metal.set_editor_property("r", metallic)
        outputs = ((base, unreal.MaterialProperty.MP_BASE_COLOR),
                   (rough, unreal.MaterialProperty.MP_ROUGHNESS),
                   (metal, unreal.MaterialProperty.MP_METALLIC))
        if not all(graph.connect_material_property(node, "", prop) for node, prop in outputs):
            raise RuntimeError(f"Could not connect PBR outputs for {path}")
        graph.recompile_material(material)
        if not assets.save_loaded_asset(material):
            raise RuntimeError(f"Could not save equipment finish: {path}")


if __name__ == "__main__":
    author_equipment_finishes()
