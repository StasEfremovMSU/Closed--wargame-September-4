#include "RegimentHeroism.h"
#include "RegimentFigureRig.h"
#include "RegimentMusicians.h"

#define LOCTEXT_NAMESPACE "RegimentHeroism"

namespace RegimentHeroism
{
battle::HeroEra Profile(FStringView Id)
{
    using E = battle::HeroEra;
    if (Id == TEXT("ancient")) return E::Ancient;
    if (Id == TEXT("high_medieval")) return E::HighMedieval;
    if (Id == TEXT("late_medieval")) return E::LateMedieval;
    if (Id == TEXT("renaissance")) return E::Renaissance;
    if (Id == TEXT("sengoku")) return E::Sengoku;
    if (Id == TEXT("great_northern_war")) return E::NorthernWar;
    if (Id == TEXT("napoleonic")) return E::Napoleonic;
    if (Id == TEXT("magical_medieval") || Id == TEXT("fantasy")) return E::Magic;
    return E::None;
}

bool IsPike(FName Archetype)
{
    static const FName Pikes[] = {TEXT("commonwealth_pikes"), TEXT("austrian_pikes"), TEXT("swedish_pikes"),
        TEXT("spanish_pikes"), TEXT("french_pikes"), TEXT("german_landsknecht_pikes"), TEXT("english_pikes")};
    return std::ranges::find(Pikes, Archetype) != std::end(Pikes);
}

FText Tip(battle::HeroEra Era)
{
    using E = battle::HeroEra;
    switch (Era)
    {
    case E::Ancient: return LOCTEXT("Ancient", "«Стена щитов» · Два сомкнутых полка с промежутком до 12 м. У своего строя нажмите левый Alt+2 и удерживайте линию 1 с. Оба полка усилят натиск.");
    case E::HighMedieval: return LOCTEXT("High", "Одолейте в ближнем бою офицера, который замахнулся на вас. Верхом разгонитесь до 4 м/с и попадите по врагу, чтобы усилить натиск полка.");
    case E::LateMedieval: return LOCTEXT("Late", "Одолейте атаковавшего вас офицера в ближнем бою. При штурме первым взойдите на свободный участок стены. Следующие за вами усилят натиск на 7 с.");
    case E::Renaissance: return LOCTEXT("Pikes", "Пики и мушкеты · Поставьте пикинёров и стрелков с пороховым оружием в одном строю или рядом (до 12 м). Левый Alt+2 — держать 1 с, Alt+6 — дать залп.");
    case E::Sengoku: return LOCTEXT("Japan", "Встретьте удар спереди точным парированием. Попадите ответным ударом в течение 0,5 с, чтобы восстановить дисциплину полка.");
    case E::NorthernWar: return LOCTEXT("North", "Левый Alt+6 — залп. После выстрелов за 3 с начните движение тем же полком (левый Alt+3). Останьтесь у строя. Полк ускорится на 20%.");
    case E::Napoleonic: return LOCTEXT("Reserve", "Лично ведите свежий резерв к союзному батальону в бою. Сблизьтесь до 12 м. Нужны целый строй, от 90% состава и усталость до 25%. Соседи ускорятся.");
    case E::Magic: return LOCTEXT("Magic", "Дракон · сядьте на землю в 4 м от пехоты, чтобы сбить врагов с ног. Тролль · попадите в ближнем бою рядом с пехотой. Вождь · ведите орков вперёд. Некромант · собирайте души павших для пополнения маны.");
    default: return {};
    }
}

FText Message(const battle::BattleEvent& Event)
{
    using D = battle::HeroicDeed;
    switch (Event.deed)
    {
    case D::OfficerDefeated: return LOCTEXT("Officer", "Вражеский офицер повержен · Воодушевление в радиусе 12 м");
    case D::DuelWon: return LOCTEXT("Duel", "Поединок выигран · Усиленное воодушевление в радиусе 12 м");
    case D::FirstOnWall: return Event.regiment && Event.amount > 0.f
        ? LOCTEXT("WallPush", "Первым на стене · Союзный полк усиливает натиск")
        : LOCTEXT("Wall", "Первым на стене · Рядом нет последователей");
    case D::StandardHeld: return LOCTEXT("Hold", "Строй у знамени удержан · Полк восстанавливает дисциплину");
    case D::CommanderSaved: return LOCTEXT("Save", "Командир спасён · Его полк усиливает натиск");
    case D::Rallied: return LOCTEXT("Rally", "Бегущие собраны · Полк снова в строю");
    case D::StandardCaptured: return LOCTEXT("Capture", "Знамя захвачено · Трофей у ваших бойцов");
    case D::ShieldLine: return LOCTEXT("Shields", "Стена щитов · Оба полка укрепляют строй и натиск");
    case D::MountedCharge: return LOCTEXT("Charge", "Конный удар · Полк усиливает натиск");
    case D::PikeAndShot: return LOCTEXT("Pike", "Пики и мушкеты · Крепче строй и сильнее натиск");
    case D::CounterStrike: return LOCTEXT("Counter", "Точный ответ · Полк восстанавливает дисциплину");
    case D::VolleyAdvance: return LOCTEXT("Volley", "Вперёд после залпа · Полк движется на 20% быстрее");
    case D::ReserveCommitted: return LOCTEXT("Help", "Резерв вступил в бой · У соседей крепче строй и быстрее шаг");
    case D::TrollBlow: return FText::Format(LOCTEXT("Troll", "Удар тролля · Потеряли равновесие — {0}"), FText::AsNumber(Event.amount));
    case D::DragonLanding: return FText::Format(LOCTEXT("Dragon", "Посадка дракона · Сбито с ног — {0}"), FText::AsNumber(Event.amount));
    case D::OrcCharge: return LOCTEXT("Orcs", "За вождём! · Орки ускоряют шаг и усиливают натиск");
    case D::SoulHarvest: return FText::Format(LOCTEXT("Souls", "Душа собрана · Мана +{0}"), FText::AsNumber(Event.amount));
    default: return {};
    }
}

void Salute(FRegimentFigureMotion& Motion, float Weight)
{
    if (Weight <= 0.f || Motion.bParrying || Motion.CastWeight > 0. || Motion.Windup > 0.f ||
        Motion.AttackPhase > 0.f || Motion.bAirborne || Motion.KneelingMusketAim > 0.f ||
        Motion.MountedFirearmAim > 0.f || Motion.bLooseRelease || Motion.RisingKneel > 0. ||
        !Motion.StaggerRecoil.IsNearlyZero() || !Motion.GuardRecoil.IsNearlyZero())
        return;
    // Use the two-bone reach solver. Bows stay in the left hand, other props in the right.
    Motion.CastingHand = FVector(17., -32., 179.);
    Motion.CastWeight = Weight;
    Motion.bCastingWithStaff = !Motion.bArcher;
}

bool FResponse::IsLocal(const battle::UnitState& Unit) const
{
    return Unit.alive && Witnesses.Contains(Unit.id.value) && battle::Distance(Unit.pose.position, Center) <= 12.f;
}

void FResponse::Observe(const battle::World& World, const battle::BattleEvent& Event)
{
    using D = battle::HeroicDeed;
    if (Event.kind == battle::EventKind::PersonalCombat && !Event.id &&
        Event.personal_result == battle::PersonalCombatResult::Stagger)
    {
        if (StaggerTick != Event.tick || StaggerSource != Event.source)
            Staggered.Reset();
        StaggerTick = Event.tick;
        StaggerSource = Event.source;
        if (Staggered.Num() < 6)
            Staggered.AddUnique(Event.target);
        return;
    }
    if (Event.kind != battle::EventKind::HeroicDeed || Event.deed == D::None || !Event.aim_point)
        return;

    // Core posts zero-ID per-victim staggers immediately before the landing.
    if (Event.deed == D::DragonLanding && Event.source == StaggerSource && Event.tick == StaggerTick &&
        Event.due_tick > Event.tick)
    {
        Falls.RemoveAll([&](const FFall& Fall) { return Fall.End <= Event.tick; });
        for (auto Target : Staggered)
            if (Falls.Num() < 24)
                Falls.Add({Target, Event.tick, Event.due_tick});
        Staggered.Reset();
    }

    const auto* Actor = battle::FindUnit(World, Event.source);
    if (!Actor)
        return;
    if (NoticeTick != Event.tick || LastNotice.IsEmpty())
        LastNotice = Message(Event);
    else if (!LastNotice.ToString().Contains(TEXT("\n")))
        LastNotice = FText::Format(LOCTEXT("Pair", "{0}\n{1}"), LastNotice, Message(Event));
    NoticeTick = Event.tick;

    // A volley or a stream of souls may publish several deeds together. At most one local response per second.
    if (Start && Event.tick < Start + 20)
        return;
    Start = Event.tick;
    Center = *Event.aim_point;
    Speaker = Musician = {};
    Witnesses.Reset();
    const auto Team = battle::UnitTeam(World, *Actor);
    const auto* Beneficiary = battle::FindRegiment(World, Event.regiment);
    const bool bRegimental = Beneficiary && Beneficiary->team == Team &&
        Event.deed != D::OfficerDefeated && Event.deed != D::DuelWon &&
        Event.deed != D::TrollBlow && Event.deed != D::DragonLanding && Event.deed != D::SoulHarvest;
    float Nearest = 13.f;
    // One pass at the deed, never a search per rendered soldier. Staff get first choice of the limited slots.
    const auto Enlist = [&](const battle::UnitState& Unit, bool bMusician)
    {
        if (Witnesses.Num() >= 32 || !Unit.alive || Unit.id == Event.source || Unit.platform != battle::BattlePlatform::None ||
            Unit.time_skiff || Unit.jump_started_tick || battle::EffectiveMonsterKind(Unit) != battle::MonsterKind::None ||
            (bRegimental && Unit.regiment != Event.regiment && Unit.regiment != Actor->regiment))
            return;
        const float Gap = battle::Distance(Unit.pose.position, Center);
        if (Gap > 12.f || battle::UnitTeam(World, Unit) != Team)
            return;
        if (const auto* Regiment = battle::FindRegiment(World, Unit.regiment); Regiment && Regiment->panic)
            return;
        Witnesses.Add(Unit.id.value);
        if (bMusician && !Musician)
            Musician = Unit.id;
        if (!bMusician && Gap < Nearest)
        {
            Speaker = Unit.id;
            Nearest = Gap;
        }
    };
    for (const auto& Officer : World.officers)
        if (Officer.role == 3 || Officer.role == 4)
            if (const auto* Staff = battle::FindUnit(World, Officer.unit))
                Enlist(*Staff, Officer.role == 4);
    for (const auto& Unit : World.units)
    {
        if (Witnesses.Num() >= 32)
            break;
        if (!Witnesses.Contains(Unit.id.value))
            Enlist(Unit, false);
    }
}

float FResponse::Cheer(const battle::UnitState& Unit, battle::Tick Tick) const
{
    if (!Start || Tick < Start || Tick >= Start + 20 || !IsLocal(Unit))
        return 0.f;
    const float Age = float(Tick - Start);
    return FMath::SmoothStep(0.f, 5.f, Age) * (1.f - FMath::SmoothStep(11.f, 20.f, Age));
}

float FResponse::Knockdown(battle::UnitId Target, battle::Tick Tick) const
{
    // Published in chronological order with one fixed landing duration.
    if (Falls.IsEmpty() || Tick >= Falls.Last().End)
        return 0.f;
    for (const auto& Fall : Falls)
        if (Fall.Target == Target && Tick >= Fall.Start && Tick < Fall.End)
        {
            const float Phase = float(Tick - Fall.Start) / float(Fall.End - Fall.Start);
            return FMath::SmoothStep(0.f, .28f, Phase) * (1.f - FMath::SmoothStep(.56f, 1.f, Phase));
        }
    return 0.f;
}

static constexpr battle::Tick MusicianSignalDelays[] = {3, 13};

bool FResponse::MusicianSignalAt(battle::Tick Tick) const
{
    return Musician && Start && Tick >= Start && MakeArrayView(MusicianSignalDelays).Contains(Tick - Start);
}

double FResponse::MusicianPlayingWeight(battle::Tick Tick) const
{
    if (!Musician || !Start || Tick < Start)
        return 0.;
    const double Age = double(Tick - Start);
    double Weight = 0.;
    for (const auto Delay : MusicianSignalDelays)
        Weight = FMath::Max(Weight, RegimentMusicians::SignalPoseWeight(Age - double(Delay)));
    return Weight;
}

bool FResponse::HasPoseAt(battle::Tick Tick, bool bAnimateMusician) const
{
    return (Start && Tick >= Start && Tick < Start + 20) || (!Falls.IsEmpty() && Tick < Falls.Last().End) ||
        (bAnimateMusician && MusicianPlayingWeight(Tick) > 0.);
}

bool FResponse::NeedsTimeAt(battle::Tick Tick, bool bAnimateMusician) const
{
    return HasPoseAt(Tick, bAnimateMusician) || !Notice(Tick).IsEmpty();
}

FText FResponse::Notice(battle::Tick Tick) const
{
    return Tick >= NoticeTick && Tick < NoticeTick + 60 ? LastNotice : FText::GetEmpty();
}
}
#undef LOCTEXT_NAMESPACE
