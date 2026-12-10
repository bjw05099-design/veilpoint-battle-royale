"""Build the shared local-space projection for packed linear surface textures."""

import unreal


def project_texture(graph, node, texture, sample_parameter, axis_scale, tile_cm):
    def connect(source, target, pin="", output=""):
        if not graph.connect_material_expressions(source, output, target, pin):
            raise RuntimeError(f"Could not wire local projection: {target.get_class().get_name()} {pin}")

    def mask(source, channels):
        result = node(unreal.MaterialExpressionComponentMask, **{channel: channel in channels for channel in "rgba"})
        connect(source, result)
        return result

    def binary(kind, left, right):
        result = node(kind)
        connect(left, result, "A")
        connect(right, result, "B")
        return result

    multiply = unreal.MaterialExpressionMultiply
    divide = unreal.MaterialExpressionDivide
    add = unreal.MaterialExpressionAdd
    scaled = node(multiply)
    connect(node(unreal.MaterialExpressionLocalPosition), scaled, "A")
    connect(axis_scale, scaled, "B", "RGB")
    position = binary(divide, scaled, tile_cm)

    normals = node(unreal.MaterialExpressionVertexInterpolator)
    connect(node(unreal.MaterialExpressionPreSkinnedNormal), normals)
    weights = node(unreal.MaterialExpressionAbs)
    connect(normals, weights)
    ones = node(unreal.MaterialExpressionConstant3Vector, constant=unreal.LinearColor(1., 1., 1., 1.))
    weights = binary(divide, weights, binary(unreal.MaterialExpressionDotProduct, weights, ones))

    layers = []
    for plane, axis in (("gb", "r"), ("rb", "g"), ("rg", "b")):
        sample = node(unreal.MaterialExpressionTextureSampleParameter2D, parameter_name=sample_parameter,
                      texture=texture, sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_MASKS)
        connect(mask(position, plane), sample)
        weighted = node(multiply)
        connect(sample, weighted, "A", "RGB")
        connect(mask(weights, axis), weighted, "B")
        layers.append(weighted)
    return binary(add, binary(add, layers[0], layers[1]), layers[2])
