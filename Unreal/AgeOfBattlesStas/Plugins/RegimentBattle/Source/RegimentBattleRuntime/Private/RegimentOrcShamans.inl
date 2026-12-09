// Totems are carved silhouettes, sized for the same right-hand grip as the other spell staffs.
FRegimentAncientFigure BuildOrcShamanStaff(FantasyFigure Style)
{
    FRegimentAncientFigure Staff;
    const bool Wolf = Style == FantasyFigure::OrcWolfShaman;
    const bool Tiger = Style == FantasyFigure::OrcTigerShaman;
    Bar(Staff, M::Wood, {0, 0, -68}, {0, 0, 52}, 7, P::Disc);
    Bar(Staff, M::Wood, {0, 0, 49}, {-5, 0, 84}, 8, P::Disc);
    Bar(Staff, M::Leather, {0, 0, -8}, {0, 0, 10}, 8, P::Disc);
    Part(Staff, P::Disc, M::Bronze, {-5, 0, 79}, {13, 13, 8});
    if (Wolf)
    {
        Part(Staff, P::BeveledBlock, M::GreyWool, {-4, 0, 91}, {21, 21, 22});
        Part(Staff, P::BeveledBlock, M::Ivory, {8, 0, 92}, {20, 14, 11}, FRotator(14, 0, 0));
        for (double Side : {-1., 1.})
            Part(Staff, P::Taper, M::Dark, {-8, Side * 8, 105}, {10, 10, 18}, FRotator(-10, 0, -Side * 14));
    }
    else if (Tiger)
    {
        Part(Staff, P::BeveledBlock, M::Ochre, {-4, 0, 94}, {23, 31, 23});
        for (double Side : {-1., 1.})
        {
            Part(Staff, P::Ellipsoid, M::Dark, {-7, Side * 13, 104}, {9, 10, 9});
            Part(Staff, P::BeveledBlock, M::Dark, {8, Side * 8, 97}, {3, 5, 12}, FRotator(0, 0, Side * 29));
            Bar(Staff, M::Ivory, {7, Side * 10, 89}, {10, Side * 9, 74}, 5, P::Taper);
        }
    }
    else
    {
        Part(Staff, P::Frustum, M::Ivory, {-4, 0, 92}, {17, 26, 22}, FRotator(180, 0, 0));
        for (double Side : {-1., 1.})
        {
            Bar(Staff, M::Ochre, {-5, Side * 9, 98}, {-6, Side * 25, 99}, 8, P::Disc);
            Bar(Staff, M::Ivory, {-6, Side * 24, 98}, {-2, Side * 32, 113}, 7, P::Taper);
        }
    }
    return Staff;
}

void AddOrcShamanDress(FRegimentAncientFigure& Model, FantasyFigure Style, bool bProxy)
{
    using A = ERegimentFigureAnchor;
    const bool Wolf = Style == FantasyFigure::OrcWolfShaman;
    const bool Tiger = Style == FantasyFigure::OrcTigerShaman;
    const M Pelt = Wolf ? M::GreyWool : Tiger ? M::Ochre : M::Chestnut;
    const auto Garment = [&](P Shape, M Surface, FVector At, FVector Size, A Anchor,
        FRotator Rotation = FRotator::ZeroRotator)
    {
        Part(Model, Shape, Surface, At, Size, Rotation);
        Model.Parts.Last().Anchor = Anchor;
    };
    Garment(P::Ellipsoid, M::Green, {4, 0, 109}, {49, 67, 55}, A::Torso, FRotator(-16, 0, 0));
    Garment(P::Frustum, M::Leather, {1, 0, 83}, {47, 57, 28}, A::Torso);
    Garment(P::Disc, M::Dark, {3, 0, 90}, {49, 61, 8}, A::Torso);
    Garment(P::BeveledBlock, M::Paint, {25, 3, 77}, {8, 24, 30}, A::Torso, FRotator(-9, 0, 0));
    if (Wolf)
    {
        // A forked long grey pelt, carried low over one shoulder.
        Garment(P::Ellipsoid, Pelt, {-7, -21, 128}, {46, 39, 21}, A::LeftShoulder, FRotator(-12, 0, -16));
        for (double Side : {-1., 1.})
            Garment(P::Frustum, Pelt, {-22, -9 + Side * 9, 100}, {13, 18, 54}, A::Torso,
                FRotator(174, 0, Side * 13));
        Garment(P::BeveledBlock, M::Ivory, {26, -13, 120}, {7, 9, 19}, A::Torso, FRotator(4, 0, -28));
    }
    else if (Tiger)
    {
        // Diagonal ochre hide with three dark marks readable from the front.
        Garment(P::BeveledBlock, Pelt, {23, 2, 112}, {12, 25, 55}, A::Torso, FRotator(-12, 0, -36));
        Garment(P::Ellipsoid, Pelt, {-5, 25, 128}, {44, 37, 22}, A::RightShoulder);
        for (int32 I = -1; I <= 1; ++I)
            Garment(P::BeveledBlock, M::Dark, {29. + I * 2, 3. + I * 5, 113. + I * 9},
                {5, 16, 5}, A::Torso, FRotator(-12, 0, 13));
    }
    else
    {
        // Square yoke and downturned horn toggles make the aurochs wider across the shoulders.
        Garment(P::BeveledBlock, Pelt, {-7, 0, 127}, {39, 78, 20}, A::Torso, FRotator(-10, 0, 0));
        for (double Side : {-1., 1.})
            Garment(P::Taper, M::Ivory, {12, Side * 31, 118}, {10, 11, 24},
                Side < 0 ? A::LeftShoulder : A::RightShoulder, FRotator(162, 0, Side * 18));
    }
    if (!bProxy)
    {
        Garment(P::Ellipsoid, M::Leather, {7, 28, 85}, {16, 14, 20}, A::Torso);
        Garment(P::Disc, M::Bronze, {26, 3, 89}, {10, 10, 4}, A::Torso, FRotator(90, 0, 0));
    }
}
