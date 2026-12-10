"""Capture the authored first-person materials on fixed Unreal review swatches."""

import hashlib
import json
import runpy
import struct
import tempfile
from pathlib import Path

import unreal


WIDTH, HEIGHT = 1280, 720
CAMERA_POSITION = (-100., 0., 22.)
CAMERA_ROTATION = (0., -5., 0.)
CAMERA_FOV = 50.
EXPOSURE = 2.
LIGHT_POSITIONS = ((-76., 23., 70.), (-67., -66., 9.))
LIGHTING = {"soft-key": (18., 5.), "side-light": (5., 16.), "dim": (4., 2.)}
REVIEW_CONTENT = "/Game/EquipmentSurfaceReview"


def constant_reference(graph, assets, tools, name, finish):
    name = f"M_ReviewFlat{name}"
    path = f"{REVIEW_CONTENT}/{name}"
    material = assets.load_asset(path) if assets.does_asset_exist(path) else None
    material = material or tools.create_asset(name, REVIEW_CONTENT, unreal.Material, unreal.MaterialFactoryNew())
    if not isinstance(material, unreal.Material):
        raise RuntimeError(f"Could not create swatch reference material: {path}")
    graph.delete_all_material_expressions(material)
    color, roughness, metallic = finish
    tint = graph.create_material_expression(material, unreal.MaterialExpressionConstant3Vector)
    tint.set_editor_property("constant", unreal.LinearColor(*color, 1.))
    outputs = [(tint, unreal.MaterialProperty.MP_BASE_COLOR)]
    for prop, value in ((unreal.MaterialProperty.MP_ROUGHNESS, roughness), (unreal.MaterialProperty.MP_METALLIC, metallic)):
        scalar = graph.create_material_expression(material, unreal.MaterialExpressionConstant)
        scalar.set_editor_property("r", value)
        outputs.append((scalar, prop))
    if not all(graph.connect_material_property(node, "", prop) for node, prop in outputs):
        raise RuntimeError(f"Could not wire swatch reference material: {path}")
    graph.recompile_material(material)
    return material


def create_scene(actors, assets, finishes):
    box = assets.load_asset("/Engine/BasicShapes/Cube")
    cylinder = assets.load_asset("/Engine/BasicShapes/Cylinder")
    surfaces = []
    for y, materials in zip((-22., 22.), finishes, strict=True):
        for z, shape, scale in ((2., box, (.20, .30, .16)), (24., cylinder, (.11, .11, .23))):
            actor = actors.spawn_actor_from_class(unreal.StaticMeshActor, unreal.Vector(0., y, z))
            axis_scale = unreal.Vector(*scale)
            actor.set_actor_scale3d(axis_scale)
            mesh = actor.static_mesh_component
            mesh.set_static_mesh(shape)
            mesh.set_custom_primitive_data_vector3(0, axis_scale)
            surfaces.append((mesh, materials))

    lights = []
    for position in LIGHT_POSITIONS:
        actor = actors.spawn_actor_from_class(unreal.PointLight, unreal.Vector(*position))
        light = actor.point_light_component
        light.set_mobility(unreal.ComponentMobility.MOVABLE)
        light.set_editor_property("intensity_units", unreal.LightUnits.CANDELAS)
        light.set_source_radius(9.)
        lights.append(light)

    exposure = actors.spawn_actor_from_class(unreal.PostProcessVolume, unreal.Vector(0., 0., 0.))
    exposure.set_editor_property("unbound", True)
    settings = exposure.get_editor_property("settings")
    for field in ("auto_exposure_min_brightness", "auto_exposure_max_brightness"):
        settings.set_editor_property(f"override_{field}", True)
        settings.set_editor_property(field, EXPOSURE)
    exposure.set_editor_property("settings", settings)
    return surfaces, lights


def read_capture(image):
    data = image.read_bytes()
    if (len(data) < 24 or data[:8] != b"\x89PNG\r\n\x1a\n" or data[12:16] != b"IHDR"
            or struct.unpack(">II", data[16:24]) != (WIDTH, HEIGHT)):
        raise RuntimeError(f"Unreal did not export a {WIDTH} x {HEIGHT} PNG: {image}")
    return {"image": image.name, "sha256": hashlib.sha256(data).hexdigest()}


def review_equipment_surfaces():
    editor_files = unreal.EditorLoadingAndSavingUtils
    if editor_files.get_dirty_map_packages():
        raise RuntimeError("Open a clean editor session to preserve the current map edits")
    root = Path(__file__).resolve().parents[2]
    recipe = runpy.run_path(str(root / "scripts" / "ue5-author-equipment-finishes.py"))
    assets = unreal.EditorAssetLibrary
    graph = unreal.MaterialEditingLibrary
    tools = unreal.AssetToolsHelpers.get_asset_tools()
    materials_dir = recipe["DIRECTORY"]
    texture = assets.load_asset(f"{materials_dir}/T_VPEquipmentSurface")
    if not isinstance(texture, unreal.Texture2D):
        raise RuntimeError("Author the equipment surface texture before running the review")

    profiles = {}
    for name in ("Metal", "Polymer"):
        material_name = f"M_VPEquipment{name}"
        material = assets.load_asset(f"{materials_dir}/{material_name}")
        if (not isinstance(material, unreal.Material)
                or graph.get_material_default_texture_parameter_value(material, unreal.Name("EquipmentSurface")) != texture):
            raise RuntimeError(f"Expected the authored equipment texture on {material_name}")
        flat = constant_reference(graph, assets, tools, name, recipe["FINISHES"][material_name])
        profiles[name] = {"flat": flat, "authored": material}

    if not editor_files.new_blank_map(False):
        raise RuntimeError("Could not open the transient equipment swatch level")
    actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    surfaces, lights = create_scene(actors, assets, list(profiles.values()))
    capture_actor = actors.spawn_actor_from_class(unreal.SceneCapture2D, unreal.Vector(*CAMERA_POSITION),
                                                  unreal.Rotator(*CAMERA_ROTATION))
    capture = capture_actor.get_editor_property("capture_component2d")
    render = unreal.RenderingLibrary
    target = render.create_render_target2d(capture_actor, WIDTH, HEIGHT, unreal.TextureRenderTargetFormat.RTF_RGBA8)
    capture.set_editor_property("texture_target", target)
    capture.set_editor_property("capture_source", unreal.SceneCaptureSource.SCS_FINAL_COLOR_LDR)
    capture.set_editor_property("fov_angle", CAMERA_FOV)
    capture.set_editor_property("capture_every_frame", False)
    capture.set_editor_property("capture_on_movement", False)

    output_root = Path(unreal.Paths.project_saved_dir()).resolve() / "Automation" / "EquipmentSurfaceReview"
    output_root.mkdir(parents=True, exist_ok=True)
    output = Path(tempfile.mkdtemp(prefix="review-", dir=output_root))
    images = {}
    for lighting, intensity in LIGHTING.items():
        for light, power in zip(lights, intensity, strict=True):
            light.set_intensity(power)
        images[lighting] = {}
        for finish in ("flat", "authored"):
            for mesh, materials in surfaces:
                mesh.set_material(0, materials[finish])
            # Finish the shaders requested by the bound mesh materials before GPU readback.
            unreal.AutomationLibrary.finish_loading_before_screenshot()
            capture.capture_scene()
            filename = f"{lighting}-{finish}.png"
            render.export_render_target(capture_actor, target, str(output), filename)
            images[lighting][finish] = read_capture(output / filename)

    statistics = {}
    for name, materials in profiles.items():
        statistics[name] = {}
        for finish, material in materials.items():
            compiled = graph.get_statistics(material)
            statistics[name][finish] = {field: compiled.get_editor_property(field) for field in (
                "num_pixel_shader_instructions", "num_vertex_shader_instructions", "num_pixel_texture_samples")}
            if statistics[name][finish]["num_pixel_shader_instructions"] <= 0:
                raise RuntimeError(f"The Editor did not compile {material.get_path_name()}")

    report = {"schema": "veilpoint-equipment-surface-review-v1", "engine": unreal.SystemLibrary.get_engine_version(),
              "size": [WIDTH, HEIGHT], "cameraPositionCm": CAMERA_POSITION, "cameraRotator": CAMERA_ROTATION,
              "cameraFovDegrees": CAMERA_FOV, "exposure": EXPOSURE, "lightPositionsCm": LIGHT_POSITIONS,
              "lightIntensitiesCd": LIGHTING, "captures": images, "shaderStatistics": statistics}
    (output / "review.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    unreal.log(f"[VEILPOINT] Equipment surface review saved: {output}")


if __name__ == "__main__":
    review_equipment_surfaces()
