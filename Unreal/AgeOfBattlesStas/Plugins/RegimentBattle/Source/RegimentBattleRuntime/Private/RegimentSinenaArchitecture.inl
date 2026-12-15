enum class ESinenaSurface : int32 { Ashlar, Limestone, Recess, Pennant, PennantTrim, Slate, SlateOverlap };

struct FSinenaSurfaces
{
    UE::Geometry::FDynamicMesh3 Mesh;

    FSinenaSurfaces()
    {
        Mesh.EnableAttributes();
        Mesh.Attributes()->EnableMaterialID();
    }

    void Quad(ESinenaSurface Material, const FVector& A, const FVector& B, const FVector& C, const FVector& D)
    {
        const FVector Normal = FVector::CrossProduct(B - A, C - A).GetSafeNormal();
        const FVector Horizontal = (B - A).GetSafeNormal();
        const FVector Vertical = FVector::CrossProduct(Normal, Horizontal);
        auto* Normals = Mesh.Attributes()->PrimaryNormals();
        auto* UVs = Mesh.Attributes()->PrimaryUV();
        int32 Vertices[4], NormalIds[4], UVIds[4];
        int32 Index = 0;
        for (const FVector& P : {A, B, C, D})
        {
            Vertices[Index] = Mesh.AppendVertex(P);
            NormalIds[Index] = Normals->AppendElement(FVector3f(Normal));
            UVIds[Index] = UVs->AppendElement(FVector2f(FVector::DotProduct(P, Horizontal) / 340.,
                FVector::DotProduct(P, Vertical) / 340.));
            ++Index;
        }
        using UE::Geometry::FIndex3i;
        for (const FIndex3i& Corner : {FIndex3i(0, 2, 1), FIndex3i(0, 3, 2)})
        {
            if (Corner.B == 3 && C.Equals(D))
                break;
            const int32 Id = Mesh.AppendTriangle(Vertices[Corner.A], Vertices[Corner.B], Vertices[Corner.C]);
            Normals->SetTriangle(Id, {NormalIds[Corner.A], NormalIds[Corner.B], NormalIds[Corner.C]});
            UVs->SetTriangle(Id, {UVIds[Corner.A], UVIds[Corner.B], UVIds[Corner.C]});
            Mesh.Attributes()->GetMaterialID()->SetValue(Id, int32(Material));
        }
    }
};

void AddSinenaArch(FSinenaSurfaces& Stone, FVector Center, FVector Run, double HalfSpan, double Rise,
    double Top, double HalfDepth, double Trim, int32 Blocks)
{
    using S = ESinenaSurface;
    const FVector Face = FVector::CrossProduct(Run, FVector::UpVector);
    const auto At = [&](double FaceDepth, double Width, double Height)
    {
        return Center + Face * FaceDepth + Run * Width + FVector(0., 0., Height);
    };
    for (int32 Block = 0; Block < Blocks; ++Block)
    {
        const double A = UE_DOUBLE_PI * Block / Blocks;
        const double B = UE_DOUBLE_PI * (Block + 1) / Blocks;
        const double YA = HalfSpan * FMath::Cos(A), YB = HalfSpan * FMath::Cos(B);
        const double ZA = Rise * FMath::Sin(A), ZB = Rise * FMath::Sin(B);
        const FVector FL = At(HalfDepth, YB, ZB), FR = At(HalfDepth, YA, ZA);
        const FVector BL = At(-HalfDepth, YB, ZB), BR = At(-HalfDepth, YA, ZA);
        Stone.Quad(S::Ashlar, FL, FR, At(HalfDepth, YA, Top), At(HalfDepth, YB, Top));
        Stone.Quad(S::Ashlar, BR, BL, At(-HalfDepth, YB, Top), At(-HalfDepth, YA, Top));
        Stone.Quad(S::Recess, BL, BR, FR, FL);

        // Slight setbacks between the individual voussoirs make the stone joints read in silhouette and shade.
        for (const double Side : {-1., 1.})
        {
            const double Gap = .0015;
            const double Depth = Side * (HalfDepth + (Block == Blocks / 2 ? 26. : 17.));
            const auto Rib = [&](double Angle, double Offset)
            {
                return At(Depth, (HalfSpan + Offset) * FMath::Cos(Angle), (Rise + Offset) * FMath::Sin(Angle));
            };
            const FVector L = Rib(B - Gap, 0.), R = Rib(A + Gap, 0.);
            const FVector LTop = Rib(B - Gap, Trim), RTop = Rib(A + Gap, Trim);
            if (Side > 0.)
                Stone.Quad(S::Limestone, L, R, RTop, LTop);
            else
                Stone.Quad(S::Limestone, R, L, LTop, RTop);
        }
    }
}

void AddSinenaTower(FSinenaSurfaces& Stone, TArray<FShapeBatch>& Batches, FVector Center)
{
    using B = EBoardColor;
    using S = ESinenaSurface;
    const double Deck = Cm * RegimentSinena::FightingDeckM;
    const auto Round = [&](EShape Shape, B Color, double Width, double Bottom, double Top)
    {
        AddShape(Batches, Shape, Color, Center + FVector(0., 0., (Bottom + Top) * .5), {Width, Width, Top - Bottom});
    };
    Round(EShape::Cylinder, B::WallStone, 774., -398., 25.);
    Round(EShape::Cylinder, B::WallCap, 786., 18., 66.);
    Round(EShape::Cylinder, B::Stone, 742., Deck - 141., Deck - 98.);
    Round(EShape::Cylinder, B::Stone, 768., Deck - 98., Deck - 35.);
    Round(EShape::Cylinder, B::WallCap, 789., Deck - 36., Deck);

    const auto Polar = [&](double Angle, double Radius, double Z)
    {
        return Center + FVector(Radius * FMath::Cos(Angle), Radius * FMath::Sin(Angle), Z);
    };
    constexpr int32 Faces = 40;
    constexpr double Levels[] = {50., 282., 446., 613., 786., 982.};
    for (int32 Face = 0; Face < Faces; ++Face)
    {
        const double Angle = (Face - .5) * 2. * UE_DOUBLE_PI / Faces;
        const double Next = (Face + .5) * 2. * UE_DOUBLE_PI / Faces;
        for (int32 Row = 0; Row + 1 < UE_ARRAY_COUNT(Levels); ++Row)
        {
            const double Low = Levels[Row], High = Levels[Row + 1];
            const double LowerRadius = FMath::GetMappedRangeValueClamped(FVector2D(50., 982.), FVector2D(372., 334.), Low);
            const double UpperRadius = FMath::GetMappedRangeValueClamped(FVector2D(50., 982.), FVector2D(372., 334.), High);
            const FVector A = Polar(Angle, LowerRadius, Low), D = Polar(Angle, UpperRadius, High);
            const FVector Btm = Polar(Next, LowerRadius, Low), C = Polar(Next, UpperRadius, High);
            if ((Row == 1 && Face % 10 == 0) || (Row == 3 && Face % 10 == 5))
            {
                const double Mid = (Angle + Next) * .5;
                const FVector I0 = Polar(Mid - .035, LowerRadius - 43., Low + 21.);
                const FVector I1 = Polar(Mid + .035, LowerRadius - 43., Low + 21.);
                const FVector I2 = Polar(Mid + .035, UpperRadius - 43., High - 15.);
                const FVector I3 = Polar(Mid - .035, UpperRadius - 43., High - 15.);
                Stone.Quad(S::Limestone, A, Btm, I1, I0);
                Stone.Quad(S::Ashlar, Btm, C, I2, I1);
                Stone.Quad(S::Limestone, C, D, I3, I2);
                Stone.Quad(S::Ashlar, D, A, I0, I3);
                Stone.Quad(S::Recess, I0, I1, I2, I3);
            }
            else
                Stone.Quad(S::Ashlar, A, Btm, C, D);
        }
    }

    // The conical roof stands above the open fighting platform. Merlons and piers sit on the outer rim.
    for (int32 Index = 0; Index < 16; ++Index)
    {
        const double Angle = Index * 2. * UE_DOUBLE_PI / 16.;
        const double Yaw = FMath::RadiansToDegrees(Angle);
        AddBox(Batches, B::WallStone, Polar(Angle, 350., Deck + 37.), {75., 144., 74.}, Yaw);
        AddBox(Batches, B::WallPale, Polar(Angle, 350., Deck + 108.), {81., 77., 82.}, Yaw);
        AddBox(Batches, B::WallCap, Polar(Angle, 350., Deck + 153.), {87., 84., 19.}, Yaw);
        if (Index % 4 == 2)
        {
            AddBox(Batches, B::WallStone, Polar(Angle, 310., Deck + 305.), {103., 102., 365.}, Yaw);
            AddBox(Batches, B::WallCap, Polar(Angle, 310., Deck + 482.), {135., 135., 31.}, Yaw);
        }
    }
    constexpr double Eaves = 1620.;
    constexpr double Peak = 2310.;
    constexpr double RoofRadius = 382.;
    Round(EShape::Cylinder, B::WallCap, 784., 1592., Eaves);
    Round(EShape::Cone, B::WallMortar, 2. * RoofRadius, Eaves, Peak);

    // Each slate course overlaps the one below it. A recessed backing cone closes the underside.
    constexpr int32 Courses = 12;
    constexpr int32 Tiles = 48;
    for (int32 Course = 0; Course < Courses; ++Course)
    {
        const double BottomFraction = double(Course) / Courses;
        const double TopFraction = double(Course + 1) / Courses;
        const double Bottom = FMath::Lerp(Eaves, Peak, BottomFraction);
        const double Top = FMath::Lerp(Eaves, Peak, TopFraction);
        const double BottomRadius = RoofRadius * (1. - BottomFraction);
        const double TopRadius = RoofRadius * (1. - TopFraction);
        for (int32 Tile = 0; Tile < Tiles; ++Tile)
        {
            const double A = (Tile + .5 * (Course % 2)) * 2. * UE_DOUBLE_PI / Tiles;
            const double N = A + 2. * UE_DOUBLE_PI / Tiles;
            const FVector LowerA = Polar(A, BottomRadius + 10., Bottom);
            const FVector LowerN = Polar(N, BottomRadius + 10., Bottom);
            const FVector UpperA = Polar(A, TopRadius + 3., Top);
            const FVector UpperN = Polar(N, TopRadius + 3., Top);
            Stone.Quad(S::Slate, LowerA, LowerN, UpperN, UpperA);
            Stone.Quad(S::SlateOverlap, LowerN, LowerA,
                Polar(A, BottomRadius + 2., Bottom), Polar(N, BottomRadius + 2., Bottom));
        }
    }
    Round(EShape::Cylinder, B::Brass, 29., 2283., 2628.);
    Round(EShape::Sphere, B::Brass, 52., 2608., 2660.);

    const auto Pennant = [&](double Along, double Z)
    {
        return Center + FVector(Along, Along * .35 + 31. * FMath::Sin(Along / 84.), Z - 15. * FMath::Sin(Along / 125.));
    };
    const auto Cloth = [&](S Material, FVector A, FVector Btm, FVector C, FVector D)
    {
        Stone.Quad(Material, A, Btm, C, D);
        Stone.Quad(Material, D, C, Btm, A);
    };
    for (int32 Panel = 0; Panel < 4; ++Panel)
    {
        const double A = 10. + Panel * 76., N = A + 76.;
        Cloth(S::Pennant, Pennant(A, 2425. + Panel * 12.), Pennant(N, 2437. + Panel * 12.),
            Pennant(N, 2594. - Panel * 10.), Pennant(A, 2604. - Panel * 10.));
        Cloth(S::PennantTrim, Pennant(A, 2604. - Panel * 10.), Pennant(N, 2594. - Panel * 10.),
            Pennant(N, 2607. - Panel * 10.), Pennant(A, 2617. - Panel * 10.));
    }
    Cloth(S::Pennant, Pennant(314., 2473.), Pennant(408., 2482.), Pennant(349., 2524.), Pennant(314., 2524.));
    Cloth(S::Pennant, Pennant(314., 2524.), Pennant(349., 2524.), Pennant(415., 2582.), Pennant(314., 2564.));
}

void AddSinenaKnight(FSinenaSurfaces& Stone, TArray<FShapeBatch>& Batches, const battle::SinenaWatchtower& Site)
{
    using B = EBoardColor;
    using S = ESinenaSurface;
    const FVector Base(Cm * Site.center.x, Cm * Site.center.y, 0.);
    const double Width = Cm * Site.radius_m * 1.4;
    const double Yaw = Base.X > 0. ? 0. : 180.;
    const FRotator Facing(0., Yaw, 0.);
    const auto At = [&](double X, double Y, double Z) { return Base + Facing.RotateVector({X, Y, Z}); };
    const auto Form = [&](EShape Shape, B Color, FVector P, FVector Size)
    {
        AddShape(Batches, Shape, Color, At(P.X, P.Y, P.Z), Size, Facing);
    };
    const auto Limb = [&](B Color, FVector From, FVector To, double Depth, double WidthAtLimb)
    {
        const FVector A = At(From.X, From.Y, From.Z), N = At(To.X, To.Y, To.Z);
        AddShape(Batches, EShape::Cylinder, Color, (A + N) * .5, {Depth, WidthAtLimb, FVector::Dist(A, N)},
            FRotationMatrix::MakeFromZ(N - A).Rotator());
    };

    Form(EShape::Box, B::WallStone, {0., 0., -25.}, {Width, Width, 310.});
    Form(EShape::Box, B::WallCap, {0., 0., 135.}, {Width, Width, 35.});
    Form(EShape::Box, B::WallStone, {0., 0., 200.}, {Width * .76, Width * .76, 110.});
    Form(EShape::Box, B::WallCap, {0., 0., 264.}, {Width * .86, Width * .86, 35.});
    Form(EShape::Box, B::WallStone, {0., 0., 325.}, {Width * .60, Width * .60, 110.});
    Form(EShape::Box, B::WallCap, {0., 0., 385.}, {Width * .72, Width * .72, 30.});
    Form(EShape::Box, B::WallPale, {Width * .305, 0., 325.}, {12., Width * .31, 66.});

    for (const double Side : {-1., 1.})
    {
        Form(EShape::Box, B::WallCap, {22., Side * 52., 429.}, {123., 79., 58.});
        Limb(B::WallStone, {0., Side * 52., 448.}, {18., Side * 57., 570.}, 72., 77.);
        Form(EShape::Sphere, B::WallPale, {37., Side * 57., 567.}, {71., 90., 84.});
        Limb(B::WallStone, {8., Side * 57., 560.}, {-13., Side * 49., 674.}, 95., 90.);
        Form(EShape::Sphere, B::WallPale, {-10., Side * 106., 800.}, {113., 113., 103.});
        Limb(B::WallStone, {-10., Side * 113., 785.}, {19., Side * 142., 700.}, 73., 79.);
    }
    Form(EShape::Cylinder, B::WallStone, {-6., 0., 665.}, {125., 211., 92.});
    Form(EShape::Cylinder, B::WallCap, {0., 0., 710.}, {148., 207., 33.});
    Form(EShape::Sphere, B::WallPale, {-4., 0., 771.}, {170., 234., 173.});
    Form(EShape::Cylinder, B::WallStone, {-4., 0., 842.}, {99., 111., 59.});
    Form(EShape::Cylinder, B::WallCap, {3., 0., 893.}, {114., 123., 94.});
    Form(EShape::Cone, B::WallPale, {-3., 0., 959.}, {113., 120., 57.});
    Form(EShape::Box, B::PaphosShadow, {60., 0., 910.}, {10., 96., 13.});
    Form(EShape::Box, B::WallPale, {67., 0., 896.}, {22., 14., 69.});

    // The stone shield has a raised bevel and a pointed heel. The sword descends beside the other hand.
    Limb(B::WallCap, {19., -142., 701.}, {88., -120., 729.}, 68., 67.);
    Limb(B::WallCap, {19., 142., 700.}, {83., 156., 672.}, 68., 67.);
    Limb(B::WallPale, {86., 166., 701.}, {101., 188., 431.}, 20., 39.);
    Form(EShape::Box, B::WallStone, {86., 167., 696.}, {27., 109., 15.});
    const FVector2D Shield[] = {{-160., 796.}, {-229., 758.}, {-211., 644.},
        {-113., 582.}, {-53., 664.}, {-62., 780.}};
    const FVector2D Hub(-142., 718.);
    for (int32 Side = 0; Side < UE_ARRAY_COUNT(Shield); ++Side)
    {
        const FVector2D A = Shield[Side], N = Shield[(Side + 1) % UE_ARRAY_COUNT(Shield)];
        const FVector2D InnerA = FMath::Lerp(Hub, A, .84), InnerN = FMath::Lerp(Hub, N, .84);
        Stone.Quad(S::Limestone, At(100., A.X, A.Y), At(100., N.X, N.Y),
            At(122., InnerN.X, InnerN.Y), At(122., InnerA.X, InnerA.Y));
        const FVector Tip = At(134., Hub.X, Hub.Y);
        Stone.Quad(S::Ashlar, At(122., InnerA.X, InnerA.Y), At(122., InnerN.X, InnerN.Y), Tip, Tip);
    }
    Form(EShape::Box, B::WallCap, {136., Hub.X, Hub.Y}, {13., 55., 13.});
    Form(EShape::Box, B::WallCap, {136., Hub.X, Hub.Y}, {13., 14., 81.});

    constexpr int32 Folds = 8;
    const auto Hem = [&](int32 Fold)
    {
        return At(-103. - 19. * (Fold % 2), 34. * (Fold - Folds / 2) - 25., 483. + 13. * FMath::Abs(Fold - 3));
    };
    const auto Mantle = [&](int32 Fold)
    {
        return At(-62. - 9. * (Fold % 2), 24. * (Fold - Folds / 2), 818. - 4. * FMath::Abs(Fold - 4));
    };
    for (int32 Fold = 0; Fold < Folds; ++Fold)
    {
        const auto Color = Fold % 2 == 0 ? S::Ashlar : S::Limestone;
        Stone.Quad(Color, Hem(Fold + 1), Hem(Fold), Mantle(Fold), Mantle(Fold + 1));
        Stone.Quad(Color, Mantle(Fold + 1), Mantle(Fold), Hem(Fold), Hem(Fold + 1));
    }
}

UE::Geometry::FDynamicMesh3 MakeSinenaArchitecture(TArray<FShapeBatch>& Batches)
{
    using B = EBoardColor;
    FSinenaSurfaces Stone;
    for (const double Axis : RegimentSinena::GateAxesM)
    {
        const double X = Cm * Axis;
        AddSinenaArch(Stone, {X, 0., 442.}, FVector::RightVector, 1645., 480., 638., 221., 99., 27);
        const double Deck = Cm * RegimentSinena::FightingDeckM;
        AddBox(Batches, B::WallCap, {X, 0., Deck - 10.}, {508., 3300., 22.});
        for (const double Side : {-1., 1.})
        {
            AddBox(Batches, B::WallStone, {X + Side * 218., 0., Deck + 40.}, {74., 3300., 80.});
            for (int32 Crenel = -10; Crenel <= 10; ++Crenel)
            {
                const double Y = 151. * Crenel;
                AddBox(Batches, B::WallStone, {X + Side * 218., Y, Deck + 116.}, {83., 79., 79.});
                AddBox(Batches, B::WallCap, {X + Side * 218., Y, Deck + 153.}, {94., 92., 21.});
            }
        }
        for (const double Y : RegimentSinena::TowerOffsetsM)
            AddSinenaTower(Stone, Batches, {X, Cm * Y, 0.});
    }

    // Low segmental vaults leave the existing deck height and river level intact.
    constexpr int32 Bays = 12;
    const double HalfLength = Cm * battle::SinenaBridgeHalfLength;
    const double HalfWidth = Cm * battle::SinenaBridgeHalfWidth;
    const double Bay = 2. * HalfLength / Bays;
    for (int32 Index = 0; Index < Bays; ++Index)
    {
        const double X = -HalfLength + (Index + .5) * Bay;
        AddSinenaArch(Stone, {X, 0., -302.}, FVector::ForwardVector, Bay * .46, 187., 218., HalfWidth, 28., 13);
        const double Pier = X + Bay * .5;
        AddBox(Batches, B::WallStone, {Pier, 0., -226.}, {102., 2. * HalfWidth, 304.});
        for (const double Side : {-1., 1.})
            AddBox(Batches, B::WallStone, {Pier, Side * HalfWidth, -216.}, {116., 116., 270.}, 45.);
    }
    for (const auto& Site : battle::SinenaWatchtowers)
        AddSinenaKnight(Stone, Batches, Site);
    return MoveTemp(Stone.Mesh);
}
