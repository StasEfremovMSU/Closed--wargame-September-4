#pragma once

#include "battle/PersonalCombat.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <utility>
#include <vector>

namespace RegimentPersonalCombat
{
enum EKey { Primary, Guard, Shove, Cry, Forward, Backward, Left, Right, Count };

struct FKeyEdges
{
    bool bDown = false;
    bool bPressed = false;
    bool bReleased = false;
};

struct FFrame
{
    battle::UnitId Officer;
    std::array<FKeyEdges, Count> Keys{};
    double Now = 0.;
    float AimYaw = 0.f;
    float HorizontalMouse = 0.f;
    bool bGun = false;
};

struct FIntent
{
    battle::Command Command;
    bool bGun = false;
};

// Sample each rendered frame, then hand the ordered edges to the next authoritative step.
class FInput
{
public:
    void Sample(const FFrame& Frame)
    {
        if (Officer != Frame.Officer)
        {
            Suspend();
            Officer = Frame.Officer;
            for (size_t Index = 0; Index < Count; ++Index)
                Blocked[Index] = Frame.Keys[Index].bDown || Frame.Keys[Index].bPressed;
        }
        if (!Officer)
            return;

        const auto& PrimaryKey = Frame.Keys[Primary];
        const bool bRepress = Held[Primary] && PrimaryKey.bReleased && PrimaryKey.bPressed && PrimaryKey.bDown;
        if (bRepress && bStrikeHeld)
        {
            Horizontal += Frame.HorizontalMouse;
            Release(Frame);
        }

        std::array<bool, Count> Pressed{};
        for (size_t Index = 0; Index < Count; ++Index)
        {
            const auto& Key = Frame.Keys[Index];
            Pressed[Index] = !Blocked[Index] && Key.bPressed &&
                (!Held[Index] || (Key.bReleased && (Key.bDown || Index == Guard)));
            Held[Index] = Key.bDown;
            if (!Key.bDown)
                Blocked[Index] = false;
        }

        using Action = battle::PersonalCombatAction;
        if (!Held[Guard] || Pressed[Guard])
        {
            GuardPress.reset();
            bMaintainingGuard = bGuardRepress = false;
        }
        GuardAim = Frame.AimYaw;
        if (Pressed[Guard])
        {
            if (bStrikeHeld)
                Add(Action::CancelStrike, Frame);
            bStrikeHeld = false;
            // Multiple edges can reach the same tick. Only the latest press owns its result.
            std::erase_if(Pending, [](const FIntent& Intent)
            {
                return !Intent.bGun && Intent.Command.personal_action == Action::Parry;
            });
            Add(Action::Parry, Frame);
        }
        else if (Pressed[Primary])
        {
            if (Frame.bGun)
                Pending.push_back({{}, true});
            else
            {
                bStrikeHeld = true;
                Horizontal = 0.f;
                Add(Action::BeginStrike, Frame);
            }
        }
        if (bStrikeHeld && !bRepress)
        {
            Horizontal += Frame.HorizontalMouse;
            if (PrimaryKey.bReleased)
                Release(Frame);
            else if (!PrimaryKey.bDown)
            {
                Add(Action::CancelStrike, Frame);
                bStrikeHeld = false;
            }
        }

        for (const EKey Direction : {Forward, Backward, Left, Right})
        {
            if (!Pressed[Direction])
                continue;
            if (Tap && Tap->Direction == Direction && Frame.Now - Tap->Seconds <= .26)
            {
                const auto Facing = battle::Forward(Frame.AimYaw);
                const auto Strafe = battle::Right(Frame.AimYaw);
                Add(Action::Dodge, Frame).velocity = Direction == Forward ? Facing : Direction == Backward
                    ? Facing * -1.f : Direction == Left ? Strafe * -1.f : Strafe;
                Tap.reset();
            }
            else
                Tap = FTap{Direction, Frame.Now};
        }
        if (Pressed[Shove])
            Add(Action::Shove, Frame);
        if (Pressed[Cry])
            Add(Action::BattleCry, Frame);
    }

    void Suspend()
    {
        if (SubmittedCharge)
            CancelOfficer = std::exchange(SubmittedCharge, {});
        Officer = {};
        Pending.clear();
        Tap.reset();
        GuardPress.reset();
        Held = {};
        Blocked = {};
        bStrikeHeld = bMaintainingGuard = bGuardRepress = false;
    }

    bool NeedsGunAim() const
    {
        return bStrikeHeld || SubmittedCharge ||
            std::ranges::any_of(Pending, [](const FIntent& Intent) { return Intent.bGun || IsStrike(Intent); });
    }

    bool HasGuardInput() const { return Held[Guard] && !Blocked[Guard]; }

    bool NeedsGuardRepress(battle::Tick Tick, const battle::PersonalCombatStatus& Status) const
    {
        return HasGuardInput() && Status.eligible && (bGuardRepress ||
            (GuardPress && Tick > GuardPress->Tick && !CanMaintainGuard(Tick, Status)));
    }

    std::vector<FIntent> TakeStep(battle::UnitId Controlled, bool bGun, battle::Tick Tick = 0,
        const battle::PersonalCombatStatus& Status = {}, std::optional<float> AimYaw = std::nullopt)
    {
        std::vector<FIntent> Step;
        using Action = battle::PersonalCombatAction;
        if (CancelOfficer && CancelOfficer == Controlled)
            Step.push_back({{.kind = battle::CommandKind::PersonalCombat, .unit = Controlled,
                .personal_action = Action::CancelStrike}});
        CancelOfficer = {};
        if (Officer != Controlled || !Controlled)
        {
            Suspend();
            return Step;
        }
        if (bGun)
        {
            bStrikeHeld = false;
            if (SubmittedCharge)
            {
                Step.push_back({{.kind = battle::CommandKind::PersonalCombat, .unit = Controlled,
                    .personal_action = Action::CancelStrike}});
                SubmittedCharge = {};
            }
        }
        const bool bGuardQueued = bGun && std::ranges::any_of(Pending, [](const FIntent& Intent)
        {
            return !Intent.bGun && Intent.Command.personal_action == Action::Parry;
        });
        if (GuardPress && Tick > GuardPress->Tick)
        {
            bMaintainingGuard = CanMaintainGuard(Tick, Status);
            if (bMaintainingGuard)
            {
                battle::Command Continue;
                Continue.kind = battle::CommandKind::PersonalCombat;
                Continue.unit = Controlled;
                Continue.personal_action = Action::MaintainGuard;
                Continue.pose.yaw = AimYaw.value_or(GuardAim);
                Step.push_back({Continue});
                bStrikeHeld = false;
            }
            else
            {
                GuardPress.reset();
                bGuardRepress = true;
            }
        }
        for (const auto& Intent : Pending)
        {
            if (Intent.bGun ? !bGun || bGuardQueued : (bGun || bMaintainingGuard) && IsStrike(Intent))
                continue;
            if (!Intent.bGun)
            {
                if (Intent.Command.personal_action == Action::BeginStrike)
                    SubmittedCharge = Controlled;
                else if (Intent.Command.personal_action == Action::ReleaseStrike ||
                    Intent.Command.personal_action == Action::CancelStrike)
                    SubmittedCharge = {};
                else if (Intent.Command.personal_action == Action::Parry && HasGuardInput())
                    GuardPress = FGuardPress{Tick, Status.parry_ready_tick};
            }
            Step.push_back(Intent);
        }
        Pending.clear();
        return Step;
    }

private:
    struct FTap { EKey Direction; double Seconds; };
    struct FGuardPress { battle::Tick Tick; battle::Tick PreviousReadyTick; };

    bool CanMaintainGuard(battle::Tick Tick, const battle::PersonalCombatStatus& Status) const
    {
        return Status.eligible && Status.parry_until > Tick && Status.stagger_until <= Tick &&
            Status.perfect_parry_until != 0 &&
            (bMaintainingGuard || (Status.parry_ready_tick > GuardPress->PreviousReadyTick &&
                Status.perfect_parry_until > Tick));
    }

    static bool IsStrike(const FIntent& Intent)
    {
        return Intent.Command.personal_action == battle::PersonalCombatAction::BeginStrike ||
            Intent.Command.personal_action == battle::PersonalCombatAction::ReleaseStrike;
    }

    void Release(const FFrame& Frame)
    {
        using Side = battle::PersonalCombatSide;
        Add(battle::PersonalCombatAction::ReleaseStrike, Frame).personal_side =
            Horizontal < -5.f ? Side::Left : Horizontal > 5.f ? Side::Right : Side::Center;
        bStrikeHeld = false;
    }

    battle::Command& Add(battle::PersonalCombatAction Action, const FFrame& Frame)
    {
        battle::Command Command;
        Command.kind = battle::CommandKind::PersonalCombat;
        Command.unit = Officer;
        Command.personal_action = Action;
        Command.pose.yaw = Frame.AimYaw;
        return Pending.emplace_back(FIntent{Command}).Command;
    }

    battle::UnitId Officer{}, SubmittedCharge{}, CancelOfficer{};
    std::vector<FIntent> Pending;
    std::optional<FTap> Tap;
    std::optional<FGuardPress> GuardPress;
    std::array<bool, Count> Held{}, Blocked{};
    float Horizontal = 0.f;
    float GuardAim = 0.f;
    bool bStrikeHeld = false;
    bool bMaintainingGuard = false;
    bool bGuardRepress = false;
};

class FFocus
{
public:
    bool Observe(const battle::BattleEvent& Event, battle::UnitId Officer, bool bLocalStandalone, double Now)
    {
        if (!bLocalStandalone || !Officer || Event.source != Officer ||
            Event.kind != battle::EventKind::Parried || Event.personal_result != battle::PersonalCombatResult::PerfectParry ||
            Event.id.value <= LastEvent)
            return false;
        LastEvent = Event.id.value;
        Started = Now;
        return true;
    }

    double Weight(double Now) const
    {
        if (!Started)
            return 0.;
        return std::clamp(1. - (Now - *Started) / Duration, 0., 1.);
    }

    double ScaleDelta(double Now, double Delta) const
    {
        if (!Started)
            return Delta;
        const double Slowed = std::max(0., std::min(Now, *Started + Duration) - std::max(Now - Delta, *Started));
        return Delta - (1. - Rate) * Slowed;
    }

    void Clear() { Started.reset(); }

private:
    static constexpr double Duration = .24;
    static constexpr double Rate = .38;
    std::optional<double> Started;
    uint64_t LastEvent = 0;
};
}
