#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Camera/CameraTypes.h"
#include "Math/RotationMatrix.h"
#include "RegimentBattleGround.h"
#include "RegimentTacticalCamera.h"
#include "RegimentTacticalSpellTarget.h"
#include "SceneView.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentTacticalSpellTargetTest, "RegimentBattle.Presentation.TacticalSpellTarget",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentTacticalSpellTargetTest::RunTest(const FString&)
{
    battle::World World;
    auto& Mage = World.units.emplace_back();
    Mage.id = {1};
    Mage.independent_team = 0;
    World.officers.push_back({{1}, Mage.id});
    World.officers.front().magic_school = battle::MagicSchool::Fire;
    for (const int32 Index : {1, 2, 3})
    {
        auto& Regiment = World.regiments.emplace_back();
        Regiment.id = {uint64(Index)};
        Regiment.team = Index == 1 ? 0 : 1;
        Regiment.pose.position = {float(Index * 20), 0.f, 0.f};
        auto& Unit = World.units.emplace_back();
        Unit.id = {uint64(Index + 1)};
        Unit.regiment = Regiment.id;
        Unit.pose = Regiment.pose;
        Regiment.units.push_back(Unit.id);
    }
    const auto& Caster = World.units.front();
    const auto FireBolt = [&](float X, float Y)
    {
        return RegimentTacticalSpellTarget(World, Caster, battle::SpellKind::FireBolt, {X, Y, 0.f}, 1.f);
    };
    const auto Enemy = FireBolt(40.f, 0.f);
    TestTrue(TEXT("A click names the enemy regiment under the cursor"), Enemy && Enemy->regiment.value == 2);
    TestFalse(TEXT("Clicking a friendly regiment does not redirect the spell to an enemy"),
        FireBolt(20.f, 0.f).has_value());
    const auto FeetAt = [](battle::Vec3 Point) { return FVector(Point.x, Point.y, Point.z) * 100.; };
    const FVector PersonalEye(0, 0, 165);
    const auto PointedFigure = RegimentSpellTargetFigureRay(World, battle::SpellKind::FireBolt,
        PersonalEye, FVector(1., 0., 0.), {}, FeetAt);
    TestTrue(TEXT("A level personal-view ray picks the foreground body without a ground hit"),
        PointedFigure && PointedFigure->id == battle::UnitId{2});
    if (PointedFigure)
        TestFalse(TEXT("A ray into a friendly figure never redirects an offensive spell through it"),
            RegimentTacticalSpellTarget(World, Caster, battle::SpellKind::FireBolt, PointedFigure->pose.position,
                0.f, 0, {}, 0, 0, PointedFigure->id).has_value());
    const auto EnemyBody = RegimentSpellTargetFigureRay(World, battle::SpellKind::FireBolt,
        FVector(2500, 0, 165), FVector(1., 0., 0.), {}, FeetAt);
    if (TestNotNull(TEXT("A body can be picked when the personal view sees no ground behind it"), EnemyBody))
    {
        const auto Cast = RegimentTacticalSpellTarget(World, Caster, battle::SpellKind::FireBolt,
            EnemyBody->pose.position, 0.f, 0, {}, 0, 0, EnemyBody->id);
        TestTrue(TEXT("A ray hit confirms the regiment of that actual figure"), Cast && Cast->regiment.value == 2);
    }
    const float Range = battle::PreviewSpellCast(World, Caster.id, battle::SpellKind::FireBolt).range_m;
    World.regiments[2].pose.position.x = World.units[3].pose.position.x = Range + 20.f;
    TestFalse(TEXT("Clicking an enemy outside spell range leaves the cast unconfirmed"),
        FireBolt(Range + 20.f, 0.f).has_value());
    TestFalse(TEXT("Empty ground does not redirect a regiment spell"),
        FireBolt(39.f, 12.f).has_value());
    constexpr auto Lightning = battle::SpellKind::BookThunderLightning;
    World.officers.front().magic_school = battle::MagicSchool::Thunder;
    TestFalse(TEXT("Lightning rejects a gap inside the enemy formation"),
        RegimentTacticalSpellTarget(World, Caster, Lightning, {40.f, .3f, 0.f}, .1f).has_value());
    World.officers.front().magic_school = battle::MagicSchool::Fire;
    World.scenario.obstacles.push_back({25.f, -3.f, 30.f, 3.f, true});
    TestFalse(TEXT("The tactical view cannot cast through a projectile-blocking obstacle"),
        FireBolt(40.f, 0.f).has_value());

    const auto FireWall = RegimentTacticalSpellTarget(World, Caster, battle::SpellKind::BookFireWall,
        {-12.f, 7.f, 0.f}, 1.f);
    TestTrue(TEXT("A ground spell keeps the exact position under the cursor"),
        FireWall && FireWall->pose.position == battle::Vec3{-12.f, 7.f, 0.f});
    const auto Armor = RegimentTacticalSpellSelfTarget(World, Caster, battle::SpellKind::BookFireArmor);
    TestTrue(TEXT("Explicit self confirmation targets the actual caster without a regiment"),
        Armor && Armor->target == Caster.id && !Armor->regiment);
    TestFalse(TEXT("An offensive spell cannot be cast on self"),
        RegimentTacticalSpellSelfTarget(World, Caster, battle::SpellKind::FireBolt).has_value());
    TestFalse(TEXT("A blank map click does not choose the caster of a beneficial spell"),
        RegimentTacticalSpellTarget(World, Caster, battle::SpellKind::BookFireArmor, {0.f, 12.f, 0.f}, 1.f).has_value());

    World.officers.front().magic_school = battle::MagicSchool::Thunder;
    const auto Strike = RegimentTacticalSpellTarget(World, Caster, Lightning, {40.f, 0.f, 0.f}, .1f);
    TestTrue(TEXT("Lightning preserves the chosen enemy fighter across a projectile-blocking obstacle"),
        Strike && Strike->target == battle::UnitId{3});

    {
        battle::World RiftBattle = World;
        auto& Sorceress = RiftBattle.units[0];
        auto& Ally = RiftBattle.units[1];
        auto& EnemyMage = RiftBattle.units[2];
        RiftBattle.officers.front().magic_school = battle::MagicSchool::Time;
        RiftBattle.officers.front().time_mana_crystals = 30;
        Ally.pose.position = {35.f, 0.f, 0.f};
        EnemyMage.pose.position = {35.5f, 0.f, 0.f};
        Ally.independent_team = 1;
        EnemyMage.independent_team = 0;
        for (const auto* PendingCaster : {&Ally, &EnemyMage})
        {
            auto& Pending = RiftBattle.magic_casts.emplace_back();
            Pending.caster = PendingCaster->id;
            Pending.spell = battle::SpellKind::FireBolt;
            Pending.due_tick = RiftBattle.tick + 1;
        }
        constexpr auto Rift = battle::SpellKind::BookTimeRift;
        const auto Cast = RegimentTacticalSpellTarget(RiftBattle, Sorceress, Rift, Ally.pose.position, 1.f);
        TestTrue(TEXT("Rift ground picking chooses the pending enemy even when a pending ally is closer"),
            Cast && Cast->target == EnemyMage.id && Cast->regiment == EnemyMage.regiment);
        TestFalse(TEXT("Rift rejects an explicitly pointed ally"),
            RegimentTacticalSpellTarget(RiftBattle, Sorceress, Rift, Ally.pose.position, 1.f,
                0, {}, 0, 0, Ally.id).has_value());
    }

    {
        battle::World DemonBattle;
        DemonBattle.units.resize(4);
        auto& Necromancer = DemonBattle.units[0];
        Necromancer.id = {1};
        Necromancer.magic_mana_adjustment = 2;
        DemonBattle.officers.push_back({{1}, Necromancer.id});
        DemonBattle.officers.front().magic_school = battle::MagicSchool::Grave;

        auto& Company = DemonBattle.regiments.emplace_back();
        Company.id = {1};
        Company.team = 1;
        Company.pose.position = {20.f, 0.f, 0.f};
        auto& Front = DemonBattle.units[1];
        Front.id = {2};
        Front.regiment = Company.id;
        Front.pose = Company.pose;
        auto& Rear = DemonBattle.units[2];
        Rear.id = {3};
        Rear.regiment = Company.id;
        Rear.pose.position = {23.f, 0.f, 0.f};
        Rear.archer = true;
        Rear.ranged_weapon = battle::RangedWeapon::Bow;
        Company.units = {Front.id, Rear.id};
        auto& Scout = DemonBattle.units[3];
        Scout.id = {4};
        Scout.independent_team = 1;
        Scout.pose.position = {26.f, 0.f, 0.f};

        const auto Aim = [&](battle::Vec3 Point)
        {
            return RegimentTacticalSpellTarget(DemonBattle, Necromancer,
                battle::SpellKind::BookGraveWingedDemon, Point, .25f);
        };
        const auto RearTarget = Aim(Rear.pose.position);
        TestTrue(TEXT("Winged Demon targets the clicked rear archer"),
            RearTarget && RearTarget->regiment == Company.id && RearTarget->target == Rear.id);
        const auto FrontTarget = Aim(Front.pose.position);
        TestTrue(TEXT("Winged Demon can target the front fighter separately"),
            FrontTarget && FrontTarget->regiment == Company.id && FrontTarget->target == Front.id);
        const auto ScoutTarget = Aim(Scout.pose.position);
        TestTrue(TEXT("Winged Demon can target an independent fighter"),
            ScoutTarget && !ScoutTarget->regiment && ScoutTarget->target == Scout.id);
        TestFalse(TEXT("Winged Demon does not redirect an empty click"),
            Aim({20.f, 8.f, 0.f}).has_value());
        TestFalse(TEXT("Winged Demon does not redirect a friendly click"),
            Aim(Necromancer.pose.position).has_value());
    }

    World.officers.front().magic_school = battle::MagicSchool::Grave;
    const auto Poison = RegimentTacticalSpellSelfTarget(World, Caster, battle::SpellKind::BookGravePoisonWeapon,
        battle::SpellBoost::None, 0, 1);
    TestTrue(TEXT("Explicit targeting forwards the paid range boost to the core command"),
        Poison && Poison->spell_additional_range_mana == 1);
    const auto Portal = RegimentTacticalSpellTarget(World, Caster, battle::SpellKind::BookGraveDemonPortal,
        {20.f, 0.f, 0.f}, 1.f);
    TestTrue(TEXT("Portal first selects the allied regiment to move"), Portal && Portal->regiment.value == 1);
    if (Portal)
    {
        TestFalse(TEXT("Portal rejects a destination that would land in another regiment"),
            RegimentTacticalSpellDestination(World, Caster, *Portal, {50.f, 0.f, 0.f}).has_value());
        const auto Destination = RegimentTacticalSpellDestination(World, Caster, *Portal, {20.f, 10.f, 0.f});
        TestTrue(TEXT("Portal keeps the chosen direction when landing is clear"),
            Destination && Destination->pose.position == battle::Vec3{20.f, 10.f, 0.f});
        TestTrue(TEXT("A Portal click at the map origin points toward zero"),
            RegimentTacticalSpellDestination(World, Caster, *Portal, {}).has_value());
    }

    World.tick = 2;
    auto& Fallen = World.units.emplace_back();
    Fallen.id = {uint64(World.units.size())};
    Fallen.regiment = World.regiments.front().id;
    Fallen.pose.position = {20.f, 4.f, 0.f};
    Fallen.alive = false;
    Fallen.fallen_magic_tick = 1;
    const auto Raise = [&](battle::Vec3 Point)
    {
        return RegimentTacticalSpellTarget(World, World.units.front(), battle::SpellKind::GraveRaise, Point, 1.f);
    };
    const auto PickedFallen = Raise(Fallen.pose.position);
    TestTrue(TEXT("Clicking a fallen soldier puts that exact figure in the cast command"),
        PickedFallen && PickedFallen->target == Fallen.id);
    TestFalse(TEXT("Clicking a living soldier does not redirect to a fallen soldier in the same regiment"),
        Raise(World.units[1].pose.position).has_value());

    using School = battle::MagicSchool;
    constexpr School RingSchools[] = {School::Air, School::Fire, School::Water, School::Nature, School::Illusion};
    World.officers.front().magic_school = School::Air;
    World.officers.front().role = 1;
    World.officers.front().magic_circle = true;
    for (int32 Index = 1; Index < UE_ARRAY_COUNT(RingSchools); ++Index)
    {
        auto& Member = World.units.emplace_back();
        Member.id = {uint64(World.units.size())};
        Member.independent_team = 0;
        auto& MageOfficer = World.officers.emplace_back(battle::OfficerSpec{{Member.id.value}, Member.id, 1});
        MageOfficer.magic_school = RingSchools[Index];
        MageOfficer.magic_circle = true;
    }
    auto& DistantHero = World.units.emplace_back();
    DistantHero.id = {uint64(World.units.size())};
    DistantHero.independent_team = 0;
    DistantHero.pose.position = {250.f, 10.f, 0.f};
    World.officers.push_back({{DistantHero.id.value}, DistantHero.id, 2});
    const auto& AirMage = World.units.front();
    constexpr auto TeleportSpell = battle::SpellKind::BookAirTeleport;
    TestFalse(TEXT("Air Teleport has no immediate self action"),
        RegimentTacticalSpellSelfTarget(World, AirMage, TeleportSpell).has_value());
    TestTrue(TEXT("The Air mage may still be selected on the map before choosing a landing"),
        RegimentTacticalSpellTarget(World, AirMage, TeleportSpell, AirMage.pose.position, 1.f).has_value());
    const auto Base = battle::PreviewSpellCast(World, AirMage.id, TeleportSpell);
    const auto Teleport = RegimentTacticalSpellTarget(World, AirMage, TeleportSpell, DistantHero.pose.position, 1.f);
    TestTrue(TEXT("Air Teleport can select a distant allied hero before the landing click"),
        Teleport && Teleport->target == DistantHero.id && Teleport->pose.position == AirMage.pose.position);
    if (Teleport)
    {
        const battle::Vec3 Landing{Base.range_m + 1.f, 0.f, 0.f};
        TestFalse(TEXT("Air Teleport rejects landings beyond its base limit"),
            RegimentTacticalSpellDestination(World, AirMage, *Teleport, Landing).has_value());
        TestFalse(TEXT("Air Teleport refuses a blocked landing"),
            RegimentTacticalSpellDestination(World, AirMage, *Teleport, {40.f, 0.f, 0.f}).has_value());
        auto Boosted = *Teleport;
        Boosted.spell_additional_range_mana = Base.minimum_range_mana;
        const auto Destination = RegimentTacticalSpellDestination(World, AirMage, Boosted, Landing);
        TestTrue(TEXT("A paid range boost extends the exact Air Teleport landing limit"),
            Base.minimum_range_mana > 0 && Destination && Destination->pose.position == Landing);
        World.units.front().pose.position.x = -10.f;
        const battle::Vec3 AcrossCircle{Base.range_m - 4.f, 0.f, 0.f};
        TestTrue(TEXT("Air Teleport accepts a landing in reach of the Ring center"),
            RegimentTacticalSpellDestination(World, AirMage, *Teleport, AcrossCircle).has_value());
    }
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentTacticalSpellZoomTest, "RegimentBattle.Presentation.TacticalSpellZoom",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentTacticalSpellZoomTest::RunTest(const FString&)
{
    const FVector Origin(350, -630, 200);
    const battle::TerrainFieldBounds Field{82, 45};
    const FIntRect Rect(0, 0, 1920, 1080);
    const auto Overview = RegimentOrderOverviewView(Origin, Field, {}, double(Rect.Width()) / Rect.Height());
    {
        FRegimentSpellTargetCamera Camera;
        const FRegimentView CasterView{Origin + FVector(50., 2800., 400.), FRotator(-20., 45., 0.)};
        Camera.BeginTransition(CasterView);
        const auto Start = Camera.View(Overview);
        TestTrue(TEXT("Targeting starts at the current officer view"),
            Start.Location.Equals(CasterView.Location) && Start.Rotation.Equals(CasterView.Rotation));
        TestTrue(TEXT("The opening starts the automatic pullback"), Camera.IsTransitioning());
        Camera.AdvanceTransition(.3);
        const auto Halfway = Camera.View(Overview);
        TestTrue(TEXT("The pullback blends location and rotation before arriving"),
            Halfway.Location.Equals(FMath::Lerp(CasterView.Location, Overview.Location, .5), .01) &&
            !Halfway.Rotation.Equals(CasterView.Rotation) && !Halfway.Rotation.Equals(Overview.Rotation));
        Camera.AdvanceTransition(.3);
        TestTrue(TEXT("The pullback reaches the tactical projection in .6 seconds"),
            !Camera.IsTransitioning() && Camera.View(Overview).Location.Equals(Overview.Location) &&
            Camera.View(Overview).Rotation.Equals(Overview.Rotation));
        Camera.Pan(Overview, Origin, Field, FVector2D(1., 1.), .1);
        const auto Panned = Camera.View(Overview).Location;
        TestTrue(TEXT("Right and up pan along the projection axes at the same altitude"),
            Panned.X > Overview.Location.X && Panned.Y < Overview.Location.Y && Panned.Z == Overview.Location.Z);
        for (int32 Frame = 0; Frame < 180; ++Frame)
            Camera.Pan(Overview, Origin, Field, FVector2D(1., 1.), .1);
        TestTrue(TEXT("Panning remains within field limits"), Camera.View(Overview).Location.Equals(
            FVector(Origin.X + Field.half_width_m * 100., Origin.Y - Field.half_height_m * 100., Overview.Location.Z)));
    }
    const auto ProjectionAt = [&](const FRegimentView& View)
    {
        FMinimalViewInfo Info;
        Info.Location = View.Location;
        Info.Rotation = View.Rotation;
        Info.FOV = View.FieldOfView;
        FSceneViewProjectionData Projection;
        Projection.ViewOrigin = Info.Location;
        Projection.ViewRotationMatrix = FInverseRotationMatrix(Info.Rotation) * FMatrix(
            FPlane(0, 0, 1, 0), FPlane(1, 0, 0, 0), FPlane(0, 1, 0, 0), FPlane(0, 0, 0, 1));
        Projection.SetViewRectangle(Rect);
        FMinimalViewInfo::CalculateProjectionMatrixGivenViewRectangle(Info, AspectRatio_MaintainXFOV, Rect, Projection);
        return Projection.ComputeViewProjectionMatrix();
    };

    for (const int32 Soldiers : {1, 36})
    {
        battle::World World;
        World.units.emplace_back().id = {1};
        World.units.front().independent_team = 0;
        World.officers.push_back({{1}, {1}, 1});
        World.officers.front().magic_school = battle::MagicSchool::Fire;
        auto& Regiment = World.regiments.emplace_back();
        Regiment.id = {1};
        Regiment.team = 1;
        Regiment.pose.position = {24.f, 8.f, 0.f};
        for (int32 Index = 0; Index < Soldiers; ++Index)
        {
            auto& Unit = World.units.emplace_back();
            Unit.id = {uint64(Index + 2)};
            Unit.regiment = Regiment.id;
            Unit.pose.position = Regiment.pose.position;
            Unit.pose.position.x += 1.2f * (Index % 6);
            Unit.pose.position.y += 1.2f * (Index / 6);
            Regiment.units.push_back(Unit.id);
        }
        const FVector Target = Origin + FVector(2400, 800, 0);
        const auto Pick = [&](const FRegimentView& View, const FVector2D& Screen)
        {
            FVector RayOrigin, Direction;
            FSceneView::DeprojectScreenToWorld(Screen, Rect, ProjectionAt(View).Inverse(), RayOrigin, Direction);
            const auto Ground = RegimentGroundPoint(RayOrigin, Direction, Origin, {});
            return Ground ? RegimentSpellTargetCursor(*Ground, Origin, Field, View, Rect.Width())
                : TOptional<FVector>();
        };
        const auto& Caster = World.units.front();
        const FRegimentView PersonalView{Origin + FVector(-200, 400, 290), FRotator(-6, 8, 0), 72.f};
        FRegimentSpellTargetCamera Camera;
        Camera.BeginTransition(PersonalView);
        const auto Initial = Camera.View(Overview);
        TestTrue(TEXT("Preparing a spell retains the exact position, orientation and FOV of the personal view"),
            Initial.Location.Equals(PersonalView.Location) && Initial.Rotation.Equals(PersonalView.Rotation) &&
            Initial.FieldOfView == PersonalView.FieldOfView);

        Camera.AdvanceTransition(.24);
        const auto Partial = Camera.View(Overview);
        TestTrue(TEXT("Pullback interpolates altitude and field of view"),
            Partial.Location.Z > PersonalView.Location.Z && Partial.Location.Z < Overview.Location.Z &&
            Partial.FieldOfView > PersonalView.FieldOfView && Partial.FieldOfView < Overview.FieldOfView);
        Camera.AdvanceTransition(.4);
        const auto Far = Camera.View(Overview);

        for (const auto& View : {Initial, Partial, Far})
        {
            FVector2D Pixel;
            if (!TestTrue(TEXT("The real regiment projects in each targeting view"),
                FSceneView::ProjectWorldToScreen(Target, Rect, ProjectionAt(View), Pixel)))
                return false;
            const auto Point = Pick(View, Pixel);
            FVector2D PickedPixel;
            // Unreal deprojects whole pixels. A low grazing ray can move farther along the ground per pixel.
            if (!TestTrue(TEXT("Each view round-trips the clicked pixel and keeps the selected ground near the figure"),
                Point && Point->Equals(FVector(24., 8., 0.), .25) &&
                FSceneView::ProjectWorldToScreen(Origin + *Point * 100., Rect, ProjectionAt(View), PickedPixel) &&
                PickedPixel.Equals(Pixel, 1.01)))
                return false;
            const auto Hit = RegimentTacticalSpellTarget(World, Caster, battle::SpellKind::FireBolt,
                {float(Point->X), float(Point->Y), 0.f}, .7f);
            TestTrue(TEXT("Clicking in each view selects the actual small or large regiment"),
                Hit && Hit->regiment == Regiment.id);
        }

        Camera.Pan(Overview, Origin, Field, {1., 1.}, .12);
        const auto Panned = Camera.View(Overview);
        TestTrue(TEXT("Movement pans the overview along its screen axes without changing height"),
            Panned.Location.X > Far.Location.X + 1. && Panned.Location.Y < Far.Location.Y - 1. &&
            FMath::IsNearlyEqual(Panned.Location.Z, Far.Location.Z, 1.));
        FVector2D BeforeZoom, AfterZoom;
        TestTrue(TEXT("The wheel anchor projects in the panned view"),
            FSceneView::ProjectWorldToScreen(Target, Rect, ProjectionAt(Panned), BeforeZoom));
        Camera.Zoom(Overview, Target, Origin.Z, 3.);
        const auto Near = Camera.View(Overview);
        TestTrue(TEXT("The wheel zoom holds the battlefield point under the cursor"),
            Near.Location.Z < Panned.Location.Z &&
            FSceneView::ProjectWorldToScreen(Target, Rect, ProjectionAt(Near), AfterZoom) &&
            BeforeZoom.Equals(AfterZoom, .01));
        const FVector LandingPoint = Origin + FVector(1800, -550, 0);
        FVector2D LandingPixel;
        TestTrue(TEXT("The destination projects in the same zoomed view"),
            FSceneView::ProjectWorldToScreen(LandingPoint, Rect, ProjectionAt(Near), LandingPixel));
        const auto Landing = Pick(Near, LandingPixel);
        if (!TestTrue(TEXT("The next click still picks accurate ground at the zoomed scale"),
            Landing && Landing->Equals(FVector(18., -5.5, 0.), .12)))
            return false;
        const auto Ground = RegimentTacticalSpellTarget(World, Caster, battle::SpellKind::BookFireWall,
            {float(Landing->X), float(Landing->Y), 0.f}, .7f);
        TestTrue(TEXT("A ground spell uses the exact point picked from the zoomed view"),
            Ground && FMath::IsNearlyEqual(Ground->pose.position.x, float(Landing->X)) &&
            FMath::IsNearlyEqual(Ground->pose.position.y, float(Landing->Y)));

        Camera.Zoom(Overview, Target, Origin.Z, -3.);
        TestTrue(TEXT("Wheel out returns to the complete overview"), Camera.View(Overview).Location.Equals(Overview.Location));
        Camera.Zoom(Overview, Target, Origin.Z, 40.);
        TestTrue(TEXT("Extreme zoom preserves terrain clearance"), Camera.View(Overview).Location.Z >= Origin.Z + 400.);
        Camera.BeginTransition(PersonalView);
        TestTrue(TEXT("Leaving targeting clears pan and zoom for the next spell"),
            Camera.View(Overview).Location.Equals(PersonalView.Location));
    }
    return !HasAnyErrors();
}
#endif
