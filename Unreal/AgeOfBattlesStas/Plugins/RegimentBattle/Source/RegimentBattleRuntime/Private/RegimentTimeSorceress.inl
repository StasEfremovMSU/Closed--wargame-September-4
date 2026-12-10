// Geometry is in the dress frame (+X forward). The detailed sleeves use the
// stock rig's T-pose; the distant mesh is assembled in its standing pose.
FRegimentAncientFigure TimeSorceressDress(bool bProxy)
{
    using A = ERegimentFigureAnchor;
    FRegimentAncientFigure Model;
    const auto Add = [&](P Shape, M Surface, FVector At, FVector Size, A Anchor = A::Torso,
                         FRotator Rotation = FRotator::ZeroRotator)
    {
        DressPart(Model, Shape, Surface, At, Size, Anchor, Rotation);
    };

    // High collar, belted wrap, and an asymmetric pearl-grey shoulder mantle.
    Add(P::Ellipsoid, M::Seafoam, {0, 0, 103}, {39, 47, 55});
    Add(P::Frustum, M::Seafoam, {0, 0, 79}, {45, 50, 37});
    Add(P::Disc, M::Bronze, {0, 0, 87}, {43, 48, 5});
    Add(P::BeveledBlock, M::Leather, {15, 0, 103}, {5, 7, 37}, A::Torso, FRotator(0, 0, 28));
    Add(P::Ellipsoid, M::Bronze, {16, -6, 116}, {7, 12, 12}, A::Torso);
    Add(P::Ellipsoid, M::Ivory, {1, -6, 125}, {42, 44, 13}, A::Torso, FRotator(0, 0, -13));
    Add(P::Ellipsoid, M::Skin, {2, 0, 135}, {15, 17, 22}, A::Head);
    Add(P::Ellipsoid, M::Skin, {3, 0, 147}, {27, 24, 31}, A::Head);
    Add(P::Ellipsoid, M::Ivory, {-2, 0, 156}, {29, 27, 17}, A::Head, FRotator(14, 0, 0));
    Add(P::Ellipsoid, M::Ivory, {-10, 0, 145}, {16, 25, 30}, A::Head, FRotator(-13, 0, 0));
    Add(P::Taper, M::Ivory, {-14, -5, 129}, {12, 14, 29}, A::Head, FRotator(165, 0, -8));
    Add(P::Disc, M::Bronze, {-13, -4, 137}, {14, 16, 4}, A::Head);
    Add(P::Ellipsoid, M::Skin, {15.2, 0, 146}, {6, 5, 9}, A::Head);
    Add(P::Ellipsoid, M::Leather, {14.5, 0, 141}, {1.8, 6, 1.4}, A::Head);

    for (double Side : {-1., 1.})
    {
        const auto Shoulder = Side < 0 ? A::LeftShoulder : A::RightShoulder;
        const auto Forearm = Side < 0 ? A::LeftForearm : A::RightForearm;
        const auto Thigh = Side < 0 ? A::LeftThigh : A::RightThigh;
        const auto Shin = Side < 0 ? A::LeftShin : A::RightShin;
        const FVector EarRoot(-1, Side * 10, 146), EarTip(-11, Side * 24, 157);
        Bar(Model, M::Skin, EarRoot, EarTip, 8, P::Taper, F::Ear);
        Model.Parts.Last().Anchor = A::Head;
        Add(P::Ellipsoid, M::Dark, {14.8, Side * 5.7, 150}, {2.1, 4.7, 2.2}, A::Head,
            FRotator(0, Side * 16, Side * 7));
        const FVector ShoulderAt = bProxy ? FVector(2, Side * 22, 119) : FVector(-1, Side * 24, 109);
        const FVector Elbow = bProxy ? FVector(9, Side * 26, 101) : FVector(0, Side * 47, 105);
        const FVector Palm = bProxy ? FVector(21, Side * 28, 93) : FVector(0, Side * 71, 104);
        Bar(Model, M::Seafoam, ShoulderAt, Elbow, 18, P::Ellipsoid);
        Model.Parts.Last().Anchor = Shoulder;
        Bar(Model, M::Seafoam, Elbow, Palm, 16, P::Frustum);
        Model.Parts.Last().Anchor = Forearm;
        Bar(Model, M::Bronze, FMath::Lerp(Elbow, Palm, .75), FMath::Lerp(Elbow, Palm, .92), 15, P::Disc);
        Model.Parts.Last().Anchor = Forearm;
        if (bProxy)
            Add(P::Ellipsoid, M::Skin, Palm, {12, 10, 13}, Forearm);
        Add(P::Frustum, M::Seafoam, {-2, Side * 12, 57}, {43, 26, 52}, Thigh,
            FRotator(-5, 0, Side * 7));
        Add(P::Taper, M::Linen, {16, Side * 11, 58}, {8, 17, 48}, Thigh,
            FRotator(174, 0, Side * 8));
        Add(P::Ellipsoid, M::Leather, {0, Side * 12, 21}, {15, 14, 34}, Shin);
        Add(P::BeveledBlock, M::Leather, {4, Side * 12, 7}, {21, 14, 12}, Shin);
        if (!bProxy)
        {
            Add(P::Ellipsoid, M::Bronze, {13, Side * 6, 153.7}, {3, 7, 1.7}, A::Head);
            Add(P::Taper, M::Iron, {-7, Side * 12, 149}, {7, 5, 19}, A::Head, FRotator(167, 0, Side * 10));
            Add(P::Disc, M::Bronze, {19, Side * 8, 118}, {5, 5, 3}, A::Torso, FRotator(90, 0, 0));
        }
    }
    return Model;
}

FRegimentAncientFigure TimeSorceressStaff()
{
    FRegimentAncientFigure Model;
    Bar(Model, M::Dark, {0, 0, -63}, {0, 0, 80}, 4.8, P::Disc);
    Part(Model, P::Disc, M::Leather, {0, 0, 0}, {6, 6, 19});
    Part(Model, P::Taper, M::Iron, {0, 0, -64}, {6, 6, 8}, FRotator(180, 0, 0));
    for (double Z : {80., 107.})
        Part(Model, P::Disc, M::Bronze, {0, 0, Z}, {22, 22, 4});
    for (double Angle : {0., 120., 240.})
    {
        const FVector Post = FRotator(0, Angle, 0).RotateVector({9, 0, 0});
        Bar(Model, M::Bronze, Post + FVector(0, 0, 80), Post + FVector(0, 0, 107), 2.8, P::Disc);
    }
    Part(Model, P::Taper, M::Seafoam, {0, 0, 87.}, {14, 14, 14});
    Part(Model, P::Taper, M::Ivory, {0, 0, 100.}, {14, 14, 14}, FRotator(180, 0, 0));
    return Model;
}

FRegimentAncientFigure TimeSorceressSkiff()
{
    FRegimentAncientFigure Model;
    Model.bGenerateSimplifiedLod = true;
    Part(Model, P::Ellipsoid, M::Seafoam, {0, 0, -9}, {158, 73, 16});
    Part(Model, P::BeveledBlock, M::Dark, {0, 0, -3}, {105, 50, 6});
    Part(Model, P::Ring, M::Bronze, {0, 0, -.2}, {47, 47, 1});
    for (double Side : {-1., 1.})
    {
        const FVector Bow(87, Side * 7, 17), BowRail(48, Side * 30, -6);
        const FVector SternRail(-46, Side * 30, -6), Stern(-79, Side * 19, 9);
        Bar(Model, M::Bronze, BowRail, Bow, 6, P::Taper);
        Bar(Model, M::Iron, SternRail, BowRail, 5, P::BeveledBlock);
        Bar(Model, M::Bronze, SternRail, Stern, 6, P::Taper);
        const FVector RunnerA(-48, Side * 23, -22), RunnerB(48, Side * 23, -22);
        Bar(Model, M::Seafoam, RunnerA, RunnerB, 9, P::BeveledBlock);
        Bar(Model, M::Iron, RunnerA, SternRail, 6, P::Disc);
        Bar(Model, M::Iron, RunnerB, BowRail, 6, P::Disc);
    }
    return Model;
}
