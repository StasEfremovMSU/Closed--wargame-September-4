"""Shared river shading for the battlefield survey materials."""

import unreal

from PrepareRegimentTerrainMaterials import expression, scalar, vector


RIVER_LAYER = """
float RiverEdge = 1000000.0;
float RiverBankWidth = 0.0;
float RiverDepth = 0.0;
float Along = Map.y;
float Across = Map.x;
float Ford = 0.0;
float Reach = 1.0;
if (StreamHalfWidth > 0.0 && abs(Map.x) < StreamHalfWidth * 2.4)
{
    float3 FordDistance = abs(Along - StreamFordCenters);
    float3 FordRange = max(StreamFordHalfWidths, 1.0);
    float3 Shoals = (1.0 - smoothstep(FordRange * .24, FordRange, FordDistance)) *
                    step(2.0, StreamFordHalfWidths);
    Ford = max(Shoals.x, max(Shoals.y, Shoals.z));
    float Variation = sin(Along * .0011 + .9) * .64 + sin(Along * .0027 + 1.2) * .23;
    float Half = StreamHalfWidth * (.47 + .14 * Variation + .09 * Ford);
    float Turns = .65 * sin(Along * .00105 + .3) + .27 * sin(Along * .00029 + 1.1) +
                  .08 * sin(Along * .0035);
    float Center = (StreamHalfWidth * .92 - Half) * Turns * (1.0 - .78 * Ford);
    float BankBreaks = sin(Along * .0093 + .8 * sin(Along * .0023)) * (.6 - .4 * Ford);
    float Shore = Half + StreamHalfWidth * .045 * BankBreaks;
    RiverEdge = abs(Map.x - Center) - Shore;
    RiverBankWidth = (.21 + .21 * Variation + .23 * Ford) * StreamHalfWidth + 42.0;
    RiverDepth = smoothstep(0.0, Shore * .76, -RiverEdge);
    Reach = 1.0 - smoothstep(.16, .43, Outside.y);
}
else if (StreamRegionInfo.x > .5 && all(Map >= StreamRegionExtent.xy - 700.0) &&
         all(Map <= StreamRegionExtent.zw + 700.0))
{
    float4 Bounds[8] = { StreamRegion0, StreamRegion1, StreamRegion2, StreamRegion3,
                         StreamRegion4, StreamRegion5, StreamRegion6, StreamRegion7 };
    float4 Junctions[8] = { StreamBanks0, StreamBanks1, StreamBanks2, StreamBanks3,
                            StreamBanks4, StreamBanks5, StreamBanks6, StreamBanks7 };
    [loop] for (int Index = 0; Index < (int)StreamRegionInfo.x; ++Index)
    {
        float4 Region = Bounds[Index];
        if (any(Map < Region.xy - 700.0) || any(Map > Region.zw + 700.0))
            continue;
        uint Bit = 1u << Index;
        bool AlongX = ((uint)StreamRegionInfo.y & Bit) != 0u;
        bool IsFord = ((uint)StreamRegionInfo.z & Bit) != 0u;
        float2 Mid = (Region.xy + Region.zw) * .5;
        float2 Half = (Region.zw - Region.xy) * .5;
        float2 Local = Map - Mid;
        float S = AlongX ? Map.x : Map.y;
        float T = AlongX ? Map.y : Map.x;
        float AlongHalf = AlongX ? Half.x : Half.y;
        float LocalS = AlongX ? Local.x : Local.y;
        float AlongT = smoothstep(-AlongHalf, AlongHalf, LocalS);
        float4 Joined = Junctions[Index];
        float2 Banks = lerp(Joined.xy, Joined.zw, AlongT);
        float AcrossHalf = max(24.0, (Banks.y - Banks.x) * .5);
        float LocalT = T - (Banks.x + Banks.y) * .5;
        float EndBlend = 1.0 - smoothstep(.76, 1.0, abs(LocalS) / max(1.0, AlongHalf));
        float Bend = clamp(AcrossHalf * .19, 12.0, 360.0) *
                     (.74 * sin(S * .00086 + Mid.x * .000013) + .26 * sin(S * .0023 + .4));
        float ShoreNoise = clamp(AcrossHalf * .084, 10.0, 130.0) *
                           sin(S * .0032 + .6 * sin(S * .0015));
        float Join = clamp(AcrossHalf * .19, 28.0, 145.0);
        float BankEdge = abs(LocalT - Bend * EndBlend) - (AcrossHalf + ShoreNoise * EndBlend);
        float LongEdge = abs(LocalS) - (AlongHalf + Join);
        float2 Box = float2(LongEdge, BankEdge);
        float Edge = length(max(Box, 0.0)) + min(max(Box.x, Box.y), 0.0);
        float Depth = smoothstep(0.0, clamp(AcrossHalf * .71, 72.0, 650.0), -BankEdge);
        RiverDepth = max(RiverDepth, Depth * (1.0 - smoothstep(-Join, Join, LongEdge)));
        if (Edge < RiverEdge)
        {
            Along = S;
            Across = T;
            RiverBankWidth = clamp(AcrossHalf * .26, 80.0, 370.0);
        }
        // Soften joins between neighbouring sections without removing the natural width changes.
        float Seam = max(Join - abs(Edge - RiverEdge), 0.0) / Join;
        RiverEdge = min(RiverEdge, Edge) - .25 * Join * Seam * Seam;
        if (IsFord)
        {
            float Shoal = 1.0 - smoothstep(.38, 1.18, abs(LocalS) / max(AlongHalf, 1.0));
            Ford = max(Ford, Shoal * (1.0 - smoothstep(0.0, 230.0, Edge)));
        }
    }
}
if (RiverEdge < 660.0)
{
    float Softness = max(11.0, fwidth(RiverEdge));
    float Water = (1.0 - smoothstep(-Softness, Softness, RiverEdge)) * Reach;
    float Bank = (1.0 - smoothstep(0.0, RiverBankWidth, RiverEdge)) * Reach;
    float Gravel = clamp(.72 + 1.1 * Grain + .37 * MiddleGrain, .78, 1.37);
    float3 Silt = lerp(float3(.102, .123, .064), float3(.158, .133, .082), Ford);
    Land = lerp(Land, Silt * Gravel, .74 * Bank);

    float Depth = RiverDepth * (1.0 - .70 * Ford);
    float3 WaterColor = lerp(float3(.131, .151, .090) * (.82 + .26 * Gravel),
                            float3(.038, .074, .059), Depth);
    float Phase = Along * .0054 - GameTime * 1.5 + .83 * sin(Across * .018 + Along * .0009);
    float Ripples = sin(Phase) * (1.0 - smoothstep(.44, 1.82, fwidth(Phase)));
    float Glint = .5 + .5 * sin(Across * .010 - Along * .0021 + GameTime * .68);
    WaterColor += (.008 * Ripples * Glint + .015 * (Gravel - 1.0) * (1.0 - Depth)).xxx;
    Land = lerp(Land, WaterColor, Water);
    Micro = lerp(Micro, 1.0, Water);
}
"""


def river_inputs(material):
    inputs = [
        ("StreamHalfWidth", scalar(material, "StreamHalfWidthCm", 0., 1440), ""),
        ("StreamFordCenters", vector(material, "StreamFordCentersCm", (0., 0., 0.), 1560), "RGB"),
        ("StreamFordHalfWidths", vector(material, "StreamFordHalfWidthsCm", (1., 1., 1.), 1680), "RGB"),
        ("GameTime", expression(material, unreal.MaterialExpressionTime, -620, 1800), ""),
        ("StreamRegionInfo", vector(material, "StreamRegionInfo", (0., 0., 0.), 1920), "RGB"),
        ("StreamRegionExtent", vector(material, "StreamRegionExtent", (0., 0., 0.), 2040), "RGBA"),
    ]
    for index in range(8):
        for prefix, offset in (("StreamRegion", 0), ("StreamBanks", 120)):
            name = f"{prefix}{index}"
            inputs.append((name, vector(material, name, (0., 0., 0.), 2160 + 240 * index + offset), "RGBA"))
    return inputs
