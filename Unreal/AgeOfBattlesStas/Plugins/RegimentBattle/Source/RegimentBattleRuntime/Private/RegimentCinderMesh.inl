#include "RegimentCinderMeshData.inl"

struct FCinderTriangle
{
    uint16 Indices[3];
    uint8 Paint;
};

struct FCinderMeshPart
{
    TArray<FVector3f> Points;
    TArray<FCinderTriangle> Triangles;
};

struct FCinderMesh
{
    TArray<UMaterialInterface*> Paints;
    FCinderMeshPart Parts[int32(ERegimentCreaturePart::Count)];

    bool bFrost = false;

    bool Read(AActor& Owner, UMaterialInterface* Parent, bool bIce)
    {
        TArray<uint8> Compressed;
        Compressed.Reserve(CinderMeshDataBytes);
        for (const ANSICHAR* Chunk : CinderMeshData)
        {
            const uint32 Length = FCStringAnsi::Strlen(Chunk);
            const int32 At = Compressed.AddUninitialized(FBase64::GetDecodedDataSize(Chunk, Length));
            if (!FBase64::Decode(Chunk, Length, Compressed.GetData() + At))
                return false;
        }
        TArray<uint8> Bytes;
        Bytes.SetNumUninitialized(CinderMeshDataBytes);
        if (!FCompression::UncompressMemory(NAME_Zlib, Bytes.GetData(), Bytes.Num(), Compressed.GetData(), Compressed.Num()))
            return false;

        FMemoryReader Reader(Bytes);
        // Source slots are grouped by surface (scales, throat, eye, horn, teeth,
        // claws and membrane). Retaining their three tonal steps keeps the relief.
        static const FColor IcePalette[] = {
            {22, 38, 63}, {52, 94, 122}, {107, 165, 184},
            {35, 57, 91}, {71, 122, 151}, {130, 182, 198},
            {72, 131, 148}, {150, 210, 216}, {214, 240, 237},
            {69, 150, 180}, {174, 241, 238}, {244, 255, 249},
            {41, 63, 99}, {84, 132, 160}, {145, 193, 214},
            {80, 148, 180}, {143, 206, 221}, {226, 249, 246},
            {10, 21, 43}, {44, 64, 101}, {53, 89, 128}, {124, 188, 216},
            {9, 15, 32}, {32, 63, 94}, {52, 91, 128},
            {38, 66, 104}, {66, 117, 153}, {122, 180, 203},
            {20, 27, 71}, {33, 54, 110}, {52, 92, 155},
            {28, 54, 91}, {55, 119, 158}, {98, 182, 209},
        };
        bFrost = bIce;
        uint8 PaintCount = 0;
        Reader << PaintCount;
        if (bFrost && PaintCount != UE_ARRAY_COUNT(IcePalette))
            return false;
        Paints.Reserve(PaintCount + (bFrost ? 4 : 0));
        const auto AddPaint = [&](FColor Color, float Roughness)
        {
            auto* Paint = Parent ? UMaterialInstanceDynamic::Create(Parent, &Owner) : nullptr;
            if (Paint)
            {
                Paint->SetVectorParameterValue(TEXT("Color"), FLinearColor::FromSRGBColor(Color));
                Paint->SetScalarParameterValue(TEXT("Roughness"), Roughness);
            }
            Paints.Add(Paint);
        };
        for (int32 Index = 0; Index < PaintCount; ++Index)
        {
            uint8 R = 0, G = 0, B = 0, Roughness = 0;
            Reader << R << G << B << Roughness;
            const FColor Color = bFrost ? IcePalette[Index] : FColor(R, G, B);
            AddPaint(Color, bFrost ? Roughness / 255.f * .79f : Roughness / 255.f);
        }
        for (auto& Part : Parts)
        {
            uint16 PointCount = 0, TriangleCount = 0;
            Reader << PointCount << TriangleCount;
            Part.Points.SetNumUninitialized(PointCount);
            Part.Triangles.SetNumUninitialized(TriangleCount);
            for (auto& Point : Part.Points)
            {
                int16 X = 0, Y = 0, Z = 0;
                Reader << X << Y << Z;
                // The exporter stores forty position units per centimetre.
                Point = FVector3f(X, Y, Z) / 40.f;
            }
            for (auto& Triangle : Part.Triangles)
            {
                Reader << Triangle.Indices[0] << Triangle.Indices[1] << Triangle.Indices[2] << Triangle.Paint;
                if (Reader.IsError() || Triangle.Paint >= PaintCount || Triangle.Indices[0] >= PointCount ||
                    Triangle.Indices[1] >= PointCount || Triangle.Indices[2] >= PointCount)
                    return false;
            }
        }
        if (Reader.IsError() || !Reader.AtEnd())
            return false;
        if (bFrost)
        {
            AddPaint(FColor(59, 120, 166), .38f);
            AddPaint(FColor(113, 197, 217), .32f);
            AddPaint(FColor(180, 234, 239), .26f);
            AddPaint(FColor(228, 250, 247), .30f);
            ShapeFrost();
        }
        return true;
    }

    UStaticMesh* Build(AActor& Owner, ERegimentCreaturePart Section) const
    {
        using Part = ERegimentCreaturePart;
        const bool bFallen = Section == Part::Count;
        auto* Mesh = NewObject<UStaticMesh>(&Owner, NAME_None, RF_Transient);
        FMeshDescription Description;
        FStaticMeshAttributes Attributes(Description);
        Attributes.Register();
        auto Positions = Attributes.GetVertexPositions();
        auto Normals = Attributes.GetVertexInstanceNormals();
        auto Tangents = Attributes.GetVertexInstanceTangents();
        auto Signs = Attributes.GetVertexInstanceBinormalSigns();
        Attributes.GetVertexInstanceUVs().SetNumChannels(1);
        auto SlotNames = Attributes.GetPolygonGroupMaterialSlotNames();
        TMap<uint8, FPolygonGroupID> Groups;

        for (int32 Index = bFallen ? 0 : int32(Section); Index < (bFallen ? int32(Part::Count) : int32(Section) + 1); ++Index)
        {
            const auto& Geometry = Parts[Index];
            const FTransform Pose = bFallen ? FallenPose(Part(Index)) : FTransform::Identity;
            TArray<FVertexID> Vertices;
            Vertices.Reserve(Geometry.Points.Num());
            for (const FVector3f Point : Geometry.Points)
            {
                const FVertexID Vertex = Description.CreateVertex();
                Positions[Vertex] = FVector3f(Pose.TransformPosition(FVector(Point)));
                Vertices.Add(Vertex);
            }
            for (const auto& Triangle : Geometry.Triangles)
            {
                const uint8 Paint = Triangle.Paint;
                if (!Groups.Contains(Paint))
                {
                    const FPolygonGroupID Group = Description.CreatePolygonGroup();
                    const FName Slot(*FString::Printf(TEXT("%s_%d"), bFrost ? TEXT("Frost") : TEXT("Cinder"), Paint));
                    SlotNames[Group] = Slot;
                    Mesh->GetStaticMaterials().Emplace(Paints[Paint], Slot);
                    Groups.Add(Paint, Group);
                }

                const auto A = Vertices[Triangle.Indices[0]];
                const auto B = Vertices[Triangle.Indices[1]];
                const auto C = Vertices[Triangle.Indices[2]];
                const FVector3f Edge = Positions[B] - Positions[A];
                const FVector3f Normal = FVector3f::CrossProduct(Edge, Positions[C] - Positions[A]).GetSafeNormal();
                const FVector3f Tangent = Edge.GetSafeNormal();
                // Preserve Blender's outward normal and reverse its triangle winding for Unreal.
                const FVertexInstanceID Corners[] = { Description.CreateVertexInstance(A),
                    Description.CreateVertexInstance(C), Description.CreateVertexInstance(B) };
                for (const auto Corner : Corners)
                {
                    Normals[Corner] = Normal;
                    Tangents[Corner] = Tangent;
                    Signs[Corner] = 1.f;
                }
                Description.CreateTriangle(Groups.FindChecked(Paint), Corners);
            }
        }

        UStaticMesh::FBuildMeshDescriptionsParams Params;
        Params.bFastBuild = true;
        Params.bCommitMeshDescription = false;
        Params.bMarkPackageDirty = false;
        return Mesh->BuildFromMeshDescriptions({&Description}, Params) ? Mesh : nullptr;
    }

private:
    static void Crystal(FCinderMeshPart& Geometry, FVector3f Base, FVector3f Tip, float Width, float Depth)
    {
        const auto First = uint16(Geometry.Points.Num());
        const FVector3f Axis = (Tip - Base).GetSafeNormal();
        const FVector3f Across = FVector3f::CrossProduct(Axis, FVector3f(0, 1, 0)).GetSafeNormal() * Width;
        const FVector3f Edge = FVector3f::CrossProduct(Axis, Across.GetSafeNormal()) * Depth;
        const FVector3f Shoulder = FMath::Lerp(Base, Tip, .28f);
        const FVector3f Ring[] = {Across, Across * .46f + Edge, -Across * .58f + Edge * .8f,
            -Across, -Across * .48f - Edge, Across * .58f - Edge * .82f};
        const FVector3f Root = Base - Axis * FMath::Max(20.f, Width * 1.5f);
        for (const auto& Offset : Ring)
            Geometry.Points.Add(Root + Offset * .72f);
        for (const auto& Offset : Ring)
            Geometry.Points.Add(Shoulder + Offset);
        Geometry.Points.Add(Tip);
        for (uint16 Face = 0; Face < UE_ARRAY_COUNT(Ring); ++Face)
        {
            const uint16 A = First + Face;
            const uint16 B = First + (Face + 1) % UE_ARRAY_COUNT(Ring);
            const uint16 C = A + UE_ARRAY_COUNT(Ring);
            const uint16 D = B + UE_ARRAY_COUNT(Ring);
            const uint16 Point = First + 2 * UE_ARRAY_COUNT(Ring);
            const uint8 Paint = 34 + (Face + 1) % 4;
            Geometry.Triangles.Add(FCinderTriangle{{A, B, C}, Paint});
            Geometry.Triangles.Add(FCinderTriangle{{B, D, C}, Paint});
            Geometry.Triangles.Add(FCinderTriangle{{C, D, Point}, uint8(34 + Face % 4)});
        }
    }

    void ShapeFrost()
    {
        using Part = ERegimentCreaturePart;
        for (int32 Index = 0; Index < int32(Part::Count); ++Index)
        {
            const Part Section = Part(Index);
            const bool bWing = Section == Part::LeftWing || Section == Part::RightWing ||
                Section == Part::LeftWingTip || Section == Part::RightWingTip;
            const bool bFace = Section == Part::Head || Section == Part::Jaw;
            const bool bTail = Section == Part::Tail || Section == Part::TailTip;
            for (auto& Point : Parts[Index].Points)
            {
                if (bWing)
                {
                    // Shoulder and tip use the same deformation so both sides of their seam coincide.
                    const float Span = FMath::SmoothStep(70.f, 550.f, FMath::Abs(Point.Y));
                    Point.X -= Span * (56.f + .18f * FMath::Max(0.f, -Point.X));
                    Point.Y *= 1.f + .08f * Span;
                    Point.Z -= 29.f * Span;
                }
                else if (bFace)
                {
                    const float Snout = FMath::SmoothStep(260.f, 432.f, Point.X);
                    const float Blade = FMath::SmoothStep(536.f, 624.f, Point.Z);
                    Point.X -= Snout * 2.f + Blade * 39.f;
                    Point.Y *= 1.f + .09f * Snout + .24f * Blade;
                    Point.Z += Blade * 32.f - Snout * 3.f;
                }
                else if (bTail)
                {
                    const float Length = FMath::SmoothStep(310.f, 635.f, -Point.X);
                    Point.X -= 40.f * Length;
                    Point.Z += 20.f * Length;
                }
            }
        }

        auto& Skull = Parts[int32(Part::Head)];
        Crystal(Skull, {248, 0, 531}, {178, 0, 675}, 24, 13);
        Crystal(Skull, {281, 0, 528}, {261, 0, 610}, 18, 8);
        for (float Side : {-1.f, 1.f})
        {
            Crystal(Skull, {236, Side * 28, 527}, {150, Side * 71, 640}, 19, 10);
            Crystal(Skull, {256, Side * 35, 516}, {198, Side * 83, 579}, 13, 9);
            Crystal(Skull, {274, Side * 42, 469}, {216, Side * 86, 500}, 12, 8);
            Crystal(Parts[int32(Part::Body)], {43, Side * 52, 306}, {4, Side * 91, 382}, 15, 12);
            Crystal(Parts[int32(Part::Body)], {-52, Side * 47, 300}, {-81, Side * 69, 359}, 13, 10);
            Crystal(Parts[int32(Part::Neck)], {119, Side * 27, 414}, {78, Side * 49, 481}, 14, 8);
            Crystal(Parts[int32(Part::Neck)], {170, Side * 21, 466}, {136, Side * 43, 529}, 12, 8);
        }
        Crystal(Parts[int32(Part::Body)], {25, 0, 326}, {-21, 0, 435}, 20, 13);
        Crystal(Parts[int32(Part::Body)], {-45, 0, 311}, {-82, 0, 393}, 16, 11);
        Crystal(Parts[int32(Part::Body)], {-95, 0, 302}, {-126, 0, 370}, 13, 10);
        Crystal(Parts[int32(Part::Tail)], {-218, 4, 246}, {-257, 3, 312}, 14, 10);
        Crystal(Parts[int32(Part::Tail)], {-284, 8, 244}, {-319, 10, 293}, 12, 8);
        Crystal(Parts[int32(Part::TailTip)], {-372, 13, 190}, {-409, 7, 239}, 11, 7);
        Crystal(Parts[int32(Part::TailTip)], {-447, 23, 149}, {-482, 22, 191}, 9, 6);
    }

    FTransform FallenPose(ERegimentCreaturePart Part) const
    {
        using P = ERegimentCreaturePart;
        const auto Around = [](const FRotator& Angles, const FVector& Pivot)
        {
            const FQuat Rotation = Angles.Quaternion();
            return FTransform(Rotation, Pivot - Rotation.RotateVector(Pivot));
        };
        FTransform Body = Around(FRotator(0, 0, bFrost ? -54. : 48.), FVector(0, 0, 210));
        if (bFrost)
            Body.AddToTranslation(FVector(0, 0, -38));
        switch (Part)
        {
            case P::Neck: case P::Head: case P::Jaw:
                return Around(bFrost ? FRotator(-52, -24, 6) : FRotator(-42, 17, 0), FVector(92, 0, 242)) * Body;
            case P::Tail: case P::TailTip:
                return Around(FRotator(10, -20, 0), FVector(-152, 0, 212)) * Body;
            case P::LeftWing: case P::LeftWingTip: case P::RightWing: case P::RightWingTip:
            {
                const double Side = Part == P::LeftWing || Part == P::LeftWingTip ? -1. : 1.;
                const FVector Shoulder(68, Side * 50, 274);
                // Both wings fall outward while the trunk rolls onto one side.
                const FQuat Rotation = bFrost
                    ? FRotator(-5., Side * 14, Side * (Side < 0. ? 60. : 47.)).Quaternion()
                    : FRotator(Side < 0. ? -2. : -10., Side * 8, Side * 56).Quaternion();
                return FTransform(Rotation, Body.TransformPosition(Shoulder) - Rotation.RotateVector(Shoulder));
            }
            case P::LeftForeleg:
                return Around(FRotator(61, -12, 0), FVector(108, -52, 236)) * Body;
            case P::RightForeleg:
                return Around(FRotator(48, 23, 0), FVector(108, 52, 236)) * Body;
            case P::LeftHindleg:
                return Around(FRotator(-59, 15, 0), FVector(-130, -44, 226)) * Body;
            case P::RightHindleg:
                return Around(FRotator(-47, -17, 0), FVector(-130, 44, 226)) * Body;
            default:
                return Body;
        }
    }
};
