"""Author original solid game-art furniture for the AKM prototype view."""

import hashlib
import json
import math
import sys
from pathlib import Path

import bmesh
import bpy
from mathutils import Vector


UNREAL_MESH = "SM_VPAKMLaminate"
UNREAL_BASE_COLOR = "T_VPAKMLaminateBaseColor"
UNREAL_ROUGHNESS = "T_VPAKMLaminateRoughness"
UNREAL_NORMAL = "T_VPAKMLaminateNormal"
TEXTURE_SIZE = (512, 128)
SIDE_U_MAX = .88


def file_receipt(path):
    return {"bytes": path.stat().st_size, "sha256": hashlib.sha256(path.read_bytes()).hexdigest()}


def save_laminate_image(output, name, pixels, *, linear=False):
    width, height = TEXTURE_SIZE
    image = bpy.data.images.new(name, width=width, height=height, alpha=False)
    if linear:
        image.colorspace_settings.name = "Non-Color"
    image.pixels.foreach_set(pixels)
    image.filepath_raw = str(output / f"{name}.png")
    image.file_format = "PNG"
    image.save()
    image.pack()
    image.filepath = "//" + Path(image.filepath).name
    return image


def tangent_normals(heights):
    width, height = TEXTURE_SIZE
    pixels = []
    for row in range(height):
        for col in range(width):
            if col / (width - 1) < SIDE_U_MAX:
                # The side texture wraps in V, with the last row duplicating the first.
                previous, following = (row - 1) % (height - 1), (row + 1) % (height - 1)
            else:
                previous, following = max(0, row - 1), min(height - 1, row + 1)
            left = heights[row * width + max(0, col - 1)]
            right = heights[row * width + min(width - 1, col + 1)]
            below = heights[previous * width + col]
            above = heights[following * width + col]
            x, y = .085 * (left - right), .085 * (below - above)
            length = math.sqrt(x * x + y * y + 1.)
            pixels.extend((.5 + .5 * x / length, .5 + .5 * y / length, .5 + .5 / length, 1.))
    return pixels


def laminate(output):
    width, height = TEXTURE_SIZE
    color_pixels = []
    roughness_pixels = []
    heights = []
    for row in range(height):
        v = row / (height - 1)
        for col in range(width):
            u = col / (width - 1)
            if u < SIDE_U_MAX:
                bend = .026 * math.sin(math.tau * (u * .85 + v * .5))
                layers = math.cos(math.tau * (v + bend) * 7.)
                grain = math.sin(math.tau * ((v + bend) * 37. + .25 * math.sin(math.tau * u)))
                pores = math.sin(math.tau * (u * 25. + v * 53.)) * math.sin(math.tau * (u * 13. - v * 82.))
                tone = .91 + .14 * layers + .057 * grain + .016 * pores
                # A full turn in V gives the same roughness on either side of the wrap seam.
                sheen_bend = .026 * math.sin(math.tau * (u * .85 + v))
                sheen = math.cos(math.tau * (v + sheen_bend) * 7.)
                grain_sheen = math.sin(math.tau * ((v + sheen_bend) * 37. + .25 * math.sin(math.tau * u)))
                roughness = .55 - .078 * sheen - .036 * grain_sheen + .02 * pores
                height_sample = .63 * grain_sheen + .22 * pores + .15 * sheen
            else:
                cross = (u - SIDE_U_MAX) / (1. - SIDE_U_MAX)
                layers = math.cos(math.tau * (v * 6. + .22 * (cross - .52) ** 2))
                grain = math.sin(math.tau * (v * 29. + cross * 9.))
                tone = .80 + .11 * layers + .04 * grain
                roughness = .63 - .057 * layers + .026 * grain
                height_sample = .54 * grain + .35 * layers
            color_pixels.extend((.265 * tone, .129 * tone, .061 * tone, 1.))
            roughness_pixels.extend((roughness, roughness, roughness, 1.))
            heights.append(height_sample)

    material = bpy.data.materials.new("VP Laminate Prototype")
    if material.node_tree is None:
        material.use_nodes = True
    shader = next(node for node in material.node_tree.nodes if node.type == "BSDF_PRINCIPLED")
    shader.inputs["Metallic"].default_value = 0.
    color = material.node_tree.nodes.new("ShaderNodeTexImage")
    color.image = save_laminate_image(output, UNREAL_BASE_COLOR, color_pixels)
    color.extension = "EXTEND"
    color.location = (-460, 80)
    roughness = material.node_tree.nodes.new("ShaderNodeTexImage")
    roughness.image = save_laminate_image(output, UNREAL_ROUGHNESS, roughness_pixels, linear=True)
    roughness.extension = "EXTEND"
    roughness.location = (-460, -220)
    channels = material.node_tree.nodes.new("ShaderNodeSeparateColor")
    channels.location = (-180, -220)
    normal = material.node_tree.nodes.new("ShaderNodeTexImage")
    normal.image = save_laminate_image(output, UNREAL_NORMAL, tangent_normals(heights), linear=True)
    normal.extension = "EXTEND"
    normal.location = (-460, -520)
    normal_map = material.node_tree.nodes.new("ShaderNodeNormalMap")
    normal_map.location = (-180, -520)
    material.node_tree.links.new(color.outputs["Color"], shader.inputs["Base Color"])
    material.node_tree.links.new(roughness.outputs["Color"], channels.inputs["Color"])
    material.node_tree.links.new(channels.outputs["Green"], shader.inputs["Roughness"])
    material.node_tree.links.new(normal.outputs["Color"], normal_map.inputs["Color"])
    material.node_tree.links.new(normal_map.outputs["Normal"], shader.inputs["Normal"])
    return material


def solid_profile(name, sections, material):
    """Build a closed render shell from artist-defined silhouettes in game space."""
    sides = 12
    vertices = []
    for x, z, half_width, half_height in sections:
        for side in range(sides):
            angle = math.tau * side / sides
            y = math.cos(angle)
            h = math.sin(angle)
            vertices.append((x, math.copysign(abs(y) ** .63, y) * half_width,
                             z + math.copysign(abs(h) ** .63, h) * half_height))
    faces = []
    for ring in range(len(sections) - 1):
        for side in range(sides):
            a, b = ring * sides + side, ring * sides + (side + 1) % sides
            faces.append((a, b, b + sides, a + sides))
    faces.extend((tuple(reversed(range(sides))), tuple(range(len(vertices) - sides, len(vertices)))))
    mesh = bpy.data.meshes.new(name)
    mesh.from_pydata(vertices, [], faces)
    uv = mesh.uv_layers.new(name="LaminateUV")
    side_faces = (len(sections) - 1) * sides
    start, end = sections[0][0], sections[-1][0]
    for polygon in mesh.polygons:
        cap = polygon.index >= side_faces
        polygon.use_smooth = not cap
        for loop in polygon.loop_indices:
            vertex = mesh.loops[loop].vertex_index
            distance = (mesh.vertices[vertex].co.x - start) / (end - start)
            side = vertex % sides
            if side == 0 and polygon.index % sides == sides - 1 and not cap:
                side = sides
            if cap:
                _, z, half_width, half_height = sections[0 if polygon.index == side_faces else -1]
                point = mesh.vertices[vertex].co
                uv.data[loop].uv = (.94 + .046 * point.y / half_width, .5 + .47 * (point.z - z) / half_height)
            else:
                uv.data[loop].uv = (.84 * distance, side / sides)

    check = bmesh.new()
    check.from_mesh(mesh)
    if any(not edge.is_manifold for edge in check.edges):
        raise RuntimeError(f"Open render shell: {name}")
    bmesh.ops.recalc_face_normals(check, faces=list(check.faces))
    check.to_mesh(mesh)
    check.free()
    mesh.update()
    obj = bpy.data.objects.new(name, mesh)
    bpy.context.collection.objects.link(obj)
    obj.data.materials.append(material)
    return obj


def aim(obj, target):
    obj.rotation_euler = (Vector(target) - obj.location).to_track_quat("-Z", "Y").to_euler()


def preview_scene():
    scene = bpy.context.scene
    scene.world = bpy.data.worlds.new("Equipment Review World")
    if scene.world.node_tree is None:
        scene.world.use_nodes = True
    background = next(node for node in scene.world.node_tree.nodes if node.type == "BACKGROUND")
    background.inputs["Color"].default_value = (.065, .080, .088, 1.)
    background.inputs["Strength"].default_value = .36
    camera_data = bpy.data.cameras.new("Equipment Review Camera")
    camera_data.type = "ORTHO"
    camera_data.ortho_scale = .88
    camera = bpy.data.objects.new(camera_data.name, camera_data)
    bpy.context.collection.objects.link(camera)
    camera.location = (.28, -.73, .32)
    aim(camera, (-.02, 0., -.01))
    scene.camera = camera
    lights = (
        ("Key", (-.24, -.37, .48), 28., .42, (1., .91, .81)),
        ("Fill", (.23, -.29, .09), 7., .32, (.79, .90, 1.)),
        ("Rim", (.25, .21, .36), 30., .36, (1., .96, .90)),
    )
    for name, location, energy, size, color in lights:
        data = bpy.data.lights.new(name, "AREA")
        data.energy, data.size, data.color = energy, size, color
        light = bpy.data.objects.new(name, data)
        bpy.context.collection.objects.link(light)
        light.location = location
        aim(light, (0., 0., 0.))
    scene.render.engine = "CYCLES"
    scene.cycles.samples = 24
    scene.cycles.use_denoising = True
    scene.render.resolution_x, scene.render.resolution_y = 960, 540
    scene.render.resolution_percentage = 100
    scene.render.image_settings.file_format = "PNG"
    return scene


def export_unreal_mesh(output, parts):
    # Keep the three independently editable pieces in the saved .blend. The
    # runtime pieces share a material and move with the same presentation pivot.
    bpy.context.view_layer.objects.active = parts[0]
    bpy.ops.object.join()
    mesh = bpy.context.object
    mesh.name = UNREAL_MESH
    mesh.data.name = UNREAL_MESH
    mesh.data.calc_loop_triangles()
    coordinates = [mesh.matrix_world @ vertex.co for vertex in mesh.data.vertices]
    bounds = [[round(edge(vertex[axis] for vertex in coordinates) * 100, 4) for axis in range(3)]
              for edge in (min, max)]
    fbx = output / f"{UNREAL_MESH}.fbx"
    bpy.ops.export_scene.fbx(filepath=str(fbx), use_selection=True, object_types={"MESH"},
                             axis_forward="-Y", axis_up="Z", apply_unit_scale=True,
                             mesh_smooth_type="FACE", use_triangles=True, bake_anim=False, add_leaf_bones=False)
    return {
        "schema": "veilpoint-equipment-unreal-source-v3",
        "boundsCm": bounds,
        "triangles": len(mesh.data.loop_triangles),
        "textureSize": TEXTURE_SIZE,
        "normalConvention": "tangent-positive-y",
        "files": {path.name: file_receipt(path) for path in (
            fbx, output / f"{UNREAL_BASE_COLOR}.png", output / f"{UNREAL_ROUGHNESS}.png", output / f"{UNREAL_NORMAL}.png")},
    }


def main():
    output = Path(sys.argv[sys.argv.index("--") + 1]).resolve()
    output.mkdir(parents=True, exist_ok=False)
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.context.scene.unit_settings.system = "METRIC"
    bpy.context.scene.unit_settings.scale_length = 1.
    material = laminate(output)
    # These curves live in the prototype's render space and are intentionally
    # solid exterior pieces for camera tests. They contain no mating features.
    parts = [
        solid_profile("VP_AKM_LaminateStock", (
            (-.320, -.021, .014, .022), (-.311, -.020, .024, .032),
            (-.277, -.018, .025, .032), (-.228, -.013, .023, .025),
            (-.172, -.006, .020, .018), (-.129, -.003, .019, .015),
            (-.113, -.003, .016, .014)), material),
        solid_profile("VP_AKM_LaminateForeEnd", (
            (.087, -.003, .014, .016), (.100, -.004, .023, .023),
            (.146, -.006, .026, .025), (.196, -.002, .024, .021),
            (.223, .002, .017, .013)), material),
        solid_profile("VP_AKM_LaminateUpper", (
            (.102, .051, .013, .007), (.118, .052, .019, .010),
            (.161, .053, .020, .011), (.195, .051, .017, .008),
            (.211, .050, .012, .006)), material),
    ]
    scene = preview_scene()
    for part in parts:
        part.select_set(True)
    bpy.context.view_layer.objects.active = parts[0]
    part_names = [part.name for part in parts]
    blend = output / "akm-laminate-visual.blend"
    glb = output / "akm-laminate-visual.glb"
    preview = output / "akm-laminate-preview.png"
    scene.render.filepath = "//" + preview.name
    bpy.ops.wm.save_as_mainfile(filepath=str(blend), compress=True)
    # MikkTSpace needs the end caps triangulated when exporting tangents.
    triangulation = [part.modifiers.new("Export triangulation", "TRIANGULATE") for part in parts]
    bpy.ops.export_scene.gltf(filepath=str(glb), export_format="GLB", use_selection=True,
                              export_apply=True, export_tangents=True)
    for part, modifier in zip(parts, triangulation, strict=True):
        part.modifiers.remove(modifier)
    bpy.ops.render.render(write_still=True)
    manifest = export_unreal_mesh(output, parts)
    manifest["blender"] = bpy.app.version_string
    (output / "unreal-source.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
    receipt = {
        "schema": "veilpoint-equipment-visual-draft-v1",
        "blender": bpy.app.version_string,
        "parts": part_names,
        "files": {file.name: file_receipt(file) for file in (blend, glb, preview)},
    }
    (output / "receipt.json").write_text(json.dumps(receipt, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
