"""Rebuild the Castle Town ground material with a local-space landscape beyond the paint."""

import unreal as u


HORIZON_COLOR = """
struct Grass
{
    float Hash(float2 P)
    {
        float3 H = frac(float3(P.xyx) * .1031);
        H += dot(H, H.yzx + 33.33);
        return frac((H.x + H.y) * H.z);
    }

    float Sample(float2 P)
    {
        float2 Cell = floor(P);
        float2 F = frac(P);
        F = F * F * (3.0 - 2.0 * F);
        return lerp(lerp(Hash(Cell), Hash(Cell + float2(1, 0)), F.x),
                    lerp(Hash(Cell + float2(0, 1)), Hash(Cell + 1.0), F.x), F.y);
    }
};
Grass Noise;
float2 P = Local.xy;
float Dist = max(abs(P.x), abs(P.y));
float Field = Noise.Sample(P / 4400.0 + 1.73);
float Tufts = Noise.Sample(P / 770.0 - 5.26);
float Blend = smoothstep(HorizonStart, 14950.0, Dist + (Tufts - .5) * 90.0);
float Detail = 1.0 - smoothstep(25.0, 95.0, max(length(ddx(P)), length(ddy(P))));
float Grain = Noise.Sample(P / 108.0 + 7.24);
float3 Turf = lerp(float3(.077, .105, .042), float3(.142, .175, .073), Field);
Turf *= .86 + .24 * Tufts + (Grain - .5) * .27 * Detail;
return lerp(Paint, Turf, Blend);
"""


def prepare(ground, texture):
    edit = u.MaterialEditingLibrary
    edit.delete_all_material_expressions(ground)

    def node(cls, x, y):
        return edit.create_material_expression(ground, cls, x, y)

    sample = node(u.MaterialExpressionTextureSample, -580, 0)
    sample.set_editor_property("texture", texture)
    local = node(u.MaterialExpressionLocalPosition, -580, 230)
    start = node(u.MaterialExpressionScalarParameter, -580, 360)
    start.set_editor_property("parameter_name", "HorizonStartCm")
    start.set_editor_property("default_value", 13250.0)
    color = node(u.MaterialExpressionCustom, -260, 100)
    color.set_editor_property("code", HORIZON_COLOR)
    color.set_editor_property("output_type", u.CustomMaterialOutputType.CMOT_FLOAT3)
    inputs = []
    for name in ("Paint", "Local", "HorizonStart"):
        pin = u.CustomInput()
        pin.set_editor_property("input_name", name)
        inputs.append(pin)
    color.set_editor_property("inputs", inputs)
    for expression, output, pin in ((sample, "RGB", "Paint"), (local, "XY", "Local"), (start, "", "HorizonStart")):
        if not edit.connect_material_expressions(expression, output, color, pin):
            raise RuntimeError(f"Could not connect town ground input {pin}")
    if not edit.connect_material_property(color, "", u.MaterialProperty.MP_BASE_COLOR):
        raise RuntimeError("Could not connect the town ground color")
    rough = node(u.MaterialExpressionConstant, -260, 330)
    rough.set_editor_property("r", .93)
    if not edit.connect_material_property(rough, "", u.MaterialProperty.MP_ROUGHNESS):
        raise RuntimeError("Could not connect town ground roughness")
    errors = edit.recompile_material(ground)
    if errors:
        raise RuntimeError("Could not compile town ground: " + "\n".join(errors))
    if not u.EditorAssetLibrary.save_loaded_asset(ground, False):
        raise RuntimeError("Could not save town ground")
    u.log("Prepared continuous Castle Town ground")
