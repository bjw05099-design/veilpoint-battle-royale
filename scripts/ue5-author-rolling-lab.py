"""Author a metric rolling-contact fixture in the Unreal Editor."""

import json
import math
from pathlib import Path

import unreal


MAP = "/Game/Maps/RollingLab"
FINISHES = "/Game/Materials/RollingLab"
LANES = (
    ("RollingDry", "01   DRY FLOOR", -370., -280.),
    ("RollingSmooth", "02   SMOOTH FLOOR", 0., -280.),
    ("RollingGrade", "03   6.5% GRADE", 370., -203.),
)


def author():
    assets = unreal.EditorAssetLibrary
    tools = unreal.AssetToolsHelpers.get_asset_tools()
    levels = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    editor = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem)
    mode = unreal.load_class(None, "/Script/Veilpoint.VPRollingLabMode")
    cart_class = unreal.load_class(None, "/Script/Veilpoint.VPRollingCart")
    cube = assets.load_asset("/Engine/BasicShapes/Cube")
    if not all((mode, cart_class, cube)):
        raise RuntimeError("The rolling lab needs its compiled native classes")
    if assets.does_asset_exist(MAP) or not levels.new_level(MAP, False):
        raise RuntimeError("Use a fresh checkout to generate the rolling lab")
    editor.get_editor_world().get_world_settings().set_editor_property("default_game_mode", mode)

    def save(asset):
        if not asset or not assets.save_loaded_asset(asset):
            raise RuntimeError("Could not save a rolling lab asset")
        return asset

    def finish(name, rgb, roughness, metal):
        material = tools.create_asset("M_Rolling_" + name, FINISHES, unreal.Material, unreal.MaterialFactoryNew())
        edit = unreal.MaterialEditingLibrary
        tint = edit.create_material_expression(material, unreal.MaterialExpressionConstant3Vector, -360, -60)
        tint.set_editor_property("constant", unreal.LinearColor(*rgb, 1.))
        edit.connect_material_property(tint, "", unreal.MaterialProperty.MP_BASE_COLOR)
        for y, value, pin in ((50, roughness, unreal.MaterialProperty.MP_ROUGHNESS),
                              (135, metal, unreal.MaterialProperty.MP_METALLIC)):
            node = edit.create_material_expression(material, unreal.MaterialExpressionConstant, -360, y)
            node.set_editor_property("r", value)
            edit.connect_material_property(node, "", pin)
        edit.recompile_material(material)
        return save(material)

    def physical(name, friction):
        material = tools.create_asset("PM_Rolling_" + name, FINISHES, unreal.PhysicalMaterial, unreal.PhysicalMaterialFactoryNew())
        material.set_editor_property("friction", friction)
        material.set_editor_property("static_friction", friction)
        material.set_editor_property("restitution", .03)
        material.set_editor_property("override_friction_combine_mode", True)
        material.set_editor_property("friction_combine_mode", unreal.FrictionCombineMode.MIN)
        return save(material)

    finishes = {
        "slab": finish("Concrete", (.24, .22, .19), .82, 0.),
        "smooth": finish("Sealed", (.13, .20, .22), .22, .08),
        "wall": finish("Cladding", (.27, .32, .31), .70, .07),
        "steel": finish("Frame", (.26, .32, .34), .33, .77),
        "orange": finish("PowderCoat", (.69, .201, .029), .44, .08),
        "rubber": finish("Rubber", (.026, .029, .027), .83, 0.),
        "deck": finish("Deck", (.12, .105, .09), .72, 0.),
    }
    dry = physical("Dry", .86)
    smooth = physical("Smooth", .065)
    tyre = physical("Tyre", .9)

    def spawn(actor_class, label, centre, rotation=None):
        actor = actors.spawn_actor_from_class(actor_class, unreal.Vector(*centre), rotation or unreal.Rotator())
        if not actor:
            raise RuntimeError(f"Could not place {label}")
        actor.set_actor_label(label)
        return actor

    def block(label, centre, size, key, solid=True, contact=None, rotation=None):
        actor = spawn(unreal.StaticMeshActor, label, centre, rotation)
        component = actor.get_component_by_class(unreal.StaticMeshComponent)
        component.set_mobility(unreal.ComponentMobility.STATIC)
        component.set_editor_property("use_default_collision", False)
        component.set_static_mesh(cube)
        component.set_material(0, finishes[key])
        component.set_collision_profile_name("BlockAll" if solid else "NoCollision")
        actor.set_actor_scale3d(unreal.Vector(*(value / 100. for value in size)))
        if contact:
            component.set_phys_material_override(contact)
        return actor

    def xspan(label, x0, x1, y, height, key, contact):
        return block(label, ((x0 + x1) / 2., y, height - 23.),
                     (x1 - x0, 326., 46.), key, contact=contact)

    block("Workshop foundations", (0., 0., -68.), (1990., 1450., 104.), "slab")
    block("Cart approach", (-710., 0., -23.), (290., 1110., 46.), "slab", contact=dry)
    block("Long wall", (0., 615., 136.), (1695., 24., 272.), "wall")
    block("Workshop end", (733., 0., 145.), (27., 1248., 290.), "wall")
    for y in (-605., 605.):
        block(f"Channel {y:+.0f}", (20., y, 15.), (1470., 15., 30.), "steel")
    for x in range(-600, 701, 260):
        block(f"Steel mullion {x:+d}", (x, 598., 139.), (13., 12., 278.), "steel", False)
    block("Covered service alcove", (580., 5., 297.), (280., 1210., 22.), "steel")

    xspan("Dry track", -565., 640., -370., 0., "slab", dry)
    xspan("Smooth track", -565., 640., 0., 0., "smooth", smooth)
    low, high, rise, thickness = -104., 296., 26., 22.
    xspan("Grade approach", -565., low, 370., 0., "slab", dry)
    xspan("Grade landing", high, 640., 370., rise, "slab", dry)
    angle = math.atan2(rise, high - low)
    block("Solid grade surface", ((low + high) * .5 + math.sin(angle) * thickness * .5, 370.,
                                  rise * .5 - math.cos(angle) * thickness * .5),
          (math.hypot(high - low, rise), 326., thickness), "slab", contact=dry,
          rotation=unreal.Rotator(pitch=math.degrees(angle)))

    for index, (tag, name, y, x) in enumerate(LANES):
        cart = spawn(cart_class, name + " cart", (x, y, 23.4))
        for prop, value in {"tags": [tag], "deck_material": finishes["deck"],
                            "frame_material": finishes["orange"], "rubber_material": finishes["rubber"],
                            "hub_material": finishes["steel"], "tyre_contact": tyre}.items():
            cart.set_editor_property(prop, value)
        marker = spawn(unreal.TargetPoint, name + " stance", (x - 182., y, 0.), unreal.Rotator(pitch=-21.))
        marker.set_editor_property("tags", [tag])
        block(name + " label plate", (664., y, 176.), (6., 178., 27.), "rubber", False)
        sign_actor = spawn(unreal.TextRenderActor, name, (659., y, 187.), unreal.Rotator(yaw=180.))
        sign = sign_actor.get_component_by_class(unreal.TextRenderComponent)
        sign.set_text(name)
        sign.set_world_size(15.)
        sign.set_horizontal_alignment(unreal.HorizTextAligment.EHTA_CENTER)
        sign.set_text_render_color(unreal.Color(233, 237, 223, 255))
        for side in (-1., 1.):
            for j, stripe_x in enumerate(range(-530, -250, 70)):
                block(f"Lane {index} stripe {side:+.0f} {j}", (stripe_x, y + side * 139., .19),
                      (40., 3.6, .3), "orange", False)
        block(name + " buffer", (637., y, (26. if index == 2 else 0.) + 17.),
              (17., 318., 34.), "rubber")

    for y in (-370., 0., 370.):
        light = spawn(unreal.RectLight, f"Workbench light {y:+.0f}", (583., y, 273.), unreal.Rotator(pitch=-90.))
        lamp = light.get_component_by_class(unreal.RectLightComponent)
        lamp.set_mobility(unreal.ComponentMobility.MOVABLE)
        lamp.set_intensity(5600.)
        lamp.set_editor_property("source_width", 145.)
        lamp.set_editor_property("attenuation_radius", 520.)

    sun = spawn(unreal.DirectionalLight, "Workshop sun", (0., 0., 650.), unreal.Rotator(pitch=-52., yaw=-33.))
    direct = sun.get_component_by_class(unreal.DirectionalLightComponent)
    direct.set_mobility(unreal.ComponentMobility.MOVABLE)
    direct.set_intensity(32000.)
    direct.set_editor_property("atmosphere_sun_light", True)
    sky = spawn(unreal.SkyLight, "Workshop sky", (0., 0., 540.))
    sky_light = sky.get_component_by_class(unreal.SkyLightComponent)
    sky_light.set_mobility(unreal.ComponentMobility.MOVABLE)
    sky_light.set_editor_property("real_time_capture", True)
    spawn(unreal.SkyAtmosphere, "Workshop atmosphere", (0., 0., 0.))
    spawn(unreal.PlayerStart, "Workshop entry", (-508., -370., 99.), unreal.Rotator(pitch=-14.))
    editor.set_level_viewport_camera_info(unreal.Vector(-610., -555., 253.), unreal.Rotator(pitch=-10., yaw=22.))

    if not levels.save_current_level() or not levels.load_level(MAP):
        raise RuntimeError("Could not reopen the saved rolling workshop")
    if editor.get_editor_world().get_world_settings().get_editor_property("default_game_mode") != mode:
        raise RuntimeError("Saved rolling lab lost its game mode")
    checked = {a.get_actor_label(): a for a in actors.get_all_level_actors()}
    for tag, label, y, _ in LANES:
        cart = checked[label + " cart"]
        if (cart.get_class() != cart_class or str(cart.get_editor_property("tags")[0]) != tag
                or cart.get_actor_location().y != y or cart.get_editor_property("tyre_contact") != tyre):
            raise RuntimeError(f"Saved cart changed: {label}")
    for name, contact in (("Dry track", dry), ("Smooth track", smooth)):
        component = checked[name].get_component_by_class(unreal.StaticMeshComponent)
        if component.get_editor_property("body_instance").get_editor_property("phys_material_override") != contact:
            raise RuntimeError(f"Saved course lost its physical material: {name}")
    receipt = {"map": MAP, "carts": len(LANES), "floorFriction": [.86, .065], "grade": rise / (high - low),
               "savedReloadVerified": True}
    saved = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_saved_dir())) / "Veilpoint"
    saved.mkdir(parents=True, exist_ok=True)
    (saved / "rolling-lab-receipt.json").write_text(json.dumps(receipt, indent=2) + "\n", encoding="utf-8")
    unreal.log("VEILPOINT: saved and reopened the three rolling-contact lanes")


author()
