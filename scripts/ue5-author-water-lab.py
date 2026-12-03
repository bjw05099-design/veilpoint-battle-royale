"""Author the finite-basin physics fixture and its shared materials in Unreal."""

from pathlib import Path

import unreal


MAP = "/Game/Maps/WaterLab"
FINISHES = "/Game/Materials/WaterLab"
WATER = "/Game/Materials/Water/M_StillWater"
HALF_BASIN = (185., 160., 47.5)
BASIN_Y = 145.
SURFACE_Z = -17.
HULL_HALF = (40., 25., 12.)
TANKS = (
    ("WaterLight", "LIGHT", -430., 24., "teal"),
    ("WaterBallast", "BALLAST", 0., 60., "orange"),
    ("WaterCurrent", "CURRENT", 430., 24., "teal"),
)


class MaterialGraph:
    def __init__(self, material):
        self.material = material
        self.edit = unreal.MaterialEditingLibrary

    def node(self, kind, x, y, **properties):
        expression = self.edit.create_material_expression(self.material, kind, x, y)
        for name, value in properties.items():
            expression.set_editor_property(name, value)
        return expression

    def link(self, source, target, pin):
        names = self.edit.get_material_expression_input_names(target)
        normalized = pin.replace(" ", "").lower()
        resolved = next((name for name in names if name.replace(" ", "").lower() == normalized), pin)
        if not self.edit.connect_material_expressions(source, "", target, resolved):
            raise RuntimeError(f"Could not connect {target.get_class().get_name()}.{pin}; inputs: {list(names)}")

    def output(self, source, pin):
        if not self.edit.connect_material_property(source, "", pin):
            raise RuntimeError(f"Could not connect {pin}")

    def scalar(self, x, y, value):
        return self.node(unreal.MaterialExpressionConstant, x, y, r=value)

    def colour(self, x, y, colour):
        return self.node(unreal.MaterialExpressionConstant3Vector, x, y, constant=unreal.LinearColor(*colour, 1.))

    def save(self):
        self.edit.recompile_material(self.material)
        if not unreal.EditorAssetLibrary.save_loaded_asset(self.material):
            raise RuntimeError(f"Could not save {self.material.get_path_name()}")


def make_material(name, folder):
    material = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
        name, folder, unreal.Material, unreal.MaterialFactoryNew()
    )
    if not material:
        raise RuntimeError(f"Could not create material {name}")
    return material


def make_water():
    material = make_material("M_StillWater", WATER.rsplit("/", 1)[0])
    material.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_SINGLE_LAYER_WATER)
    material.set_editor_property("tangent_space_normal", False)
    graph = MaterialGraph(material)
    position = graph.node(unreal.MaterialExpressionWorldPosition, -840, -290)
    time = graph.node(unreal.MaterialExpressionTime, -840, -60)
    inputs = []
    for name in ("Position", "Seconds"):
        entry = unreal.CustomInput()
        entry.set_editor_property("input_name", name)
        inputs.append(entry)
    # These harmonics only change the reflection and refraction normals. The
    # optical surface stays on the same plane the buoyancy component samples.
    normal = graph.node(
        unreal.MaterialExpressionCustom, -570, -290, description="Metric surface ripples",
        output_type=unreal.CustomMaterialOutputType.CMOT_FLOAT3,
        inputs=inputs,
        code="""
float2 p = Position.xy;
float a = dot(p, float2(0.059, 0.036)) - 1.55 * Seconds;
float b = dot(p, float2(-0.102, 0.078)) - 2.87 * Seconds;
float c = dot(p, float2(0.18, -0.21)) + 3.3 * Seconds;
float2 slope = 0.042 * cos(a) * float2(0.85, 0.52)
             + 0.031 * cos(b) * float2(-0.79, 0.61)
             + 0.018 * cos(c) * float2(0.65, -0.76);
return normalize(float3(-slope, 1.0));
""",
    )
    graph.link(position, normal, "Position")
    graph.link(time, normal, "Seconds")
    graph.output(normal, unreal.MaterialProperty.MP_NORMAL)
    graph.output(graph.colour(-350, -120, (.014, .025, .03)), unreal.MaterialProperty.MP_BASE_COLOR)
    graph.output(graph.scalar(-350, 15, .105), unreal.MaterialProperty.MP_ROUGHNESS)
    graph.output(graph.scalar(-350, 95, .255), unreal.MaterialProperty.MP_SPECULAR)
    graph.output(graph.scalar(-350, 175, .025), unreal.MaterialProperty.MP_OPACITY)
    medium = graph.node(unreal.MaterialExpressionSingleLayerWaterMaterialOutput, -30, 400)
    graph.link(graph.colour(-350, 350, (.00039, .00071, .00073)), medium, "Scattering Coefficients")
    graph.link(graph.colour(-350, 475, (.0044, .0017, .00075)), medium, "Absorption Coefficients")
    graph.link(graph.scalar(-350, 600, .18), medium, "PhaseG")
    graph.save()
    return material


def make_yard_finishes():
    material = make_material("M_WaterYardFinish", FINISHES)
    graph = MaterialGraph(material)
    grain = graph.node(unreal.MaterialExpressionNoise, -700, 145, scale=.22, quality=1, levels=1,
                       output_min=0., output_max=1.)
    tint = graph.node(unreal.MaterialExpressionVectorParameter, -700, -110, parameter_name="Tint",
                      default_value=unreal.LinearColor(.23, .25, .25, 1.))
    variation = graph.node(unreal.MaterialExpressionLinearInterpolate, -450, 145, const_a=1., const_b=.82)
    colour = graph.node(unreal.MaterialExpressionMultiply, -210, 10)
    graph.link(grain, variation, "Alpha")
    graph.link(tint, colour, "A")
    graph.link(variation, colour, "B")
    graph.output(colour, unreal.MaterialProperty.MP_BASE_COLOR)
    for name, value, prop, y in (
        ("Roughness", .68, unreal.MaterialProperty.MP_ROUGHNESS, 320),
        ("Metallic", 0., unreal.MaterialProperty.MP_METALLIC, 455),
    ):
        node = graph.node(unreal.MaterialExpressionScalarParameter, -235, y, parameter_name=name, default_value=value)
        graph.output(node, prop)
    graph.save()

    tools = unreal.AssetToolsHelpers.get_asset_tools()
    specs = {
        "deck": ((.245, .246, .227), .81, 0.),
        "pool": ((.295, .345, .34), .56, 0.),
        "wall": ((.36, .363, .34), .73, 0.),
        "steel": ((.134, .167, .178), .42, .79),
        "rubber": ((.029, .032, .033), .88, 0.),
        "teal": ((.037, .28, .25), .36, .04),
        "orange": ((.62, .22, .04), .37, .04),
        "mark": ((.69, .57, .32), .63, 0.),
    }
    finishes = {}
    for key, (rgb, roughness, metallic) in specs.items():
        instance = tools.create_asset("MI_WaterYard_" + key, FINISHES, unreal.MaterialInstanceConstant,
                                      unreal.MaterialInstanceConstantFactoryNew())
        if not instance:
            raise RuntimeError(f"Could not create finish {key}")
        graph.edit.set_material_instance_parent(instance, material)
        graph.edit.set_material_instance_vector_parameter_value(instance, "Tint", unreal.LinearColor(*rgb, 1.))
        graph.edit.set_material_instance_scalar_parameter_value(instance, "Roughness", roughness)
        graph.edit.set_material_instance_scalar_parameter_value(instance, "Metallic", metallic)
        if not unreal.EditorAssetLibrary.save_loaded_asset(instance):
            raise RuntimeError(f"Could not save finish {key}")
        finishes[key] = instance
    return finishes


def author_water_lab():
    assets = unreal.EditorAssetLibrary
    levels = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    actor_tools = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    editor = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem)
    mode = unreal.load_class(None, "/Script/Veilpoint.VPWaterLabMode")
    water_class = unreal.load_class(None, "/Script/Veilpoint.VPWaterVolume")
    float_class = unreal.load_class(None, "/Script/Veilpoint.VPFloatingProp")
    cube = assets.load_asset("/Engine/BasicShapes/Cube")
    plane = assets.load_asset("/Engine/BasicShapes/Plane")
    if not all((mode, water_class, float_class, cube, plane)):
        raise RuntimeError("Compile the native water classes before authoring the Water Lab")
    if any(assets.does_asset_exist(path) for path in (MAP, WATER, FINISHES + "/M_WaterYardFinish")):
        raise RuntimeError("Use a fresh worktree without the generated Water Lab assets")
    if not levels.new_level(MAP, False):
        raise RuntimeError("Could not create the Water Lab level")
    editor.get_editor_world().get_world_settings().set_editor_property("default_game_mode", mode)
    finish = make_yard_finishes()
    water_finish = make_water()

    def spawn(actor_class, label, location, rotation=(0., 0., 0.)):
        actor = actor_tools.spawn_actor_from_class(actor_class, unreal.Vector(*location),
                                                  unreal.Rotator(roll=rotation[0], pitch=rotation[1], yaw=rotation[2]))
        if not actor:
            raise RuntimeError(f"Could not place {label}")
        actor.set_actor_label(label)
        return actor

    def box(label, location, size, material, solid=True):
        actor = spawn(unreal.StaticMeshActor, label, location)
        component = actor.get_component_by_class(unreal.StaticMeshComponent)
        if not component.set_static_mesh(cube):
            raise RuntimeError(f"Could not assign mesh for {label}")
        actor.set_actor_scale3d(unreal.Vector(*(item / 100. for item in size)))
        component.set_material(0, finish[material])
        component.set_editor_property("use_default_collision", False)
        component.set_collision_profile_name("BlockAll" if solid else "NoCollision")
        return actor

    def label(name, x):
        actor = spawn(unreal.TextRenderActor, "Sign_" + name, (x, 493., 194.), (0., 0., -90.))
        render = actor.get_component_by_class(unreal.TextRenderComponent)
        render.set_text(name)
        render.set_horizontal_alignment(unreal.HorizTextAligment.EHTA_CENTER)
        render.set_world_size(30.)
        render.set_text_render_color(unreal.Color(216, 222, 211))

    box("Front observation deck", (0., -170., -15.), (1350., 310., 30.), "deck")
    box("Rear passage", (0., 405., -15.), (1350., 200., 30.), "deck")
    box("Yard back wall", (0., 520., 142.), (1400., 30., 314.), "wall")
    box("Rear kick plate", (0., 501., 41.), (1360., 8., 62.), "steel")
    box("Yard side passage left", (-652., 145., -15.), (74., 320., 30.), "deck")
    box("Yard side passage right", (652., 145., -15.), (74., 320., 30.), "deck")
    for x in (-215., 215.):
        box("Service aisle", (x, 145., -15.), (40., 320., 30.), "deck")
        box("Pier", (x, 493., 136.), (34., 36., 272.), "steel")
    for x in (-650., 650.):
        box("End bollard", (x, -289., 48.), (16., 16., 96.), "steel")
    box("Rear walkway handrail", (0., 327., 86.), (1320., 5., 5.), "steel")
    for x in (-632., -430., -215., 0., 215., 430., 632.):
        box("Handrail post", (x, 327., 43.), (6., 6., 86.), "steel")

    for index, (tag, name, x, mass, tint) in enumerate(TANKS):
        is_current = index == 2
        in_water = spawn(water_class, f"Basin_{name}", (x, BASIN_Y, SURFACE_Z - HALF_BASIN[2]))
        in_water.set_editor_property("half_extent_cm", unreal.Vector(*HALF_BASIN))
        in_water.set_editor_property("current_cm_per_second", unreal.Vector2D(0., 38. if is_current else 0.))
        in_water.set_editor_property("flow_enabled", not is_current)
        surface = in_water.get_editor_property("surface")
        # Preserve the native scale and plane offset derived from the bounds.
        if not surface.set_static_mesh(plane):
            raise RuntimeError("Could not assign basin water plane")
        surface.set_material(0, water_finish)

        box(f"Bed_{name}", (x, BASIN_Y, -122.), (388., 338., 20.), "pool")
        for side in (-1., 1.):
            box(f"Tank side_{name}", (x + side * 194., BASIN_Y, -52.), (18., 338., 128.), "pool")
        for y in (-23., 313.):
            box(f"Tank end_{name}", (x, y, -52.), (370., 16., 128.), "pool")
        box(f"Tank lip_{name}", (x, -23., 14.), (370., 18., 4.), "steel")
        box(f"Walkway line_{name}", (x, -42., .10), (355., 3.8, .2), "mark", False)
        for y in (42., 112., 182., 252.):
            box(f"Bed scale stripe_{name}", (x, y, -111.85), (305., 2.8, .3), "steel", False)
        label(name, x)

        if is_current:
            bumper = box("Channel bumper", (x, 277., -15.), (150., 18., 46.), "rubber")
            bumper.set_editor_property("tags", ["WaterBumper"])
        marker = spawn(unreal.TargetPoint, f"View_{name}", (x, -119., 0.), (0., -47., 90.))
        marker.set_editor_property("tags", [tag])
        if index == 0:
            spawn(unreal.PlayerStart, "Observation spawn", (x, -119., 92.), (0., -47., 90.))
        floating = spawn(float_class, f"Float_{name}", (x, 50., 28.), (8., -11., 0.))
        floating.set_editor_property("tags", [tag])
        floating.set_editor_property("mass_kg", mass)
        floating.set_editor_property("use_continuous_collision", True)
        floating.set_actor_scale3d(unreal.Vector(*(half / 50. for half in HULL_HALF)))
        body = floating.get_editor_property("body")
        if not body.set_static_mesh(cube):
            raise RuntimeError(f"Could not assign {name} test hull")
        body.set_material(0, finish[tint])
        buoyancy = floating.get_editor_property("buoyancy")
        buoyancy.set_editor_property("water", in_water)
        buoyancy.set_editor_property("hull_half_extent_cm", unreal.Vector(*HULL_HALF))

    sun = spawn(unreal.DirectionalLight, "Afternoon sun", (0., 0., 420.), (0., -51., 38.))
    direct = sun.get_component_by_class(unreal.DirectionalLightComponent)
    direct.set_mobility(unreal.ComponentMobility.MOVABLE)
    direct.set_intensity(43000.)
    direct.set_editor_property("atmosphere_sun_light", True)
    direct.set_editor_property("light_source_angle", 1.4)
    sky = spawn(unreal.SkyLight, "Captured skylight", (0., 0., 420.))
    ambient = sky.get_component_by_class(unreal.SkyLightComponent)
    ambient.set_mobility(unreal.ComponentMobility.MOVABLE)
    ambient.set_editor_property("real_time_capture", True)
    spawn(unreal.SkyAtmosphere, "Atmosphere", (0., 0., 0.))

    editor.set_level_viewport_camera_info(unreal.Vector(1100., -1070., 960.),
                                          unreal.Rotator(roll=0., pitch=-28., yaw=133.))
    if not levels.save_current_level() or not levels.load_level(MAP):
        raise RuntimeError("Could not save and reload the Unreal Water Lab")
    world = editor.get_editor_world()
    if world.get_world_settings().get_editor_property("default_game_mode") != mode:
        raise RuntimeError("Saved lab lost its game mode")
    placed = actor_tools.get_all_level_actors()
    floats = [item for item in placed if item.get_class() == float_class]
    if len(floats) != len(TANKS):
        raise RuntimeError("Saved lab is missing a test float")
    for floating in floats:
        basin = floating.get_editor_property("buoyancy").get_editor_property("water")
        if not basin or basin.get_editor_property("surface").get_material(0) != water_finish:
            raise RuntimeError("Saved float lost its basin or water finish")
    map_file = Path(unreal.Paths.project_content_dir()) / "Maps" / "WaterLab.umap"
    if not map_file.is_file():
        raise RuntimeError("Unreal did not write the native level")
    unreal.SystemLibrary.execute_console_command(world, "MAP CHECK")
    unreal.log(f"VP_WATER_AUTHOR: saved and reopened {MAP} with {len(floats)} floats and {len(placed)} actors")


author_water_lab()
