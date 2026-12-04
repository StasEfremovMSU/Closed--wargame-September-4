#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Engine/SkeletalMesh.h"
#include "RegimentAncientFigures.h"
#include "RegimentEraCatalog.h"
#include "RegimentFigureAppearance.h"
#include "RegimentFigureEquipment.h"
#include "RegimentFigureRig.h"
#include "Rendering/SkeletalMeshRenderData.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentFigureRigTest, "RegimentBattle.Figures",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentFigureRigTest::RunTest(const FString& Parameters)
{
    const FString Folder = TEXT("/Game/Fab/Free_LOWPO__Mercenary_Company___Low_Poly_Characters___Weapons/");
    for (const TCHAR* Name : { TEXT("Mercenary_Swordsman"), TEXT("Mercenary_Archer"), TEXT("Mercenary_Captain") })
    {
        const auto* Mesh = LoadObject<USkeletalMesh>(nullptr, *(Folder + Name + TEXT(".") + Name));
        if (!TestNotNull(Name, Mesh))
            return false;
        const auto& Skeleton = Mesh->GetRefSkeleton();
        const FRegimentFigureRig Rig(Skeleton);
        if (!TestTrue(TEXT("LOWPO character has all driven bones"), Rig.IsValid()))
            return false;

        const FQuat MeshYaw(FVector::UpVector, -Rig.GetMeshForwardYaw());
        TestTrue(TEXT("Mesh forward is corrected to engine X"),
            MeshYaw.RotateVector(Rig.GetMeshForward()).Equals(FVector::ForwardVector, 0.01));
        const bool bArcher = FStringView(Name) == TEXT("Mercenary_Archer");
        TArray<FTransform> Idle;
        TArray<FTransform> Walking;
        TArray<FTransform> Attacking;
        const FTransform IdleGrip = Rig.Evaluate({ 0.f, 0.f, 0.f, bArcher }, Idle);
        Rig.Evaluate({ HALF_PI, 1.f, 0.f, bArcher }, Walking);
        const FTransform AttackGrip = Rig.Evaluate({ 0.f, 0.f, 0.55f, bArcher }, Attacking);
        if (bArcher)
        {
            FRegimentFigureMotion Ancient{0.f, 0.f, .55f, true};
            Ancient.bAncientBow = true;
            const auto Bow = Rig.Evaluate(Ancient, Attacking);
            int32 Bone = Skeleton.FindBoneIndex(TEXT("hand_L"));
            FTransform Hand = Attacking[Bone];
            while ((Bone = Skeleton.GetParentIndex(Bone)) != INDEX_NONE)
                Hand *= Attacking[Bone];
            const double Scale = Bow.GetScale3D().Z / IdleGrip.GetScale3D().Z;
            TestTrue(TEXT("An ancient bow is enlarged around the actual left-hand grip"),
                Scale >= 1.5 && Scale <= 2. && Bow.GetLocation().Equals(Hand.GetLocation(), .01));
            TestTrue(TEXT("The ancient bow string faces back toward the archer"),
                FVector::DotProduct(Bow.GetRotation().GetAxisX(), Rig.GetMeshForward()) > .95);
        }
        const int32 Arm = Skeleton.FindBoneIndex(TEXT("upper_arm_R"));
        const int32 Leg = Skeleton.FindBoneIndex(TEXT("thigh_L"));
        TestFalse(TEXT("Idle lowers the arms from rest pose"), Idle[Arm].Equals(Skeleton.GetRefBonePose()[Arm]));
        TestFalse(TEXT("Movement drives the legs"), Walking[Leg].Equals(Idle[Leg]));
        TestFalse(TEXT("Attack animates the weapon grip"), AttackGrip.Equals(IdleGrip, 0.1));
        TestFalse(TEXT("Attack changes the arm pose"), Attacking[Arm].Equals(Idle[Arm]));

        const int32 Pelvis = Skeleton.FindBoneIndex(TEXT("spine"));
        if (!TestTrue(TEXT("The character mesh has a pelvis bone"), Pelvis != INDEX_NONE))
            continue;
        FTransform PelvisPose = Skeleton.GetRefBonePose()[Pelvis];
        for (int32 Parent = Skeleton.GetParentIndex(Pelvis); Parent != INDEX_NONE; Parent = Skeleton.GetParentIndex(Parent))
            PelvisPose *= Skeleton.GetRefBonePose()[Parent];
        const FTransform Horse(FRotator(0, 48, 0), FVector(130, 260, 9), FVector(.93));
        FTransform Rider(FRotator(14, 48, -8), FVector::ZeroVector, FVector(1.12));
        Rider.SetTranslation(Rig.SeatMountedRider(Horse, Rider, 140.0));
        const FVector SeatedPelvis = Rider.TransformPosition(PelvisPose.GetTranslation());
        TestTrue(TEXT("The rider's hips stay in the saddle when the figure leans"),
            SeatedPelvis.Equals(Horse.TransformPosition(FVector(0, 0, 140)), .01));

        const int32 StockHead = Skeleton.FindBoneIndex(TEXT("spine_006"));
        if (!TestTrue(TEXT("Every dressed body mesh has a separately hideable stock head"), Rig.HasStockHead()))
            return false;
        const auto* Render = Mesh->GetResourceForRendering();
        if (TestTrue(TEXT("The dressed body has render geometry"), Render && Render->LODRenderData.Num() > 0))
        {
            const auto& Lod = Render->LODRenderData[0];
            const auto& Positions = Lod.StaticVertexBuffers.PositionVertexBuffer;
            const auto* Weights = Lod.GetSkinWeightVertexBuffer();
            float Ground = TNumericLimits<float>::Max();
            float Crown = -Ground;
            for (uint32 Vertex = 0; Vertex < Positions.GetNumVertices(); ++Vertex)
            {
                const float Z = Positions.VertexPosition(Vertex).Z;
                Ground = FMath::Min(Ground, Z);
                Crown = FMath::Max(Crown, Z);
            }
            const float HeadStart = FMath::Lerp(Ground, Crown, .88f);
            const auto ComponentPose = [&Skeleton](TConstArrayView<FTransform> Bones)
            {
                TArray<FTransform> Component;
                Component.Reserve(Bones.Num());
                for (int32 Bone = 0; Bone < Bones.Num(); ++Bone)
                {
                    const int32 Parent = Skeleton.GetParentIndex(Bone);
                    Component.Add(Parent == INDEX_NONE ? Bones[Bone] : Bones[Bone] * Component[Parent]);
                }
                return Component;
            };
            const auto Bind = ComponentPose(Skeleton.GetRefBonePose());
            using FPosedMatrices = TArray<FMatrix>;
            const TPair<float, bool> Poses[] = {{0.f, false}, {.55f, false}, {0.f, true}};
            constexpr int32 MotionCount = 2 * UE_ARRAY_COUNT(Poses);
            TArray<FPosedMatrices, TInlineAllocator<MotionCount>> MotionSkin;
            TArray<FVector, TInlineAllocator<MotionCount>> HeadPivots;
            for (const bool bMounted : {false, true})
                for (const auto& [Phase, bParrying] : Poses)
                {
                    TArray<FTransform> Local;
                    FRegimentFigureMotion Motion;
                    Motion.bMounted = bMounted;
                    Motion.bParrying = bParrying;
                    Motion.bArcher = bArcher;
                    Motion.AttackPhase = Phase;
                    Motion.bHideStockHead = true;
                    Rig.Evaluate(Motion, Local);
                    const auto Posed = ComponentPose(Local);
                    HeadPivots.Add(Posed[StockHead].GetLocation());
                    auto& Matrices = MotionSkin.AddDefaulted_GetRef();
                    for (int32 Bone = 0; Bone < Posed.Num(); ++Bone)
                        Matrices.Add(Bind[Bone].ToInverseMatrixWithScale() * Posed[Bone].ToMatrixWithScale());
                }
            uint32 HeadVertices = 0;
            double Residual = 0.0;
            for (const auto& Section : Lod.RenderSections)
                for (uint32 Vertex = Section.BaseVertexIndex; Vertex < Section.BaseVertexIndex + Section.NumVertices; ++Vertex)
                {
                    const FVector Position(Positions.VertexPosition(Vertex));
                    if (Position.Z < HeadStart)
                        continue;
                    ++HeadVertices;
                    FVector Posed[MotionCount]{};
                    double TotalWeight = 0.0;
                    for (uint32 Influence = 0; Influence < Weights->GetMaxBoneInfluences(); ++Influence)
                    {
                        const auto Weight = Weights->GetBoneWeight(Vertex, Influence);
                        if (!Weight)
                            continue;
                        const int32 Bone = Section.BoneMap[Weights->GetBoneIndex(Vertex, Influence)];
                        TotalWeight += Weight;
                        for (int32 State = 0; State < MotionSkin.Num(); ++State)
                            Posed[State] += FVector(MotionSkin[State][Bone].TransformPosition(Position)) * Weight;
                    }
                    if (TotalWeight > 0.0)
                        for (int32 State = 0; State < MotionSkin.Num(); ++State)
                            Residual = FMath::Max(Residual, FVector::Distance(Posed[State] / TotalWeight, HeadPivots[State]));
                }
            TestTrue(FString::Printf(TEXT("%s has weighted head geometry to replace"), Name), HeadVertices > 0);
            TestTrue(FString::Printf(TEXT("%s stock crown collapses within 3 cm throughout combat poses (%.2f cm)"),
                Name, Residual), Residual < 3.0);
        }
        FRegimentFigureAnchors Stock, Replacement;
        TArray<FTransform> Visible, Hidden;
        Rig.Evaluate({}, Visible, &Stock);
        FRegimentFigureMotion Costume;
        Costume.bHideStockHead = true;
        Rig.Evaluate(Costume, Hidden, &Replacement);
        if (Visible.IsValidIndex(StockHead) && Hidden.IsValidIndex(StockHead))
        {
            TestFalse(TEXT("The stock cap remains on an unmodified figure"), Visible[StockHead].GetScale3D().IsNearlyZero());
            TestTrue(TEXT("An authored costume removes the stock cap after sampling its attachment"),
                Hidden[StockHead].GetScale3D().IsNearlyZero() &&
                Replacement.At(ERegimentFigureAnchor::Head).Equals(Stock.At(ERegimentFigureAnchor::Head), .001));
            TestTrue(TEXT("The remaining body keeps its original pose"), Hidden[Arm].Equals(Visible[Arm]));
        }

        for (const FRotator& Lean : {FRotator::ZeroRotator, FRotator(7, 0, -11)})
        {
            Rider.SetRotation(Horse.GetRotation() * Lean.Quaternion() * MeshYaw);
            Rider.SetTranslation(Rig.SeatMountedRider(Horse, Rider, FVector(-5, 0, 140)));
            const auto Boots = Rig.MountedBoots(Horse, Rider, FVector(11, 29, 110));
            FRegimentFigureMotion Mounted;
            Mounted.bMounted = true;
            Mounted.MountedBoots = Boots;
            Mounted.bCourier = true;
            TArray<FTransform> MountedPose;
            Rig.Evaluate(Mounted, MountedPose);
            for (int32 Side : {-1, 1})
            {
                const int32 Foot = Skeleton.FindBoneIndex(Side < 0 ? TEXT("foot_L") : TEXT("foot_R"));
                FTransform BootPose = MountedPose[Foot];
                for (int32 Parent = Skeleton.GetParentIndex(Foot); Parent != INDEX_NONE;
                     Parent = Skeleton.GetParentIndex(Parent))
                    BootPose *= MountedPose[Parent];
                TestTrue(FString::Printf(TEXT("%s boot %d meets the stirrup at lean %g"), Name, Side, Lean.Roll),
                    Rider.TransformPosition(BootPose.GetTranslation()).Equals(
                        Horse.TransformPosition(FVector(11, Side * 29, 110)), .2));
            }
        }
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentDressPoseTest, "RegimentBattle.Graphics.HistoricalDressPose",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentDressPoseTest::RunTest(const FString&)
{
    const FQuat Lean = FRotator(14, 51, -8).Quaternion();
    const FQuat MeshYaw(FVector::UpVector, HALF_PI);
    const FVector Feet(807, 190, 35);
    const FTransform Figure(Lean * MeshYaw.Inverse(), Feet + Lean.RotateVector(FVector(0, 0, 4)), FVector(1.1));
    const auto Dress = RegimentHistoricalDressPose(Figure, HALF_PI, 4.0, 198.0);
    TestTrue(TEXT("The clothing uses the same ground pivot after translation and lean"), Dress.GetTranslation().Equals(Feet));
    TestTrue(TEXT("A tall officer's headwear and armor inherit both the lean and stature"),
        Dress.TransformPosition(FVector(-5, 8, 153)).Equals(Feet + Lean.RotateVector(FVector(-6, 9.6, 183.6)), .01) &&
        Dress.TransformPosition(FVector(0, 0, 107)).Equals(Feet + Lean.RotateVector(FVector(0, 0, 128.4)), .01));
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentFigureAppearanceTest, "RegimentBattle.Graphics.FigureAppearance",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentFigureAppearanceTest::RunTest(const FString& Parameters)
{
    for (uint64 First : {1ull, 2501ull})
    {
        TSet<FColor> SkinTones;
        TSet<FColor> Coats;
        TSet<FColor> Points;
        float LightestSkin = 0.f;
        float DarkestSkin = 1.f;
        float MinCloth = 1.f;
        float MaxCloth = 1.f;
        float MinLeather = 1.f;
        float MaxLeather = 1.f;
        for (uint64 Id = First; Id < First + 80; ++Id)
        {
            const auto Look = RegimentFigureAppearance(Id);
            const auto Same = RegimentFigureAppearance(Id);
            TestEqual(TEXT("Skin color is stable by unit ID"), Look.Skin, Same.Skin);
            TestEqual(TEXT("Horse coat is stable by unit ID"), Look.Coat.Body, Same.Coat.Body);
            SkinTones.Add(Look.Skin.ToFColorSRGB());
            Coats.Add(Look.Coat.Body.ToFColorSRGB());
            Points.Add(Look.Coat.Points.ToFColorSRGB());
            LightestSkin = FMath::Max(LightestSkin, Look.Skin.GetLuminance());
            DarkestSkin = FMath::Min(DarkestSkin, Look.Skin.GetLuminance());
            MinCloth = FMath::Min(MinCloth, Look.ClothShade);
            MaxCloth = FMath::Max(MaxCloth, Look.ClothShade);
            MinLeather = FMath::Min(MinLeather, Look.LeatherShade);
            MaxLeather = FMath::Max(MaxLeather, Look.LeatherShade);
        }
        TestTrue(TEXT("Both sides contain a substantial range of skin tones"),
            SkinTones.Num() >= 6 && LightestSkin > .45f && DarkestSkin < .09f);
        TestTrue(TEXT("Both sides contain distinct horse coats and points"), Coats.Num() >= 4 && Points.Num() >= 3);
        TestTrue(TEXT("Cloth varies subtly within the team color"),
            MaxCloth - MinCloth > .12f && MinCloth >= .85f && MaxCloth <= 1.15f);
        TestTrue(TEXT("Straps have visibly different shades"), MaxLeather - MinLeather > .2f);
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentAnimatedEquipmentTest, "RegimentBattle.Graphics.AnimatedEquipment",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentAnimatedEquipmentTest::RunTest(const FString&)
{
    const auto* Mesh = LoadObject<USkeletalMesh>(nullptr,
        TEXT("/Game/Fab/Free_LOWPO__Mercenary_Company___Low_Poly_Characters___Weapons/Mercenary_Swordsman.Mercenary_Swordsman"));
    if (!TestNotNull(TEXT("Swordsman"), Mesh))
        return false;
    const FRegimentFigureRig Rig(Mesh->GetRefSkeleton());
    TArray<FTransform> Local;
    FRegimentFigureAnchors Idle, Strike, Guard;
    Rig.Evaluate({}, Local, &Idle);
    FRegimentFigureMotion Swing;
    Swing.AttackPhase = .55f;
    Rig.Evaluate(Swing, Local, &Strike);
    FRegimentFigureMotion Parry;
    Parry.bParrying = true;
    Rig.Evaluate(Parry, Local, &Guard);
    TestFalse(TEXT("The sword-arm plate rotates with a strike"),
        Strike.At(ERegimentFigureAnchor::RightShoulder).Equals(Idle.At(ERegimentFigureAnchor::RightShoulder), .01));
    TestFalse(TEXT("The shield anchor follows the parrying arm"),
        Guard.At(ERegimentFigureAnchor::LeftForearm).Equals(Idle.At(ERegimentFigureAnchor::LeftForearm), .01));
    const FTransform Rider(FRotator(0, 34, 0), FVector(140, -73, 15), FVector(1.1));
    const FTransform Outfit(FRotator(0, 69, 0), {135, -73, 142}, FVector(1.2));
    const FTransform Relative = Outfit.GetRelativeTransform(Rider);
    const auto Posed = Relative * Guard.At(ERegimentFigureAnchor::LeftShoulder);
    const FTransform Fallen(FRotator(11, 34, -84), {144, -78, 9}, Rider.GetScale3D());
    TestTrue(TEXT("A fallen shoulder plate retains its last pose relative to its wearer"),
        (Posed * Fallen).GetRelativeTransform(Fallen).Equals(Posed, .01));
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentSarissaRanksTest, "RegimentBattle.Graphics.SarissaRanks",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentSarissaRanksTest::RunTest(const FString&)
{
    const auto* Mesh = LoadObject<USkeletalMesh>(nullptr,
        TEXT("/Game/Fab/Free_LOWPO__Mercenary_Company___Low_Poly_Characters___Weapons/Mercenary_Swordsman.Mercenary_Swordsman"));
    if (!TestNotNull(TEXT("Swordsman"), Mesh))
        return false;
    const FRegimentFigureRig Rig(Mesh->GetRefSkeleton());
    TArray<FTransform> Pose;
    FRegimentFigureMotion Motion;
    Motion.bPolearm = true;
    const auto Grip = [&](ERegimentSarissaRank Rank)
    {
        Motion.SarissaRank = Rank;
        return Rig.Evaluate(Motion, Pose);
    };
    using R = ERegimentSarissaRank;
    const auto Front = Grip(R::Front);
    const auto Second = Grip(R::Second);
    const auto Third = Grip(R::Third);
    const auto Carry = Grip(R::Carry);
    const auto Forward = Rig.GetMeshForward();
    TestTrue(TEXT("All three engaged ranks aim forward even between attack animations"),
        (Front.GetRotation().GetAxisZ() | Forward) > .95 &&
        (Second.GetRotation().GetAxisZ() | Forward) > .95 &&
        (Third.GetRotation().GetAxisZ() | Forward) > .95);
    TestTrue(TEXT("The second and third ranks raise their hands above the rank ahead"),
        Second.GetLocation().Z - Front.GetLocation().Z > 20.0 &&
        Third.GetLocation().Z - Second.GetLocation().Z > 7.0);
    TestTrue(TEXT("The shafts rise by rank and the reserve rank carries its sarissa upright"),
        Front.GetRotation().GetAxisZ().Z < Second.GetRotation().GetAxisZ().Z &&
        Second.GetRotation().GetAxisZ().Z < Third.GetRotation().GetAxisZ().Z &&
        Carry.GetRotation().GetAxisZ().Z > .9);
    Motion.AttackPhase = .5f;
    const auto Strike = Grip(R::Second);
    TestTrue(TEXT("The second rank thrusts along its raised sarissa while staying aimed forward"),
        ((Strike.GetLocation() - Second.GetLocation()) | Forward) > 6.0 &&
        Strike.GetRotation().Equals(Second.GetRotation(), .001));
    Motion.StrikeWeapon = ERegimentStrikeWeapon::Pike;
    const FVector Across = FVector::CrossProduct(FVector::UpVector, Forward);
    for (const float Phase : {.22f, .35f, .5f, .62f, .74f, .9f})
    {
        Motion.AttackPhase = Phase;
        Motion.StrikeVariant = ERegimentStrikeVariant::Second;
        const auto SecondHigh = Grip(R::Second);
        Motion.StrikeVariant = ERegimentStrikeVariant::Third;
        const auto ThirdLow = Grip(R::Third);
        TestTrue(FString::Printf(TEXT("At %.2f the third rank's low thrust stays above the second rank's high thrust"), Phase),
            ThirdLow.GetLocation().Z > SecondHigh.GetLocation().Z &&
            ThirdLow.GetRotation().GetAxisZ().Z > SecondHigh.GetRotation().GetAxisZ().Z);
        TestTrue(FString::Printf(TEXT("At %.2f both spear shafts stay aligned with their files"), Phase),
            FMath::Abs(SecondHigh.GetRotation().GetAxisZ() | Across) < .001 &&
            FMath::Abs(ThirdLow.GetRotation().GetAxisZ() | Across) < .001);
    }
    for (const auto Rank : {R::Front, R::Second, R::Third, R::Carry})
    {
        const auto Proxy = BuildRegimentHistoricalProxy(ERegimentHistoricalFigure::Sarissa, Rank);
        const FVector GripCenter = RegimentSarissaProxyShoulder + RegimentSarissaStance(Rank).HandOffset;
        TestTrue(TEXT("The distant pike grip is attached to the hand of a matching rank silhouette"),
            Proxy.Parts.ContainsByPredicate([&](const auto& Part)
            {
                return Part.Material == ERegimentAncientMaterial::Skin &&
                    Part.Transform.GetLocation().Equals(GripCenter, .01);
            }));
    }
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentRiderBootPoseTest, "RegimentBattle.Graphics.RiderBootPose",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentRiderBootPoseTest::RunTest(const FString&)
{
    const FVector Hip(0, 11, 126);
    const FVector Ankle(11, 32, 63);
    const auto Leg = SolveRegimentLimb(Hip, Ankle, 39, 38, FVector::ForwardVector);
    TestTrue(TEXT("A reachable stirrup is met by the ankle"), Leg.End.Equals(Ankle, .01));
    TestTrue(TEXT("The knee leads the ankle while preserving the upper and lower segments"),
        Leg.Joint.X > Ankle.X && FMath::IsNearlyEqual(FVector::Dist(Hip, Leg.Joint), 39.0, .01) &&
        FMath::IsNearlyEqual(FVector::Dist(Leg.Joint, Leg.End), 38.0, .01));
    const auto Extended = SolveRegimentLimb(Hip, {12, 35, -20}, 39, 38, FVector::ForwardVector);
    TestTrue(TEXT("An unreachable stirrup keeps the leg inside the maximum reach"),
        FVector::Dist(Hip, Extended.End) < 77.0 && !Extended.Joint.ContainsNaN());
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentFigureMotionVariationTest, "RegimentBattle.Graphics.FigureMotionVariation",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentFigureMotionVariationTest::RunTest(const FString& Parameters)
{
    TSet<int32> PhaseBuckets;
    for (uint64 Id = 1; Id <= 24; ++Id)
    {
        const float Phase = RegimentInitialStridePhase(Id);
        TestEqual(TEXT("Gait starts at a stable phase"), Phase, RegimentInitialStridePhase(Id));
        PhaseBuckets.Add(FMath::FloorToInt(Phase * 12.f / (2.f * UE_PI)));
    }
    TestTrue(TEXT("A rank uses most of the stride cycle"), PhaseBuckets.Num() >= 9);
    const FRotator AtRest = RegimentStandardFlutter(3.0, 4.f, FMath::Square(10000.0));
    TestTrue(TEXT("Standards remain still out of flutter range"), AtRest.IsNearlyZero());
    const FRotator Nearby = RegimentStandardFlutter(3.0, 4.f, 100.0);
    TestTrue(TEXT("Nearby standards move gently"),
        !Nearby.IsNearlyZero() && FMath::Abs(Nearby.Yaw) < 10.0 && FMath::Abs(Nearby.Pitch) < 5.0);
    TestTrue(TEXT("Nearby standards keep moving when the bearer stands"),
        !Nearby.Equals(RegimentStandardFlutter(3.5, 4.f, 100.0)));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentMeleeStrikeVariationTest, "RegimentBattle.Graphics.MeleeStrikeVariation",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentMeleeStrikeVariationTest::RunTest(const FString&)
{
    const auto* Mesh = LoadObject<USkeletalMesh>(nullptr,
        TEXT("/Game/Fab/Free_LOWPO__Mercenary_Company___Low_Poly_Characters___Weapons/Mercenary_Swordsman.Mercenary_Swordsman"));
    if (!TestNotNull(TEXT("Swordsman"), Mesh))
        return false;
    const FRegimentFigureRig Rig(Mesh->GetRefSkeleton());
    if (!TestTrue(TEXT("Swordsman rig is valid"), Rig.IsValid()))
        return false;

    TSet<ERegimentStrikeVariant> Selected;
    for (uint64 AttackId = 30; AttackId < 60; ++AttackId)
    {
        const auto Variant = RegimentStrikeVariant(AttackId);
        Selected.Add(Variant);
        TestTrue(TEXT("Replaying an attack selects the same variant"), Variant == RegimentStrikeVariant(AttackId));
    }
    TestEqual(TEXT("An attack sequence can use every variant"), Selected.Num(), 3);

    using W = ERegimentStrikeWeapon;
    using R = ERegimentSarissaRank;
    struct FWeaponCase
    {
        const TCHAR* Name;
        W Weapon;
        R Rank;
    };
    const FWeaponCase Cases[] = {
        {TEXT("Sword"), W::Blade, R::None}, {TEXT("Dagger"), W::Dagger, R::None},
        {TEXT("Spear"), W::Spear, R::None}, {TEXT("Pike"), W::Pike, R::None},
        {TEXT("Second-rank sarissa"), W::Pike, R::Second}, {TEXT("Bayonet"), W::Bayonet, R::None},
    };
    for (const auto& Weapon : Cases)
    {
        FRegimentFigureMotion Motion;
        Motion.StrikeWeapon = Weapon.Weapon;
        Motion.bPolearm = Weapon.Weapon == W::Spear || Weapon.Weapon == W::Pike || Weapon.Weapon == W::Bayonet;
        Motion.SarissaRank = Weapon.Rank;
        TArray<FTransform> Local;
        const FTransform Rest = Rig.Evaluate(Motion, Local);
        FTransform Grips[3];
        FQuat Shoulders[3];
        for (int32 Variant = 0; Variant < UE_ARRAY_COUNT(Grips); ++Variant)
        {
            Motion.StrikeVariant = ERegimentStrikeVariant(Variant);
            Motion.AttackPhase = 0.f;
            TestTrue(FString::Printf(TEXT("%s shares one rest pose"), Weapon.Name), Rig.Evaluate(Motion, Local).Equals(Rest, .001));
            Motion.AttackPhase = .5f;
            FRegimentFigureAnchors Anchors;
            Grips[Variant] = Rig.Evaluate(Motion, Local, &Anchors);
            Shoulders[Variant] = Anchors.At(ERegimentFigureAnchor::RightShoulder).GetRotation();
            if (Weapon.Rank != R::None)
            {
                TestTrue(TEXT("An engaged sarissa points down its own file during the strike"),
                    (Grips[Variant].GetRotation().GetAxisZ() | Rig.GetMeshForward()) > .9);
                TestTrue(TEXT("Every sarissa thrust advances the grip visibly along the file"),
                    ((Grips[Variant].GetLocation() - Rest.GetLocation()) | Rig.GetMeshForward()) > 15.0);
            }
            if (Weapon.Weapon == W::Spear || Weapon.Weapon == W::Pike)
            {
                Motion.AttackPhase = .22f;
                const FTransform Draw = Rig.Evaluate(Motion, Local);
                TestTrue(TEXT("The extended spear moves forward from the drawn position"),
                    ((Grips[Variant].GetLocation() - Draw.GetLocation()) | Rig.GetMeshForward()) > 20.0);
                Motion.AttackPhase = 1.f;
                TestTrue(TEXT("The spear returns to its original guard"), Rig.Evaluate(Motion, Local).Equals(Rest, .001));
            }
            for (int32 Previous = 0; Previous < Variant; ++Previous)
            {
                const double HandDifference = FVector::Dist(Grips[Variant].GetLocation(), Grips[Previous].GetLocation());
                const double AxisDifference = Grips[Variant].GetRotation().AngularDistance(Grips[Previous].GetRotation());
                TestTrue(FString::Printf(TEXT("%s strikes %d and %d have distinct weapon poses"), Weapon.Name, Previous, Variant),
                    HandDifference > 5.0 || AxisDifference > .12);
                TestTrue(FString::Printf(TEXT("%s strikes %d and %d move the arm differently"), Weapon.Name, Previous, Variant),
                    Shoulders[Variant].AngularDistance(Shoulders[Previous]) > .07);
            }
        }
    }
    return !HasAnyErrors();
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentMountedFirearmPoseTest, "RegimentBattle.Graphics.MountedFirearm",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentMountedFirearmPoseTest::RunTest(const FString&)
{
    const auto* Mesh = LoadObject<USkeletalMesh>(nullptr,
        TEXT("/Game/Fab/Free_LOWPO__Mercenary_Company___Low_Poly_Characters___Weapons/Mercenary_Swordsman.Mercenary_Swordsman"));
    if (!TestNotNull(TEXT("Swordsman"), Mesh))
        return false;
    const FRegimentFigureRig Rig(Mesh->GetRefSkeleton());
    if (!TestTrue(TEXT("The rider rig is valid"), Rig.IsValid()))
        return false;
    FRegimentEraFirearm Firearm;
    Firearm.Kind = ERegimentFirearmKind::Pistol;
    TestFalse(TEXT("A melee launch keeps the blade"), RegimentShowsMountedFirearm(&Firearm, false, 1));
    TestFalse(TEXT("A spent animation returns to the blade"),
        RegimentShowsMountedFirearm(&Firearm, true, RegimentMountedFirearmPoseTicks));
    TestFalse(TEXT("A rider without a profile cannot display a firearm"), RegimentShowsMountedFirearm(nullptr, true, 1));
    TestTrue(TEXT("A projectile launch displays the firearm even if this was the last cartridge"),
        RegimentShowsMountedFirearm(&Firearm, true, 1));
    const auto& PistolModel = RegimentMountedFirearmModel(ERegimentFirearmKind::Pistol);
    const auto& CarbineModel = RegimentMountedFirearmModel(ERegimentFirearmKind::Carbine);
    TestTrue(TEXT("The pistol is shorter and has no long shoulder stock"),
        PistolModel.Muzzle + 20 < CarbineModel.Muzzle && PistolModel.Parts[2].Size.X < CarbineModel.Parts[2].Size.X);

    TArray<FTransform> Local;
    FRegimentFigureAnchors Idle, Pistol, Carbine;
    FRegimentFigureMotion Motion;
    Motion.bMounted = true;
    Rig.Evaluate(Motion, Local, &Idle);
    Motion.MountedFirearmAim = 1.f;
    const auto CarbineGrip = Rig.Evaluate(Motion, Local, &Carbine);
    Motion.bMountedPistol = true;
    const auto PistolGrip = Rig.Evaluate(Motion, Local, &Pistol);
    const auto Forward = Rig.GetMeshForward();
    TestTrue(TEXT("Both gun barrels aim forward from the right hand"),
        (CarbineGrip.GetRotation().GetAxisZ() | Forward) > .98 && (PistolGrip.GetRotation().GetAxisZ() | Forward) > .98);
    TestTrue(TEXT("The one-handed pistol extends ahead of the supported carbine"),
        ((PistolGrip.GetLocation() - CarbineGrip.GetLocation()) | Forward) > 5.0);
    TestTrue(TEXT("Only the carbine calls the left hand off the reins"),
        Pistol.At(ERegimentFigureAnchor::LeftForearm).Equals(Idle.At(ERegimentFigureAnchor::LeftForearm), .001) &&
        !Carbine.At(ERegimentFigureAnchor::LeftForearm).Equals(Idle.At(ERegimentFigureAnchor::LeftForearm), .001));
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentKneelingMusketTest, "RegimentBattle.Graphics.KneelingMusket",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentKneelingMusketTest::RunTest(const FString&)
{
    for (const TCHAR* Name : {TEXT("Mercenary_Archer"), TEXT("Mercenary_Swordsman")})
    {
        const FString Path = FString::Printf(TEXT("/Game/Fab/Free_LOWPO__Mercenary_Company___Low_Poly_Characters___Weapons/%s.%s"), Name, Name);
        const auto* Mesh = LoadObject<USkeletalMesh>(nullptr, *Path);
        if (!TestNotNull(Name, Mesh))
            return false;
        const auto& Skeleton = Mesh->GetRefSkeleton();
        const FRegimentFigureRig Rig(Skeleton);
        if (!TestTrue(TEXT("Shooter rig is valid"), Rig.IsValid()))
            return false;

        const auto At = [&](const TArray<FTransform>& Pose, const TCHAR* BoneName)
        {
            int32 Bone = Skeleton.FindBoneIndex(BoneName);
            FTransform Result = Pose[Bone];
            while (Bone != 0)
            {
                Bone = Skeleton.GetParentIndex(Bone);
                Result *= Pose[Bone];
            }
            return Result.GetLocation();
        };
        const FVector Forward = Rig.GetMeshForward();
        TArray<FTransform> Idle;
        TArray<FTransform> Firing;
        FRegimentFigureMotion Motion;
        Motion.bArcher = FStringView(Name) == TEXT("Mercenary_Archer");
        Rig.Evaluate(Motion, Idle);
        Motion.KneelingMusket = 1.f;
        const auto Grip = Rig.Evaluate(Motion, Firing);
        const double FootZ = At(Idle, TEXT("foot_L")).Z;
        const double LegLength = At(Idle, TEXT("thigh_R")).Z - FootZ;
        TestTrue(TEXT("The firing head drops visibly"), At(Idle, TEXT("spine_006")).Z -
            At(Firing, TEXT("spine_006")).Z > LegLength * .32);
        TestTrue(TEXT("The left foot stays planted"), FMath::Abs(At(Firing, TEXT("foot_L")).Z - FootZ) < LegLength * .08);
        TestTrue(TEXT("The right knee drops near ground"), FMath::Abs(At(Firing, TEXT("shin_R")).Z - FootZ) < LegLength * .13);
        TestTrue(TEXT("The supporting left foot is ahead of the down knee"),
            ((At(Firing, TEXT("foot_L")) - At(Firing, TEXT("shin_R"))) | Forward) > LegLength * .23);
        TestTrue(TEXT("The musket grip stays in the shooting hand"), Grip.GetLocation().Equals(At(Firing, TEXT("hand_R")), .01));
        TestTrue(TEXT("The front hand supports the aimed musket"),
            ((At(Firing, TEXT("hand_L")) - Grip.GetLocation()) | Forward) > LegLength * .16);
        TestTrue(TEXT("The musket points forward at release"), (Grip.GetRotation().GetAxisZ() | Forward) > .98);
        Motion.MusketRecoil = 1.f;
        const auto RecoilGrip = Rig.Evaluate(Motion, Firing);
        TestTrue(TEXT("Recoil brings the musket back into the shoulder"),
            ((Grip.GetLocation() - RecoilGrip.GetLocation()) | Forward) > LegLength * .025);
        const auto Release = RegimentKneelingMusketPose(.05, 0.f);
        Motion.KneelingMusket = Release.Kneel;
        Motion.KneelingMusketAim = Release.Aim;
        Motion.MusketRecoil = Release.Recoil;
        const auto ReleaseGrip = Rig.Evaluate(Motion, Firing);
        TestTrue(TEXT("The trigger grip is attached at the first displayed release sample"),
            ReleaseGrip.GetLocation().Equals(At(Firing, TEXT("hand_R")), .01));
        TestTrue(TEXT("The support hand reaches under the barrel during the release blend"),
            ((At(Firing, TEXT("hand_L")) - ReleaseGrip.GetLocation()) | Forward) > LegLength * .16);
    }
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentKneelingFireTimingTest, "RegimentBattle.Graphics.KneelingFireTiming",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentKneelingFireTimingTest::RunTest(const FString&)
{
    const auto Preparing = RegimentKneelingMusketPose(-.30, 0.f);
    TestTrue(TEXT("The shooter lowers a knee and raises the musket before release"),
        FMath::IsNearlyEqual(Preparing.Kneel, .5f) && Preparing.Aim > .4f);
    TestEqual(TEXT("The musket does not recoil before release"), Preparing.Recoil, 0.f);
    const auto Release = RegimentKneelingMusketPose(.05, 0.f);
    TestTrue(TEXT("At release the shooter is kneeling with the gun shouldered"),
        Release.Kneel > .95f && Release.Aim > .95f && Release.Recoil > .9f);
    TestTrue(TEXT("The shooter remains fully kneeling through the recovery pause"),
        RegimentKneelingMusketPose(.65, 0.f).Kneel == 1.f && RegimentKneelingMusketPose(1.75, 0.f).Kneel == 1.f);
    TestTrue(TEXT("Standing back up takes nearly a second"),
        FMath::IsNearlyEqual(RegimentKneelingMusketPose(2.25, 0.f).Kneel, .5f));
    TestEqual(TEXT("The pose returns to the standing carry"), RegimentKneelingMusketPose(2.80, 0.f).Kneel, 0.f);
    TestEqual(TEXT("A jogging skirmisher keeps the feet under the body"), RegimentKneelingMusketPose(.8, .45f).Kneel, 0.f);
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentKneelingFireProfilesTest, "RegimentBattle.Graphics.KneelingFireProfiles",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentKneelingFireProfilesTest::RunTest(const FString&)
{
    const auto* Era = RegimentEraCatalog::Find(TEXT("napoleonic"));
    if (!TestNotNull(TEXT("Napoleonic module"), Era))
        return false;
    for (const TCHAR* Id : {TEXT("france"), TEXT("russia"), TEXT("britain"), TEXT("austria"), TEXT("spain"), TEXT("portugal")})
    {
        const auto* Faction = RegimentEraCatalog::FindFaction(*Era, Id);
        if (!TestNotNull(Id, Faction))
            return false;
        const auto* Line = RegimentEraCatalog::RangedTroop(*Faction, ERegimentRangedClass::FactionDefault);
        const auto* Variant = RegimentEraCatalog::RangedTroop(*Faction, ERegimentRangedClass::Musket);
        if (!TestNotNull(TEXT("Line troop"), Line) || !TestNotNull(TEXT("Musket troop"), Variant))
            return false;
        TestFalse(FString::Printf(TEXT("%s line troops stand to fire"), Id), Line->bKneelingFire);
        TestTrue(FString::Printf(TEXT("%s light musket variant kneels"), Id), Variant->bKneelingFire);
    }
    const auto* French = RegimentEraCatalog::FindFaction(*Era, TEXT("france"));
    for (const TCHAR* Id : {TEXT("chasseurs"), TEXT("young_guard")})
    {
        const auto* Profile = French->InfantryProfiles.Find(Id);
        if (!TestNotNull(Id, Profile))
            return false;
        TestTrue(FString::Printf(TEXT("The named %s profile kneels"), Id), Profile->Troop.bKneelingFire);
    }
    return !HasAnyErrors();
}
#endif
