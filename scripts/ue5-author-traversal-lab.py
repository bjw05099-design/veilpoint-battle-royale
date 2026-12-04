"""Author and reopen the development-only metric traversal course in Unreal."""

import hashlib
import json
import math
from pathlib import Path

import unreal

PACKAGE = "/Game/Maps/TraversalLab"
MODE = "/Script/Veilpoint.VPTraversalLabMode"
LEVEL_FINISHES = "/Game/Materials/TraversalLab"


def author_traversal_lab(configure_daylight, verify_saved_daylight, verify_collision_profile):
    assets = unreal.EditorAssetLibrary
    levels = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    editor = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem)
    mode = unreal.load_class(None, MODE)
    carrier_class = unreal.load_class(None, "/Script/Veilpoint.VPCargoPlatform")
    prop_class = unreal.load_class(None, "/Script/Veilpoint.VPPhysicsProp")
    cube = assets.load_asset("/Engine/BasicShapes/Cube")
    if not mode or not carrier_class or not prop_class or not cube:
        raise RuntimeError("Traversal lab requires the compiled native classes and engine cube")
    if assets.does_asset_exist(PACKAGE) or not levels.new_level(PACKAGE, False):
        raise RuntimeError("Traversal lab requires a fresh authoring checkout")

    editor.get_editor_world().get_world_settings().set_editor_property("default_game_mode", mode)
    material_paths = {"slab": "M_CH01_Paving", "wall": "M_CH01_Wall", "edge": "M_CH01_Metal",
                      "course": "M_CH01_ShelterTeal"}
    materials = {key: assets.load_asset("/Game/Materials/" + name) for key, name in material_paths.items()}
    if not all(materials.values()):
        raise RuntimeError("Traversal lab is missing the native civic finishes")

    def spawn(actor_class, centre, heading, name):
        actor = actors.spawn_actor_from_class(actor_class, unreal.Vector(*centre), heading)
        if not actor:
            raise RuntimeError("Failed to place traversal component " + name)
        actor.set_actor_label(name)
        return actor

    def physical(name, friction):
        if assets.does_asset_exist(LEVEL_FINISHES + "/" + name):
            raise RuntimeError("Existing traversal physical material " + name)
        result = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
            name, LEVEL_FINISHES, unreal.PhysicalMaterial, unreal.PhysicalMaterialFactoryNew())
        if not result:
            raise RuntimeError("Failed to author physical material " + name)
        result.set_editor_property("friction", friction)
        result.set_editor_property("static_friction", friction)
        result.set_editor_property("restitution", .05)
        if not assets.save_loaded_asset(result):
            raise RuntimeError("Failed to save physical material " + name)
        return result

    smooth = physical("PM_LabSmooth", .06)
    coarse = physical("PM_LabCoarse", .86)
    authored = {}

    def block(name, centre, dimensions, finish, heading=None, solid=True, surface=None, actor_class=None):
        actor = spawn(actor_class or unreal.StaticMeshActor, centre, heading or unreal.Rotator(), name)
        component = actor.get_component_by_class(unreal.StaticMeshComponent)
        component.set_editor_property("use_default_collision", False)
        component.set_editor_property("mobility", unreal.ComponentMobility.MOVABLE if actor_class else unreal.ComponentMobility.STATIC)
        if not component.set_static_mesh(cube):
            raise RuntimeError("Failed to set cube geometry for " + name)
        component.set_material(0, materials[finish])
        profile = ("PhysicsActor" if actor_class == prop_class else "BlockAllDynamic" if actor_class
                   else "BlockAll" if solid else "NoCollision")
        component.set_collision_profile_name(profile)
        actor.set_actor_scale3d(unreal.Vector(*(value / 100. for value in dimensions)))
        if surface:
            component.set_phys_material_override(surface)
        if actor_class is None:
            authored[name] = (solid, dimensions)
        return actor

    block("Lab_Foundation", (0, 0, -25), (4400, 2920, 50), "slab")
    block("Lab_ExteriorGrade", (0, 0, -94), (23600, 19600, 80), "wall", solid=False)
    for y in (-1460, 1460):
        block(f"Lab_Side_{y}", (0, y, 125), (4400, 28, 250), "wall")
        block(f"Lab_Side_Cap_{y}", (0, y, 260), (4400, 44, 20), "edge", solid=False)
    for x in (-2200, 2200):
        block(f"Lab_End_{x}", (x, 0, 125), (28, 2920, 250), "wall")
    for y in (-365, 365):
        block(f"Lab_LaneStripe_{y}", (-95, y, 1), (2680, 8, 2), "course", solid=False)
    for y in (-136, 136):
        block(f"Lab_CarrierTrack_{y}", (496, y, 1), (1200, 12, 2), "edge", solid=False)
    for x in range(-1450, 1551, 300):
        block(f"Lab_CentreTick_{x}", (x, 0, 1), (36, 10, 2), "edge", solid=False)

    # Keep the review fixtures in the west margin, clear of the traversal lanes.
    review_stations = {
        "LabEquipmentDaylight": (-1750., -990., 0.),
        "LabEquipmentShade": (-1750., -470., 0.),
        "LabEquipmentInterior": (-1780., 1040., 0.),
    }
    for tag, position in review_stations.items():
        marker = spawn(unreal.TargetPoint, position, unreal.Rotator(), tag)
        marker.set_editor_property("tags", [tag])
    block("Lab_EquipmentCanopy", (-1810., -450., 304.), (500., 440., 18.), "wall")
    for y in (-650., -250.):
        block(f"Lab_EquipmentCanopyPost_{y}", (-2010., y, 148.), (24., 24., 296.), "wall")
    block("Lab_EquipmentRoomRoof", (-1780., 1040., 289.), (560., 440., 18.), "wall")
    block("Lab_EquipmentRoomRear", (-2052., 1040., 140.), (16., 440., 280.), "wall")
    block("Lab_EquipmentRoomFront", (-1508., 1040., 140.), (16., 440., 280.), "wall")
    block("Lab_EquipmentRoomSide", (-1780., 1252., 140.), (528., 16., 280.), "wall")
    for x in (-1986., -1574.):
        block(f"Lab_EquipmentRoomEntry_{x}", (x, 828., 140.), (116., 16., 280.), "wall")
    fixture = spawn(unreal.PointLight, (-1630., 1100., 250.), unreal.Rotator(), "Lab_EquipmentRoomLight")
    light = fixture.get_component_by_class(unreal.PointLightComponent)
    light.set_mobility(unreal.ComponentMobility.MOVABLE)
    light.set_editor_property("intensity_units", unreal.LightUnits.LUMENS)
    light.set_intensity(1900.)
    light.set_attenuation_radius(500.)

    # The two routes finish at equal height using distinct collision geometry.
    stairs_y, ramp_y = -635., 635.
    for step in range(1, 8):
        height = 16. * step
        block(f"Lab_Stair_{step}", (-570. + (step - .5) * 44., stairs_y, height * .5),
              (44., 380., height), "course" if step % 2 else "wall")
    block("Lab_StairLanding", (114., stairs_y, 56.), (752., 380., 112.), "wall")
    low_x, high_x, rise, thickness = -720., 80., 112., 24.
    rad = math.atan2(rise, high_x - low_x)
    block("Lab_Ramp", ((low_x + high_x) * .5 + math.sin(rad) * thickness * .5,
                       ramp_y, rise * .5 - math.cos(rad) * thickness * .5),
          (math.hypot(high_x - low_x, rise), 380., thickness), "course",
          heading=unreal.Rotator(pitch=math.degrees(rad)))
    block("Lab_RampLanding", (285., ramp_y, 56.), (410., 380., 112.), "wall")

    for name, x, y, z, yaw, pitch in (("LabStairStart", -1000, stairs_y, 0, 0, 0),
                                      ("LabStairEnd", 340, stairs_y, 112, 0, 0),
                                      ("LabRampStart", -1000, ramp_y, 0, 0, 0),
                                      ("LabRampEnd", 340, ramp_y, 112, 0, 0),
                                      ("LabCarrierDock", -197, 0, 120, 0, 0),
                                      ("LabCrateStation", 970, -905, 22, -90, -39)):
        marker = spawn(unreal.TargetPoint, (x, y, z), unreal.Rotator(yaw=yaw, pitch=pitch), name)
        marker.set_editor_property("tags", [name])

    for step in range(1, 7):
        height = 20. * step
        block(f"Lab_BoardingStep_{step}", (-455. + (step - .5) * 45., 0., height * .5),
              (45., 240., height), "wall")
    block("Lab_WestDock", (-154., 0., 60.), (62., 240., 120.), "wall")
    block("Lab_EastDock", (1315., 0., 60.), (390., 240., 120.), "wall")
    block("Lab_LowClearanceRoof", (1680., -310., 116.), (280., 245., 28.), "edge")
    for y in (-447., -173.):
        block(f"Lab_LowClearancePier_{y}", (1680., y, 66.), (280., 32., 132.), "wall")
    clearance_start = spawn(unreal.TargetPoint, (1360., -310., 0.), unreal.Rotator(), "LabLowClearanceStart")
    clearance_start.set_editor_property("tags", ["LabLowClearanceStart"])
    clearance_end = spawn(unreal.TargetPoint, (1990., -310., 0.), unreal.Rotator(), "LabLowClearanceEnd")
    clearance_end.set_editor_property("tags", ["LabLowClearanceEnd"])
    platform = block("Lab_Carrier", (0., 0., 100.), (230., 240., 40.), "course", actor_class=carrier_class)
    platform.set_editor_property("travel_cm", 990.)
    platform.set_editor_property("cruise_speed_cm_per_second", 180.)
    platform.set_editor_property("hold_seconds", 2.)

    for y, surface, finish in ((-1050., smooth, "wall"), (1050., coarse, "course")):
        block(f"Lab_PracticePad_{y}", (1350., y, 11.), (1160., 440., 22.), finish, surface=surface)
        block(f"Lab_PracticeStop_{y}", (1930., y, 73.), (24., 440., 130.), "edge")
        for i, mass in enumerate((12., 38.)):
            prop = block(f"Lab_Props_{y}_{i}", (970. + 270. * i, y, 54.), (66., 56., 60.),
                         "edge" if i else "wall", actor_class=prop_class)
            prop.set_editor_property("mass_kg", mass)
            prop.set_editor_property("surface_material", surface)
            prop.set_editor_property("use_continuous_collision", True)
            kind = ("LabLight" if i == 0 else "LabHeavy") + ("Smooth" if y < 0. else "Coarse")
            prop.set_editor_property("tags", [kind])

    for title, x, y, height in (("STAIRS", -565., stairs_y, 214.), ("RAMP", -665., ramp_y, 214.),
                                ("CARRIER", -165., 0., 270.), ("SMOOTH", 820., -1050., 206.),
                                ("COARSE", 820., 1050., 206.)):
        actor = spawn(unreal.TextRenderActor, (x, y, height), unreal.Rotator(yaw=180.), f"Lab_Sign_{title}")
        sign = actor.get_component_by_class(unreal.TextRenderComponent)
        sign.set_text(title)
        sign.set_world_size(33.)
        sign.set_horizontal_alignment(unreal.HorizTextAligment.EHTA_CENTER)
        sign.set_text_render_color(unreal.Color(231, 243, 238, 255))

    spawn(unreal.PlayerStart, (-1650., 0., 99.), unreal.Rotator(), "Lab_Spawn")
    sun = spawn(unreal.DirectionalLight, (0, 0, 0), unreal.Rotator(pitch=-48., yaw=-36.), "Lab_Sun")
    sky = spawn(unreal.SkyLight, (0, 0, 0), unreal.Rotator(), "Lab_Sky")
    atmosphere = spawn(unreal.SkyAtmosphere, (0, 0, 0), unreal.Rotator(), "Lab_Atmosphere")
    configure_daylight(sun, sky, atmosphere)
    if not levels.save_current_level() or not levels.load_level(PACKAGE):
        raise RuntimeError("Traversal lab could not save and reload its Unreal level")
    if editor.get_editor_world().get_world_settings().get_editor_property("default_game_mode") != mode:
        raise RuntimeError("Saved traversal level lost its game mode")
    reloaded = {actor.get_actor_label(): actor for actor in actors.get_all_level_actors()}
    for tag, position in review_stations.items():
        marker = reloaded[tag]
        if not marker.actor_has_tag(tag) or marker.get_actor_location() != unreal.Vector(*position):
            raise RuntimeError("Equipment review camera marker changed after reload: " + tag)
    saved_light = reloaded["Lab_EquipmentRoomLight"].get_component_by_class(unreal.PointLightComponent)
    if saved_light.get_editor_property("intensity") != 1900.:
        raise RuntimeError("Equipment review interior light changed after reload")
    for name, (solid, dimensions) in authored.items():
        actor = reloaded[name]
        component = actor.get_component_by_class(unreal.StaticMeshComponent)
        verify_collision_profile(component, solid)
        scale = actor.get_actor_scale3d()
        if any(abs(axis * 100. - size) > .001 for axis, size in zip((scale.x, scale.y, scale.z), dimensions, strict=True)):
            raise RuntimeError("Traversal geometry scale changed after reload: " + name)
    if reloaded["Lab_Carrier"].get_editor_property("travel_cm") != 990.:
        raise RuntimeError("Saved traversal carrier lost its travel setting")
    props = [actor for actor in reloaded.values() if actor.get_class() == prop_class]
    if sorted(actor.get_editor_property("mass_kg") for actor in props) != [12., 12., 38., 38.]:
        raise RuntimeError("Saved traversal props lost their physical settings")
    content = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_content_dir()))
    binary = (content / "Maps" / "TraversalLab.umap").read_bytes()
    receipt = {"schema": "veilpoint-native-traversal-lab-v1", "map": PACKAGE, "gameMode": MODE,
               "staticFixtures": len(authored), "movingProps": len(props), "carrierTravelCm": 990,
               "mapBytes": len(binary), "mapSha256": hashlib.sha256(binary).hexdigest(),
               "daylight": verify_saved_daylight(list(reloaded.values())), "savedReloadVerified": True}
    saved = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_saved_dir())) / "Veilpoint"
    saved.mkdir(parents=True, exist_ok=True)
    (saved / "traversal-lab-receipt.json").write_text(json.dumps(receipt, indent=2) + "\n", encoding="utf-8")
    unreal.log("VEILPOINT: authored and reopened development-only traversal lab")
