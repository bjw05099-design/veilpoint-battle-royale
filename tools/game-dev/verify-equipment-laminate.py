"""Reopen the laminate Blender sources and round-trip their Unreal-bound FBX files."""

import hashlib
import json
import math
import sys
from array import array
from pathlib import Path

import bmesh
import bpy

MESH = "SM_VPAKMLaminate"
PIECES = {"VP_AKM_LaminateStock", "VP_AKM_LaminateForeEnd", "VP_AKM_LaminateUpper"}
MAPS = {"T_VPAKMLaminateBaseColor": "sRGB", "T_VPAKMLaminateRoughness": "Non-Color",
        "T_VPAKMLaminateNormal": "Non-Color"}


def texture_digest(image):
    samples = array("f", [0.]) * len(image.pixels)
    image.pixels.foreach_get(samples)
    pixels = bytes(round(value * 255) for value in samples)
    width = image.size[0]
    row_size = width * 4
    side_size = (int((width - 1) * .84) + 1) * 4
    last_row = len(pixels) - row_size
    assert pixels[:side_size] == pixels[last_row:last_row + side_size], f"Visible grain seam in {image.name}"
    return hashlib.sha256(pixels).hexdigest()


def surface_digest(mesh, points):
    texcoords = mesh.uv_layers.active.data
    triangles = []
    for triangle in mesh.loop_triangles:
        corners = []
        for index in triangle.loops:
            point = points[mesh.loops[index].vertex_index]
            values = (*point, *texcoords[index].uv)
            corners.append(tuple(round(value * 100_000) for value in values))
        triangles.append(tuple(sorted(corners)))
    return hashlib.sha256(str(sorted(triangles)).encode("ascii")).hexdigest()


def verify_source(directory):
    manifest = json.loads((directory / "unreal-source.json").read_text(encoding="utf-8"))
    assert manifest["schema"] == "veilpoint-equipment-unreal-source-v3"
    assert manifest["normalConvention"] == "tangent-positive-y"
    assert manifest["textureSize"] == [512, 128]
    assert manifest["triangles"] == 396
    assert set(manifest["files"]) == {f"{MESH}.fbx", *(f"{name}.png" for name in MAPS)}
    for filename, evidence in manifest["files"].items():
        data = (directory / filename).read_bytes()
        assert evidence == {"bytes": len(data), "sha256": hashlib.sha256(data).hexdigest()}, filename

    bpy.ops.wm.open_mainfile(filepath=str(directory / "akm-laminate-visual.blend"))
    pieces = {item.name for item in bpy.context.scene.objects if item.type == "MESH"}
    assert pieces == PIECES, pieces
    map_digests = {}
    for name, expected_space in MAPS.items():
        image = bpy.data.images[name]
        assert image.packed_file, name
        assert tuple(image.size) == tuple(manifest["textureSize"]), name
        assert image.colorspace_settings.name == expected_space, name
        exported = bpy.data.images.load(str(directory / f"{name}.png"), check_existing=False)
        exported.colorspace_settings.name = expected_space
        map_digests[name] = texture_digest(image)
        assert texture_digest(exported) == map_digests[name], f"{name} differs from the packed Blender texture"

    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.ops.import_scene.fbx(filepath=str(directory / f"{MESH}.fbx"))
    meshes = [item for item in bpy.context.scene.objects if item.type == "MESH"]
    assert len(meshes) == 1 and meshes[0].name == MESH, [item.name for item in meshes]
    obj = meshes[0]
    mesh = obj.data
    mesh.calc_loop_triangles()
    assert len(mesh.loop_triangles) == manifest["triangles"]
    assert len(mesh.uv_layers) == 1 and len(mesh.materials) == 1
    topo = bmesh.new()
    try:
        topo.from_mesh(mesh)
        assert all(edge.is_manifold for edge in topo.edges), "FBX contains an open surface"
    finally:
        topo.free()
    points = [obj.matrix_world @ vertex.co for vertex in mesh.vertices]
    bounds = [[round(edge(point[i] for point in points) * 100., 4) for i in range(3)] for edge in (min, max)]
    assert all(math.isclose(value, expected, abs_tol=.001)
               for edge, target in zip(bounds, manifest["boundsCm"], strict=True)
               for value, expected in zip(edge, target, strict=True)), bounds
    return {"mesh": MESH, "triangles": len(mesh.loop_triangles), "boundsCm": bounds,
            "uvChannels": len(mesh.uv_layers), "materialSlots": len(mesh.materials),
            "surfaceSha256": surface_digest(mesh, points), "decodedMapSha256": map_digests}


if __name__ == "__main__":
    tracked, generated = (Path(value).resolve() for value in sys.argv[sys.argv.index("--") + 1:])
    saved = verify_source(tracked)
    rebuilt = verify_source(generated)
    assert saved == rebuilt, (saved, rebuilt)
    report = {"schema": "veilpoint-equipment-source-roundtrip-v1", "blender": bpy.app.version_string,
              "trackedSource": saved, "generatedSource": rebuilt}
    (generated / "source-roundtrip.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(json.dumps(report))
