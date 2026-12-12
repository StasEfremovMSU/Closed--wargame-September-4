void PrepareSinenaBridge(battle::Scenario& Scenario, const FMissionPreset& Preset, const FRegimentEraFaction& Defenders)
{
    const auto* Crossbows = Defenders.InfantryProfiles.Find(TEXT("human_crossbows"));
    if (!Crossbows)
        return;

    uint64 NextUnit = 1;
    for (const auto& Unit : Scenario.units)
        NextUnit = FMath::Max(NextUnit, Unit.id.value + 1);
    const auto& Troop = Crossbows->Troop;
    const FText Names[] = {
        NSLOCTEXT("RegimentMission", "SinenaSouthWestTower", "Южная западная башня · арбалетчики"),
        NSLOCTEXT("RegimentMission", "SinenaSouthEastTower", "Южная восточная башня · арбалетчики"),
    };
    for (int32 Index = 0; Index < UE_ARRAY_COUNT(Names); ++Index)
    {
        const auto& Tower = battle::SinenaWatchtowers[Index];
        battle::RegimentSpec Post;
        Post.id = {FirstFortressPostRegimentId + uint64(Index)};
        Post.team = 0;
        Post.name = TCHAR_TO_UTF8(*Names[Index].ToString());
        Post.pose = {Tower.center + battle::Vec3{1.6f, 0.f, Tower.deck_m}, 0.f};
        Post.formation = {5, .82f, .29f};
        Post.speed = 0.f;
        Post.wall_detachment = true;
        Scenario.regiments.push_back(Post);
        // Each figure on the deck represents ten of the two hundred in the chronicle.
        for (int32 Figure = 0; Figure < 10; ++Figure)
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
            Unit.d20 = Troop.D20;
            Scenario.units.push_back(std::move(Unit));
        }
    }

    const auto& Tower = battle::SinenaWatchtowers.front();
    if (Preset.Individuals[0][0].Kind == EMissionIndividualKind::Illusion)
        if (const auto Mage = std::ranges::find(Scenario.units, MissionIndividualId(0, 0), &battle::UnitSpec::id);
            Mage != Scenario.units.end())
        {
            Mage->name = TCHAR_TO_UTF8(*NSLOCTEXT("RegimentMission", "SinenaIllusionist", "Молодой иллюзионист").ToString());
            Mage->pose.position = Tower.center + battle::Vec3{-1.6f, 0.f, Tower.deck_m};
        }
    if (Preset.Individuals[0][1].Kind == EMissionIndividualKind::Hero)
        if (const auto Hero = std::ranges::find(Scenario.units, MissionIndividualId(0, 1), &battle::UnitSpec::id);
            Hero != Scenario.units.end())
            Hero->name = TCHAR_TO_UTF8(*NSLOCTEXT("RegimentMission", "SinenaBerserker", "Берсеркер Элагона").ToString());
}
