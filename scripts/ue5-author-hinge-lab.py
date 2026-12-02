"""Build the self-contained workshop fixture using Unreal Editor Python."""

import hashlib
import json
from pathlib import Path

import unreal


PACKAGE = "/Game/Maps/HingeLab"
FINISHES = "/Game/Materials/HingeLab"
WORK_LIGHT_CANDELAS = 8500.
BAYS = (
    ("HingeLight", "LIGHT", -540., 24., False, "teal"),
    ("HingeHeavy", "HEAVY", -180., 54., False, "grey"),
    ("HingeCloser", "CLOSER", 180., 24., True, "teal"),
    ("HingeStopper", "STOP", 540., 24., False, "ochre"),
)


def make_finishes(assets):
    editing = unreal.MaterialEditingLibrary
    tools = unreal.AssetToolsHelpers.get_asset_tools()
    parent = tools.create_asset("M_WorkshopFinish", FINISHES, unreal.Material, unreal.MaterialFactoryNew())
    if not parent:
        raise RuntimeError("Could not create workshop material")

    def node(kind, x, y, **values):
        expression = editing.create_material_expression(parent, kind, x, y)
        for name, value in values.items():
            expression.set_editor_property(name, value)
        return expression

    def connect(source, destination, pin):
        if not editing.connect_material_expressions(source, "", destination, pin):
            raise RuntimeError(f"Material input could not be connected: {pin}")

    # A shared world-space grain gives the scaled wall, floor and frame cubes
    # consistent texture density. Low amplitude variation keeps metal specular.
    grain = node(unreal.MaterialExpressionNoise, -720, 264, scale=.30, quality=1, levels=1,
                 output_min=0., output_max=1.)
    tint = node(unreal.MaterialExpressionVectorParameter, -720, 0, parameter_name="Tint",
                default_value=unreal.LinearColor(.22, .23, .23, 1.))
    amount = node(unreal.MaterialExpressionScalarParameter, -720, 405, parameter_name="GrainAmount",
                  default_value=.05)
    variation = node(unreal.MaterialExpressionLinearInterpolate, -490, 240, const_a=1.)
    colour = node(unreal.MaterialExpressionMultiply, -225, 0)
    connect(grain, variation, "B")
    connect(amount, variation, "Alpha")
    connect(tint, colour, "A")
    connect(variation, colour, "B")
    roughness = node(unreal.MaterialExpressionScalarParameter, -720, 565, parameter_name="Roughness",
                     default_value=.68)
    scratches = node(unreal.MaterialExpressionMultiply, -470, 500)
    surface = node(unreal.MaterialExpressionAdd, -220, 482)
    connect(grain, scratches, "A")
    connect(amount, scratches, "B")
    connect(roughness, surface, "A")
    connect(scratches, surface, "B")
    metal = node(unreal.MaterialExpressionScalarParameter, -230, 190, parameter_name="Metallic", default_value=0.)
    for expression, prop in ((colour, unreal.MaterialProperty.MP_BASE_COLOR),
                             (surface, unreal.MaterialProperty.MP_ROUGHNESS),
                             (metal, unreal.MaterialProperty.MP_METALLIC)):
        if not editing.connect_material_property(expression, "", prop):
            raise RuntimeError(f"Material output could not be connected: {prop}")
    editing.recompile_material(parent)
    if not assets.save_loaded_asset(parent):
        raise RuntimeError("Could not save workshop material")

    specs = {
        "concrete": ((.24, .215, .178), .75, 0., .13),
        "wall": ((.29, .28, .25), .72, 0., .12),
        "steel": ((.14, .17, .18), .40, .81, .045),
        "grey": ((.135, .17, .18), .33, .10, .064),
        "teal": ((.025, .13, .115), .37, .10, .064),
        "ochre": ((.68, .32, .046), .43, .09, .055),
        "rubber": ((.027, .027, .025), .77, 0., .045),
    }
    materials = {}
    for name, (colour, roughness, metallic, grain_amount) in specs.items():
        instance = tools.create_asset("MI_Workshop_" + name, FINISHES, unreal.MaterialInstanceConstant,
                                      unreal.MaterialInstanceConstantFactoryNew())
        if not instance:
            raise RuntimeError(f"Could not create finish: {name}")
        editing.set_material_instance_parent(instance, parent)
        editing.set_material_instance_vector_parameter_value(instance, "Tint", unreal.LinearColor(*colour, 1.))
        editing.set_material_instance_scalar_parameter_value(instance, "Roughness", roughness)
        editing.set_material_instance_scalar_parameter_value(instance, "Metallic", metallic)
        editing.set_material_instance_scalar_parameter_value(instance, "GrainAmount", grain_amount)
        if not assets.save_loaded_asset(instance):
            raise RuntimeError(f"Could not save finish: {name}")
        materials[name] = instance

    contact = tools.create_asset("PM_WorkshopSteel", FINISHES, unreal.PhysicalMaterial, unreal.PhysicalMaterialFactoryNew())
    if not contact:
        raise RuntimeError("Could not create leaf contact surface")
    contact.set_editor_property("friction", .46)
    contact.set_editor_property("static_friction", .51)
    contact.set_editor_property("restitution", .06)
    if not assets.save_loaded_asset(contact):
        raise RuntimeError("Could not save leaf contact surface")
    return materials, contact


def author_hinge_lab():
    assets = unreal.EditorAssetLibrary
    levels = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    editor = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem)
    mode = unreal.load_class(None, "/Script/Veilpoint.VPHingeLabMode")
    door_class = unreal.load_class(None, "/Script/Veilpoint.VPHingedDoor")
    cube = assets.load_asset("/Engine/BasicShapes/Cube")
    if not mode or not door_class or not cube:
        raise RuntimeError("Compile the native hinge lab classes before authoring")
    if assets.does_asset_exist(PACKAGE) or assets.does_asset_exist(FINISHES + "/M_WorkshopFinish"):
        raise RuntimeError("Use a fresh checkout to regenerate the authored level and materials")
    if not levels.new_level(PACKAGE, False):
        raise RuntimeError("Could not create the workshop level")
    editor.get_editor_world().get_world_settings().set_editor_property("default_game_mode", mode)
    materials, contact = make_finishes(assets)
    fixtures = {}

    def spawn(actor_class, name, centre, rotation=None):
        actor = actors.spawn_actor_from_class(actor_class, unreal.Vector(*centre), rotation or unreal.Rotator())
        if not actor:
            raise RuntimeError(f"Could not place {name}")
        actor.set_actor_label(name)
        return actor

    def block(name, centre, dimensions, finish, solid=True):
        actor = spawn(unreal.StaticMeshActor, name, centre)
        component = actor.get_component_by_class(unreal.StaticMeshComponent)
        component.set_editor_property("use_default_collision", False)
        component.set_mobility(unreal.ComponentMobility.STATIC)
        if not component.set_static_mesh(cube):
            raise RuntimeError(f"Could not set fixture geometry: {name}")
        component.set_material(0, materials[finish])
        component.set_collision_profile_name("BlockAll" if solid else "NoCollision")
        actor.set_actor_scale3d(unreal.Vector(*(value / 100. for value in dimensions)))
        fixtures[name] = solid, dimensions
        return actor

    block("Workshop slab", (25., 0., -24.), (1810., 1700., 48.), "concrete")
    block("Exterior apron", (-940., 0., -53.), (3400., 3600., 90.), "concrete")
    block("East wall", (716., 0., 175.), (30., 1580., 350.), "wall")
    for y in (-797., 797.):
        block(f"Side wall {y:+.0f}", (80., y, 165.), (1272., 28., 330.), "wall")
        block(f"Side wall lower guard {y:+.0f}", (79., y * .977, 48.), (1220., 8., 96.), "grey")
    block("East roof", (465., 0., 338.), (525., 1600., 20.), "steel")
    block("Fascia beam", (195., 0., 316.), (26., 1610., 37.), "grey")
    for y in range(-720, 721, 240):
        block(f"Roof purlin {y:+d}", (456., y, 316.), (520., 17., 26.), "steel", False)
    for y in range(-720, 721, 360):
        block(f"Expansion joint {y:+d}", (-376., y, .11), (858., 1.1, .14), "rubber", False)
        block(f"Bank pier {y:+d}", (0., y, 155.), (106., 70., 310.), "wall")
    block("Portal bank header", (0., 0., 295.), (72., 1510., 56.), "wall")

    for index, (tag, label, y, mass, closer, finish) in enumerate(BAYS, 1):
        for side in (-1., 1.):
            # Leave clearance for the 6 cm half-depth to rotate past the jamb.
            post_y = y + side * 90.
            block(f"Bay {index} jamb {side:+.0f}", (0., post_y, 111.), (38., 22., 222.), "grey")
            block(f"Bay {index} base {side:+.0f}", (0., y + side * 92., 1.2), (54., 26., 2.4), "steel", False)
            block(f"Bay {index} infill {side:+.0f}", (0., y + side * 123., 134.), (18., 49., 268.), "wall")
        for z in (40.44, 107., 173.56):
            block(f"Bay {index} hinge plate {z:.0f}", (0., y - 76., z), (8., 13., 10.), "steel", False)
        block(f"Bay {index} lintel", (0., y, 225.), (38., 190., 25.), "grey")
        block(f"Bay {index} fascia", (-2., y, 252.), (35., 210., 24.), "wall")
        block(f"Bay {index} threshold", (0., y, .25), (67., 145., .5), "steel", False)
        for x in (-237., 237.):
            block(f"Bay {index} threshold line {x:+.0f}", (x, y, .2), (7., 148., .3), "ochre", False)
        door = spawn(door_class, f"Bay {index} {label.title()} leaf", (0., y, 107.))
        for name, value in {"mass_kg": mass, "use_closer": closer, "panel_material": materials[finish],
                            "hardware_material": materials["steel"], "contact_material": contact, "tags": [tag]}.items():
            door.set_editor_property(name, value)
        marker = spawn(unreal.TargetPoint, f"Bay {index} test position", (-184., y + 24., 0.),
                       unreal.Rotator(pitch=-9.))
        marker.set_editor_property("tags", [tag])
        for side, yaw in ((-1., 180.), (1., 0.)):
            block(f"Bay {index} label plate {side:+.0f}", (side * 39., y, 280.), (6., 157., 30.), "grey", False)
            signage = spawn(unreal.TextRenderActor, f"Bay {index} {label} {side:+.0f}", (side * 43., y, 290.),
                            unreal.Rotator(yaw=yaw))
            sign = signage.get_component_by_class(unreal.TextRenderComponent)
            sign.set_text(f"{index:02d}  {label}")
            sign.set_world_size(16.)
            sign.set_horizontal_alignment(unreal.HorizTextAligment.EHTA_CENTER)
            sign.set_text_render_color(unreal.Color(237, 226, 193, 255))

    bumper = block("Fixed bay 4 bumper", (103., 568., 42.), (32., 36., 84.), "rubber")
    bumper.set_editor_property("tags", ["HingeBumper"])
    block("Bumper wear cap", (103., 568., 85.), (35., 39., 5.), "ochre", False)
    spawn(unreal.PlayerStart, "Workshop entry", (-503., -536., 99.), unreal.Rotator(yaw=4.))
    sun = spawn(unreal.DirectionalLight, "Workshop sun", (0., 0., 680.), unreal.Rotator(pitch=-32., yaw=28.))
    direct = sun.get_component_by_class(unreal.DirectionalLightComponent)
    direct.set_mobility(unreal.ComponentMobility.MOVABLE)
    direct.set_intensity(35000.)
    direct.set_editor_property("atmosphere_sun_light", True)
    sky = spawn(unreal.SkyLight, "Workshop sky capture", (0., 0., 470.))
    diffuse = sky.get_component_by_class(unreal.SkyLightComponent)
    diffuse.set_mobility(unreal.ComponentMobility.MOVABLE)
    diffuse.set_intensity(1.)
    diffuse.set_editor_property("real_time_capture", True)
    spawn(unreal.SkyAtmosphere, "Workshop atmosphere", (0., 0., 0.))
    for y in (-460., 0., 460.):
        light = spawn(unreal.RectLight, f"Overhead work light {y:+.0f}", (469., y, 303.), unreal.Rotator(pitch=-90.))
        component = light.get_component_by_class(unreal.RectLightComponent)
        component.set_mobility(unreal.ComponentMobility.MOVABLE)
        component.set_intensity(WORK_LIGHT_CANDELAS)
        component.set_editor_property("source_width", 114.)
        component.set_editor_property("source_height", 25.)
        component.set_editor_property("attenuation_radius", 520.)
        block(f"Light housing {y:+.0f}", (469., y, 313.), (119., 30., 12.), "steel", False)

    editor.set_level_viewport_camera_info(unreal.Vector(-690., -770., 298.), unreal.Rotator(pitch=-10., yaw=35.))
    if not levels.save_current_level() or not levels.load_level(PACKAGE):
        raise RuntimeError("Could not reopen the saved workshop level")
    if editor.get_editor_world().get_world_settings().get_editor_property("default_game_mode") != mode:
        raise RuntimeError("Saved workshop game mode did not resolve")
    observed = {actor.get_actor_label(): actor for actor in actors.get_all_level_actors()}
    for y in (-460., 0., 460.):
        component = observed[f"Overhead work light {y:+.0f}"].get_component_by_class(unreal.RectLightComponent)
        if abs(component.get_editor_property("intensity") - WORK_LIGHT_CANDELAS) > .1:
            raise RuntimeError("Saved work light intensity changed")
    reloaded = {str(actor.get_editor_property("tags")[0]): actor for actor in observed.values()
                if actor.get_class() == door_class}
    for tag, _, y, mass, closer, finish in BAYS:
        actor = reloaded[tag]
        if (actor.get_actor_location().y != y or actor.get_editor_property("mass_kg") != mass
                or actor.get_editor_property("use_closer") != closer
                or actor.get_editor_property("panel_material") != materials[finish]
                or actor.get_editor_property("contact_material") != contact):
            raise RuntimeError(f"Saved leaf properties changed: {tag}")
    for name, (solid, dimensions) in fixtures.items():
        actor = observed[name]
        component = actor.get_component_by_class(unreal.StaticMeshComponent)
        if component.get_collision_profile_name() != ("BlockAll" if solid else "NoCollision"):
            raise RuntimeError(f"Saved collision profile changed: {name}")
        scale = actor.get_actor_scale3d()
        if any(abs(axis * 100. - size) > .01 for axis, size in zip((scale.x, scale.y, scale.z), dimensions, strict=True)):
            raise RuntimeError(f"Saved fixture dimensions changed: {name}")
    content = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_content_dir()))
    binary = (content / "Maps" / "HingeLab.umap").read_bytes()
    receipt = {"schema": "veilpoint-hinge-authoring-v1", "map": PACKAGE, "doors": len(reloaded),
               "fixtures": len(fixtures), "finishInstances": len(materials), "mapBytes": len(binary),
               "mapSha256": hashlib.sha256(binary).hexdigest(), "savedReloadVerified": True}
    saved = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_saved_dir())) / "Veilpoint"
    saved.mkdir(parents=True, exist_ok=True)
    (saved / "hinge-lab-receipt.json").write_text(json.dumps(receipt, indent=2) + "\n", encoding="utf-8")
    unreal.log("VEILPOINT: saved and reopened the hinge workshop with four native doors")


author_hinge_lab()
