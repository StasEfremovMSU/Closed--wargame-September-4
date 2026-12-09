using ADress = ERegimentFigureAnchor;

void DressPart(FRegimentAncientFigure& Model, P Shape, M Surface, FVector At, FVector Size,
    ADress Anchor = ADress::Torso, FRotator Rotation = FRotator::ZeroRotator)
{
    Part(Model, Shape, Surface, At, Size, Rotation);
    Model.Parts.Last().Anchor = Anchor;
}

bool IsCrownPlateKnight(FantasyFigure Style)
{
    return Style == FantasyFigure::CrownRider || Style == FantasyFigure::CrownHeavySwordRider ||
        Style == FantasyFigure::CrownVeteranSwordRider || Style == FantasyFigure::CrownVeteranLanceRider;
}

FRegimentAncientFigure CrownPlateDress(bool bVeteran, bool bProxy)
{
    using A = ADress;
    FRegimentAncientFigure Model;

    // Bevor and visor meet over the coif. The recessed-looking slit stays below the brow of the helmet dome.
    DressPart(Model, P::Ellipsoid, M::Iron, {-1, 0, 159}, {43, 41, 38}, A::Head);
    DressPart(Model, P::BeveledBlock, M::Iron, {10, 0, 144}, {36, 34, 24}, A::Head, FRotator(8, 0, 0));
    DressPart(Model, P::BeveledBlock, M::Iron, {13, 0, 157}, {28, 37, 17}, A::Head, FRotator(-7, 0, 0));
    DressPart(Model, P::BeveledBlock, M::Dark, {27, 0, 157}, {4, 27, 3.8}, A::Head);
    DressPart(Model, P::BeveledBlock, M::Iron, {-13, 0, 144}, {21, 33, 17}, A::Head, FRotator(-12, 0, 0));
    DressPart(Model, P::BeveledBlock, M::Iron, {3, 0, 129}, {35, 40, 10});
    if (bVeteran)
    {
        DressPart(Model, P::Ellipsoid, M::Paint, {-7, 0, 177}, {36, 10, 16}, A::Head, FRotator(-17, 0, 0));
        DressPart(Model, P::Taper, M::Scarlet, {-18, 0, 178}, {19, 9, 28}, A::Head, FRotator(-53, 0, 0));
    }

    // A solid rounded breastplate over the backplate and a stepped fauld around the waist.
    DressPart(Model, P::BeveledBlock, M::Iron, {-6, 0, 110}, {35, 54, 41});
    DressPart(Model, P::Ellipsoid, M::Iron, {11, 0, 111}, {44, 58, 46}, A::Torso, FRotator(-6, 0, 0));
    DressPart(Model, P::BeveledBlock, M::Iron, {23, 0, 112}, {17, 12, 32}, A::Torso, FRotator(-7, 0, 0));
    for (int32 Row = 0; Row < 3; ++Row)
        DressPart(Model, P::BeveledBlock, M::Iron, {1, 0, 92. - Row * 6.}, {39. + Row * 3., 47. + Row * 3., 8});
    if (bVeteran)
        DressPart(Model, P::Disc, M::Bronze, {32, 0, 116}, {11, 11, 2.5}, A::Torso, FRotator(90, 0, 0));

    for (double Side : {-1., 1.})
    {
        const A Shoulder = Side < 0 ? A::LeftShoulder : A::RightShoulder;
        const A Thigh = Side < 0 ? A::LeftThigh : A::RightThigh;
        DressPart(Model, P::Ellipsoid, M::Iron, {-1, Side * 28, 122}, {37, 27, 22}, Shoulder,
            FRotator(0, 0, Side * 14));
        DressPart(Model, P::BeveledBlock, M::Iron, {0, Side * 35, 108}, {24, 25, 20}, Shoulder,
            FRotator(-9, 0, Side * 10));
        if (!bProxy)
        {
            DressPart(Model, P::BeveledBlock, M::Iron, {0, Side * 30, 115}, {32, 22, 8}, Shoulder,
                FRotator(-5, 0, Side * 14));
            const A Forearm = Side < 0 ? A::LeftForearm : A::RightForearm;
            const A Shin = Side < 0 ? A::LeftShin : A::RightShin;
            DressPart(Model, P::BeveledBlock, M::Iron, {0, Side * 58, 105}, {19, 25, 18}, Forearm);
            DressPart(Model, P::BeveledBlock, M::Iron, {1, Side * 68, 105}, {19, 7, 17}, Forearm);
            DressPart(Model, P::BeveledBlock, M::Iron, {5, Side * 12, 19}, {19, 19, 25}, Shin,
                FRotator(6, 0, 0));
            DressPart(Model, P::Ellipsoid, M::Iron, {9, Side * 12, 30}, {16, 20, 15}, Shin);
            DressPart(Model, P::Disc, bVeteran ? M::Bronze : M::Iron, {18, Side * 28, 113}, {10, 10, 4}, Shoulder,
                FRotator(90, 0, 0));
        }
        DressPart(Model, P::BeveledBlock, M::Iron, {5, Side * 14, 51}, {24, 22, 34}, Thigh,
            FRotator(-9, 0, Side * 9));
        DressPart(Model, P::BeveledBlock, M::Iron, {11, Side * 14, 68}, {23, 23, 11}, Thigh,
            FRotator(-13, 0, Side * 9));
    }
    return Model;
}

FRegimentAncientFigure CrownMageDress(FantasyFigure Style, bool bProxy)
{
    using A = ADress;
    M Cloth = M::Scarlet;
    switch (Style)
    {
    case FantasyFigure::CrownNatureMage: Cloth = M::Green; break;
    case FantasyFigure::CrownAirMage: Cloth = M::Linen; break;
    case FantasyFigure::CrownWaterMage: Cloth = M::RoyalAzure; break;
    case FantasyFigure::CrownIllusionMage: Cloth = M::SunYellow; break;
    case FantasyFigure::CrownThunderMage:
    case FantasyFigure::CrownAbsoluteMage: Cloth = M::Ivory; break;
    default: break;
    }

    FRegimentAncientFigure Model;
    // The brim and crown overlap at the head's center, with the face clear below.
    DressPart(Model, P::Disc, Cloth, {1, 0, 161}, {51, 49, 5}, A::Head);
    DressPart(Model, P::Taper, Cloth, {1, 0, 181}, {39, 39, 40}, A::Head);
    const M Trim = Style == FantasyFigure::CrownThunderMage ? M::Iron : M::Bronze;
    DressPart(Model, P::Disc, Trim, {1, 0, 165}, {37, 37, 4}, A::Head);

    DressPart(Model, P::Ellipsoid, Cloth, {-1, 0, 109}, {45, 54, 53});
    DressPart(Model, P::Disc, Cloth, {0, 0, 123}, {39, 54, 18});
    DressPart(Model, P::BeveledBlock, Cloth, {-20, 0, 96}, {14, 46, 67},
        A::Torso, FRotator(8, 0, 0));
    DressPart(Model, P::Disc, M::Leather, {1, 0, 84}, {44, 49, 7});
    DressPart(Model, P::Disc, Trim, {24, 0, 117}, {10, 10, 4}, A::Torso, FRotator(90, 0, 0));
    for (double Side : {-1., 1.})
    {
        const A Thigh = Side < 0 ? A::LeftThigh : A::RightThigh;
        DressPart(Model, P::BeveledBlock, Cloth, {-1, Side * 13, 61}, {37, 27, 47},
            Thigh, FRotator(-6, 0, Side * 5));
        if (!bProxy)
        {
            const A Forearm = Side < 0 ? A::LeftForearm : A::RightForearm;
            DressPart(Model, P::Ellipsoid, Cloth, {0, Side * 53, 105}, {15, 22, 16}, Forearm);
        }
    }
    return Model;
}

FRegimentAncientFigure CrownFieldDress(FFantasyRole Role, bool bProxy)
{
    using A = ADress;
    FRegimentAncientFigure Model;
    const bool bVeteran = IsFantasyVeteranRole(Role);
    const bool bBow = IsFantasyBowRole(Role);
    const bool bCrossbow = Role == FFantasyRole::Crossbow || Role == FFantasyRole::CrossbowRider;
    const bool bMissile = bBow || bCrossbow;

    const double HelmetForward = Role == FFantasyRole::Sword || Role == FFantasyRole::VeteranSword ? 6. : 0.;
    Part(Model, P::Ellipsoid, M::Iron, {HelmetForward - 4, 0, 162}, {38, 36, 28});
    Part(Model, P::Disc, M::Iron, {HelmetForward - 2, 0, 156}, bMissile ? FVector(51, 45, 5) : FVector(43, 40, 5));
    if (bVeteran)
        Part(Model, P::BeveledBlock, M::Bronze, {HelmetForward + 16, 0, 166}, {8, 15, 5});
    FitHeadgear(Model, 0);

    DressPart(Model, P::BeveledBlock, bMissile ? M::Paint : M::GreyWool, {0, 0, 107}, {39, 50, 45});
    DressPart(Model, P::BeveledBlock, M::Paint, {14, 0, 107}, {17, bVeteran ? 27. : 43., 42});
    DressPart(Model, P::BeveledBlock, M::Leather, {1, 0, 83}, {41, 52, 8});
    DressPart(Model, P::Disc, M::Bronze, {23, 0, 84.}, {10, 10, 4}, A::Torso, FRotator(90, 0, 0));
    for (double Side : {-1., 1.})
    {
        const A Shoulder = Side < 0 ? A::LeftShoulder : A::RightShoulder;
        const A Thigh = Side < 0 ? A::LeftThigh : A::RightThigh;
        if (!bMissile)
            DressPart(Model, P::BeveledBlock, bVeteran ? M::Iron : M::GreyWool, {0, Side * 25, 122},
                {bVeteran ? 35. : 28., bVeteran ? 24. : 17., 13}, Shoulder, FRotator(0, 0, Side * 14));
        if (!bProxy)
            DressPart(Model, P::BeveledBlock, M::Paint, {-1, Side * 13, 73.},
                {34, 23, 20.}, Thigh, FRotator(-6, 0, Side * 7));
    }
    if (bMissile)
        Bar(Model, M::Leather, {-20, 13, bCrossbow ? 88. : 76.}, {-24, 22, bCrossbow ? 116. : 139.},
            bCrossbow ? 19. : 14., P::Disc, F::Quiver);
    if (bVeteran)
        DressPart(Model, P::BeveledBlock, M::Paint, {-22, 0, 102.}, {9, 36, 42.},
            A::Torso, FRotator(10, 0, 0));
    return Model;
}

void GraveSkull(FRegimentAncientFigure& Model)
{
    using A = ADress;
    DressPart(Model, P::BeveledBlock, M::Dark, {-2, 0, 128}, {24, 23, 33}, A::Head);
    DressPart(Model, P::Ellipsoid, M::Ivory, {2, 0, 149}, {35, 34, 33}, A::Head);
    DressPart(Model, P::BeveledBlock, M::Ivory, {11, 0, 142}, {19, 28, 16}, A::Head);
    DressPart(Model, P::BeveledBlock, M::Ivory, {9, 0, 133}, {19, 21, 8}, A::Head, FRotator(-5, 0, 0));
    DressPart(Model, P::Taper, M::Dark, {20, 0, 144}, {4, 5, 5}, A::Head, FRotator(90, 0, 0));
    DressPart(Model, P::BeveledBlock, M::Dark, {21.4, 0, 136}, {3, 16, 3}, A::Head);
    for (double Side : {-1., 1.})
    {
        DressPart(Model, P::BeveledBlock, M::Dark, {20, Side * 7.7, 151}, {4, 10, 6}, A::Head,
            FRotator(0, 0, Side * 11));
    }
}

FRegimentAncientFigure GraveMageDress(bool bProxy, bool bCloak)
{
    using A = ADress;
    FRegimentAncientFigure Model;
    DressPart(Model, P::BeveledBlock, M::Linen, {0, 0, 126}, {24, 23, 24}, A::Head);
    DressPart(Model, P::Ellipsoid, M::Linen, {3, 0, 149}, {35, 33, 33}, A::Head);
    DressPart(Model, P::BeveledBlock, M::Linen, {9, 0, 140}, {23, 23, 16}, A::Head);
    DressPart(Model, P::BeveledBlock, M::Linen, {19, 0, 147}, {7, 5, 10}, A::Head, FRotator(-6, 0, 0));
    DressPart(Model, P::Block, M::Leather, {21, 0, 137}, {2, 9.5, 1.4}, A::Head);
    for (double Side : {-1., 1.})
    {
        DressPart(Model, P::BeveledBlock, M::GreyWool, {19, Side * 6.8, 151}, {3, 8.3, 3.2}, A::Head);
        DressPart(Model, P::Block, M::Ivory, {20.5, Side * 6.8, 151}, {1.8, 6.8, 1.9}, A::Head);
        DressPart(Model, P::Block, M::Dark, {21.4, Side * 6.2, 151}, {1, 2.4, 1.9}, A::Head);
        DressPart(Model, P::BeveledBlock, M::Dark, {19, Side * 7, 154}, {3.8, 9, 2.4}, A::Head,
            FRotator(0, 0, Side * 8));
    }

    // Side part, swept crown and two distinct locks framing the exposed face.
    DressPart(Model, P::Ellipsoid, M::Dark, {-5, -2, 163}, {36, 37, 19}, A::Head, FRotator(-15, 0, 13));
    DressPart(Model, P::BeveledBlock, M::Dark, {-10, 0, 145}, {19, 31, 33}, A::Head);
    DressPart(Model, P::BeveledBlock, M::Dark, {0, -15, 148}, {19, 9, 29}, A::Head, FRotator(-13, 0, -13));
    DressPart(Model, P::Taper, M::Dark, {5, 14, 144}, {16, 10, 36}, A::Head, FRotator(179, 0, -24));
    DressPart(Model, P::Ellipsoid, M::Navy, {2, -6, 169}, {24, 14, 6}, A::Head, FRotator(-14, 24, 8));

    DressPart(Model, P::BeveledBlock, M::Dark, {0, 0, 102}, {43, 53, 54});
    DressPart(Model, P::BeveledBlock, M::Navy, {19, 0, 103}, {10, 33, 48});
    DressPart(Model, P::BeveledBlock, M::Leather, {3, 0, 81}, {43, 53, 7});
    DressPart(Model, P::BeveledBlock, M::Dark, {-9, 0, 129}, {29, 50, 14}, A::Torso, FRotator(-9, 0, 0));
    if (bCloak)
    {
        DressPart(Model, P::BeveledBlock, M::Navy, {-25, 0, 85}, {14, 54, 78}, A::Torso, FRotator(12, 0, 0));
        DressPart(Model, P::BeveledBlock, M::Dark, {-28, -19, 83}, {13, 20, 78}, A::Torso, FRotator(13, 0, -9));
        DressPart(Model, P::BeveledBlock, M::Dark, {-26, 19, 88}, {13, 24, 69}, A::Torso, FRotator(14, 0, 9));
    }
    else
    {
        DressPart(Model, P::BeveledBlock, M::Leather, {-20, 7, 103}, {9, 10, 43}, A::Torso, FRotator(0, 0, 18));
        DressPart(Model, P::BeveledBlock, M::Navy, {2, -25, 121}, {27, 16, 13}, A::LeftShoulder, FRotator(0, 0, -15));
        DressPart(Model, P::BeveledBlock, M::Navy, {0, 25, 119}, {27, 16, 13}, A::RightShoulder, FRotator(0, 0, 15));
    }
    DressPart(Model, P::Disc, M::Bronze, {25, -12, 121}, {10, 10, 3}, A::Torso, FRotator(90, 0, 0));
    for (double Side : {-1., 1.})
    {
        const A Thigh = Side < 0 ? A::LeftThigh : A::RightThigh;
        DressPart(Model, P::BeveledBlock, M::Dark, {-2, Side * 13, 61}, {39, 24, 43}, Thigh,
            FRotator(-6, 0, Side * 7));
    }

    // Hip lantern with a visible soul inside a separate cage. The top loop joins the belt.
    DressPart(Model, P::BeveledBlock, M::Leather, {-5, -31, 82}, {7, 13, 5});
    DressPart(Model, P::Ring, M::Bronze, {-5, -37, 79}, {11, 11, 3}, A::Torso, FRotator(0, 0, 90));
    DressPart(Model, P::Disc, M::Bronze, {-5, -37, 72}, {17, 17, 4});
    DressPart(Model, P::Disc, M::Bronze, {-5, -37, 52}, {16, 16, 4});
    DressPart(Model, P::Ellipsoid, M::Green, {-5, -37, 62}, {13, 13, 18});
    if (!bProxy)
    {
        for (double X : {-11., 1.})
            for (double Y : {-43., -31.})
                Bar(Model, M::Bronze, {X, Y, 52}, {X, Y, 72}, 2.0, P::Disc);
        DressPart(Model, P::Ellipsoid, M::Ivory, {-2, -42, 63}, {4, 3, 7});
    }
    return Model;
}

FRegimentAncientFigure GraveLegionDress(FFantasyRole Role, bool bProxy)
{
    using A = ADress;
    FRegimentAncientFigure Model;
    const bool bBow = IsFantasyBowRole(Role);
    const bool bVeteran = IsFantasyVeteranRole(Role);
    const bool bAuxiliary = Role == FFantasyRole::Rider || Role == FFantasyRole::BowRider || Role == FFantasyRole::Spear || Role == FFantasyRole::VeteranSpear || Role == FFantasyRole::Halberd;
    const bool bMail = bBow || Role == FFantasyRole::Rider || Role == FFantasyRole::Spear || Role == FFantasyRole::VeteranSpear;
    const M Cloth = bBow ? M::Navy : bAuxiliary ? M::Leather : M::Scarlet;
    const M Metal = bAuxiliary ? M::Bronze : M::Iron;
    GraveSkull(Model);

    if (bBow)
    {
        DressPart(Model, P::Ellipsoid, Metal, {-3, 0, 163}, {36, 36, 24}, A::Head);
        DressPart(Model, P::BeveledBlock, Metal, {3, 0, 157}, {34, 36, 4}, A::Head);
        DressPart(Model, P::BeveledBlock, Metal, {-13, 0, 149}, {21, 33, 7}, A::Head, FRotator(-15, 0, 0));
    }
    else
    {
        DressPart(Model, P::Ellipsoid, Metal, {-3, 0, 164}, {38, 38, 27}, A::Head);
        DressPart(Model, P::BeveledBlock, Metal, {4, 0, 156}, {33, 38, 5}, A::Head);
        DressPart(Model, P::BeveledBlock, Metal, {-13, 0, 148}, {24, 37, 10}, A::Head, FRotator(-15, 0, 0));
    }
    for (double Side : {-1., 1.})
        DressPart(Model, P::BeveledBlock, Metal, {7, Side * 15, 145}, {15, 6, bBow ? 12. : 18.}, A::Head,
            FRotator(3, 0, Side * 14));
    if (bVeteran && !bBow)
        DressPart(Model, P::Ellipsoid, M::Scarlet, {-5, 0, 178}, {41, 9, 18}, A::Head, FRotator(-13, 0, 0));

    const int32 Rows = bAuxiliary ? 4 : 5;
    const double Span = bBow ? 34. : bAuxiliary ? 45. : 51.;
    const double Depth = bBow ? 30. : 44.;
    DressPart(Model, P::BeveledBlock, Cloth, {0, 0, 100}, {bBow ? 27. : 35., Span - 7., 54});
    if (bMail)
    {
        DressPart(Model, P::BeveledBlock, M::GreyWool, {0, 0, 104}, {bBow ? 31. : 42., bBow ? 34. : 48., 47});
        if (!bProxy)
        {
            for (int32 Row = 0; Row < 6; ++Row)
            {
                for (int32 Column = -2; Column <= 2; ++Column)
                {
                    const double Spacing = bBow ? 5.3 : 7.5;
                    const double Y = (Column + (Row % 2) * .5 - .25) * Spacing;
                    const double Link = Spacing * 1.12;
                    DressPart(Model, P::Ring, M::Iron, {bBow ? 15.5 : 21., Y, 87. + Row * 7.},
                        {Link, Link, 2.5}, A::Torso, FRotator(90, 0, 0));
                }
            }
        }
    }
    else
    {
        // The lower edge of each lamina stands proud of the one above, then wraps around the flank.
        for (int32 Row = 0; Row < Rows; ++Row)
        {
            const double Z = 110. - Row * 5.2;
            const double Width = Span + Row * .42;
            DressPart(Model, P::BeveledBlock, Metal, {2, 0, Z}, {Depth + Row * .6, Width, 6.5}, A::Torso,
                FRotator(1.5, 0, 0));
            DressPart(Model, P::BeveledBlock, M::Dark, {Depth * .5 + 2.5 + Row * .3, 0, Z - 2.6}, {2.3, Width * .82, 1.4});
        }
        DressPart(Model, P::BeveledBlock, Metal, {4, 0, 119}, {40, Span - 3., 13});
    }
    DressPart(Model, P::BeveledBlock, M::Leather, {2, 0, 82},
        {bBow ? 32. : 42., bBow ? 35. : 52., 7});
    DressPart(Model, P::BeveledBlock, M::Bronze, {bBow ? 19. : 25., 0, 83}, {5, 9, 7});
    for (double Side : {-1., 1.})
    {
        const A Shoulder = Side < 0 ? A::LeftShoulder : A::RightShoulder;
        const A Thigh = Side < 0 ? A::LeftThigh : A::RightThigh;
        if (bMail && !bBow)
        {
            DressPart(Model, P::BeveledBlock, M::GreyWool, {0, Side * 25, 117}, {34, 17, 21}, Shoulder,
                FRotator(0, 0, Side * 12));
        }
        else if (!bBow)
        {
            DressPart(Model, P::BeveledBlock, Metal, {-1, Side * 24, 124}, {34, 18, 9}, Shoulder,
                FRotator(0, 0, Side * 15));
            DressPart(Model, P::BeveledBlock, Metal, {-1, Side * 27, 118}, {32, 16, 8}, Shoulder,
                FRotator(0, 0, Side * 20));
        }
        DressPart(Model, P::BeveledBlock, Cloth, {1, Side * (bBow ? 9. : 13.), 73},
            {bBow ? 30. : 36., bBow ? 17. : 24., 20}, Thigh);
        if (!bBow && !bProxy)
        {
            for (double Each : {8., 16., 24.})
                DressPart(Model, P::BeveledBlock, bVeteran ? M::Scarlet : M::Leather,
                    {21, Side * Each, 72}, {5, 5, bVeteran ? 23. : 16.}, Thigh, FRotator(-8, 0, Side * 7));
            if (!bMail)
                DressPart(Model, P::Disc, M::Bronze, {25, Side * 13, 118}, {5.8, 5.8, 2}, A::Torso,
                    FRotator(90, 0, 0));
        }
    }
    if (bBow)
    {
        Bar(Model, M::Leather, {-18, 12, 76}, {-22, 18, 137}, 12, P::Disc, F::Quiver);
        DressPart(Model, P::BeveledBlock, M::Leather, {16, 0, 103}, {4, 5, 43}, A::Torso, FRotator(0, 0, -32));
        if (!bProxy)
        {
            for (double Side : {-1., 1.})
            {
                DressPart(Model, P::BeveledBlock, M::GreyWool, {-1, Side * 19, 107}, {20, 14, 17},
                    Side < 0. ? A::LeftShoulder : A::RightShoulder);
                DressPart(Model, P::BeveledBlock, M::Ivory, {0, Side * 34, 105}, {8, 29, 9},
                    Side < 0. ? A::LeftShoulder : A::RightShoulder);
                DressPart(Model, P::BeveledBlock, M::Ivory, {0, Side * 58, 104}, {7, 26, 8},
                    Side < 0. ? A::LeftForearm : A::RightForearm);
                DressPart(Model, P::BeveledBlock, M::Ivory, {1, Side * 72, 104}, {10, 12, 10},
                    Side < 0. ? A::LeftForearm : A::RightForearm);
                DressPart(Model, P::BeveledBlock, M::Ivory, {1, Side * 12, 45}, {10, 10, 41},
                    Side < 0. ? A::LeftThigh : A::RightThigh);
                DressPart(Model, P::BeveledBlock, M::Ivory, {0, Side * 12, 23}, {9, 10, 32},
                    Side < 0. ? A::LeftShin : A::RightShin);
                DressPart(Model, P::BeveledBlock, M::Leather, {4, Side * 12, 7}, {21, 12, 12},
                    Side < 0. ? A::LeftShin : A::RightShin);
            }
        }
    }
    return Model;
}

FRegimentAncientFigure BuildCrownGraveDress(FantasyFigure Style, bool bProxy)
{
    if (RegimentRoyalMageFigure(Style))
        return CrownMageDress(Style, bProxy);
    const auto Role = FantasyRole(Style);
    if (FantasyFigureArmy(Style) == FantasyFigure::CrownSword)
        return IsCrownPlateKnight(Style) ? CrownPlateDress(IsFantasyVeteranRole(Role), bProxy) : CrownFieldDress(Role, bProxy);
    if (Style == FantasyFigure::GraveMage || Style == FantasyFigure::GraveMageUncloaked || Style == FantasyFigure::GraveMountedNecromancer)
        return GraveMageDress(bProxy, Style != FantasyFigure::GraveMageUncloaked);
    return GraveLegionDress(Role, bProxy);
}

FRegimentAncientFigure BuildGraveMageStaff()
{
    FRegimentAncientFigure Model;
    Bar(Model, M::Dark, {0, 0, -59}, {0, 0, 95}, 5, P::Disc);
    Bar(Model, M::Leather, {0, 0, -11}, {0, 0, 11}, 6.4, P::Disc);
    Part(Model, P::Disc, M::Bronze, {0, 0, -55}, {7, 7, 6});
    Part(Model, P::Disc, M::Bronze, {0, 0, 87}, {11, 11, 7});
    Part(Model, P::Frustum, M::Iron, {0, 0, 96}, {11, 13, 20});

    // The forged crescent opens away from the pole, with a bright edge and a dark spine.
    Part(Model, P::BeveledBlock, M::Dark, {0, 11, 103}, {8.5, 31, 14}, FRotator(0, 0, -28));
    Part(Model, P::BeveledBlock, M::Iron, {0, 15, 107}, {6.6, 30, 11}, FRotator(0, 0, -28));
    Part(Model, P::Taper, M::Iron, {0, 30, 107}, {6, 13, 23}, FRotator(0, 0, -72));
    Part(Model, P::Taper, M::Iron, {0, -4, 110}, {7, 16, 28}, FRotator(0, 0, 27));
    Part(Model, P::Disc, M::Bronze, {4, 8, 104}, {9, 9, 2}, FRotator(90, 0, 0));
    Part(Model, P::Ellipsoid, M::Green, {5, 8, 104}, {4, 6, 6});
    return Model;
}
