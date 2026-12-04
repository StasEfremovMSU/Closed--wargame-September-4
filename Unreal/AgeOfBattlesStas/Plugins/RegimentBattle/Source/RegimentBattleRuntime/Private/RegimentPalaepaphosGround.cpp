#include "RegimentPalaepaphosGround.h"
#include "RegimentPalaepaphosEarthworks.h"

#include "Async/ParallelFor.h"
#include "Engine/Texture2D.h"
#include "TextureResource.h"

TArray<FPalaepaphosRoadSection> BuildPalaepaphosApproachTracks(std::span<const battle::Obstacle> Areas)
{
    TArray<FPalaepaphosRoadSection> Tracks;
    for (const auto& Area : Areas)
    {
        if (Area.feature != battle::TerrainFeature::Road)
            continue;
        const FVector2D Size(Area.max_x - Area.min_x, Area.max_y - Area.min_y);
        const FVector2D Center(.5 * (Area.min_x + Area.max_x), .5 * (Area.min_y + Area.max_y));
        const FVector2D Direction = Size.X >= Size.Y ? FVector2D(Size.X * .5, 0.) : FVector2D(0., Size.Y * .5);
        if (Direction.SizeSquared() > UE_DOUBLE_SMALL_NUMBER)
            Tracks.Add({Center - Direction, Center + Direction, .80 * FMath::Min(Size.X, Size.Y) * .5});
    }
    return Tracks;
}

TArray<FPalaepaphosRoadSection> BuildPalaepaphosCivicLanes(battle::MarchField Field, const battle::MarchFortress& Fort)
{
    TArray<FPalaepaphosRoadSection> Lanes;
    const auto Street = [&](TConstArrayView<FVector2D> Knots, double HalfWidth, double Wear,
                            bool bFadeStart = false, bool bFadeEnd = true)
    {
        for (int32 I = 1; I < Knots.Num(); ++I)
            if (FVector2D::DistSquared(Knots[I - 1], Knots[I]) > 1.)
                Lanes.Add({Knots[I - 1], Knots[I], HalfWidth,
                    bFadeStart && I == 1 ? 0. : Wear, bFadeEnd && I + 1 == Knots.Num() ? 0. : Wear});
    };
    const double GateX = Fort.center.x - Fort.half_width;
    const double GateY = Fort.center.y + Fort.gate_y_offset;
    const double Rear = Fort.center.x + Fort.half_width;
    const double East = Field.HalfWidth(), North = Field.HalfHeight();
    const double UpperFlank = Fort.half_height + 6.8;
    const double LowerFlank = -Fort.half_height - 7.3;
    const double RearLane = FMath::Min(Rear + 6.5, East - 2.);

    // The gate feeds the court. Traffic reaches the town outside the curtain
    // ends, leaving the reconstructed rear wall intact.
    const FVector2D Court[] = {{GateX - 1.8, GateY}, {GateX + 4.5, GateY},
        {Fort.center.x + 1.6, GateY - 5.}, {Rear - 5.8, GateY - 3.}};
    Street(Court, 2.45, .68);
    const FVector2D NorthReturn[] = {{GateX - 4.2, GateY + 2.}, {GateX - 5.8, Fort.half_height - 4.},
        {GateX - 3.6, UpperFlank}, {Fort.center.x, UpperFlank + .8}, {RearLane - 1.6, UpperFlank},
        {RearLane, UpperFlank - 5.}, {RearLane + .8, GateY + 6.}};
    Street(NorthReturn, 1.75, .73, true, false);
    const FVector2D Tail[] = {{RearLane + .8, GateY + 6.}, {RearLane, GateY - 6.},
        {RearLane + .6, LowerFlank + 5.}, {RearLane - 1.5, LowerFlank},
        {Fort.center.x, LowerFlank - 1.4}, {GateX + 4., LowerFlank - 3.}};
    Street(Tail, 1.55, .66);
    const FVector2D MainStreet[] = {{RearLane + .15, GateY}, {FMath::Lerp(RearLane, East, .58), 6.8},
        {East, 6.9}, {East + 9.0, 7.45}, {East + 20., 6.85}, {East + 31.7, 9.4}, {East + 49., 12.8}};
    Street(MainStreet, 2.15, .87);
    const FVector2D NorthStreet[] = {{East + 5.8, 7.25}, {East + 5.6, 12.9},
        {East + 1.5, 28.5}, {East + 3.1, 41.5}, {East + 2.1, North - 3.2},
        {East + .6, North + 7.5}, {East - 6.7, North + 17.4}, {East - 22.4, North + 18.5},
        {East - 46.7, North + 16.4}, {East - 54., North + 14.}};
    Street(NorthStreet, 1.54, .78);
    const FVector2D SouthStreet[] = {{East + 8.6, 7.45}, {East + 6.5, -4.1},
        {East + 4.4, -14.5}, {East + 4.5, -29.8}, {East + 17.9, -31.4}, {East + 39., -31.}};
    Street(SouthStreet, 1.47, .77);
    const FVector2D NorthYards[] = {{East + 5.6, 12.9}, {East + 8.0, 12.7}};
    const FVector2D SouthYards[] = {{East + 4.5, -14.5}, {East + 11.1, -13.1}, {East + 19.8, -13.4}};
    const FVector2D RearCourts[] = {{RearLane + .4, -29.}, {East - 17.8, -30.4}, {East + 2., -29.9},
        {East + 4.5, -29.8}};
    const FVector2D RearGardens[] = {{RearLane, 30.}, {East - 21.3, 30.7}, {East + 1.6, 28.5}};
    Street(NorthYards, .91, .8, false, false);
    Street(SouthYards, .92, .72);
    Street(RearCourts, 1.22, .62, false, false);
    Street(RearGardens, 1.1, .61, false, false);
    return Lanes;
}

namespace
{
struct FGroundPalette
{
    FVector3d Earth{153, 138, 116};
    FVector3d DryGrass{145, 140, 103};
    FVector3d Scrub{111, 124, 92};
    FVector3d Limestone{166, 152, 126};
    FVector3d Court{166, 126, 97};
    FVector3d Track{156, 110, 81};
    FVector3d Dust{168, 150, 124};
};

// Macro colour comes from wind-dried grasses and calcareous soil. The cooked
// mapped-ground material adds metre-scale grain and camera-dependent detail.
FColor GroundColor(FVector2D P, const battle::MarchFortress& Fort,
    TConstArrayView<FPalaepaphosRoadSection> Tracks, TConstArrayView<const battle::Obstacle*> Earthworks,
    TConstArrayView<FPalaepaphosRoadSection> Lanes, const FGroundPalette& Palette)
{
    const double Broad = FMath::PerlinNoise2D(P / 44. + FVector2D(7.5, 3.2));
    const double Sward = FMath::PerlinNoise2D(P / 15. + FVector2D(5.3, -6.9));
    const double Stones = FMath::PerlinNoise2D(P / 4.7 + FVector2D(-4.3, 5.2));
    const double Grain = FMath::PerlinNoise2D(P / .79);
    const double Flecks = FMath::PerlinNoise2D(P / .34 + FVector2D(7.7, 0.9));
    const double Cover = FMath::SmoothStep(-.43, .46, .71 * Broad + .79 * Sward + .27 * Stones);
    const double Scrub = FMath::SmoothStep(.02, .44, Broad + .58 * Sward + .24 * Stones);
    const double Exposed = FMath::SmoothStep(.09, .50, -.53 * Sward + Stones + .35 * Grain);
    auto Color = FMath::Lerp(Palette.Earth, Palette.DryGrass, .90 * Cover);
    Color = FMath::Lerp(Color, Palette.Scrub, .85 * Scrub);
    Color = FMath::Lerp(Color, Palette.Limestone, .62 * Exposed);

    // Exposed, compacted earth spreads from passage through the offset gate.
    // The blend fades into the grass without a corresponding geometry edge.
    const double EdgeX = FMath::Abs(P.X - Fort.center.x) - Fort.half_width;
    const double EdgeY = FMath::Abs(P.Y - Fort.center.y) - Fort.half_height;
    const double GateX = Fort.center.x - Fort.half_width;
    const double GateY = Fort.center.y + Fort.gate_y_offset;
    const double Court = 1. - FMath::SmoothStep(-6., 2.4, FMath::Max(EdgeX, EdgeY) + 2.5 * Stones);
    const double Apron = 1. - FMath::SmoothStep(.26, 1.08,
        FVector2D((P.X - GateX + 6.) / 20., (P.Y - GateY - 1.) / 15.).Size() + .12 * Stones);
    double Track = 0., WheelWear = 0.;
    for (const auto& Section : Tracks)
    {
        const auto Line = Section.End - Section.Start;
        const double Along = FMath::Clamp(FVector2D::DotProduct(P - Section.Start, Line) / Line.SizeSquared(), 0., 1.);
        const double Dist = (P - (Section.Start + Along * Line)).Size();
        const double Verge = 1. - FMath::SmoothStep(.25 * Section.HalfWidth, Section.HalfWidth + 1.7,
            Dist + .48 * Grain + 1.05 * Stones);
        Track = FMath::Max(Track, Verge);
        const double Rut = FMath::Abs(Dist - .66 + .58 * Stones);
        WheelWear = FMath::Max(WheelWear, Verge * (1. - FMath::SmoothStep(.11, .45, Rut)));
    }

    const double CourtScuffs = .68 + .23 * Sward + .18 * Grain;
    const double Worn = FMath::Max(Court * CourtScuffs, Apron * .57);
    Color = FMath::Lerp(Color, Palette.Court, Worn);
    Color = FMath::Lerp(Color, Palette.Track, (.78 + .13 * Sward) * Track);
    double Dust = 0.;
    for (const auto& Lane : Lanes)
    {
        const auto Line = Lane.End - Lane.Start;
        const FVector2D Offset = P - Lane.Start;
        const double Reach = Lane.HalfWidth + 2.6;
        if (Offset.X < FMath::Min(0., Line.X) - Reach || Offset.X > FMath::Max(0., Line.X) + Reach ||
            Offset.Y < FMath::Min(0., Line.Y) - Reach || Offset.Y > FMath::Max(0., Line.Y) + Reach)
            continue;
        const double Along = FMath::Clamp(FVector2D::DotProduct(Offset, Line) / Line.SizeSquared(), 0., 1.);
        const double Distance = (Offset - Along * Line).Size();
        const double Edge = Distance + .65 * Stones + .40 * Grain + .23 * Flecks;
        const double Intensity = FMath::Lerp(Lane.StartWear, Lane.EndWear, FMath::SmoothStep(0., 1., Along));
        Dust = FMath::Max(Dust, Intensity * (1. - FMath::SmoothStep(Lane.HalfWidth * .30, Lane.HalfWidth + 1.9, Edge)));
    }
    Color = FMath::Lerp(Color, Palette.Dust, Dust * (.83 + .15 * Sward) * (1. - .67 * Track));
    // Soil and rock follow the continuous profile. Ground grain and surface detail
    // carry across these blends in the same world coordinates as the surrounding plain.
    for (const auto* Area : Earthworks)
    {
        const auto Surface = RegimentPalaepaphosEarthworkAt(*Area, 100.0 * P);
        const FVector3d Spoil(175.0, 138.0, 100.0);
        const FVector3d Fosse(127.0, 102.0, 77.0);
        Color = FMath::Lerp(Color, Spoil, .79 * Surface.ExposedSoil);
        Color = FMath::Lerp(Color, Fosse, .61 * Surface.FosseFloor);
        Color = FMath::Lerp(Color, Palette.Limestone, (.59 + .25 * Grain) * Surface.Scree);
    }
    const double Texture = 7. * Broad + 5. * Sward + 7. * Stones + 5. * Grain + 3. * Flecks - 7. * WheelWear;
    Color += FVector3d(Texture, Texture, Texture);
    return FColor(uint8(FMath::Clamp(FMath::RoundToInt(Color.X), 0, 255)),
        uint8(FMath::Clamp(FMath::RoundToInt(Color.Y), 0, 255)),
        uint8(FMath::Clamp(FMath::RoundToInt(Color.Z), 0, 255)));
}

uint32 SurfaceHash(uint32 X, uint32 Y)
{
    uint32 Key = X * 0x9E3779B1u ^ Y * 0x85EBCA77u;
    Key ^= Key >> 16;
    Key *= 0x7FEB352Du;
    return Key ^ (Key >> 15);
}

void FillMip(FTexture2DMipMap& Mip, const FColor* Colors, int32 Width, int32 Height)
{
    Mip.BulkData.Lock(LOCK_READ_WRITE);
    const int64 NumBytes = int64(Width) * Height * sizeof(FColor);
    FMemory::Memcpy(Mip.BulkData.Realloc(NumBytes), Colors, NumBytes);
    Mip.BulkData.Unlock();
}
}

UTexture2D* BuildRegimentPalaepaphosSurvey(battle::MarchField Field, std::span<const battle::Obstacle> Areas)
{
    constexpr int32 Width = 4096;
    constexpr int32 Height = 2048;
    constexpr int32 MacroWidth = 1024;
    constexpr int32 MacroHeight = 512;
    using F = battle::TerrainFeature;
    const auto Fort = battle::MarchFortressLayout(Field, battle::MarchTerrain::Palaepaphos);
    const auto Tracks = BuildPalaepaphosApproachTracks(Areas);
    TArray<const battle::Obstacle*, TInlineAllocator<2>> Earthworks;
    for (const auto& Area : Areas)
        if (Area.feature == F::RedoubtRamp || Area.feature == F::RedoubtBank)
            Earthworks.Add(&Area);

    const FVector2D Span(Field.width_m * RegimentPalaepaphosSurveyScale,
        Field.height_m * RegimentPalaepaphosSurveyScale);
    const auto Lanes = BuildPalaepaphosCivicLanes(Field, Fort);
    const FGroundPalette Palette;
    TArray<FColor> Macro;
    Macro.SetNumUninitialized(MacroWidth * MacroHeight);
    ParallelFor(MacroHeight, [&](int32 Row)
    {
        for (int32 Column = 0; Column < MacroWidth; ++Column)
        {
            const FVector2D P((Column + .5) / MacroWidth - .5, (Row + .5) / MacroHeight - .5);
            FColor Color = GroundColor(P * Span, Fort, Tracks, Earthworks, Lanes, Palette);
            // The mapped-ground shader mirrors the outer atlas. Fade out strong marks
            // before that fold so distant slopes retain only subtle dry earth variation.
            const double Edge = .86 * FMath::SmoothStep(.32, .50, FMath::Max(FMath::Abs(P.X), FMath::Abs(P.Y)));
            Color.R = uint8(FMath::RoundToInt(FMath::Lerp(double(Color.R), 144., Edge)));
            Color.G = uint8(FMath::RoundToInt(FMath::Lerp(double(Color.G), 137., Edge)));
            Color.B = uint8(FMath::RoundToInt(FMath::Lerp(double(Color.B), 114., Edge)));
            Macro[Row * MacroWidth + Column] = Color;
        }
    });

    TArray<FColor> Colors;
    Colors.SetNumUninitialized(Width * Height);
    ParallelFor(Height, [&](int32 Row)
    {
        const float MapY = FMath::Max(0.f, (Row + .5f) * MacroHeight / Height - .5f);
        const int32 Y0 = FMath::FloorToInt(MapY);
        const int32 Y1 = FMath::Min(Y0 + 1, MacroHeight - 1);
        const float V = MapY - Y0;
        for (int32 Column = 0; Column < Width; ++Column)
        {
            const float MapX = FMath::Max(0.f, (Column + .5f) * MacroWidth / Width - .5f);
            const int32 X0 = FMath::FloorToInt(MapX);
            const int32 X1 = FMath::Min(X0 + 1, MacroWidth - 1);
            const float U = MapX - X0;
            const FColor C00 = Macro[Y0 * MacroWidth + X0], C10 = Macro[Y0 * MacroWidth + X1];
            const FColor C01 = Macro[Y1 * MacroWidth + X0], C11 = Macro[Y1 * MacroWidth + X1];

            // Fragments cover a few pixels, slanted across staggered cells.
            const uint32 ChipX = Column + Row / 3;
            const uint32 Chip = SurfaceHash(ChipX / 3, Row / 2);
            const bool bStone = (Chip & 63) < 11 && (ChipX % 3 + Row % 2 < 2);
            const int32 Grain = int32((SurfaceHash(Column, Row) >> 12) & 15) - 7;
            const int32 Shift = Grain + (bStone ? 10 + int32((Chip >> 10) & 7) : 0);
            const auto Shade = [=](uint8 A, uint8 B, uint8 C, uint8 D)
            {
                const float Tint = FMath::Lerp(FMath::Lerp(float(A), float(B), U), FMath::Lerp(float(C), float(D), U), V);
                return uint8(FMath::Clamp(FMath::RoundToInt(Tint) + Shift, 0, 255));
            };
            Colors[Row * Width + Column] = FColor(Shade(C00.R, C10.R, C01.R, C11.R),
                Shade(C00.G, C10.G, C01.G, C11.G), Shade(C00.B, C10.B, C01.B, C11.B));
        }
    });

    auto* Texture = UTexture2D::CreateTransient(Width, Height, PF_B8G8R8A8);
    if (!Texture)
        return nullptr;
    Texture->SRGB = true;
    Texture->NeverStream = true;
    Texture->Filter = TF_Trilinear;
    auto& Mips = Texture->GetPlatformData()->Mips;
    FillMip(Mips[0], Colors.GetData(), Width, Height);
    int32 PrevWidth = Width;
    int32 PrevHeight = Height;
    while (PrevWidth > 1 || PrevHeight > 1)
    {
        const int32 MipWidth = FMath::Max(1, PrevWidth / 2);
        const int32 MipHeight = FMath::Max(1, PrevHeight / 2);
        for (int32 Row = 0; Row < MipHeight; ++Row)
        {
            const int32 RowA = 2 * Row * PrevWidth;
            const int32 RowB = FMath::Min(2 * Row + 1, PrevHeight - 1) * PrevWidth;
            for (int32 Column = 0; Column < MipWidth; ++Column)
            {
                const int32 A = 2 * Column;
                const int32 B = FMath::Min(A + 1, PrevWidth - 1);
                const FColor C0 = Colors[RowA + A], C1 = Colors[RowA + B];
                const FColor C2 = Colors[RowB + A], C3 = Colors[RowB + B];
                Colors[Row * MipWidth + Column] = FColor((int32(C0.R) + C1.R + C2.R + C3.R + 2) / 4,
                    (int32(C0.G) + C1.G + C2.G + C3.G + 2) / 4, (int32(C0.B) + C1.B + C2.B + C3.B + 2) / 4);
            }
        }
        auto* Mip = new FTexture2DMipMap(MipWidth, MipHeight, 1);
        Mips.Add(Mip);
        FillMip(*Mip, Colors.GetData(), MipWidth, MipHeight);
        PrevWidth = MipWidth;
        PrevHeight = MipHeight;
    }
    Texture->UpdateResource();
    return Texture;
}
