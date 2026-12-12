TArray<FShapeBatch> MakeSinenaBridgeTerrain(battle::MarchField Field)
{
    using B = EBoardColor;
    const double HalfX = Cm * Field.HalfWidth(), HalfY = Cm * Field.HalfHeight();
    const double Bank = FMath::Min(Cm * battle::SinenaBridgeHalfLength, HalfX);
    const double Deck = Cm * battle::SinenaBridgeHalfWidth;
    TArray<FShapeBatch> Batches;
    AddBox(Batches, B::Earth, {0., 0., -550.}, {2. * HalfX, 2. * HalfY, 500.});
    AddBox(Batches, B::DeepWater, {0., 0., -239.}, {2. * Bank, 2. * HalfY, 30.});
    for (double Side : {-1., 1.})
    {
        AddBox(Batches, B::Meadow, {Side * (HalfX + Bank) / 2., 0., -130.},
            {HalfX - Bank, 2. * HalfY, 260.});
        AddBox(Batches, B::Bank, {Side * (Bank - 75.), 0., -149.}, {150., 2. * HalfY, 151.});
    }
    AddBox(Batches, B::WallMortar, {0., 0., -44.5}, {2. * Bank, 2. * Deck, 83.});
    // Alternate paving stones across each row along the length of the crossing.
    constexpr int32 Courses = 60;
    const double Pitch = 2. * Bank / Courses;
    for (int32 Course = 0; Course < Courses; ++Course)
    {
        const double X = -Bank + (Course + .5) * Pitch;
        const bool bStagger = Course % 2 != 0;
        const double TileWidth = Deck / 6.;
        for (int32 Tile = 0; Tile < (bStagger ? 13 : 12); ++Tile)
        {
            const double Edge = -Deck + (Tile - (bStagger ? .5 : 0.)) * TileWidth;
            const double Low = FMath::Max(-Deck, Edge), High = FMath::Min(Deck, Edge + TileWidth);
            const B Tone = (Course + 3 * Tile) % 7 == 0 ? B::WallPale : B::WallStone;
            AddBox(Batches, Tone, {X, .5 * (Low + High), -4.}, {Pitch - 2., High - Low - 2., 8.});
        }
        if (Course % 6 == 3)
        {
            // Cutwaters lead into both sides of each main pier.
            AddBox(Batches, B::WallStone, {X, 0., -151.}, {242., 2. * Deck, 180.});
            for (double Side : {-1., 1.})
                AddShape(Batches, EShape::Box, B::WallPale, {X, Side * Deck, -152.},
                    {185., 185., 185.}, FRotator(0., 45., 0.));
        }
        for (const double Side : {-1., 1.})
        {
            const double Edge = Side * (Deck - 24.);
            AddBox(Batches, B::WallStone, {X, Edge, 46.}, {Pitch + 1., 49., 89.});
            AddBox(Batches, B::WallCap, {X, Edge, 94.}, {Pitch - 2., 55., 14.});
            if (Course % 2 == 0)
                AddBox(Batches, B::WallPale, {X, Edge, 124.}, {111., 52., 55.});
        }
    }

    FRandomStream Rubble(137);
    // The stone ammunition is stored along the rail, clear of the battery and the retreat lane.
    for (const double Side : {-1., 1.})
        for (int32 Index = 0; Index < 15; ++Index)
        {
            const double Size = Rubble.FRandRange(32.f, 83.f);
            AddShape(Batches, EShape::Sphere, Index % 3 == 0 ? B::WallPale : B::Stone,
                {-900. + Rubble.FRandRange(-210.f, 210.f), Side * (1080. + Rubble.FRandRange(-135.f, 135.f)), Size * .4},
                {Size * .78, Size, Size * .8});
        }
    return Batches;
}
