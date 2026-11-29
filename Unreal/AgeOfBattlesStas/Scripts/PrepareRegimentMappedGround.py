"""Import the baked surveys and build the shared ground material in Unreal Editor."""

from pathlib import Path
import sys

import unreal

scripts = Path(__file__).resolve().parent
sys.path.insert(0, str(scripts))
from PrepareRegimentTerrainMaterials import ASSETS, DIRECTORY, EDITOR, TOOLS, connect, custom, expression, scalar, vector
from PrepareRegimentSurveyMaterials import prepare_survey_material, prepare_texture, texture_parameter


COLOR = """
float2 Map = World.xy - Origin.xy;
float2 Span = max(Size.xy, 1.0);
float2 Field = Map / Span;
float2 Outside = max(abs(Field) - 0.5, 0.0);
// Keep the playable texture exact. Ease into less frequent, wider patches beyond the edges.
float2 Survey = Field - sign(Field) * (0.64 * Outside * Outside / (0.36 + Outside));
float Exterior = smoothstep(.025, .86, max(Outside.x, Outside.y));
Survey += Exterior * .19 * float2(sin(Field.y * 4.2 + Field.x * 1.3), sin(Field.x * 3.1 - Field.y * 1.8));
float2 AtlasUV = 1.0 - abs(2.0 * frac((Survey + 0.5) * 0.5) - 1.0);
float Distance = distance(Camera, World);
float FarDetail = smoothstep(8000.0, 27000.0, Distance);
float3 Atlas = Texture2DSampleBias(SurveyAtlas, SurveyAtlasSampler, AtlasUV, -0.36 * FarDetail).rgb;
if (Valley > 0.5)
{
    // Let the hand-painted paddies meet continuous wooded slopes outside the valley.
    float Border = max(Outside.x, Outside.y);
    float Cover = smoothstep(0.34, 0.94, abs(Field.y) + 0.13 * sin(Map.x * 0.00021));
    float Undergrowth = sin(Map.x * 0.00011 + Map.y * 0.00017) *
                        cos(Map.y * 0.00009 - Map.x * 0.00014);
    float3 FarGround = lerp(float3(0.25, 0.229, 0.101), float3(0.089, 0.118, 0.064), Cover);
    Atlas = lerp(Atlas, FarGround * (0.96 + 0.17 * Undergrowth), smoothstep(0.025, 0.54, Border));
}
float3 Tile = Texture2DSample(DetailTile, DetailTileSampler, Map / DetailSize).rgb;
float Grain = dot(Tile, float3(0.2126, 0.7152, 0.0722));
float2 Rotated = float2(dot(Map, float2(.79, .61)), dot(Map, float2(-.61, .79)));
float3 MiddleTile = Texture2DSample(DetailTile, DetailTileSampler, Rotated / (DetailSize * 5.2)).rgb;
float MiddleGrain = dot(MiddleTile, float3(0.2126, 0.7152, 0.0722));
float Detail = 1.0 - smoothstep(2400.0, 12500.0, Distance);
float Meso = smoothstep(1400.0, 6000.0, Distance) * (1.0 - smoothstep(13500.0, 38000.0, Distance));
float Micro = 1.0 + (clamp(Grain / .25, .52, 1.51) - 1.0) * DetailStrength * Detail +
    (clamp(MiddleGrain / .25, .56, 1.50) - 1.0) * .23 * Meso;
float Luma = dot(Atlas, float3(0.2126, 0.7152, 0.0722));
float3 Land = lerp(Atlas, Accent.rgb * clamp(0.72 + Luma, 0.80, 1.32), Accent.a);
if (Lake > .5)
{
    // Whole-lake shading on the same surface avoids the perimeter of stacked ice and snow boxes.
    float Shore = .020 + .027 * sin(Map.x * .00013) + .008 * sin(Map.x * .00041);
    float Ice = smoothstep(Shore - .018, Shore + .039, Field.y);
    float Drift = sin(Map.y * .00084 + sin(Map.x * .00039) * 1.8) *
                  cos(Map.x * .00043 + Map.y * .00053);
    float3 Frozen = Land * float3(.72, .84, .97) + float3(.028, .052, .081);
    Land = lerp(Land, Frozen * (1.0 + .10 * Drift), Ice);
    Micro = lerp(Micro, 1.0 + .20 * (Micro - 1.0), Ice);
}
if (Coast > .5)
{
    // The mountain and the coastal strip share the same albedo across native material slots.
    float Height = World.z - Origin.z;
    float Bluff = smoothstep(390.0, 2800.0, Height) * smoothstep(.22, .48, Field.y);
    float StratumPhase = (Height + .028 * Map.x + 182.0 * sin(Map.x * .00112 + Height * .00137)) / 325.0;
    float Bedding = sin(StratumPhase) * (1.0 - smoothstep(.52, 2.23, fwidth(StratumPhase)));
    float3 Rock = Land * float3(.47, .53, .62) + float3(.136, .112, .087);
    Rock *= .95 + .11 * Bedding + .19 * clamp(MiddleGrain - .25, -.15, .22);
    Land = lerp(Land, Rock, Bluff * .92);
    float InletX = (Field.x - .051) / .131;
    float Inlet = exp(-InletX * InletX);
    float Shore = -.247 + .043 * Inlet + .005 * sin(Map.x * .00029) + .002 * sin(Map.x * .00115);
    float WetSand = 1.0 - smoothstep(.005, .041, abs(Field.y - Shore));
    Land = lerp(Land, Land * float3(.82, .86, .75) + float3(.027, .017, .007), .72 * WetSand);
    float Water = 1.0 - smoothstep(-.008, .005, Field.y - Shore);
    float Bathymetry = smoothstep(.000, .112, Shore - Field.y);
    float WavePhase = Map.x * .0041 + Map.y * .0191 + 1.23 * sin(Map.x * .00139);
    float Ripples = sin(WavePhase) * (1.0 - smoothstep(.56, 2.38, fwidth(WavePhase)));
    float3 WaterColor = lerp(float3(.127, .219, .203), float3(.048, .143, .203), Bathymetry);
    Land = lerp(Land, WaterColor + Ripples * float3(.012, .017, .022), Water);
    Micro = lerp(Micro, 1.0, Water);
}
return Land * Micro;
"""


def import_atlases(names=()):
    directory = scripts.parent / "SourceAssets" / "Terrain" / "SurveyMaps"
    sources = ([directory / f"T_Survey_{name}_Albedo.png" for name in names]
               if names else sorted(directory.glob("T_Survey_*_Albedo.png")))
    if not sources:
        raise FileNotFoundError(f"Bake the battlefield surveys first: {directory}")
    tasks = []
    for source in sources:
        if not source.is_file():
            raise FileNotFoundError(source)
        task = unreal.AssetImportTask()
        for key, value in {
            "filename": str(source), "destination_path": DIRECTORY,
            "automated": True, "replace_existing": True, "save": False,
        }.items():
            task.set_editor_property(key, value)
        tasks.append(task)
    TOOLS.import_asset_tasks(tasks)
    for source in sources:
        path = f"{DIRECTORY}/{source.stem}"
        texture = ASSETS.load_asset(path)
        if not isinstance(texture, unreal.Texture2D):
            raise RuntimeError(f"Texture import failed for {path}")
        for key, value in {
            "address_x": unreal.TextureAddress.TA_CLAMP, "address_y": unreal.TextureAddress.TA_CLAMP,
            "srgb": True, "mip_gen_settings": unreal.TextureMipGenSettings.TMGS_FROM_TEXTURE_GROUP,
            "power_of_two_mode": unreal.TexturePowerOfTwoSetting.STRETCH_TO_POWER_OF_TWO,
        }.items():
            texture.set_editor_property(key, value)
        if not ASSETS.save_loaded_asset(texture):
            raise RuntimeError(f"Could not save {path}")
    unreal.log(f"Imported {len(sources)} battlefield surveys")


def prepare_mapped_ground():
    name = "M_RegimentMappedGround"
    path = f"{DIRECTORY}/{name}"
    if ASSETS.does_asset_exist(path):
        material = ASSETS.load_asset(path)
        EDITOR.delete_all_material_expressions(material)
    else:
        material = TOOLS.create_asset(name, DIRECTORY, unreal.Material, unreal.MaterialFactoryNew())
    if not material:
        raise RuntimeError(f"Unable to create {path}")
    material.set_editor_property("blend_mode", unreal.BlendMode.BLEND_OPAQUE)
    material.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_DEFAULT_LIT)
    atlas = ASSETS.load_asset(f"{DIRECTORY}/T_Survey_River_Albedo")
    tile = ASSETS.load_asset(f"{DIRECTORY}/T_Survey_DryGrassDetail")
    if not atlas or not tile:
        raise RuntimeError("Default survey or ground detail texture is missing")
    color = custom(material, COLOR, unreal.CustomMaterialOutputType.CMOT_FLOAT3, [
        ("World", expression(material, unreal.MaterialExpressionWorldPosition, -620, 0), "XYZ"),
        ("Camera", expression(material, unreal.MaterialExpressionCameraPositionWS, -620, 120), ""),
        ("Origin", vector(material, "BoardOrigin", (0., 0., 0.), 240), "RGB"),
        ("Size", vector(material, "SurveySizeCm", (12000., 7600., 0.), 360), "RGB"),
        ("SurveyAtlas", texture_parameter(material, "SurveyAtlas", atlas, 480), ""),
        ("DetailTile", texture_parameter(material, "DetailTile", tile, 600), ""),
        ("DetailSize", scalar(material, "DetailSizeCm", 400., 720), ""),
        ("DetailStrength", scalar(material, "DetailStrength", .38, 840), ""),
        ("Accent", expression(material, unreal.MaterialExpressionVectorParameter, -620, 960,
                              parameter_name="Accent", default_value=unreal.LinearColor(0., 0., 0., 0.)), "RGBA"),
        ("Valley", scalar(material, "ValleyLandscape", 0., 1080), ""),
        ("Lake", scalar(material, "LakeLandscape", 0., 1200), ""),
        ("Coast", scalar(material, "CoastLandscape", 0., 1320), ""),
    ])
    connect(color, unreal.MaterialProperty.MP_BASE_COLOR)
    connect(scalar(material, "Roughness", .89, 1080), unreal.MaterialProperty.MP_ROUGHNESS)
    connect(scalar(material, "Specular", .12, 1200), unreal.MaterialProperty.MP_SPECULAR)
    usage = unreal.MaterialUsage.MATUSAGE_INSTANCED_STATIC_MESHES
    EDITOR.set_base_material_usage(material, usage)
    if not EDITOR.has_material_usage(material, usage):
        raise RuntimeError(f"Could not enable instanced mesh usage on {path}")
    EDITOR.recompile_material(material)
    if not ASSETS.save_loaded_asset(material):
        raise RuntimeError(f"Could not save {path}")
    unreal.log(f"Prepared shared battlefield ground {path}")


if __name__ == "__main__":
    import_atlases()
    borodino = prepare_texture("T_Survey_Borodino_Albedo", unreal.TextureAddress.TA_CLAMP)
    detail = prepare_texture("T_Survey_DryGrassDetail", unreal.TextureAddress.TA_MIRROR)
    prepare_mapped_ground()
    prepare_survey_material(borodino, detail)
