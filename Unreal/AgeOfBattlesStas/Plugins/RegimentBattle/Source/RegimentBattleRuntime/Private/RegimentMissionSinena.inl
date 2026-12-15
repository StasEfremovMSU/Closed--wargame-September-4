void PrepareSinenaBridge(battle::Scenario& Scenario, const FMissionPreset& Preset, const FRegimentEraFaction& Defenders)
{
    const auto* Crossbows = Defenders.InfantryProfiles.Find(TEXT("human_crossbows"));
    if (!Crossbows)
        return;

    uint64 NextUnit = 1;
    for (const auto& Unit : Scenario.units)
        NextUnit = FMath::Max(NextUnit, Unit.id.value + 1);
    const auto& Troop = Crossbows->Troop;
    const bool bPairedGate = Preset.Id == MissionSinenaBridgeId;
    const FText Names[] = {
        bPairedGate ? NSLOCTEXT("RegimentMission", "SinenaFirstGateWestTower", "Западная башня южных ворот · арбалетчики")
            : NSLOCTEXT("RegimentMission", "SinenaSouthWestTower", "Южная западная башня · арбалетчики"),
        bPairedGate ? NSLOCTEXT("RegimentMission", "SinenaFirstGateEastTower", "Восточная башня южных ворот · арбалетчики")
            : NSLOCTEXT("RegimentMission", "SinenaSouthEastTower", "Южная восточная башня · арбалетчики"),
    };
    const auto DeckCenter = [bPairedGate](int32 Index)
    {
        const auto& Original = battle::SinenaWatchtowers[Index];
        return bPairedGate ? battle::Vec3{RegimentSinena::GateAxesM[0], RegimentSinena::TowerOffsetsM[Index],
            RegimentSinena::FightingDeckM} : Original.center + battle::Vec3{0.f, 0.f, Original.deck_m};
    };
    for (int32 Index = 0; Index < UE_ARRAY_COUNT(Names); ++Index)
    {
        battle::RegimentSpec Post;
        Post.id = {FirstFortressPostRegimentId + uint64(Index)};
        Post.team = 0;
        Post.name = TCHAR_TO_UTF8(*Names[Index].ToString());
        Post.pose = {DeckCenter(Index) + battle::Vec3{1.6f, 0.f, 0.f}, 0.f};
        Post.formation = {5, .82f, .29f};
        Post.speed = 0.f;
        Post.wall_detachment = true;
        Scenario.regiments.push_back(Post);
        // Twenty figures in four ranks fit on each deck without extending past the parapet.
        for (int32 Figure = 0; Figure < 20; ++Figure)
        {
            battle::UnitSpec Unit;
            Unit.id = {NextUnit++};
            Unit.regiment = Post.id;
            Unit.name = TCHAR_TO_UTF8(*Troop.Name);
            Unit.pose = Post.pose;
            Unit.pose.position.x -= (Figure / 5) * Post.formation.spacing_m;
            Unit.pose.position.y += (Figure % 5 - 2) * Post.formation.spacing_m;
            Unit.archer = true;
            Unit.ranged_weapon = Troop.RangedWeapon;
            Unit.ammunition = Troop.Ammunition;
            Unit.health = Troop.Health;
            Unit.speed = 0.f;
            Unit.armour = Troop.Armour;
            Unit.weapon = Troop.Weapon;
            // The forward towers cover the roadway from both sides.
            Unit.weapon.range = 34.f;
            Unit.d20 = Troop.D20;
            Scenario.units.push_back(std::move(Unit));
        }
    }

    if (Preset.Individuals[0][0].Kind == EMissionIndividualKind::Illusion)
        if (const auto Mage = std::ranges::find(Scenario.units, MissionIndividualId(0, 0), &battle::UnitSpec::id);
            Mage != Scenario.units.end())
        {
            Mage->name = TCHAR_TO_UTF8(*NSLOCTEXT("RegimentMission", "SinenaIllusionist", "Молодой иллюзионист").ToString());
            Mage->pose.position = DeckCenter(0) + battle::Vec3{bPairedGate ? -2.15f : -1.6f, 0.f, 0.f};
        }
}
