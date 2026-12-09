FRegimentAncientFigure BuildElvenDress(FantasyFigure Style, bool bProxy)
{
    using A = ERegimentFigureAnchor;
    const auto Role = FantasyRole(Style);
    const bool bBow = IsFantasyBowRole(Role);
    const bool bMountedArcher = Role == FFantasyRole::BowRider;
    const bool bFootArcher = bBow && !bMountedArcher;
    const bool bVeteran = IsFantasyVeteranRole(Role) || Role == FFantasyRole::Leader;
    const M Trim = bVeteran ? M::Bronze : M::Ochre;

    FRegimentAncientFigure Model;
    const auto Add = [&](P Shape, M Surface, FVector At, FVector Size, A Anchor = A::Torso,
                         FRotator Rotation = FRotator::ZeroRotator, F Feature = F::None)
    {
        Part(Model, Shape, Surface, At, Size, Rotation, Feature);
        Model.Parts.Last().Anchor = Anchor;
    };

    if (bFootArcher)
    {
        Add(P::Ellipsoid, M::Dark, {5, 0, 157}, {30, 30, 16}, A::Head, FRotator(-8, 0, 0));
        Add(P::Ellipsoid, M::Dark, {-7, 0, 147}, {22, 27, 24}, A::Head, FRotator(-14, 0, 0));
        if (!bProxy)
            Add(P::Taper, M::Dark, {-13, 0, 135}, {9, 15, 23}, A::Head, FRotator(164, 0, 0));
        for (double Side : {-1., 1.})
        {
            if (Side > 0.)
                Add(P::Taper, M::Dark, {16, Side * 6, 155}, {8, 14, 16}, A::Head, FRotator(-66, 0, Side * 24));
            const FVector Root(-1, Side * 13, 144);
            const FVector Tip(-6, Side * 23, 155);
            Add(P::Taper, M::Skin, (Root + Tip) * .5, {10, 7, (Tip - Root).Size()}, A::Head,
                FRotationMatrix::MakeFromZY(Tip - Root, FVector::RightVector).Rotator(), F::Ear);
        }
    }
    else
    {
        const int32 FirstHeadgear = Model.Parts.Num();
        const double CrestHeight = bMountedArcher ? 25. : bVeteran ? 39. : 32.;
        Add(P::Ellipsoid, M::Iron, {-5, 0, 156}, {37, 35, 26}, A::Head);
        Add(P::Taper, M::Iron, {-10, 0, 171}, {31, 31, CrestHeight}, A::Head, FRotator(-10, 0, 0));
        Add(P::Taper, Trim, {2, 0, 171}, {13, 7, CrestHeight * .72}, A::Head, FRotator(-20, 0, 0));
        Add(P::BeveledBlock, M::Iron, {-16, 0, 145}, {15, 32, 18}, A::Head, FRotator(14, 0, 0));
        for (double Side : {-1., 1.})
        {
            Add(P::Taper, M::Iron, {-7, Side * 16, 151}, {22, 8, 26}, A::Head,
                FRotator(163, 0, Side * 14));
            if (!bProxy)
                Add(P::BeveledBlock, Trim, {2, Side * 18, 162}, {23, 4, 5}, A::Head,
                    FRotator(7, Side * -17, Side * 10));
        }
        FitHeadgear(Model, FirstHeadgear);
    }

    Add(P::BeveledBlock, M::Paint, {-2, 0, 105}, {38, 45, 50});
    Add(P::BeveledBlock, M::Leather, {1, 0, 82}, {40, 46, 8});
    Add(P::Ellipsoid, Trim, {22, 0, 82}, {6, 11, 8});

    if (bFootArcher)
    {
        Bar(Model, bVeteran ? M::Bronze : M::Leather, {20, -14, 125}, {21, 17, 88}, 4.5, P::BeveledBlock);
    }
    else
    {
        // A smooth central cuirass supports two swept plates and the pointed lower lames.
        Add(P::Ellipsoid, M::Iron, {12, 0, 109}, {31, 48, 41});
        for (double Side : {-1., 1.})
        {
            Add(P::Ellipsoid, M::Iron, {19, Side * 10, 118}, {20, 23, 22}, A::Torso,
                FRotator(-6, Side * 13, Side * 20));
            if (!bProxy)
                Add(P::Taper, Trim, {27, Side * 9, 116}, {5, 9, 28}, A::Torso,
                    FRotator(0, 0, Side * -24));
        }
        Add(P::Taper, M::Iron, {18, 0, 99}, {18, 35, 18}, A::Torso, FRotator(174, 0, 0));
        Add(P::Taper, M::Iron, {17, 0, 91}, {16, 30, 15}, A::Torso, FRotator(174, 0, 0));
    }

    for (double Side : {-1., 1.})
    {
        const A Shoulder = Side < 0 ? A::LeftShoulder : A::RightShoulder;
        const A Thigh = Side < 0 ? A::LeftThigh : A::RightThigh;
        if (!bFootArcher || !bProxy)
            Add(P::Ellipsoid, bFootArcher ? M::Leather : bVeteran ? M::Bronze : M::Iron, {-1, Side * 24, 126},
                bFootArcher ? FVector(23, 14, 9) : FVector(34, 21, 14), Shoulder, FRotator(0, 0, Side * 15));
        if (!bProxy)
            Add(P::Taper, bFootArcher ? M::Paint : M::Iron, {-1, Side * 14, 72}, {31, 18, 23}, Thigh,
                FRotator(175, 0, Side * 15));
    }
    if (bBow)
        Bar(Model, bVeteran ? M::Bronze : M::Leather, {-20, 8, 77}, {-24, 23, 136}, 13, P::Disc, F::Quiver);
    return Model;
}

FRegimentAncientFigure BuildElvenBow()
{
    FRegimentAncientFigure Model;
    const FVector Limb[] = {{0, 0, 0}, {0, 0, 10}, {-1.0, 0, 22}, {-3.6, 0, 34},
        {-8.6, 0, 45}, {-16.2, 0, 54}, {-21.0, 0, 60}, {-22.4, 0, 64}, {-20.4, 0, 69}};
    const double Thickness[] = {3.8, 3.6, 3.35, 3.0, 2.65, 2.35, 2.05, 1.85};
    static_assert(UE_ARRAY_COUNT(Limb) == UE_ARRAY_COUNT(Thickness) + 1);
    for (double Side : {-1., 1.})
    {
        for (int32 Index = 1; Index < UE_ARRAY_COUNT(Limb); ++Index)
        {
            const FVector From(Limb[Index - 1].X, 0, Limb[Index - 1].Z * Side);
            const FVector To(Limb[Index].X, 0, Limb[Index].Z * Side);
            const FVector Overlap = (To - From).GetSafeNormal() * .35;
            Bar(Model, Index == UE_ARRAY_COUNT(Limb) - 1 ? M::Ivory : M::Wood,
                From - Overlap, To + Overlap, Thickness[Index - 1], P::Disc);
        }
    }
    const FVector Tip = Limb[UE_ARRAY_COUNT(Limb) - 1];
    Bar(Model, M::Linen, {Tip.X, 0, -Tip.Z}, Tip, 1.15, P::Disc);
    Bar(Model, M::Leather, {0, 0, -8}, {0, 0, 8}, 4.9, P::Disc);
    return Model;
}
