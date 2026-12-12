UE::Geometry::FDynamicMesh3 MakeSinenaBanks(FVector2D HalfExtent)
{
    using namespace UE::Geometry;
    FDynamicMesh3 Mesh;
    Mesh.EnableAttributes();
    auto* Normals = Mesh.Attributes()->PrimaryNormals();
    auto* UVs = Mesh.Attributes()->PrimaryUV();
    const double Bank = FMath::Min(Cm * battle::SinenaBridgeHalfLength, HalfExtent.X);
    const int32 Rows = FMath::Max(2, FMath::CeilToInt(HalfExtent.Y / 105.));
    TArray<double> Axis{-HalfExtent.X, 0., HalfExtent.X};
    for (double Side : {-1., 1.})
    {
        for (const double Offset : SinenaShoreOffsets)
            if (Bank + Offset < HalfExtent.X && Bank + Offset > 0.)
                Axis.Add(Side * (Bank + Offset));
        for (double X = Bank + 1700.; X < HalfExtent.X; X += 960.)
            Axis.Add(Side * X);
    }
    Axis.Sort();
    const int32 Width = Axis.Num();
    for (int32 Row = 0; Row <= Rows; ++Row)
    {
        const double Y = FMath::Lerp(-HalfExtent.Y, HalfExtent.Y, double(Row) / Rows);
        for (const double X : Axis)
        {
            const FVector2D P(X, Y);
            const double Dx = (SinenaShoreHeight(P + FVector2D(30., 0.), HalfExtent) -
                SinenaShoreHeight(P - FVector2D(30., 0.), HalfExtent)) / 60.;
            const double Dy = (SinenaShoreHeight(P + FVector2D(0., 30.), HalfExtent) -
                SinenaShoreHeight(P - FVector2D(0., 30.), HalfExtent)) / 60.;
            Mesh.AppendVertex(FVector(P, SinenaShoreHeight(P, HalfExtent)));
            Normals->AppendElement(FVector3f(FVector(-Dx, -Dy, 1.).GetSafeNormal()));
            UVs->AppendElement(FVector2f(P / 400.));
        }
        if (Row == 0)
            continue;
        for (int32 Column = 0; Column + 1 < Width; ++Column)
        {
            const int32 A = (Row - 1) * Width + Column, D = A + Width + 1;
            for (const FIndex3i Face : {FIndex3i(A, D, A + 1), FIndex3i(A, D - 1, D)})
            {
                const int32 Id = Mesh.AppendTriangle(Face);
                Normals->SetTriangle(Id, Face);
                UVs->SetTriangle(Id, Face);
            }
        }
    }
    return Mesh;
}

UE::Geometry::FDynamicMesh3 MakeSinenaPaving(FVector2D HalfExtent)
{
    using namespace UE::Geometry;
    FDynamicMesh3 Mesh;
    Mesh.EnableAttributes();
    auto* Normals = Mesh.Attributes()->PrimaryNormals();
    auto* UVs = Mesh.Attributes()->PrimaryUV();
    const double Deck = Cm * battle::SinenaBridgeHalfWidth;
    const double Reach = FMath::Min(Cm * battle::SinenaBridgeHalfLength + 260., HalfExtent.X);
    for (const FVector2D P : {FVector2D(-Reach, -Deck), FVector2D(Reach, -Deck),
                            FVector2D(Reach, Deck), FVector2D(-Reach, Deck)})
    {
        Mesh.AppendVertex(FVector(P, 5.));
        Normals->AppendElement(FVector3f::UpVector);
        UVs->AppendElement(FVector2f(P / 530.));
    }
    for (const FIndex3i Face : {FIndex3i(0, 2, 1), FIndex3i(0, 3, 2)})
    {
        const int32 Id = Mesh.AppendTriangle(Face);
        Normals->SetTriangle(Id, Face);
        UVs->SetTriangle(Id, Face);
    }
    return Mesh;
}

UE::Geometry::FDynamicMesh3 MakeSinenaRoads(FVector2D HalfExtent)
{
    const double Bank = Cm * battle::SinenaBridgeHalfLength;
    TArray<FRegimentScenicTrack> Tracks;
    if (HalfExtent.X <= Bank + 300.)
        return {};
    for (double Side : {-1., 1.})
    {
        auto& Path = Tracks.Add_GetRef({{}, 610.});
        const double Start = Bank + 240.;
        const int32 Count = FMath::CeilToInt((HalfExtent.X - Start) / 170.);
        for (int32 Id = 0; Id <= Count; ++Id)
        {
            const double X = FMath::Lerp(Start, HalfExtent.X, double(Id) / Count);
            const double Run = X - Start;
            const double Bend = FMath::SmoothStep(0., 2200., Run) * (410. * FMath::Sin(Run / 2200.) +
                110. * FMath::Sin(Run / 925. + Side));
            Path.Stations.Add({Side * (Id == Count ? X - 35. : X), Side * Bend});
        }
    }
    auto Mesh = BuildRegimentScenicTrackMesh(nullptr, Tracks);
    for (const int32 Id : Mesh.VertexIndicesItr())
    {
        FVector P = Mesh.GetVertex(Id);
        P.Z = 3. + SinenaShoreHeight(FVector2D(P.X, P.Y), HalfExtent);
        Mesh.SetVertex(Id, P);
    }
    return Mesh;
}

void DressSinenaBanks(FRegimentFieldScenery& Layout, FVector2D HalfExtent)
{
    const double Bank = Cm * battle::SinenaBridgeHalfLength;
    if (HalfExtent.X < Bank + 600.)
        return;
    FRandomStream Random(728);
    for (const double XSide : {-1., 1.})
        for (const double YSide : {-1., 1.})
            for (double Y = 2600.; Y < HalfExtent.Y - 200.; Y += Random.FRandRange(340.f, 680.f))
            {
                const FVector2D Shore(XSide * (Bank + Random.FRandRange(-165.f, 170.f)), YSide * Y);
                const double Z = SinenaShoreHeight(Shore, HalfExtent);
                const double Scale = Random.FRandRange(.82f, 1.85f);
                const double Yaw = Random.FRandRange(-180.f, 180.f);
                if (Z > SinenaWaterZ + 12.)
                    Layout.PlaceDecoration(TEXT("Sedge"), FVector(Shore, Z - 9.), Yaw, FVector(Scale));
                const FVector2D Gravel = Shore + FVector2D(XSide * Random.FRandRange(160.f, 350.f), 150.);
                Layout.PlaceDecoration(TEXT("RiverPebbles"), FVector(Gravel, SinenaShoreHeight(Gravel, HalfExtent) - 6.),
                    Yaw + 94., FVector(Scale));
                for (int32 Clump = 0; Clump < 3; ++Clump)
                {
                    const FVector2D Tuft = Shore + FVector2D(XSide * Random.FRandRange(450.f, 1510.f),
                        Random.FRandRange(-245.f, 245.f));
                    const double Turf = SinenaShoreHeight(Tuft, HalfExtent);
                    if (FMath::Abs(Tuft.X) < HalfExtent.X - 100. && Turf > SinenaWaterZ + 25.)
                        Layout.PlaceDecoration(TEXT("MeadowTuft"), FVector(Tuft, Turf - 12.), Yaw + Clump * 53.,
                            FVector(Random.FRandRange(1.35f, 2.45f)));
                }
                const double Setback = FMath::Min(HalfExtent.X - Bank - 200., Random.FRandRange(830.f, 3390.f));
                const FVector2D Grove(XSide * (Bank + Setback), YSide * (Y + Random.FRandRange(-120.f, 120.f)));
                const bool bWillow = Random.RandRange(0, 2) == 0;
                Layout.PlaceDecoration(bWillow ? TEXT("BankWillow") : TEXT("HazelShrub"),
                    FVector(Grove, SinenaShoreHeight(Grove, HalfExtent) - 5.), Yaw,
                    FVector(bWillow ? Scale * 1.75 : Scale));
            }
}

TArray<FShapeBatch> MakeSinenaBridgeTerrain(battle::MarchField Field)
{
    using B = EBoardColor;
    const double HalfX = Cm * Field.HalfWidth(), HalfY = Cm * Field.HalfHeight();
    const double Bank = FMath::Min(Cm * battle::SinenaBridgeHalfLength, HalfX);
    const double Deck = Cm * battle::SinenaBridgeHalfWidth;
    TArray<FShapeBatch> Batches;
    AddBox(Batches, B::DeepWater, {0., 0., SinenaWaterZ - 15.},
        {2. * FMath::Min(Bank + 650., HalfX), 2. * (HalfY + LandscapeReach), 30.});
    AddBox(Batches, B::WallStone, {0., 0., -47.}, {2. * Bank, 2. * Deck, 95.});
    for (const double Side : {-1., 1.})
    {
        AddBox(Batches, B::WallStone, {Side * (Bank - 185.), 0., -114.}, {410., 2. * Deck + 84., 228.});
        AddBox(Batches, B::WallCap, {Side * (Bank + 254.), 0., -3.}, {29., 2. * Deck, 12.});
    }
    constexpr int32 Courses = 60;
    const double Pitch = 2. * Bank / Courses;
    for (int32 Course = 0; Course < Courses; ++Course)
    {
        const double X = -Bank + (Course + .5) * Pitch;
        if (Course % 6 == 3)
        {
            AddBox(Batches, B::WallStone, {X, 0., -151.}, {242., 2. * Deck, 180.});
            for (const double Side : {-1., 1.})
            {
                AddShape(Batches, EShape::Box, B::WallStone, {X, Side * Deck, -141.},
                    {185., 185., 208.}, FRotator(0., 45., 0.));
                AddShape(Batches, EShape::Box, B::WallCap, {X, Side * Deck, -37.},
                    {170., 170., 26.}, FRotator(0., 45., 0.));
            }
        }
        for (const double Side : {-1., 1.})
        {
            const double Edge = Side * (Deck - 24.);
            AddBox(Batches, B::WallStone, {X, Edge, 46.}, {Pitch + 1., 49., 89.});
            AddBox(Batches, B::WallCap, {X, Edge, 94.}, {Pitch - 2., 55., 14.});
            if (Course % 2 == 0)
                AddBox(Batches, B::WallPale, {X, Edge, 123.}, {105., 52., 49. + 2. * (Course % 5)});
        }
    }

    FRandomStream Rubble(137);
    // Stone ammunition rests along the rail, clear of the battery and the retreat lane.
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
