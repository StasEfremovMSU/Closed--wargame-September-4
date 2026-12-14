#pragma once

#include "RegimentAncientFigures.h"

enum class ERegimentFantasyCreature : uint8 { FireDragon, IceDragon, OrcSiegeLizard };

// Meshes and attack sockets share a local frame in centimetres, +X forward, feet at Z=0.
FRegimentAncientFigure BuildRegimentFantasyCreature(ERegimentFantasyCreature Creature, bool bProxy = false);
FVector RegimentFantasyCreatureMuzzle(ERegimentFantasyCreature Creature);

enum class ERegimentCreaturePart : uint8
{
    Body, Head, Jaw, Tail, LeftWing, RightWing, LeftForeleg, RightForeleg, LeftHindleg, RightHindleg, LoadedStone,
    Neck, TailTip, LeftWingTip, RightWingTip, Count
};

constexpr double RegimentDragonBreathFlowSeconds = .50;
constexpr double RegimentDragonBreathEndSeconds = .74;
constexpr double RegimentDragonBreathPoseSeconds = .98;

struct FRegimentCreatureMotion
{
    double Phase = 0.;
    double Walk = 0.;
    double Flight = 0.;
    double ShotAge = -1.;
    double StrikePhase = 0.;
    double Climb = 0.; // Signed altitude change intent near takeoff and landing.
    double SpellWindup = 0.;
    double HighFlight = 0.; // Altitude blend from low to high cruise.
    FVector HitRecoil = FVector::ZeroVector; // Local direction away from damage, weighted by the reaction envelope.
};

inline constexpr double RegimentLizardTailRecoverySeconds = .45;
inline constexpr bool RegimentLizardShowsStone(double ShotAge)
{
    return ShotAge < 0. || ShotAge >= RegimentLizardTailRecoverySeconds;
}

FRegimentAncientFigure RegimentCreatureSection(ERegimentFantasyCreature Creature, ERegimentCreaturePart Part);
FTransform RegimentCreaturePartPose(ERegimentFantasyCreature Creature, ERegimentCreaturePart Part,
    const FRegimentCreatureMotion& Motion);
FVector RegimentCreatureLaunchAt(ERegimentFantasyCreature Creature, const FRegimentCreatureMotion& Motion);
FRegimentAncientFigure BuildRegimentFallenCreature(ERegimentFantasyCreature Creature);
