#include "RegimentGeneratedGround.h"
#include "RegimentRingMapScenery.h"

#include "Async/ParallelFor.h"
#include "Engine/Texture2D.h"
#include "TextureResource.h"

namespace
{
void FillMip(FTexture2DMipMap& Mip, const FColor* Colors, int32 Width, int32 Height)
{
    Mip.BulkData.Lock(LOCK_READ_WRITE);
    const int64 NumBytes = int64(Width) * Height * sizeof(FColor);
    FMemory::Memcpy(Mip.BulkData.Realloc(NumBytes), Colors, NumBytes);
    Mip.BulkData.Unlock();
}
}

UTexture2D* MakeRegimentGroundAtlas(int32 Width, int32 Height, TArray<FColor>& Colors)
{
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

UTexture2D* BuildRegimentRingGround(ERegimentRingMapScenery Site, battle::MarchField Field)
{
    using S = ERegimentRingMapScenery;
    const bool bWatchHill = Site == S::WatchHill;
    if (!bWatchHill && Site != S::ThirdOutpost)
        return nullptr;

    constexpr int32 Size = 1024;
    TArray<FColor> Colors;
    Colors.SetNumUninitialized(Size * Size);
    const FVector2D Span(Field.width_m, Field.height_m);
    const FVector3d Earth = bWatchHill ? FVector3d(112, 95, 73) : FVector3d(139, 112, 87);
    const FVector3d Turf = bWatchHill ? FVector3d(117, 130, 80) : FVector3d(143, 134, 92);
    const FVector3d Stone = bWatchHill ? FVector3d(153, 145, 118) : FVector3d(170, 161, 142);
    const FVector3d Gravel = bWatchHill ? FVector3d(144, 129, 100) : FVector3d(166, 147, 120);
    const FVector2D Seed = bWatchHill ? FVector2D(6.1, 21.3) : FVector2D(-18.4, 9.2);

    ParallelFor(Size, [&](int32 Row)
    {
        for (int32 Column = 0; Column < Size; ++Column)
        {
            const FVector2D P = FVector2D((Column + .5) / Size - .5, (Row + .5) / Size - .5) * Span;
            const double Broad = FMath::PerlinNoise2D(P / 45. + Seed);
            const double Fold = FMath::PerlinNoise2D(P / 22. + FVector2D(-7.3, 5.2));
            const FVector2D Warped = P + 11. * FVector2D(Fold, Broad);
            const double Patch = FMath::PerlinNoise2D(Warped / (bWatchHill ? 13. : 17.) + Seed);
            const double Clump = FMath::PerlinNoise2D(Warped / 3.8 + FVector2D(12.1, -6.9));
            const double Grain = FMath::PerlinNoise2D(P / .63 + FVector2D(5.2, 14.3));
            const double Scree = FMath::PerlinNoise2D(Warped / FVector2D(9., 3.4) + Seed);
            const double Grass = FMath::SmoothStep(-.43, .49, .85 * Broad + .87 * Patch + .28 * Clump +
                (bWatchHill ? .23 : -.04));
            const double GravelCover = FMath::SmoothStep(.00, .47, .64 * Fold - .58 * Patch + .33 * Clump +
                (bWatchHill ? -.14 : .18));
            const double Rock = FMath::SmoothStep(.12, .57, Scree + .21 * Clump + .23 * Grain) * (1. - .68 * Grass);
            FVector3d Color = FMath::Lerp(Earth, Turf, Grass);
            Color = FMath::Lerp(Color, Gravel, GravelCover * .72);
            Color = FMath::Lerp(Color, Stone, Rock * (bWatchHill ? .45 : .79));
            Color *= 1. + .11 * Broad + .12 * Clump + (.076 + .08 * GravelCover) * Grain;

            const auto ToByte = [](double Value) { return uint8(FMath::Clamp(FMath::RoundToInt(Value), 0, 255)); };
            Colors[Row * Size + Column] = FColor(ToByte(Color.X), ToByte(Color.Y), ToByte(Color.Z));
        }
    });
    return MakeRegimentGroundAtlas(Size, Size, Colors);
}
