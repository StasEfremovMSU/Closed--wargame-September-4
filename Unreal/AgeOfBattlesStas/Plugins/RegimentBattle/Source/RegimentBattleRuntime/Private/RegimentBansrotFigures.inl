// Local centimeters, with +X forward. The rich outfit uses the stock rig's bind pose.
using BansrotAnchor = ERegimentFigureAnchor;

void BansrotPart(FRegimentAncientFigure& Model, P Shape, M Surface, FVector At, FVector Size,
    BansrotAnchor Anchor = BansrotAnchor::Torso, FRotator Rotation = FRotator::ZeroRotator, F Feature = F::None)
{
    Part(Model, Shape, Surface, At, Size, Rotation, Feature);
    Model.Parts.Last().Anchor = Anchor;
}

void BansrotHead(FRegimentAncientFigure& Model, FVector At, double Size, double Yaw, BansrotAnchor Anchor,
    TConstArrayView<FVector2D> Eyes, bool bCrowned = false)
{
    const FQuat Facing = FRotator(0, Yaw, 0).Quaternion();
    const auto Add = [&](P Shape, M Surface, FVector Offset, FVector Dimensions, F Feature = F::None,
        FRotator Rotation = FRotator::ZeroRotator)
    {
        BansrotPart(Model, Shape, Surface, At + Facing.RotateVector(Size * Offset), Size * Dimensions,
            Anchor, (Facing * Rotation.Quaternion()).Rotator(), Feature);
    };
    Add(P::BeveledBlock, M::DemonStone, {0, 0, 2}, {32, 36, 36}, F::DemonHead);
    Add(P::BeveledBlock, M::DemonStone, {5, 0, -13}, {28, 33, 14});
    Add(P::BeveledBlock, M::Dark, {18, 0, -10}, {3, 21, 7});
    for (double Side : {-1., 1.})
    {
        Add(P::BeveledBlock, M::DemonScale, {14, Side * 15, -12}, {9, 6, 8});
        Add(P::Taper, M::Ivory, {20, Side * 7, -11}, {4, 4, 7}, F::None, FRotator(180, 0, 0));
    }
    for (const FVector2D& Eye : Eyes)
    {
        const double Width = Eye.IsNearlyZero() ? 9. : 5.7;
        const double Height = Eye.IsNearlyZero() ? 7.6 : 5.5;
        Add(P::Block, M::Dark, {16, Eye.X, Eye.Y + 4}, {3, Width + 2.4, Height + 1.9});
        Add(P::BeveledBlock, M::DemonAmber, {17.8, Eye.X, Eye.Y + 4}, {1.8, Width, Height}, F::DemonEye);
        Add(P::Block, M::Dark, {18.9, Eye.X, Eye.Y + 4}, {1.2, 1.15, Height * .72});
    }
    if (bCrowned)
    {
        Add(P::BeveledBlock, M::DemonIron, {-1, 0, 20}, {38, 42, 8});
        Add(P::BeveledBlock, M::DemonTrim, {-1, 0, 23}, {39, 43, 3});
        for (double Across : {-19., -10., 0., 10., 19.})
        {
            const double Height = (Across == 0. || FMath::Abs(Across) == 19.) ? 11. : 8.;
            Add(P::Taper, M::DemonTrim, {17, Across, 23 + Height * .45}, {6, 5, Height}, F::DemonCrown);
        }
        for (double Across : {-19., 19.})
            Add(P::Taper, M::DemonTrim, {-15, Across, 27}, {6, 6, 10}, F::DemonCrown);
    }
}

FRegimentAncientFigure BansrotDress(FantasyFigure Style, bool bProxy)
{
    using A = BansrotAnchor;
    using S = FantasyFigure;
    const bool bMarshal = Style == S::BansrotMarshal;
    const bool bChain = Style == S::BansrotChain;
    const bool bFlail = Style == S::BansrotFlail;
    const double Width = bMarshal ? 1.19 : bFlail ? 1.13 : 1.;
    FRegimentAncientFigure Model;
    const auto Add = [&](P Shape, M Surface, FVector At, FVector Size, A Anchor = A::Torso,
        FRotator Rotation = FRotator::ZeroRotator, F Feature = F::None)
    {
        BansrotPart(Model, Shape, Surface, At, Size, Anchor, Rotation, Feature);
    };
    const auto Along = [&](P Shape, M Surface, FVector From, FVector To, double Depth, double Span, A Anchor)
    {
        Add(Shape, Surface, (From + To) * .5, {Depth, Span, (To - From).Size()}, Anchor,
            FRotationMatrix::MakeFromZX(To - From, FVector::ForwardVector).Rotator());
    };
    const auto Plate = [&](FVector At, FVector Size, A Anchor = A::Torso, FRotator Rotation = FRotator::ZeroRotator)
    {
        Add(P::BeveledBlock, M::DemonTrim, At, Size, Anchor, Rotation);
        Add(P::BeveledBlock, M::DemonIron, At + Rotation.RotateVector(FVector(1.7, 0, 0)),
            Size - FVector(0, 3.3, 3.3), Anchor, Rotation);
    };

    Add(P::Ellipsoid, M::DemonScale, {-5, 0, 107}, {46, 57 * Width, 50});
    Add(P::Frustum, M::DemonIron, {-1, 0, 87}, {45, 50 * Width, 32});
    Plate({15, 0, 111}, {20, 54 * Width, 38});
    Add(P::BeveledBlock, M::DemonIron, {-18, 0, 109}, {18, 49 * Width, 36});
    Add(P::Frustum, M::DemonScale, {2, 0, 131}, {23, 24 * Width, 20});
    Add(P::Disc, M::DemonIron, {25.4, 0, 112}, {18, 18, 3}, A::Torso, FRotator(90, 0, 0));
    Add(P::Ring, M::DemonTrim, {26.5, 0, 112}, {14, 14, 3}, A::Torso, FRotator(90, 0, 0));
    for (int32 Ray = 0; Ray < 8; ++Ray)
    {
        const double Angle = 45. * Ray;
        const auto Rotation = FRotator(0, 0, -Angle);
        Add(P::Taper, M::DemonTrim, FVector(27, 0, 112) + Rotation.RotateVector(FVector(0, 0, 9.4)),
            {3, 4.5, 6}, A::Torso, Rotation);
    }
    Add(P::BeveledBlock, M::Dark, {1, 0, 86}, {48, 54 * Width, 12});
    Plate({24, 0, 86}, {7, 14, 10});
    for (double Side : {-1., 1.})
    {
        const auto Shoulder = Side < 0 ? A::LeftShoulder : A::RightShoulder;
        const auto Forearm = Side < 0 ? A::LeftForearm : A::RightForearm;
        const auto Thigh = Side < 0 ? A::LeftThigh : A::RightThigh;
        const auto Shin = Side < 0 ? A::LeftShin : A::RightShin;
        const FVector ShoulderAt(0, Side * (bProxy ? 27. * Width : 24.3), bProxy ? 121. : 107.);
        const FVector Elbow = bProxy ? FVector(8, Side * 34. * Width, 102) : FVector(0, Side * 46.5, 105);
        FVector Wrist = FVector(0, Side * 73., 104.5);
        if (bProxy)
        {
            Wrist = RegimentBansrotProxyGrip(Style);
            Wrist.Y *= Side;
            if (Side < 0.)
                Wrist.Z = 88.;
        }
        const FVector Upper = Elbow - ShoulderAt;
        Along(P::Ellipsoid, M::DemonScale, ShoulderAt - .28 * Upper, Elbow + .22 * Upper,
            26 * Width, 27 * Width, Shoulder);
        for (int32 Lame = 0; Lame < 3; ++Lame)
        {
            const double Row = double(Lame);
            const FRotator Tilt(-66 + 11 * Row, 0, Side * (14 + 5 * Row));
            const FVector Armor = ShoulderAt + FVector(0, Side * (2 + 5 * Row), 14 - 5 * Row);
            Plate(Armor, {13, (32 - Row * 4) * Width, 30 - Row * 2}, Shoulder, Tilt);
        }
        Along(P::Ellipsoid, M::DemonScale, Elbow, Wrist, 17 * Width, 20 * Width, Forearm);
        Along(P::Frustum, M::DemonIron, FMath::Lerp(Elbow, Wrist, .28), FMath::Lerp(Elbow, Wrist, .82),
            22 * Width, 24 * Width, Forearm);
        Add(P::BeveledBlock, M::DemonStone, Wrist, {14 * Width, 17 * Width, 15 * Width}, Forearm);
        for (double Finger : {-1.5, -.5, .5, 1.5})
        {
            const FVector Knuckle = Wrist + (bProxy ? FVector(5, Finger * 4.5, -3) : FVector(Finger * 4.5, Side * 7, 0));
            const FVector Tip = Knuckle + (bProxy ? FVector(7 - FMath::Abs(Finger), 0, -9)
                : FVector(2, Side * (10. - FMath::Abs(Finger)), -5));
            Along(P::Taper, M::Ivory, Knuckle, Tip, 4.5 * Width, 4.5 * Width, Forearm);
        }
        // The small shield sits close to the left wrist and follows the forearm.
        if (Side < 0.)
        {
            const FVector Shield = bProxy ? Wrist + FVector(4, -10, 4) : Wrist + FVector(-4, 9, 12);
            const double Span = (bMarshal ? 32. : 29.) * Width;
            const FRotator Turn = bProxy ? FRotator(48, 0, -57) : FRotator::ZeroRotator;
            const FVector Face = Turn.Quaternion().GetAxisZ();
            Add(P::Disc, M::DemonIron, Shield, {Span - 2, Span - 2, 5}, Forearm, Turn, F::OffhandEquipment);
            Add(P::Ring, M::DemonTrim, Shield + Face * 1.6, {Span, Span, 4}, Forearm, Turn, F::OffhandEquipment);
            Add(P::Ellipsoid, M::Bronze, Shield + Face * 4., {9, 9, 8}, Forearm, Turn, F::OffhandEquipment);
        }

        const FVector Hip(bProxy ? 0. : -1., Side * (bProxy ? 16. * Width : 12.1), bProxy ? 69. : 57.);
        const FVector Knee(3, Side * (bProxy ? 21. * Width : 12.1), bProxy ? 37. : 31.2);
        const FVector Ankle(-1, Side * (bProxy ? 22. * Width : 12.1), 8);
        Along(P::Frustum, M::DemonScale, Hip, Knee, 30 * Width, 26 * Width, Thigh);
        Along(P::Frustum, M::DemonScale, Knee, Ankle, 23 * Width, 23 * Width, Shin);
        Plate({13, Knee.Y, Knee.Z + 2}, {13, 22 * Width, 18}, Shin, FRotator(-14, 0, Side * 12));
        Add(P::BeveledBlock, M::DemonScale, Ankle + FVector(6, 0, -1), {27 * Width, 25 * Width, 14}, Shin);
        for (double Toe : {-1., 0., 1.})
            Along(P::Taper, M::Ivory, Ankle + FVector(15 * Width, Toe * 7. * Width, -1),
                Ankle + FVector((25. - FMath::Abs(Toe) * 2.) * Width, Toe * 8. * Width, -5), 6, 6, Shin);
        for (int32 Scale = 0; Scale < (bProxy ? 3 : 6); ++Scale)
        {
            const double Across = (Scale % 2 == 0 ? -1. : 1.) * 5.;
            Add(P::Frustum, Scale % 2 == 0 ? M::DemonScale : M::Hide,
                {8, Ankle.Y + Across, 15. + Scale * 3.}, {12, 14, 9}, Shin, FRotator(16, 0, Side * 12));
        }
        for (int32 Lame = 0; Lame < (bFlail ? 3 : 2); ++Lame)
        {
            const double Row = double(Lame);
            Plate({20 - Row * 1.1, Side * (14 + 1.6 * Row), 77 - Row * 10},
                {8, 24 * Width, 13}, A::Torso, FRotator(8, Side * 17, Side * 8));
        }
    }

    Add(P::BeveledBlock, M::DemonVelvet, {16, 0, 54}, {6, 15, 51}, A::Torso, FRotator(-8, 0, 0));
    Add(P::BeveledBlock, M::Scarlet, {19, 3, 53}, {3, 3.2, 40}, A::Torso, FRotator(-8, 0, 0));
    if (bMarshal)
    {
        for (int32 Fold = -3; Fold <= 3; ++Fold)
        {
            const double Spread = FMath::Abs(Fold);
            const FVector Collar(-20, Fold * 8., 129 - Spread * 2.5);
            const FVector Hem(-42 + Spread * 3., Fold * 14., 6 + Spread * 1.5);
            const auto Angle = FRotationMatrix::MakeFromZX(Collar - Hem, -FVector::ForwardVector).Rotator();
            Add(P::Frustum, M::DemonVelvet, (Collar + Hem) * .5,
                {8 + Spread * 1.7, 16, (Collar - Hem).Size()}, A::Torso, Angle, F::DemonCape);
            if (!bProxy)
                Along(P::BeveledBlock, M::Scarlet, Collar + FVector(-4, 2, -4), Hem + FVector(-4, 2, 7),
                    2.4, 3.2, A::Torso);
        }
    }

    const FVector2D NineEyes[] = {{-10, 10}, {0, 10}, {10, 10}, {-10, 0}, {0, 0}, {10, 0}, {-11, -7}, {0, -7}, {11, -7}};
    const FVector2D SwordEyes[] = {{-10, 9}, {0, 10}, {10, 9}, {-11, 0}, {0, 0}, {11, 0}};
    const FVector2D ChainEyes[] = {{0, 10}, {0, 0}, {0, -7}};
    const FVector2D FlailEyes[] = {{0, 0}};
    const FVector2D MinorEyes[] = {{-6, 4}, {6, 4}};
    if (bMarshal)
    {
        BansrotHead(Model, {9, 0, 151}, 1.12, 0, A::Head, NineEyes, true);
        for (double Side : {-1., 1.})
            BansrotHead(Model, {13, Side * 35, bProxy ? 141. : 131.}, .62, Side * 22,
                Side < 0 ? A::LeftShoulder : A::RightShoulder, MinorEyes);
    }
    else if (bFlail)
    {
        BansrotHead(Model, {10, 10, 150}, .92, 6, A::Head, FlailEyes);
        BansrotHead(Model, {6, -23, 153}, .86, -12, A::Head, ChainEyes);
    }
    else if (bChain)
    {
        BansrotHead(Model, {7, 3, 150}, 1.07, 0, A::Head, ChainEyes);
        BansrotHead(Model, {11, -33, bProxy ? 140. : 129.}, .62, -17, A::LeftShoulder, MinorEyes);
        BansrotHead(Model, {25, 16, 82}, .49, 16, A::Torso, FlailEyes);
    }
    else
        BansrotHead(Model, {7, 0, 149}, 1.09, 0, A::Head, SwordEyes);
    return Model;
}

FRegimentAncientFigure BansrotWeapon(FantasyFigure Style)
{
    using S = FantasyFigure;
    FRegimentAncientFigure Model;
    const bool bGreatsword = Style == S::BansrotMarshal;
    const bool bChain = Style == S::BansrotChain;
    const bool bFlail = Style == S::BansrotFlail;
    if (bChain || bFlail)
    {
        Bar(Model, M::DemonIron, {0, 0, -13}, {0, 0, 19}, bFlail ? 5.6 : 4.8, P::Disc);
        Part(Model, P::Disc, M::Leather, {0, 0, 0}, {7, 7, 18});
        Part(Model, P::Disc, M::DemonTrim, {0, 0, 14}, {9, 9, 4});
        const FVector Links[] = {{0, 0, 19}, {1, 0, 28}, {8, 0, 32}, {16, 0, 26}, {19, 0, 17},
            {21, 0, 8}, {22, 0, -1}, {22, 0, -10}, {21, 0, -19}, {18, 0, -28}, {13, 0, -36}, {5, 0, -41}};
        const int32 Count = bFlail ? 9 : UE_ARRAY_COUNT(Links) - 1;
        for (int32 Index = 0; Index < Count; ++Index)
        {
            const FVector Direction = Links[Index + 1] - Links[Index];
            const auto Frame = FRotationMatrix::MakeFromYX(Direction, FVector::RightVector).ToQuat();
            const auto Turn = Index % 2 == 0 ? FQuat::Identity : FQuat(FVector::RightVector, UE_DOUBLE_HALF_PI);
            Part(Model, P::Ring, Index % 3 == 2 ? M::Iron : M::DemonIron, (Links[Index] + Links[Index + 1]) * .5,
                {6.5, Direction.Size() + 2.5, 3.}, (Frame * Turn).Rotator(), F::DemonChain);
        }
        const FVector End = Links[Count];
        if (bFlail)
        {
            Part(Model, P::Ellipsoid, M::DemonIron, End, {22, 22, 22});
            Part(Model, P::Ring, M::DemonTrim, End, {22, 22, 3});
            for (const FVector Direction : {FVector(1, 0, 0), FVector(-1, 0, 0), FVector(0, 1, 0),
                FVector(0, -1, 0), FVector(0, 0, 1), FVector(0, 0, -1)})
                Bar(Model, M::DemonIron, End + 7 * Direction, End + 19 * Direction, 10, P::Taper);
        }
        else
        {
            Bar(Model, M::DemonIron, End + FVector(6, 0, 9), End + FVector(-2, 0, -11), 9, P::BeveledBlock);
            Bar(Model, M::DemonIron, End + FVector(-2, 0, -11), End + FVector(-15, 0, -9), 8, P::BeveledBlock);
            Bar(Model, M::Iron, End + FVector(-15, 0, -9), End + FVector(-17, 0, 5), 7, P::Taper);
        }
        return Model;
    }

    const double Length = bGreatsword ? 119. : 76.;
    const double Span = bGreatsword ? 18. : 13.;
    Bar(Model, M::Leather, {0, 0, bGreatsword ? -24. : -13.}, {0, 0, 11}, bGreatsword ? 6. : 5., P::Disc);
    Part(Model, P::BeveledBlock, M::DemonTrim, {0, 0, bGreatsword ? -25. : -14.}, {8, 8, 7});
    Part(Model, P::BeveledBlock, M::DemonTrim, {0, 0, 13}, {8, Span + 15, 6});
    Part(Model, P::ElfBlade, M::Iron, {0, 0, 15 + Length * .5}, {5, Span, Length});
    Part(Model, P::ElfBlade, M::DemonIron, {0, 0, 16 + Length * .47}, {5.7, Span * .74, Length * .92});
    Part(Model, P::BeveledBlock, M::DemonTrim, {0, 0, 25}, {6, Span * .55, 14});
    if (bGreatsword)
    {
        for (const double Side : {-1., 1.})
            Bar(Model, M::DemonTrim, {0, Side * 5, 13}, {0, Side * 19, 8}, 5, P::BeveledBlock);
        Part(Model, P::BeveledBlock, M::DemonTrim, {0, 0, 43}, {6, 2.8, 31});
    }
    return Model;
}
