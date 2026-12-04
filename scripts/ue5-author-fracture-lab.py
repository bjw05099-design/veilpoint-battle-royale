"""Author the Fracture Lab and bake its shard meshes with Unreal Geometry Script."""

import math

import unreal


MAP = "/Game/Maps/FractureLab"
ASSETS = "/Game/FractureLab"
PANEL_Z = 81.
THICKNESS_CM = 1.2
DENSITY_KG_PER_CM3 = .00119
CONTOUR = (
    (-60., -40.), (-29., -40.), (16., -40.), (60., -40.),
    (60., -13.), (60., 18.), (60., 40.), (19., 40.),
    (-21., 40.), (-60., 40.), (-60., 14.), (-60., -17.),
)
FRACTURE_ORIGIN = (8., -5.)
BENCHES = (("PanelLow", "LOW DROP", -208., 10.), ("PanelHigh", "HIGH DROP", 208., 78.))


def configure(obj, **values):
    for name, value in values.items():
        obj.set_editor_property(name, value)
    return obj


def save(asset):
    if not unreal.EditorAssetLibrary.save_loaded_asset(asset):
        raise RuntimeError(f"Could not save {asset.get_path_name()}")
    return asset


def material_asset(name, rgb, roughness, metallic=0., acrylic=False):
    editor = unreal.MaterialEditingLibrary
    tools = unreal.AssetToolsHelpers.get_asset_tools()
    asset = tools.create_asset("M_" + name, ASSETS, unreal.Material, unreal.MaterialFactoryNew())
    if not asset:
        raise RuntimeError(f"Could not create {name}")

    def expression(kind, x, y, **values):
        return configure(editor.create_material_expression(asset, kind, x, y), **values)

    def output(node, pin):
        if not editor.connect_material_property(node, "", pin):
            raise RuntimeError(f"Could not connect {pin} in {name}")

    def link(start, end, pin):
        if not editor.connect_material_expressions(start, "", end, pin):
            raise RuntimeError(f"Could not connect {pin} in {name}")

    tint = expression(unreal.MaterialExpressionConstant3Vector, -700, -90, constant=unreal.LinearColor(*rgb, 1.))
    if acrylic:
        configure(asset, blend_mode=unreal.BlendMode.BLEND_TRANSLUCENT,
                  translucency_lighting_mode=unreal.TranslucencyLightingMode.TLM_SURFACE_PER_PIXEL_LIGHTING)
        edge = expression(unreal.MaterialExpressionFresnel, -650, 300, exponent=4.5, base_reflect_fraction=.04)
        opacity = expression(unreal.MaterialExpressionLinearInterpolate, -320, 300, const_a=.22, const_b=.69)
        link(edge, opacity, "Alpha")
        output(opacity, unreal.MaterialProperty.MP_OPACITY)
        output(expression(unreal.MaterialExpressionConstant, -320, 177, r=.48), unreal.MaterialProperty.MP_SPECULAR)
        output(tint, unreal.MaterialProperty.MP_BASE_COLOR)
    else:
        grain = expression(unreal.MaterialExpressionNoise, -700, 190, scale=.19, levels=1, quality=1,
                           output_min=0., output_max=1.)
        modulation = expression(unreal.MaterialExpressionLinearInterpolate, -455, 170, const_a=.87, const_b=1.06)
        tone = expression(unreal.MaterialExpressionMultiply, -238, -10)
        link(grain, modulation, "Alpha")
        link(tint, tone, "A")
        link(modulation, tone, "B")
        output(tone, unreal.MaterialProperty.MP_BASE_COLOR)
    output(expression(unreal.MaterialExpressionConstant, -200, 90, r=roughness), unreal.MaterialProperty.MP_ROUGHNESS)
    output(expression(unreal.MaterialExpressionConstant, -200, 160, r=metallic), unreal.MaterialProperty.MP_METALLIC)
    editor.recompile_material(asset)
    return save(asset)


def bake_shards(material):
    assets = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
    create = unreal.GeometryScript_NewAssetUtils.create_new_static_mesh_asset_from_mesh
    convex = configure(unreal.GeometryScriptCollisionFromMeshOptions(),
                       method=unreal.GeometryScriptCollisionGenerationMethod.CONVEX_HULLS,
                       auto_detect_spheres=False, auto_detect_boxes=False, auto_detect_capsules=False,
                       simplify_hulls=False, min_thickness=THICKNESS_CM)
    options = configure(unreal.GeometryScriptCreateNewStaticMeshAssetOptions(), enable_collision=False)
    primitive = unreal.GeometryScriptPrimitiveOptions()
    pieces = []
    swept_area = 0.
    for index, first in enumerate(CONTOUR):
        second = CONTOUR[(index + 1) % len(CONTOUR)]
        origin = FRACTURE_ORIGIN
        triangle = (origin, first, second)
        area = .5 * ((first[0] - origin[0]) * (second[1] - origin[1]) -
                     (first[1] - origin[1]) * (second[0] - origin[0]))
        if area <= 0.:
            raise RuntimeError("The fracture contour must partition the panel into positive areas")
        swept_area += area
        centre = tuple(sum(v[axis] for v in triangle) / 3. for axis in range(2))
        # Small clearance around each piece prevents adjacent contact margins
        # from kicking the entire sheet apart at the swap.
        vertices = [unreal.Vector2D(.987 * (x - centre[0]), .987 * (y - centre[1])) for x, y in triangle]
        source = unreal.DynamicMesh()
        unreal.GeometryScript_Primitives.append_simple_extrude_polygon(
            source, primitive, unreal.Transform(), vertices, THICKNESS_CM, 0, True,
            unreal.GeometryScriptPrimitiveOriginMode.CENTER,
        )
        mesh, result = create(source, f"{ASSETS}/SM_PanelPiece_{index + 1:02d}", options)
        if not mesh:
            raise RuntimeError(f"Could not bake panel fragment {index + 1}: {result}")
        unreal.GeometryScript_Collision.set_static_mesh_collision_from_mesh(source, mesh, convex)
        mesh.set_material(0, material)
        bounds = mesh.get_bounding_box()
        hulls = assets.get_convex_collision_count(mesh)
        thickness = bounds.max.z - bounds.min.z
        if hulls != 1 or not math.isclose(thickness, THICKNESS_CM, abs_tol=.03):
            raise RuntimeError(f"{mesh.get_name()} has {hulls} convex hulls and is {thickness:.4f} cm thick")
        save(mesh)
        pieces.append(configure(unreal.VPPanelPiece(), mesh=mesh, centre_cm=unreal.Vector2D(*centre),
                                mass_kg=area * THICKNESS_CM * DENSITY_KG_PER_CM3))
    if not math.isclose(swept_area, 120. * 80.):
        raise RuntimeError("Fragment coverage differs from the intact pane footprint")
    return pieces


def author_lab():
    assets = unreal.EditorAssetLibrary
    levels = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    editor = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem)
    classes = {
        key: unreal.load_class(None, "/Script/Veilpoint." + name)
        for key, name in (("mode", "VPFractureLabMode"), ("panel", "VPBreakablePanel"), ("weight", "VPPanelDropWeight"))
    }
    cube = assets.load_asset("/Engine/BasicShapes/Cube")
    if not all(classes.values()) or not cube or not hasattr(unreal, "GeometryScript_NewAssetUtils"):
        raise RuntimeError("Fracture Lab requires the native Editor build and the Geometry Script editor plugin")
    if assets.does_asset_exist(MAP) or assets.does_directory_exist(ASSETS):
        raise RuntimeError("Author in a worktree without previously generated Fracture Lab assets")
    if not levels.new_level(MAP, False):
        raise RuntimeError("Could not create Fracture Lab")
    world = editor.get_editor_world()
    world.get_world_settings().set_editor_property("default_game_mode", classes["mode"])

    materials = {
        key: material_asset(key, colour, roughness, metallic, acrylic)
        for key, colour, roughness, metallic, acrylic in (
            ("Concrete", (.24, .247, .23), .76, 0., False),
            ("PaintedSteel", (.08, .13, .15), .42, .35, False),
            ("Liner", (.058, .063, .066), .86, 0., False),
            ("Ochre", (.62, .27, .047), .46, .05, False),
            ("Acrylic", (.22, .46, .51), .19, 0., True),
        )
    }
    physical = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
        "PM_PanelShard", ASSETS, unreal.PhysicalMaterial, unreal.PhysicalMaterialFactoryNew()
    )
    save(configure(physical, friction=.55, static_friction=.61, restitution=.06))
    pieces = bake_shards(materials["Acrylic"])

    def spawn(actor_class, label, coords, yaw=0., pitch=0.):
        actor = actors.spawn_actor_from_class(actor_class, unreal.Vector(*coords),
                                              unreal.Rotator(roll=0., pitch=pitch, yaw=yaw))
        if not actor:
            raise RuntimeError(f"Could not place {label}")
        actor.set_actor_label(label)
        return actor

    def block(label, coords, size, finish, solid=True):
        actor = spawn(unreal.StaticMeshActor, label, coords)
        mesh = actor.get_component_by_class(unreal.StaticMeshComponent)
        mesh.set_static_mesh(cube)
        actor.set_actor_scale3d(unreal.Vector(*(axis / 100. for axis in size)))
        mesh.set_editor_property("use_default_collision", False)
        mesh.set_collision_profile_name("BlockAll" if solid else "NoCollision")
        mesh.set_material(0, materials[finish])
        return actor

    block("Observation deck", (0., 50., -15.), (1120., 850., 30.), "Concrete")
    block("Rear shop wall", (0., 439., 148.), (1090., 28., 296.), "Concrete")
    block("Rear kickplate", (0., 419., 33.), (1080., 10., 66.), "PaintedSteel")
    for x in (-492., 0., 492.):
        block("Wall post", (x, 416., 131.), (25., 24., 262.), "PaintedSteel")
    for tag, title, x, drop_cm in BENCHES:
        block("Catch tray " + title, (x, 100., 8.), (156., 125., 16.), "Liner")
        for side in (-1., 1.):
            block("Bench frame " + title, (x + side * 65.4, 100., 76.), (10., 97., 12.), "PaintedSteel")
            block("Support post " + title, (x + side * 71., 143., 49.), (8., 8., 82.), "PaintedSteel")
            block("Catch tray rim " + title, (x + side * 77., 100., 18.), (5., 125., 7.), "PaintedSteel")
        block("Rear tray rim " + title, (x, 162., 18.), (150., 5., 7.), "PaintedSteel")
        block("Front tray rim " + title, (x, 38., 18.), (150., 5., 7.), "PaintedSteel")
        block("Viewing line " + title, (x, -53., .11), (170., 3.4, .22), "Ochre", False)

        panel = spawn(classes["panel"], "Pane " + title, (x, 100., PANEL_Z))
        configure(panel, tags=[tag], pieces=pieces, fragment_surface=physical)
        surface = panel.get_editor_property("intact_surface")
        surface.set_static_mesh(cube)
        surface.set_material(0, materials["Acrylic"])

        block("Release bracket " + title, (x - 11., 26., 48.), (7., 10., 96.), "PaintedSteel")
        button = block("Release control " + title, (x - 11., 23., 96.), (43., 9., 18.), "Ochre")
        button.set_editor_property("tags", [tag, "PanelRelease"])

        weight = spawn(classes["weight"], "Drop weight " + title, (x + 4., 95., PANEL_Z + .6 + 7. + drop_cm))
        configure(weight, tags=[tag], mass_kg=8., use_continuous_collision=True, surface_material=physical)
        weight.set_actor_scale3d(unreal.Vector(.16, .16, .14))
        body = weight.get_editor_property("body")
        body.set_static_mesh(cube)
        body.set_material(0, materials["Ochre"])

        view = spawn(unreal.TargetPoint, "View " + title, (x, -138., 0.), yaw=90., pitch=-18.)
        view.set_editor_property("tags", [tag])
        sign = spawn(unreal.TextRenderActor, "Sign " + title, (x, 405., 174.), yaw=-90.)
        render = sign.get_component_by_class(unreal.TextRenderComponent)
        render.set_text(title)
        render.set_horizontal_alignment(unreal.HorizTextAligment.EHTA_CENTER)
        render.set_world_size(34.)
        render.set_text_render_color(unreal.Color(219, 221, 206))
    spawn(unreal.PlayerStart, "Observation entrance", (BENCHES[0][2], -138., 92.), yaw=90., pitch=-18.)

    sunlight = spawn(unreal.DirectionalLight, "Yard sunlight", (0., 0., 395.), yaw=36., pitch=-52.)
    sun = sunlight.get_component_by_class(unreal.DirectionalLightComponent)
    sun.set_mobility(unreal.ComponentMobility.MOVABLE)
    sun.set_intensity(36000.)
    configure(sun, atmosphere_sun_light=True, light_source_angle=1.6)
    sky = spawn(unreal.SkyLight, "Yard skylight", (0., 0., 402.)).get_component_by_class(unreal.SkyLightComponent)
    sky.set_mobility(unreal.ComponentMobility.MOVABLE)
    sky.set_editor_property("real_time_capture", True)
    spawn(unreal.SkyAtmosphere, "Yard atmosphere", (0., 0., 0.))
    exposure = spawn(unreal.PostProcessVolume, "Fixed test exposure", (0., 0., 0.))
    exposure.set_editor_property("unbound", True)
    settings = exposure.get_editor_property("settings")
    configure(settings, override_auto_exposure_min_brightness=True, override_auto_exposure_max_brightness=True,
              auto_exposure_min_brightness=13., auto_exposure_max_brightness=13.)
    exposure.set_editor_property("settings", settings)

    editor.set_level_viewport_camera_info(unreal.Vector(740., -930., 680.),
                                          unreal.Rotator(roll=0., pitch=-26., yaw=128.))
    if not levels.save_current_level() or not levels.load_level(MAP):
        raise RuntimeError("Could not save and reopen Fracture Lab")
    saved_world = editor.get_editor_world()
    panes = [actor for actor in actors.get_all_level_actors() if actor.get_class() == classes["panel"]]
    if saved_world.get_world_settings().get_editor_property("default_game_mode") != classes["mode"] or len(panes) != 2:
        raise RuntimeError("Saved level lost its mode or a test pane")
    for panel in panes:
        authored = panel.get_editor_property("pieces")
        if len(authored) != 12 or not all(piece.get_editor_property("mesh") for piece in authored):
            raise RuntimeError("Saved pane lost its baked fragments")
    unreal.SystemLibrary.execute_console_command(saved_world, "MAP CHECK")
    unreal.log(f"VP_FRACTURE_AUTHOR: saved and reopened {MAP} with 2 benches and 12 reusable shards")


author_lab()
