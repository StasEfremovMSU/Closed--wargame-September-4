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

    bool Read(AActor& Owner, UMaterialInterface* Parent)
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
        uint8 PaintCount = 0;
        Reader << PaintCount;
        Paints.Reserve(PaintCount);
        for (int32 Index = 0; Index < PaintCount; ++Index)
        {
            uint8 R = 0, G = 0, B = 0, Roughness = 0;
            Reader << R << G << B << Roughness;
            auto* Paint = Parent ? UMaterialInstanceDynamic::Create(Parent, &Owner) : nullptr;
            if (Paint)
            {
                Paint->SetVectorParameterValue(TEXT("Color"), FLinearColor::FromSRGBColor(FColor(R, G, B)));
                Paint->SetScalarParameterValue(TEXT("Roughness"), Roughness / 255.f);
            }
            Paints.Add(Paint);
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
        return !Reader.IsError() && Reader.AtEnd();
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
                    const FName Slot(*FString::Printf(TEXT("Cinder_%d"), Paint));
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
    static FTransform FallenPose(ERegimentCreaturePart Part)
    {
        using P = ERegimentCreaturePart;
        const auto Around = [](const FRotator& Angles, const FVector& Pivot)
        {
            const FQuat Rotation = Angles.Quaternion();
            return FTransform(Rotation, Pivot - Rotation.RotateVector(Pivot));
        };
        const FTransform Body = Around(FRotator(0, 0, 48), FVector(0, 0, 210));
        switch (Part)
        {
            case P::Neck: case P::Head: case P::Jaw:
                return Around(FRotator(-42, 17, 0), FVector(92, 0, 242)) * Body;
            case P::Tail: case P::TailTip:
                return Around(FRotator(10, -20, 0), FVector(-152, 0, 212)) * Body;
            case P::LeftWing: case P::LeftWingTip: case P::RightWing: case P::RightWingTip:
            {
                const double Side = Part == P::LeftWing || Part == P::LeftWingTip ? -1. : 1.;
                const FVector Shoulder(68, Side * 50, 274);
                // Both wings fall outward while the trunk rolls onto one side.
                const FQuat Rotation = FRotator(Side < 0. ? -2. : -10., Side * 8, Side * 56).Quaternion();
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
