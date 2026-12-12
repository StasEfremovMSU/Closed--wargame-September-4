using AElf = ERegimentFigureAnchor;

struct FElfLoftRow
{
    double Z;
    double X;
    double Depth;
    double Width;
};

void CapElfLoft(FAncientPrimitiveMesh& Mesh, int32 Sides)
{
    for (int32 Index = 1; Index + 1 < Sides; ++Index)
        Mesh.Faces.Emplace(0, Index + 1, Index);
    Mesh.Fan(Mesh.Points.Num() - Sides, Sides);
    Mesh.bAuthoredWinding = true;
}

template <int32 N>
FAncientPrimitiveMesh ElfLoft(const FElfLoftRow (&Rows)[N], int32 Sides, int32 RowStride = 1)
{
    FAncientPrimitiveMesh Mesh;
    Mesh.UVRingSides = Sides;
    for (int32 Index = 0; ; Index = FMath::Min(Index + RowStride, N - 1))
    {
        const auto& Row = Rows[Index];
        for (int32 Side = 0; Side < Sides; ++Side)
        {
            const double Phi = Side * (2. * UE_PI / Sides);
            Mesh.Points.Emplace(Row.X + Row.Depth * FMath::Cos(Phi), Row.Width * FMath::Sin(Phi), Row.Z);
        }
        if (Index == N - 1)
            break;
    }
    for (int32 First = Sides; First < Mesh.Points.Num(); First += Sides)
        Mesh.JoinRings(First - Sides, First, Sides);
    CapElfLoft(Mesh, Sides);
    return Mesh;
}

FAncientPrimitiveMesh ElfFaceMesh(bool bProxy)
{
    // Five front profile points trace the midline, nose wing, eye, cheek and temple.
    // The remaining contour runs around the ear and into the back of the skull.
    struct FRow
    {
        double Z, Width, Back;
        double Front[5];
    };
    constexpr FRow Rows[] = {
        {133.5,  6.6, -8.0, { 8.4,  8.1,  6.1,  3.3,  1.0}},
        {136.4,  9.0, -9.0, {11.8, 11.1,  9.1,  5.9,  1.4}},
        {140.1, 10.1,-11.2, {11.5, 11.4,  9.9,  7.3,  1.8}},
        {142.4, 10.8,-12.1, {12.1, 11.7, 10.5,  8.1,  2.2}},
        {145.2, 11.9,-12.7, {15.4, 13.1, 10.8,  8.9,  2.7}},
        {147.1, 12.2,-13.6, {15.1, 12.3, 11.0,  9.4,  3.3}},
        {150.0, 12.0,-14.0, {14.0, 11.8, 10.7,  9.1,  3.25}},
        {152.7, 11.7,-14.3, {12.8, 12.1, 11.4,  9.3,  3.3}},
        {156.6, 11.4,-14.4, {11.8, 11.6, 10.5,  8.7,  3.5}},
        {160.7, 10.3,-13.2, { 8.9,  8.7,  7.8,  6.0,  2.5}},
        {163.5,  6.8,-10.3, { 3.5,  3.4,  3.0,  2.3,  0.6}}
    };
    constexpr double Across[] = {0., .20, .47, .72, .90, 1., .86, .54, 0.};
    const int32 Step = bProxy ? 2 : 1;
    const int32 RingSize = 16 / Step;
    FAncientPrimitiveMesh Mesh;
    for (int32 Row = 0; Row < UE_ARRAY_COUNT(Rows); Row += Step)
    {
        const auto& Profile = Rows[Row];
        for (int32 Space = 0; Space < 16; Space += Step)
        {
            const int32 Index = FMath::Min(Space, 16 - Space);
            const double Side = Space < 8 ? 1. : -1.;
            const double X = Index < 5 ? Profile.Front[Index] : Profile.Back * ((Index - 4.) / 4.);
            Mesh.Points.Emplace(X / 34., Profile.Width * Across[Index] * Side / 26., (Profile.Z - 148.5) / 31.);
        }
        const int32 Last = Mesh.Points.Num() - RingSize;
        if (Last > 0)
            Mesh.JoinRings(Last - RingSize, Last, RingSize);
    }
    CapElfLoft(Mesh, RingSize);
    return Mesh;
}

const FVector ElfBowProfile[] = {{0, 0, 0}, {0, 0, 11}, {-1.0, 0, 24}, {-3.6, 0, 37},
    {-8.6, 0, 48}, {-16.2, 0, 57}, {-21.0, 0, 63}, {-22.4, 0, 67}, {-20.4, 0, 72}};

FAncientPrimitiveMesh ElvenPrimitive(P Shape, bool bProxy)
{
    switch (Shape)
    {
    case P::ElfFace:
        return ElfFaceMesh(bProxy);
    case P::ElfHair:
    case P::ElfHelm:
    {
        const int32 Sides = bProxy ? 8 : 12;
        // Raise the front edge over the brows, then sweep it down over the temples and nape.
        const bool bHair = Shape == P::ElfHair;
        FElfLoftRow Rows[] = {
            {-.48, -.10, .45, .47}, {-.12, -.015, .475, .50}, {.14, -.025, .445, .475},
            {.34, -.07, .34, .38}, {.47, -.11, .18, .24}, {.50, -.12, .04, .07}
        };
        if (bHair)
        {
            Rows[0].Depth = .49;
            Rows[1].Depth = .49;
            Rows[2].X = .015;
            Rows[2].Depth = .48;
            Rows[3].Depth = .41;
            Rows[4].Depth = .28;
        }
        auto Shell = ElfLoft(Rows, Sides);
        for (int32 Index = 0; Index < Sides * 2; ++Index)
        {
            auto& Point = Shell.Points[Index];
            const double Phi = Index * (2. * UE_PI / Sides);
            const double Front = FMath::Max(0., FMath::Cos(Phi));
            const double Back = FMath::Max(0., -FMath::Cos(Phi));
            const double Lift = .55 * FMath::Sqrt(Front) - .01 * Back;
            Point.Z += (Index < Sides ? Lift : .38 * Lift);
            if (bHair)
            {
                const double Part = .036 * FMath::Sin(2. * Phi + .4);
                Point.Z += Part;
                Point.X -= .015 * FMath::Sin(Phi);
            }
        }
        return Shell;
    }
    case P::ElfTunic:
    {
        constexpr FElfLoftRow Rows[] = {
            {-.5, -.01, .40, .37}, {-.28, -.02, .44, .40}, {.07, -.03, .47, .46},
            {.30, -.03, .46, .50}, {.42, -.055, .38, .44}, {.50, -.08, .27, .26}
        };
        return ElfLoft(Rows, bProxy ? 6 : 12, bProxy ? 2 : 1);
    }
    case P::ElfSkirt:
    {
        const int32 Sides = bProxy ? 6 : 12;
        constexpr FElfLoftRow Rows[] = {
            {-.5, -.03, .47, .50}, {-.31, -.05, .45, .47}, {.14, -.04, .40, .42}, {.50, 0, .35, .39}
        };
        auto Mesh = ElfLoft(Rows, Sides, bProxy ? 2 : 1);
        for (int32 Index = 0; Index < Mesh.Points.Num(); ++Index)
        {
            auto& Point = Mesh.Points[Index];
            const double Fold = FMath::Cos((Index % Sides) * (8. * UE_PI / Sides));
            const double Ripple = .027 * (.50 - Point.Z) * Fold;
            Point.X *= 1. + 2. * Ripple;
            Point.Y *= 1. + 2. * Ripple;
            if (Index < Sides)
                Point.Z += .026 + Ripple;
        }
        return Mesh;
    }
    case P::ElfCuirass:
    {
        // The keel and recurved sides catch the light; broad surfaces leave the plate legible at range.
        constexpr FElfLoftRow Rows[] = {
            {-.5, .04, .27, .32}, {-.34, .065, .33, .38}, {.07, .05, .40, .48},
            {.32, .03, .41, .50}, {.46, -.02, .29, .45}, {.50, -.05, .20, .31}
        };
        auto Mesh = ElfLoft(Rows, bProxy ? 6 : 12, bProxy ? 2 : 1);
        for (auto& Point : Mesh.Points)
            Point.Z -= .075 * Point.X * (1. - 2. * FMath::Abs(Point.Y));
        return Mesh;
    }
    case P::ElfCrest:
    {
        constexpr FElfLoftRow Rows[] = {
            {-.50, .00, .48, .50}, {-.18, -.03, .44, .40}, {.13, -.15, .31, .29},
            {.37, -.32, .14, .15}, {.50, -.48, .02, .035}
        };
        return ElfLoft(Rows, bProxy ? 4 : 6);
    }
    case P::ElfPanel:
    {
        // Rounded plate edges wrap back, while the central ridge and angled lower tip keep a leaf profile.
        constexpr FElfLoftRow Rows[] = {
            {-.48, -.10, .28, .12}, {-.30, -.04, .41, .37}, {.14, 0, .50, .50},
            {.43, -.10, .36, .44}, {.50, -.23, .21, .29}
        };
        auto Mesh = ElfLoft(Rows, bProxy ? 6 : 8, bProxy ? 2 : 1);
        for (auto& Point : Mesh.Points)
            Point.Z -= .045 * (Point.X + .2) * (1. - FMath::Abs(2. * Point.Y));
        return Mesh;
    }
    case P::ElfCape:
    {
        const int32 Sides = bProxy ? 6 : 12;
        constexpr FElfLoftRow Rows[] = {
            {-.50, -.31, .18, .50}, {-.30, -.24, .20, .45}, {.08, -.14, .25, .39},
            {.32, -.05, .29, .35}, {.50, .14, .36, .30}
        };
        auto Mesh = ElfLoft(Rows, Sides, bProxy ? 2 : 1);
        for (int32 Index = 0; Index < Mesh.Points.Num(); ++Index)
        {
            auto& Point = Mesh.Points[Index];
            const double Fold = FMath::Cos(6. * UE_PI * (Index % Sides) / Sides);
            Point.X += .046 * Fold * (.55 - Point.Z);
            Point.Z += Index < Sides ? .022 * (1. + Fold) : 0.;
        }
        return Mesh;
    }
    case P::ElfBow:
    {
        FAncientPrimitiveMesh Mesh;
        constexpr int32 Half = UE_ARRAY_COUNT(ElfBowProfile) - 1;
        const int32 RingSize = bProxy ? 4 : 6;
        for (int32 Index = -Half; Index <= Half; Index += bProxy ? 2 : 1)
        {
            const auto& From = ElfBowProfile[FMath::Abs(Index)];
            const double Radius = FMath::Lerp(1.48, .61, FMath::Abs(Index) / double(Half));
            const int32 First = Mesh.Points.Num();
            for (int32 Side = 0; Side < RingSize; ++Side)
            {
                const double Phi = Side * (2. * UE_PI / RingSize);
                Mesh.Points.Emplace((From.X + 11. + Radius * FMath::Cos(Phi)) / 26.,
                    Radius * FMath::Sin(Phi) / 3.1, (Index < 0 ? -From.Z : From.Z) / 144.);
            }
            if (First > 0)
                Mesh.JoinRings(First - RingSize, First, RingSize);
        }
        CapElfLoft(Mesh, RingSize);
        return Mesh;
    }
    default:
        checkNoEntry();
        return {};
    }
}

M ElvenTunic(FFantasyRole Role, FantasyFigure Style)
{
    if (IsFantasyBowRole(Role)) return M::Green;
    if (Style == FantasyFigure::ElfWarden) return M::Tartan;
    if (Style == FantasyFigure::ElfSwordMail) return M::Ochre;
    if (Role == FFantasyRole::Spear || Role == FFantasyRole::Halberd || Role == FFantasyRole::VeteranHalberd)
        return M::Navy;
    return M::ElfCloth;
}

FRegimentAncientFigure BuildElvenDress(FantasyFigure Style, bool bProxy)
{
    using A = AElf;
    const auto Role = FantasyRole(Style);
    const bool bBow = IsFantasyBowRole(Role);
    const bool bFootArcher = bBow && Role != FFantasyRole::BowRider;
    const bool bWarden = Style == FantasyFigure::ElfWarden;
    const bool bVeteran = IsFantasyVeteranRole(Role);
    const bool bPolearm = Role == FFantasyRole::Spear || Role == FFantasyRole::Halberd ||
        Role == FFantasyRole::VeteranHalberd;
    const bool bOchre = Style == FantasyFigure::ElfSwordMail;
    const bool bLight = bFootArcher || bOchre;
    const bool bSegmented = bWarden || (bVeteran && !bFootArcher) || bPolearm;
    const M Tunic = ElvenTunic(Role, Style);
    const M Plate = bSegmented || bBow ? M::ElfSteel : M::ElfGold;

    FRegimentAncientFigure Model;
    const auto Add = [&](P Shape, M Surface, FVector At, FVector Size, A Anchor = A::Torso,
                         FRotator Rotation = FRotator::ZeroRotator, F Feature = F::None)
    {
        if (Anchor == A::Head && Shape != P::Frustum)
        {
            const FVector EyeLine(0, 0, 149.7);
            const FVector Proportion(.92, .92, .86);
            At = EyeLine + (At - EyeLine) * Proportion;
            Size *= Proportion;
        }
        Part(Model, Shape, Surface, At, Size, Rotation, Feature);
        Model.Parts.Last().Anchor = Anchor;
    };
    const auto Rod = [&](M Surface, FVector From, FVector To, double Width, A Anchor = A::Torso,
                         F Feature = F::None)
    {
        Add(P::Disc, Surface, (From + To) * .5, {Width, Width, (To - From).Size()}, Anchor,
            FRotationMatrix::MakeFromZ(To - From).Rotator(), Feature);
    };

    Add(P::ElfFace, M::Skin, {0, 0, 148.5}, {34, 26, 31}, A::Head);
    Add(P::Frustum, M::Skin, {-3, 0, 130.4}, {19.5, 18, 19.5}, A::Head, FRotator(-7, 0, 0));
    if (bFootArcher)
    {
        Add(P::ElfHair, M::Leather, {-1.6, 0, 152.8}, {34.5, 27.1, 31.7}, A::Head, FRotator(0, 0, -4));
        Add(P::Ellipsoid, M::Leather, {-14, 1.1, 134}, {10, 14, 15}, A::Head, FRotator(-20, 0, 0));
        if (!bProxy)
            Add(P::Ellipsoid, M::Hide, {-15.7, 1, 136.5}, {8, 11, 2.8}, A::Head);
        for (const double Side : {-1., 1.})
        {
            Add(P::ElfCrest, M::Skin, {-2.8, Side * 12.45, 145.4}, {9.0, 4.2, 9.7}, A::Head,
                FRotator(-3, 0, Side * -17), F::Ear);
        }
    }
    else
    {
        const M Helm = bOchre ? M::ElfGold : M::ElfSteel;
        Add(P::ElfHelm, Helm, {-1.0, 0, 153.0}, {34, 28.5, bWarden ? 31. : 29.}, A::Head);
        if (bWarden)
        {
            Add(P::ElfCrest, M::ElfSteel, {-4, 0, 170}, {28, 5.7, 31}, A::Head);
            Add(P::ElfCrest, M::ElfGold, {4, 0, 165}, {17, 7.1, 23}, A::Head, FRotator(-17, 0, 0));
        }
        else if (bVeteran && !bBow)
        {
            Add(P::ElfCrest, M::ElfGold, {-2, 0, 166}, {16, 5.4, 18}, A::Head);
        }
        for (const double Side : {-1., 1.})
        {
            Rod(M::ElfGold, {13.3, 0, 157.4}, {9.0, Side * 9.2, 154.4}, 2.0, A::Head);
            if (bWarden || (bVeteran && !bBow))
            {
                Add(P::ElfPanel, Helm, {0., Side * 11.9, 142.5}, {21, 6.2, 18.5}, A::Head,
                    FRotator(-33, 0, Side * 12));
                if (!bProxy)
                    Add(P::ElfPanel, M::ElfGold, {5.4, Side * 13.5, 139.8}, {12, 3.3, 12.3}, A::Head,
                        FRotator(-41, 0, Side * 16));
            }
            else
                Add(P::ElfPanel, Helm, {-5.6, Side * 12.4, 145.5}, {13.1, 5.7, 14}, A::Head,
                    FRotator(-24, 0, Side * 8));
            if (Style == FantasyFigure::ElfSword || bOchre)
            {
                const double Height = bOchre ? 11.5 : 17.8;
                Add(P::ElfCrest, M::ElfGold, {1, Side * (bOchre ? 10.7 : 12.1), bOchre ? 163.5 : 160.35},
                    {bOchre ? 7.4 : 14., 3.8, Height}, A::Head, FRotator(-5, Side * 4, Side * -13));
                if (!bProxy && !bOchre)
                    Add(P::ElfCrest, M::ElfSteel, {-1.8, Side * 12.4, 160.1}, {8.6, 2.5, 14.8}, A::Head,
                        FRotator(-12, Side * 6, Side * -12));
            }
        }
    }

    if (!bProxy)
    {
        for (const double Side : {-1., 1.})
        {
            // White is tucked into the upper lid; the cheek and brow are part of the continuous face.
            const FRotator EyeAngle(0, Side * 23, Side * 4);
            Add(P::Ellipsoid, M::Leather, {10.93, Side * 5.7, 150.02}, {.91, 5.4, 1.76}, A::Head, EyeAngle);
            Add(P::Ellipsoid, M::Ivory, {11.26, Side * 5.65, 149.99}, {.53, 4.22, 1.23}, A::Head, EyeAngle);
            Add(P::Ellipsoid, M::Dark, {11.56, Side * 5.29, 150.01}, {.41, 2.12, 1.43}, A::Head);
            Add(P::Ellipsoid, M::Leather, {11.4, Side * 5.69, 151.95}, {.94, 6.25, 1.02}, A::Head,
                FRotator(0, Side * 25., Side * -3.));
        }
        Add(P::Ellipsoid, M::Hide, {11.88, 0, 141.6}, {.56, 6.4, .94}, A::Head);
        Add(P::Ellipsoid, M::Leather, {12.05, 0, 141.73}, {.32, 5.05, .34}, A::Head);
    }

    Add(P::ElfTunic, Tunic, {0, 0, 103.4}, {45, 52, 53});
    Add(P::ElfSkirt, M::ElfMail, {.9, 0, bPolearm ? 62.5 : 67.5},
        {47., bPolearm ? 51.5 : 49., bPolearm ? 40. : 31.});
    Add(P::ElfSkirt, Tunic, {1.8, 0, bPolearm ? 66.7 : 70.3},
        {49.5, 51.6, bPolearm ? 35. : 29.});
    Add(P::ElfSkirt, M::Leather, {-.7, 0, 84.4}, {48.4, 53, 6.4});
    if (bFootArcher)
    {
        Add(P::ElfCuirass, M::ElfMail, {7.8, 0, 105.9}, {43, 41.5, 43.5});
        const FVector Strap[] = {{13.8, 17.2, 126.2}, {27.2, 10.7, 117.2}, {28.9, -1.0, 103.3},
            {26.4, -11.1, 91.3}, {21.8, -15.0, 85.9}};
        for (int32 Index = 1; Index < UE_ARRAY_COUNT(Strap); ++Index)
        {
            const FVector Span = Strap[Index] - Strap[Index - 1];
            Add(P::BeveledBlock, M::Leather, (Strap[Index] + Strap[Index - 1]) * .5, {1.65, 4.5, Span.Size() + 1.35},
                A::Torso, FRotationMatrix::MakeFromZX(Span, FVector::ForwardVector).Rotator());
        }
    }
    else if (!bLight)
    {
        Add(P::ElfCuirass, Plate, {4.5, 0, bSegmented ? 109.9 : 107.3},
            {41, bWarden ? 48.5 : 44.8, bSegmented ? 34. : 40.3});
        if (bSegmented)
        {
            for (int32 Lame = 0; Lame < (bProxy ? 2 : 3); ++Lame)
            {
                const double Z = 104.0 - 6.2 * Lame;
                const double Width = 41.0 - Lame * 3.5;
                Add(P::ElfCuirass, M::ElfSteel, {9. - Lame, 0, Z}, {35, Width, 11.5});
                if (!bProxy)
                    Add(P::ElfCuirass, bWarden ? M::ElfGold : M::Bronze, {9.3 - Lame, 0, Z - 4.4},
                        {35.2, Width + .3, 2.85});
            }
        }
    }
    Add(P::ElfSkirt, M::ElfMail, {-2.3, 0, 128.2}, {32, 33, 9.3});
    Add(P::Ellipsoid, M::ElfGold, {22.1, 0, 84.8}, {4.2, 10, 7.2});
    if (!bProxy)
        Add(P::Ellipsoid, M::Leather, {23.9, 0, 84.8}, {1.8, 5.9, 3.8});
    if (!bFootArcher && !bBow)
        Add(P::ElfPanel, bOchre ? M::Bronze : Plate, {16.9, 0, 72.9}, {13.8, bWarden ? 25. : 18.5, 19.4},
            A::Torso, FRotator(-7, 0, 0));

    if (bWarden)
    {
        Add(P::ElfCape, M::Navy, {-22.8, 0, 94.7}, {39, 65, 76});
        Add(P::ElfCuirass, M::Navy, {-1., 0, 127.6}, {41, 52, 13});
        Add(P::Ellipsoid, M::ElfGold, {20, 5.1, 125.1}, {5, 8.4, 8.4});
        for (const double Side : {-1., 1.})
            Rod(M::ElfGold, {20, 5.1, 125.1}, {-2.8, Side * 25.9, 127.0}, 2.3);
    }

    for (const double Side : {-1., 1.})
    {
        const A Shoulder = Side < 0 ? A::LeftShoulder : A::RightShoulder;
        const A Forearm = Side < 0 ? A::LeftForearm : A::RightForearm;
        const A Thigh = Side < 0 ? A::LeftThigh : A::RightThigh;
        const A Shin = Side < 0 ? A::LeftShin : A::RightShin;
        const A Hand = Side < 0 ? A::LeftHand : A::RightHand;
        const A Foot = Side < 0 ? A::LeftFoot : A::RightFoot;
        // The fit uses the mercenary driver bind pose with a 155 cm unhelmeted reference,
        // rescaled to the 165 cm costume frame. Its arms are horizontal in bind pose.
        const FVector UpperArm(-2.09, Side * 28.19, 124.08);
        const FVector Elbow(.15, Side * 53.95, 121.82);
        const FVector Wrist(-.05, Side * 82.24, 121.26);
        const FVector Hip(-.97, Side * 14.06, 61.53);
        const FVector Knee(2.24, Side * 14.06, 36.25);
        const FVector Ankle(-1.27, Side * 14.06, 6.92);
        const auto Limb = [&](P Shape, M Surface, FVector From, FVector To, double Depth, double Width, A Anchor)
        {
            Add(Shape, Surface, (From + To) * .5, {Depth, Width, (From - To).Size()}, Anchor,
                FRotationMatrix::MakeFromZX(From - To, FVector::ForwardVector).Rotator());
        };
        if (!bProxy)
        {
            const FVector ShoulderInset = UpperArm - FVector(0, Side * 7., .3);
            Limb(P::ElfTunic, bOchre || bFootArcher ? M::ElfMail : M::Navy,
                ShoulderInset + FVector(0, Side * 4.5, 0), Elbow + FVector(0, Side * 3.8, 0),
                15.4, 16.3, Shoulder);
            Limb(P::ElfTunic, Tunic, ShoulderInset, FMath::Lerp(UpperArm, Elbow, .61), 22, 22, Shoulder);
            Limb(P::ElfTunic, M::Navy, Elbow - FVector(0, Side * 6.0, 0),
                Wrist - FVector(0, Side * 3.2, 0), 13.2, 13.1, Forearm);
            Limb(P::ElfTunic, M::Leather, FMath::Lerp(Elbow, Wrist, .31), Wrist + FVector(0, Side * .24, 0),
                14.2, 14.6, Forearm);
            Limb(P::ElfSkirt, bWarden ? M::ElfGold : M::Hide, FMath::Lerp(Elbow, Wrist, .38),
                FMath::Lerp(Elbow, Wrist, .46), 15.1, 15.2, Forearm);
            Add(P::Ellipsoid, M::Skin, Wrist + FVector(.2, 0, .2), {10, 12.2, 8.6}, Hand);
            Add(P::Ellipsoid, M::Skin, Wrist + FVector(3.55, Side * .7, 1.8), {5.4, 8.1, 5.2}, Hand);
            Limb(P::ElfTunic, bWarden ? M::Navy : M::Dark, Hip + FVector(0, 0, 7.4),
                Knee - FVector(0, 0, 5.2), 17.8, 17.3, Thigh);
            Limb(P::ElfTunic, M::Dark, Knee + FVector(0, 0, 5.6), Ankle + FVector(0, 0, 4.1), 14.2, 14.5, Shin);
            Add(P::Ellipsoid, M::Dark, Ankle + FVector(5.1, 0, -4.6), {25.4, 14.2, 4.4}, Foot);
            Add(P::Ellipsoid, M::Leather, Ankle + FVector(4.5, 0, -2.35), {24, 14.4, 7.9}, Foot);
            Add(P::Ellipsoid, M::Leather, Ankle + FVector(.6, 0, .35), {15, 14.7, 12.2}, Foot);
        }
        if (!bFootArcher)
        {
            const M ShoulderMetal = bOchre ? M::Leather : Plate;
            const FVector GuardCenter = bProxy ? FVector(0, Side * 25, 123.) : UpperArm + FVector(0, Side * 2, 7.7);
            Add(P::ElfPanel, ShoulderMetal, GuardCenter,
                bSegmented ? FVector(21, 17.2, 8.5) : FVector(18.5, 14.7, 5.7), Shoulder,
                FRotator(0, Side * 5, Side * -14));
            if (bSegmented && !bProxy)
                Add(P::ElfPanel, M::ElfGold, GuardCenter + FVector(.15, Side * 6.1, -2.2),
                    {18.2, 10.8, 4.6}, Shoulder, FRotator(0, Side * 5, Side * -22));
        }
        const FVector Boot = bProxy ? FVector(-.9, Side * 11.8, 19.5) : FMath::Lerp(Ankle, Knee, .44);
        const FRotator BootTurn = FRotationMatrix::MakeFromZX(Knee - Ankle, FVector::ForwardVector).Rotator();
        Add(P::ElfSkirt, M::Leather, Boot, {17.6, 16.4, 29.8}, Shin, BootTurn);
        if (!bFootArcher)
        {
            Add(P::ElfPanel, M::Bronze, Boot + FVector(6.7, 0, 1.75), {9.3, 15.8, 30.9}, Shin, BootTurn);
            if (!bProxy)
                Add(P::ElfPanel, M::Bronze, Boot + FVector(8.65, 0, 12), {10.5, 16.3, 10.7}, Shin, BootTurn);
        }
        else if (!bProxy)
        {
            Add(P::ElfSkirt, M::Bay, Boot + FVector(1.05, 0, 10.3), {17.8, 17.4, 4.}, Shin, BootTurn);
            Add(P::ElfSkirt, M::Bay, Boot + FVector(-.1, 0, -1.6), {18.1, 17.4, 2.7}, Shin, BootTurn);
        }
    }
    if (bBow)
    {
        const FVector Bottom(-20, 3, 89), Mouth(-24, 18, 132);
        Rod(M::Leather, Bottom, Mouth, 13.3, A::Torso, F::Quiver);
        const FVector Direction = (Mouth - Bottom).GetSafeNormal();
        Rod(M::ElfGold, Mouth - Direction * 3.1, Mouth + Direction * .8, 14.0);
        const int32 Count = bProxy ? 2 : 4;
        for (int32 Index = 0; Index < Count; ++Index)
        {
            const FVector Seat = Mouth + FVector((Index % 2 - .5) * 4, (Index - (Count - 1) * .5) * 2.1, 0);
            const FVector Tip = Seat + Direction * (10.0 + 1.8 * Index);
            Rod(M::Wood, Seat - Direction * 2, Tip, 1.15);
            Rod(M::Linen, Tip - Direction * 4.8, Tip - Direction * .1, 2.5);
        }
    }
    return Model;
}

FRegimentAncientFigure BuildElvenBow()
{
    FRegimentAncientFigure Model;
    constexpr double HeightScale = 1.055;
    Part(Model, P::ElfBow, M::Wood, {-11, 0, 0}, {26, 3.1, 144 * HeightScale});
    const FVector Tip = ElfBowProfile[UE_ARRAY_COUNT(ElfBowProfile) - 1] * FVector(1., 1., HeightScale);
    Bar(Model, M::Linen, {Tip.X, 0, -Tip.Z}, Tip, .72, P::Disc);
    Bar(Model, M::Leather, {0, 0, -7}, {0, 0, 7}, 4.4, P::Disc);
    return Model;
}
