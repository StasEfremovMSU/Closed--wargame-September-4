"""Build the world-aligned Salt Pillars ground material via UnrealEditor-Cmd."""

import os
import sys

import unreal

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from PrepareRegimentTerrainMaterials import connect, custom, expression, prepare, scalar, vector


SALT_COLOR = """
struct FCrust
{
    float2 Hash(float2 P)
    {
        float3 V = frac(float3(P.xyx) * float3(.1031, .1030, .0973));
        V += dot(V, V.yzx + 33.33);
        return frac((V.xx + V.yz) * V.zy);
    }

    float Noise(float2 P)
    {
        float2 Cell = floor(P);
        float2 F = frac(P);
        F = F * F * (3.0 - 2.0 * F);
        return lerp(lerp(Hash(Cell).x, Hash(Cell + float2(1, 0)).x, F.x),
                    lerp(Hash(Cell + float2(0, 1)).x, Hash(Cell + 1.0).x, F.x), F.y);
    }
};

FCrust Surface;
float2 XY = World.xy - Origin.xy;
float Footprint = max(length(ddx(XY)), length(ddy(XY)));

// Old watercourses leave several metres of chalk crust between exposed soil beds.
float Warp = Surface.Noise(XY * .00029 + 19.0);
float2 Beds = XY * .00071 + (Warp - .5) * float2(2.7, -1.6);
float Basin = .76 * Surface.Noise(Beds) + .24 * Surface.Noise(XY * .0023 - 13.0);
float Salt = smoothstep(.34, .68, Basin);
float Coarse = Surface.Noise(XY * .0049 + 2.0);
float3 Sediment = lerp(float3(.197, .143, .106), float3(.392, .325, .237), Coarse);
float3 Chalk = lerp(float3(.48, .47, .422), float3(.71, .74, .70), Coarse);

// Jittered polygon plates break into narrow dirt fissures with a raised white rim.
float2 P = XY / 175.0 + (Coarse - .5) * float2(.23, -.28);
float2 Grid = floor(P);
float2 Within = frac(P);
float Closest = 10.0, Next = 10.0;
UNROLL
for (int Y = -1; Y <= 1; ++Y)
{
    UNROLL
    for (int X = -1; X <= 1; ++X)
    {
        float2 Cell = float2(X, Y);
        float2 Delta = Cell + .16 + .68 * Surface.Hash(Grid + Cell) - Within;
        float Distance = dot(Delta, Delta);
        Next = min(Next, max(Closest, Distance));
        Closest = min(Closest, Distance);
    }
}
float Edge = sqrt(Next) - sqrt(Closest);
float AA = max(.013, Footprint / 175.0);
float Crack = (1.0 - smoothstep(.016, .045 + AA, Edge)) * (1.0 - smoothstep(13.0, 58.0, Footprint));
float Rim = (1.0 - smoothstep(.046, .12 + AA, Edge)) * (1.0 - Crack);
float3 Color = lerp(Sediment, Chalk, Salt);
Color = lerp(Color, float3(.131, .103, .087), Crack * (.45 + .40 * Salt));
Color = lerp(Color, float3(.77, .77, .71), Rim * Salt * .40);

// Fine crystal grains disappear into the larger mineral patches as the camera pulls back.
float Grain = Surface.Noise(XY * .24);
float Detail = 1.0 - smoothstep(2.2, 8.0, Footprint);
Color *= 1.0 + Detail * (.33 * Grain - .16);
float CrystalPatch = smoothstep(.56, .86, Surface.Noise(XY * .018 + 37.0)) * Salt;
Color = lerp(Color, float3(.82, .87, .84), CrystalPatch * (.36 + .36 * Detail * Grain));
return Color;
"""


def build(material):
    color = custom(material, SALT_COLOR, unreal.CustomMaterialOutputType.CMOT_FLOAT3, [
        ("World", expression(material, unreal.MaterialExpressionWorldPosition, -620, 0), "XYZ"),
        ("Origin", vector(material, "BoardOrigin", (0.0, 0.0, 0.0), 180), "RGB"),
    ])
    connect(color, unreal.MaterialProperty.MP_BASE_COLOR)
    connect(scalar(material, "Roughness", .83, 370), unreal.MaterialProperty.MP_ROUGHNESS)
    connect(scalar(material, "Specular", .19, 540), unreal.MaterialProperty.MP_SPECULAR)


if __name__ == "__main__":
    prepare("M_RegimentSaltCrust", build, rebuild=True)
