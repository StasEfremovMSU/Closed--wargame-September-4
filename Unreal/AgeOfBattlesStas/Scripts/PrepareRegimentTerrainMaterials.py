"""Generate the shared terrain, road, meadow and river materials for RegimentField.

Run via UnrealEditor-Cmd -run=pythonscript -script=<this file>.
"""

import unreal


DIRECTORY = "/Game/Battle/Materials/Terrain"
ASSETS = unreal.get_editor_subsystem(unreal.EditorAssetSubsystem)
TOOLS = unreal.AssetToolsHelpers.get_asset_tools()
EDITOR = unreal.MaterialEditingLibrary


GROUND_COLOR = """
float2 P = (World.xy - Origin.xy) * PatternScale;
float2 Cell = floor(P);
float2 Weight = frac(P);
Weight = Weight * Weight * (3.0 - 2.0 * Weight);
float4 X = Cell.x + float4(0.0, 1.0, 0.0, 1.0);
float4 Y = Cell.y + float4(0.0, 0.0, 1.0, 1.0);
float4 Seed = frac(X * 0.1031 + Y * 0.11369);
Seed *= Seed + 19.19;
float4 Shade = frac(Seed * (Seed + 4.77));
float Broad = lerp(lerp(Shade.x, Shade.y, Weight.x),
                   lerp(Shade.z, Shade.w, Weight.x), Weight.y);
float Slope = 1.0 - abs(Normal.z);
float Height = saturate((World.z - Origin.z) * 0.0011);
float Exposed = saturate(Broad * 0.74
                 + Relief * (Slope * 5.8 + Height * 0.39));
return lerp(Color, EarthTone, Exposed) * (0.93 + 0.14 * Broad);
"""

ROAD_SURFACE = """
struct FSoilNoise
{
    float Sample(float2 P)
    {
        float2 Cell = floor(P);
        float2 Blend = frac(P);
        Blend = Blend * Blend * (3.0 - 2.0 * Blend);
        float4 X = Cell.x + float4(0., 1., 0., 1.);
        float4 Y = Cell.y + float4(0., 0., 1., 1.);
        float4 Seed = frac(X * .1031 + Y * .11369 + .17);
        Seed *= Seed + 19.19;
        float4 Corners = frac(Seed * (Seed + 4.77));
        return lerp(lerp(Corners.x, Corners.y, Blend.x),
                    lerp(Corners.z, Corners.w, Blend.x), Blend.y) - .5;
    }

    float Filtered(float2 P, float Frequency, float Footprint)
    {
        return Sample(P * Frequency) * (1.0 - smoothstep(.33, 1.15, Footprint * Frequency));
    }
};
FSoilNoise Noise;
float2 XY = World.xy - Origin.xy;
float2 P = float2(dot(XY, float2(.813, .582)), dot(XY, float2(-.582, .813)));
float Footprint = max(length(ddx(P)), length(ddy(P)));
float Weathering = Noise.Filtered(P, .0045, Footprint);
float Clods = Noise.Filtered(P + float2(29, -71), .033, Footprint);
float Grit = Noise.Filtered(P + float2(-45, 93), .17, Footprint);
float Across = abs(UV.x * 2.0 - 1.0);
float BrokenEdge = Across + .16 * Weathering + .14 * Clods;
float Shoulder = smoothstep(.55, .91, BrokenEdge);
float TrackOffset = abs(Across - (.44 + .048 * Weathering + .024 * Clods));
float EdgeAA = fwidth(Across);
float Worn = 1.0 - smoothstep(.078, .22 + EdgeAA, TrackOffset);
float Rut = (1.0 - smoothstep(.025, .086 + EdgeAA, TrackOffset)) *
            (1.0 - smoothstep(.046, .20, EdgeAA));
float3 Dirt = Soil * float3(.68, .59, .48) *
    (1.0 + .44 * Weathering + .31 * Clods + .22 * Grit);
Dirt *= 1.0 - TrackDetail * (.24 * Worn + .15 * Rut) * (.90 + .25 * Weathering);
float GrassStrip = (1.0 - smoothstep(.025, .21, Across)) * (.29 + .34 * Weathering);
float3 Turf = Verge * (1.04 + .28 * Weathering + .20 * Clods + .10 * Grit);
float3 Color = lerp(Dirt, Turf, max(Shoulder, GrassStrip));
// The irregular world-space boundary fades to turf before the masked cut.
return float4(Color, 1.0 - smoothstep(.87, 1.03, BrokenEdge));
"""

MEADOW_WIND = """
float2 P = World.xy * .0031;
float Ripple = sin(Time * 2.41 + dot(P, float2(1.0, .72)) + Random * 3.8);
float Gust = sin(Time * .89 + dot(P, float2(.31, -.54)));
float3 Sway = float3(Ripple * 2.9 + Gust * 3.1, Ripple * 1.2 + Gust * 2.2, 0);
Sway *= saturate(UV.y) * saturate(UV.y);
float Phase = Time * 1.9 + Random * 6.28318;
float3 Hover = float3(sin(Phase) * 37.0, cos(Phase * 1.16) * 29.0, sin(Phase * 1.67) * 17.0);
float Flap = sin(Time * (33.0 + Random * 9.0) + Random * 10.0);
Hover.z += abs(UV.x * 2.0 - 1.0) * Flap * 6.0;
return lerp(Sway, Hover, Flight);
"""

MEADOW_COLOR = """
float BladeTip = smoothstep(.12, 1.0, UV.y);
float3 Blade = lerp(Color * .59, lerp(Color, Accent, .55 * HeadTint), BladeTip);
Blade *= .92 + .16 * UV.x;
float Head = smoothstep(.60, .98, UV.x) * HeadTint;
float3 Surface = lerp(Blade, Accent, Head);
Surface = lerp(Surface, lerp(Color, Accent, Head), Flight);
return Surface * (.86 + .24 * Random);
"""

RIVER_SURFACE = """
float2 Across = float2(-FlowDirection.y, FlowDirection.x);
float2 P = World.xy - Origin.xy;
float U = dot(P, Across);
float V = dot(P, FlowDirection.xy) - Time * Speed;
if (Breakup > .5)
{
    struct Current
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
    Current Water;
    float Flow = Water.Sample(float2(U * .0014, V * .00068) + 3.7);
    float Detail = Water.Sample(float2(U * .0079, V * .0032) + 9.1);
    float Broad = Water.Sample(float2(U * .00037, V * .00029) + 4.3);
    float Wave = U * .041 + V * .015 + (Flow - .5) * 16.0;
    float CrossWave = U * -.023 + V * .027 + (Detail - .5) * 9.0;
    float Ripples = .62 * sin(Wave) * (1.0 - smoothstep(.58, 2.1, fwidth(Wave))) +
                    .38 * sin(CrossWave) * (1.0 - smoothstep(.58, 2.1, fwidth(CrossWave)));
    float Luster = .19 + .27 * Broad + .19 * Flow + .12 * Ripples * smoothstep(.10, .80, Detail);
    return float4(lerp(Color, Sheen, Luster), lerp(.46, .33, saturate(Luster + .18 * Ripples)));
}
float Bend = sin(U * 0.014 + V * 0.0017);
float Swell = 0.5 + 0.5 * sin(V * 0.018 + U * 0.043 + Bend);
float Ripples = 0.5 + 0.5 * sin(U * 0.076 - V * 0.008 + Bend);
float Silver = smoothstep(0.75, 0.98, Swell * 0.72 + Ripples * 0.28);
return float4(lerp(Color, Sheen, Swell * 0.19 + Silver * 0.42),
              lerp(0.42, 0.25, Silver));
"""


def expression(material, cls, x, y, **properties):
    node = EDITOR.create_material_expression(material, cls, x, y)
    for name, value in properties.items():
        node.set_editor_property(name, value)
    return node


def vector(material, name, value, y):
    return expression(material, unreal.MaterialExpressionVectorParameter, -620, y,
                      parameter_name=name, default_value=unreal.LinearColor(*value, 1.0))


def scalar(material, name, value, y):
    return expression(material, unreal.MaterialExpressionScalarParameter, -620, y,
                      parameter_name=name, default_value=value)


def custom(material, code, output, nodes):
    inputs = []
    for name, _, _ in nodes:
        input_pin = unreal.CustomInput()
        input_pin.set_editor_property("input_name", name)
        inputs.append(input_pin)
    result = expression(material, unreal.MaterialExpressionCustom, -250, 0,
                        code=code, output_type=output, inputs=inputs)
    for name, source, output_name in nodes:
        if not EDITOR.connect_material_expressions(source, output_name, result, name):
            raise RuntimeError(f"Could not connect {name} on {material.get_name()}")
    return result


def connect(source, prop):
    if not EDITOR.connect_material_property(source, "", prop):
        raise RuntimeError(f"Could not connect {prop} on {source.get_outer().get_name()}")


def ground(material):
    value = custom(material, GROUND_COLOR, unreal.CustomMaterialOutputType.CMOT_FLOAT3, [
        ("World", expression(material, unreal.MaterialExpressionWorldPosition, -620, 0), "XYZ"),
        ("Normal", expression(material, unreal.MaterialExpressionVertexNormalWS, -620, 110), ""),
        ("Origin", vector(material, "BoardOrigin", (0., 0., 0.), 210), "RGB"),
        ("Color", vector(material, "Color", (.25, .29, .15), 345), "RGB"),
        ("EarthTone", vector(material, "EarthTone", (.33, .27, .17), 485), "RGB"),
        ("PatternScale", scalar(material, "PatternScale", .00064, 620), ""),
        ("Relief", scalar(material, "ReliefStrength", .65, 715), ""),
    ])
    connect(value, unreal.MaterialProperty.MP_BASE_COLOR)
    connect(scalar(material, "Roughness", .89, 820), unreal.MaterialProperty.MP_ROUGHNESS)
    connect(scalar(material, "Specular", .18, 920), unreal.MaterialProperty.MP_SPECULAR)


def road(material):
    material.set_editor_property("blend_mode", unreal.BlendMode.BLEND_MASKED)
    world = expression(material, unreal.MaterialExpressionWorldPosition, -620, 0)
    origin = vector(material, "BoardOrigin", (0., 0., 0.), 270)
    value = custom(material, ROAD_SURFACE, unreal.CustomMaterialOutputType.CMOT_FLOAT4, [
        ("World", world, "XYZ"),
        ("UV", expression(material, unreal.MaterialExpressionTextureCoordinate, -620, 150), ""),
        ("Origin", origin, "RGB"),
        ("Soil", vector(material, "RoadSoil", (.29, .24, .16), 410), "RGB"),
        ("Verge", vector(material, "RoadVerge", (.22, .26, .13), 550), "RGB"),
        ("TrackDetail", scalar(material, "RoadTrackDetail", .82, 650), ""),
    ])
    rgb = expression(material, unreal.MaterialExpressionComponentMask, 0, -25, r=True, g=True, b=True, a=False)
    alpha = expression(material, unreal.MaterialExpressionComponentMask, 0, 175, r=False, g=False, b=False, a=True)
    for mask in (rgb, alpha):
        if not EDITOR.connect_material_expressions(value, "", mask, ""):
            raise RuntimeError("Could not connect the road color and shoulder mask")
    connect(rgb, unreal.MaterialProperty.MP_BASE_COLOR)
    connect(alpha, unreal.MaterialProperty.MP_OPACITY_MASK)
    connect(scalar(material, "Roughness", .97, 730), unreal.MaterialProperty.MP_ROUGHNESS)
    connect(scalar(material, "Specular", .04, 830), unreal.MaterialProperty.MP_SPECULAR)


def meadow(material):
    material.set_editor_property("two_sided", True)
    uv = expression(material, unreal.MaterialExpressionTextureCoordinate, -640, 90)
    instance_random = expression(material, unreal.MaterialExpressionPerInstanceRandom, -640, 175)
    flight = scalar(material, "Flight", 0., 340)
    motion = custom(material, MEADOW_WIND, unreal.CustomMaterialOutputType.CMOT_FLOAT3, [
        ("World", expression(material, unreal.MaterialExpressionWorldPosition, -640, 0), "XYZ"),
        ("UV", uv, ""),
        ("Random", instance_random, ""),
        ("Time", expression(material, unreal.MaterialExpressionTime, -640, 260), ""),
        ("Flight", flight, ""),
    ])
    tint = custom(material, MEADOW_COLOR, unreal.CustomMaterialOutputType.CMOT_FLOAT3, [
        ("UV", uv, ""),
        ("Random", instance_random, ""),
        ("Color", vector(material, "Color", (.16, .21, .075), 420), "RGB"),
        ("Accent", vector(material, "Accent", (.48, .41, .21), 550), "RGB"),
        ("HeadTint", scalar(material, "HeadTint", 0., 670), ""),
        ("Flight", flight, ""),
    ])
    connect(motion, unreal.MaterialProperty.MP_WORLD_POSITION_OFFSET)
    connect(tint, unreal.MaterialProperty.MP_BASE_COLOR)
    connect(scalar(material, "Roughness", .94, 750), unreal.MaterialProperty.MP_ROUGHNESS)
    connect(scalar(material, "Specular", .11, 850), unreal.MaterialProperty.MP_SPECULAR)


def river(material):
    value = custom(material, RIVER_SURFACE, unreal.CustomMaterialOutputType.CMOT_FLOAT4, [
        ("World", expression(material, unreal.MaterialExpressionWorldPosition, -620, 0), "XYZ"),
        ("Origin", vector(material, "BoardOrigin", (0., 0., 0.), 110), "RGB"),
        ("Color", vector(material, "Color", (.05, .13, .17), 250), "RGB"),
        ("Sheen", vector(material, "Sheen", (.18, .35, .38), 395), "RGB"),
        ("FlowDirection", vector(material, "FlowDirection", (0., 1., 0.), 535), "RGB"),
        ("Time", expression(material, unreal.MaterialExpressionTime, -620, 680), ""),
        ("Speed", scalar(material, "Speed", 63., 785), ""),
        ("Breakup", scalar(material, "SurfaceBreakup", 0., 905), ""),
    ])
    rgb = expression(material, unreal.MaterialExpressionComponentMask, 0, -25, r=True, g=True, b=True)
    alpha = expression(material, unreal.MaterialExpressionComponentMask, 0, 175, a=True)
    for mask in (rgb, alpha):
        if not EDITOR.connect_material_expressions(value, "", mask, ""):
            raise RuntimeError("Could not split river color and roughness")
    connect(rgb, unreal.MaterialProperty.MP_BASE_COLOR)
    connect(alpha, unreal.MaterialProperty.MP_ROUGHNESS)


def prepare(name, build, base_color_code=None, *, rebuild=False):
    path = f"{DIRECTORY}/{name}"
    exists = ASSETS.does_asset_exist(path)
    if exists and not rebuild:
        if base_color_code is not None:
            material = ASSETS.load_asset(path)
            node = EDITOR.get_material_property_input_node(material, unreal.MaterialProperty.MP_BASE_COLOR)
            if not isinstance(node, unreal.MaterialExpressionCustom):
                raise RuntimeError(f"Expected the terrain color expression on {path}")
            if node.get_editor_property("code") != base_color_code:
                node.set_editor_property("code", base_color_code)
                compile_material(material)
                if not ASSETS.save_loaded_asset(material):
                    raise RuntimeError(f"Could not save {path}")
        return

    material = ASSETS.load_asset(path) if exists else TOOLS.create_asset(
        name, DIRECTORY, unreal.Material, unreal.MaterialFactoryNew())
    if not material:
        raise RuntimeError(f"Could not create {path}")
    if exists:
        EDITOR.delete_all_material_expressions(material)
    material.set_editor_property("blend_mode", unreal.BlendMode.BLEND_OPAQUE)
    material.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_DEFAULT_LIT)
    build(material)
    usage = unreal.MaterialUsage.MATUSAGE_INSTANCED_STATIC_MESHES
    EDITOR.set_base_material_usage(material, usage)
    if not EDITOR.has_material_usage(material, usage):
        raise RuntimeError(f"Could not enable instanced mesh usage on {path}")
    compile_material(material)
    if not ASSETS.save_loaded_asset(material):
        raise RuntimeError(f"Could not save {path}")
    unreal.log(f"Prepared battlefield material {path}")


def compile_material(material):
    errors = EDITOR.recompile_material(material)
    if errors:
        raise RuntimeError(f"Could not compile {material.get_name()}: " + "\n".join(errors))


if __name__ == "__main__":
    prepare("M_RegimentTerrain", ground, GROUND_COLOR)
    prepare("M_RegimentRiver", river, rebuild=True)
    prepare("M_RegimentRoad", road, rebuild=True)
    prepare("M_RegimentMeadow", meadow, rebuild=True)
