"""Import offline ground artwork and prepare the reusable battlefield survey material."""

from pathlib import Path
import sys

import unreal

scripts = Path(__file__).resolve().parent
sys.path.insert(0, str(scripts))
from PrepareRegimentTerrainMaterials import ASSETS, DIRECTORY, EDITOR, TOOLS, connect, custom, expression, scalar, vector
from RegimentRiverMaterial import RIVER_LAYER, river_inputs


ART = scripts.parent / "SourceAssets" / "Terrain"
ATLAS_SIZE = (4096, 2048)
SURVEY_COLOR = """
struct SurveyPaint
{
    float RectDistance(float2 P, float4 Bounds)
    {
        float2 D = max(Bounds.xy - P, P - Bounds.zw);
        return length(max(D, 0.0)) + min(max(D.x, D.y), 0.0);
    }

    float JoinedShore(float2 P, float4 A, float4 B)
    {
        float Bottom = max(A.y, B.y);
        float Top = min(A.w, B.w);
        if (min(A.z, B.z) + 0.1 < max(A.x, B.x) || Top <= Bottom)
            return 1000000.0;
        return RectDistance(P, float4(min(A.x, B.x), Bottom, max(A.z, B.z), Top));
    }

    float MergeShore(float A, float B)
    {
        float Seam = max(560.0 - abs(A - B), 0.0);
        return min(A, B) - Seam * Seam / 2240.0;
    }

    float Parcel(float2 P, float2 Extent, float2 Axis, out float Furrow)
    {
        float2 Q = float2(dot(P, Axis), dot(P, float2(-Axis.y, Axis.x)));
        Q.y += sin(Q.x / 1450.0) * 95.0;
        float2 D = abs(Q) - Extent;
        float Shape = length(max(D, 0.0)) + min(max(D.x, D.y), 0.0);
        float Phase = Q.y * 0.020 + sin(Q.x * 0.0011) * 0.47;
        Furrow = sin(Phase) * (1.0 - smoothstep(0.56, 2.35, fwidth(Phase)));
        return 1.0 - smoothstep(-130.0, 440.0, Shape);
    }
};
SurveyPaint Paint;
float2 Map = World.xy - Origin.xy;
float2 Span = max(Size.xy, 1.0);
float2 Board = Map / Span + 0.5;
// Mirror across the playable edge so the same photograph continues into the surrounding fields.
float2 AtlasUV = 1.0 - abs(2.0 * frac(Board * 0.5) - 1.0);
float ViewDistance = distance(World, Camera);
float Far = smoothstep(3400.0, 12500.0, ViewDistance);
float3 Atlas = Texture2DSampleBias(SurveyAtlas, SurveyAtlasSampler, AtlasUV, lerp(1.6, -0.20, Far)).rgb;
float3 TextureGrain = Texture2DSample(DetailTile, DetailTileSampler, Map / 400.0).rgb;
float Grain = dot(TextureGrain, float3(0.2126, 0.7152, 0.0722));
float Close = 1.0 - smoothstep(3000.0, 14000.0, ViewDistance);
float2 MiddleUV = float2(dot(Map, float2(.79, .61)), dot(Map, float2(-.61, .79))) / 2080.0;
float MidGrain = dot(Texture2DSample(DetailTile, DetailTileSampler, MiddleUV).rgb, float3(.2126, .7152, .0722));
float MidRange = smoothstep(1400.0, 6000.0, ViewDistance) * (1.0 - smoothstep(13500.0, 38000.0, ViewDistance));
float LocalContrast = lerp(1.0, clamp(Grain / 0.25, 0.55, 1.50), 0.46 * Close);
LocalContrast += (clamp(MidGrain / .25, .56, 1.50) - 1.0) * .20 * MidRange;
float Luma = dot(Atlas, float3(0.2126, 0.7152, 0.0722));
float3 Tempered = lerp(Luma.xxx, Atlas * float3(0.88, 1.08, 1.30), 0.78);
float3 Meadow = lerp(float3(0.30, 0.275, 0.145), Tempered, 0.70);
float3 PackedEarth = float3(0.32, 0.23, 0.125) * clamp(0.76 + Luma, 0.81, 1.22);

// The photograph supplies local texture. Wide hay plots and dark ploughing stay distinct through the mips.
float Broad = sin(Map.x * .00029 + Map.y * .00038 + sin(Map.y * .00059) * .55) *
              cos(Map.y * .00045 - Map.x * .00021);
float3 FarGround = Meadow + Broad * float3(.030, .041, .018);
float RowsA, RowsB, RowsC, RowsD, RowsE;
float A = Paint.Parcel(Map - Span * float2(-.102, -.114), Span * float2(.042, .058), float2(.906, .423), RowsA);
float B = Paint.Parcel(Map - Span * float2(.142, .126), Span * float2(.062, .046), float2(.966, -.259), RowsB);
float C = Paint.Parcel(Map - Span * float2(-.230, .184), Span * float2(.061, .070), float2(.788, .616), RowsC);
float D = Paint.Parcel(Map - Span * float2(.138, -.162), Span * float2(.057, .041), float2(.423, .906), RowsD);
float E = Paint.Parcel(Map - Span * float2(-.282, -.547), Span * float2(.109, .064), float2(.731, .682), RowsE);
float3 Gold = Meadow * float3(1.22, 1.14, 1.14) + float3(.01, .008, .005);
float3 Ploughed = Meadow * float3(.76, .72, .70) + float3(.025, .009, .002);
FarGround = lerp(FarGround, Gold * (1.0 + .095 * RowsA), A * .88);
FarGround = lerp(FarGround, Gold * (1.0 + .095 * RowsB), B * .84);
FarGround = lerp(FarGround, Ploughed * (1.0 + .10 * RowsC), C * .87);
FarGround = lerp(FarGround, Ploughed * (1.0 + .10 * RowsD), D * .76);
FarGround = lerp(FarGround, Gold * (1.0 + .095 * RowsE), E * .80);

float Exterior = smoothstep(0.0, 9600.0, max(abs(Map.x) - Span.x * .5, abs(Map.y) - Span.y * .5));
float2 Grid = float2(dot(Map, float2(.894, .447)), dot(Map, float2(-.447, .894))) / float2(13800.0, 9300.0);
Grid.x += sin(Grid.y * 1.4) * .16;
Grid.y += sin(Grid.x * 1.5) * .13;
float2 Lot = floor(Grid);
float2 Local = frac(Grid);
float Seed = frac(dot(Lot, float2(.618, .382)) + .174);
float Rim = min(min(Local.x, 1.0 - Local.x), min(Local.y, 1.0 - Local.y));
float OuterPlot = smoothstep(.024, .085, Rim) * Exterior * Far;
float OuterPhase = (abs(Seed - .5) > .26 ? Grid.x : Grid.y) * 135.0;
float OuterRows = sin(OuterPhase) * (1.0 - smoothstep(.56, 2.35, fwidth(OuterPhase)));
float3 OuterColor = lerp(Ploughed, Gold, smoothstep(.22, .79, Seed));
FarGround = lerp(FarGround, OuterColor * (1.0 + .10 * OuterRows), OuterPlot * .86);
Meadow = lerp(Meadow, FarGround, Far);

if (ShoreEnabled > .5)
{
    float Shore = Paint.MergeShore(Paint.RectDistance(Map, RiverRectA), Paint.RectDistance(Map, RiverRectB));
    Shore = Paint.MergeShore(Shore, Paint.RectDistance(Map, RiverRectC));
    // Adjacent native stretches share a book-keeping edge, with no corresponding shoal.
    Shore = min(Shore, min(Paint.JoinedShore(Map, RiverRectA, RiverRectB),
        Paint.JoinedShore(Map, RiverRectB, RiverRectC)));
    Shore += 280.0 * sin(Map.x * .00125 + Map.y * .00067) + 110.0 * sin(Map.y * .0021);
    float Shoal = 1.0 - smoothstep(140.0, 950.0, abs(Shore));
    float3 Bank = Meadow * float3(.78, .86, .73);
    Meadow = lerp(Meadow, Bank, Shoal * .60);
    if (RiverSurface > .5)
    {
        float Flow = Map.x - Time * 47.0;
        float Phase = Flow * .012 + Map.y * .009 + sin(Map.y * .005);
        float Ripples = sin(Phase) * (1.0 - smoothstep(.55, 2.3, fwidth(Phase)));
        float3 Shallow = lerp(float3(.20, .31, .29), Bank, Shoal * .41);
        float3 Deep = float3(.105, .218, .268) + Ripples * float3(.014, .021, .023);
        return lerp(Shallow, Deep, smoothstep(0.0, 810.0, -Shore));
    }
}
float3 Land = lerp(Meadow, PackedEarth, PackedSoil);
float Micro = LocalContrast;
float MiddleGrain = MidGrain;
float2 Outside = max(abs(Map / Span) - .5, 0.0);
""" + RIVER_LAYER + """
return Land * Micro;
"""


def prepare_texture(name, address):
    path = f"{DIRECTORY}/{name}"
    if not ASSETS.does_asset_exist(path):
        source = ART / f"{name}.png"
        if not source.is_file():
            raise FileNotFoundError(source)
        with source.open("rb") as png:
            header = png.read(24)
        if len(header) != 24 or header[:8] != bytes.fromhex("89504e470d0a1a0a") or header[12:16] != b"IHDR":
            raise RuntimeError(f"Texture import failed for {source}: expected a PNG image")
        width = int.from_bytes(header[16:20], "big")
        height = int.from_bytes(header[20:24], "big")
        if (width, height) != ATLAS_SIZE:
            raise RuntimeError(f"Unexpected atlas resolution {(width, height)} for {source}")
        task = unreal.AssetImportTask()
        for key, value in {
            "filename": str(source), "destination_path": DIRECTORY,
            "automated": True, "save": False,
        }.items():
            task.set_editor_property(key, value)
        TOOLS.import_asset_tasks([task])
    texture = ASSETS.load_asset(path)
    if not isinstance(texture, unreal.Texture2D):
        raise RuntimeError(f"Texture import failed for {path}")
    for key, value in {
        "address_x": address, "address_y": address, "srgb": True,
        "power_of_two_mode": unreal.TexturePowerOfTwoSetting.STRETCH_TO_POWER_OF_TWO,
        "mip_gen_settings": unreal.TextureMipGenSettings.TMGS_FROM_TEXTURE_GROUP,
    }.items():
        texture.set_editor_property(key, value)
    if not ASSETS.save_loaded_asset(texture):
        raise RuntimeError(f"Unable to save {path}")
    return texture


def import_atlases(names=()):
    directory = ART / "SurveyMaps"
    sources = ([directory / f"T_Survey_{name}_Albedo.png" for name in names]
               if names else sorted(directory.glob("T_Survey_*_Albedo.png")))
    if not sources:
        raise FileNotFoundError(f"Bake the battlefield surveys first: {directory}")
    for source in sources:
        if not source.is_file():
            raise FileNotFoundError(source)
        with source.open("rb") as png:
            header = png.read(24)
        if len(header) != 24 or header[:8] != bytes.fromhex("89504e470d0a1a0a") or header[12:16] != b"IHDR":
            raise RuntimeError(f"Texture import failed for {source}: expected a PNG image")
        width = int.from_bytes(header[16:20], "big")
        height = int.from_bytes(header[20:24], "big")
        if (width, height) != ATLAS_SIZE:
            raise RuntimeError(f"Unexpected atlas resolution {(width, height)} for {source}")

    textures = []
    for source in sources:
        task = unreal.AssetImportTask()
        for key, value in {
            "filename": str(source), "destination_path": DIRECTORY,
            "automated": True, "replace_existing": True, "save": False,
        }.items():
            task.set_editor_property(key, value)
        TOOLS.import_asset_tasks([task])
        path = f"{DIRECTORY}/{source.stem}.{source.stem}"
        texture = next((asset for asset in task.get_objects()
                        if isinstance(asset, unreal.Texture2D) and asset.get_path_name() == path), None)
        if texture is None:
            raise RuntimeError(f"Texture import failed for {path} from {source}")
        for key, value in {
            "address_x": unreal.TextureAddress.TA_CLAMP, "address_y": unreal.TextureAddress.TA_CLAMP,
            "srgb": True, "mip_gen_settings": unreal.TextureMipGenSettings.TMGS_SHARPEN2,
            "max_texture_size": ATLAS_SIZE[0],
            "power_of_two_mode": unreal.TexturePowerOfTwoSetting.STRETCH_TO_POWER_OF_TWO,
        }.items():
            texture.set_editor_property(key, value)
        size = (texture.blueprint_get_size_x(), texture.blueprint_get_size_y())
        if size != ATLAS_SIZE:
            raise RuntimeError(f"Unexpected atlas resolution {size} for {path}")
        if not ASSETS.save_loaded_asset(texture):
            raise RuntimeError(f"Could not save {path}")
        textures.append(texture)
        unreal.log(f"Imported {source.stem}: {size[0]} x {size[1]}")
    return textures


def texture_parameter(material, name, texture, y):
    return expression(material, unreal.MaterialExpressionTextureObjectParameter, -620, y,
                      parameter_name=name, texture=texture,
                      sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_COLOR)


def prepare_survey_material(atlas, detail):
    name = "M_RegimentSurvey"
    path = f"{DIRECTORY}/{name}"
    if ASSETS.does_asset_exist(path):
        material = ASSETS.load_asset(path)
        EDITOR.delete_all_material_expressions(material)
    else:
        material = TOOLS.create_asset(name, DIRECTORY, unreal.Material, unreal.MaterialFactoryNew())
    if not material:
        raise RuntimeError(f"Could not create {path}")
    material.set_editor_property("blend_mode", unreal.BlendMode.BLEND_OPAQUE)
    material.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_DEFAULT_LIT)
    color = custom(material, SURVEY_COLOR, unreal.CustomMaterialOutputType.CMOT_FLOAT3, [
        ("World", expression(material, unreal.MaterialExpressionWorldPosition, -620, 0), "XYZ"),
        ("Camera", expression(material, unreal.MaterialExpressionCameraPositionWS, -620, 110), ""),
        ("Origin", vector(material, "BoardOrigin", (0., 0., 0.), 220), "RGB"),
        ("Size", vector(material, "SurveySizeCm", (82000., 53500., 0.), 380), "RGB"),
        ("SurveyAtlas", texture_parameter(material, "SurveyAtlas", atlas, 540), ""),
        ("DetailTile", texture_parameter(material, "DetailTile", detail, 690), ""),
        ("PackedSoil", scalar(material, "PackedSoil", 0.0, 790), ""),
        ("ShoreEnabled", scalar(material, "ShoreEnabled", 0.0, 900), ""),
        ("RiverSurface", scalar(material, "RiverSurface", 0.0, 990), ""),
        ("RiverRectA", vector(material, "RiverRectA", (0., 0., 0.), 1080), "RGBA"),
        ("RiverRectB", vector(material, "RiverRectB", (0., 0., 0.), 1170), "RGBA"),
        ("RiverRectC", vector(material, "RiverRectC", (0., 0., 0.), 1260), "RGBA"),
        ("Time", expression(material, unreal.MaterialExpressionTime, -620, 1350), ""),
    ] + river_inputs(material))
    connect(color, unreal.MaterialProperty.MP_BASE_COLOR)
    connect(scalar(material, "Roughness", .86, 860), unreal.MaterialProperty.MP_ROUGHNESS)
    connect(scalar(material, "Specular", .12, 970), unreal.MaterialProperty.MP_SPECULAR)
    EDITOR.recompile_material(material)
    if not ASSETS.save_loaded_asset(material):
        raise RuntimeError(f"Unable to save {path}")
    unreal.log(f"Prepared battlefield survey surface {path}")


if __name__ == "__main__":
    atlas, = import_atlases(("Borodino",))
    detail = prepare_texture("T_Survey_DryGrassDetail", unreal.TextureAddress.TA_MIRROR)
    prepare_survey_material(atlas, detail)
