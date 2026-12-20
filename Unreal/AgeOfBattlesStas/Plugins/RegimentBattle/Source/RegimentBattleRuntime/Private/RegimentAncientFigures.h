#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Math/Box.h"
#include "Math/Transform.h"
#include "Misc/Optional.h"
#include "RegimentFigureRig.h"

THIRD_PARTY_INCLUDES_START
#include "battle/Types.h"
THIRD_PARTY_INCLUDES_END

class UObject;
class UMaterialInterface;
class UStaticMesh;

namespace battle { enum class BattlePlatform : uint8; enum class RangedWeapon : uint8; struct UnitSpec; }
enum class ERegimentEraVisual : uint8;
enum class ERegimentEraShield : uint8;

enum class ERegimentAncientPrimitive : uint8
{
    Block, BeveledBlock, Ellipsoid, Disc, Taper, Frustum, Ring, BatMembrane,
    ElfHair = 9, ElfTunic, ElfSkirt, ElfCuirass, ElfHelm, ElfCrest, ElfPanel, ElfCape, ElfBow, ElfLeafShield,
    ElfBlade, HelmetDome
};
enum class ERegimentAncientMaterial : uint8
{
    Paint, Bronze, Wood, Leather, Ivory, Hide, Dark, Skin, Iron, Linen, Scarlet, Green, Navy, Tartan,
    TartanStripe, Ochre, GreyWool, Wicker, Bay, Chestnut, Dapple, Hemp, OrcSkin, ZombieSkin, RoyalAzure, RoyalViolet, Seafoam, SunYellow,
    ElfGold, ElfMail, ElfCloth, ElfSteel,
    DemonStone, DemonScale, DemonIron, DemonTrim, DemonVelvet, DemonAmber, Count
};
enum class ERegimentAncientFeature : uint8
{
    None, Driver, TowerCrew, EngineCrew, Ear, Tusk, Horse, Scythe, ThrowingArm, BowArm,
    Quiver, Greatcoat, Kilt, SlingPouch, Kabuto, Jingasa, Sode, Lamellar, Sashimono, Matchlock,
    WheelRim, WheelSpoke, MuzzleLip, DispatchSatchel, CrewSpear, Reins, BreastStrap,
    TorsionBundle, Winch, LaunchPoint, HorseNeck, HorseHead, OffhandEquipment, ServiceTool, ElvenFineDetail,
    DemonHead, DemonEye, DemonCrown, DemonCape, DemonChain
};
enum class ERegimentAncientShield : uint8
{
    Aspis, Scutum, Wicker, Oval, Carthaginian, CavalryOval, Macedonian,
    Egyptian, Kite, Pavise, RoundMedieval, AspisLambda, AspisRosette, AspisSun, ElvenLeaf
};

enum class ERegimentHistoricalFigure : uint8
{
    None, Legionary, Auxiliary, RomanCavalry, Numidian, Sarissa, Companion, Hoplite,
    Sparabara, PersianArcher, LooseBow, LooseSling, LooseJavelin,
    Fusilier, Grenadier, Chasseur, OldGuard, YoungGuard, RussianLine, RussianGrenadier, RussianJaeger,
    BritishLine, BritishGrenadier, BritishLight, Highlander,
    SengokuSamurai, SengokuAshigaru, SengokuArcher, SengokuArquebusier, SengokuCavalry,
    Egyptian, Indian, Punic, Gallic, Hellenistic, Steppe, Iranian,
    AncientLightHorse, AncientHeavyHorse, SteppeRider, Cataphract,
    WesternMail, EasternMail, SteppeMedieval, MedievalKnight, MedievalSteppeHorse,
    GothicPlate, MedievalBowman, SwissPike, PaviseInfantry, LateKnight,
    PikeAndShot, PikeAndShotMissile, EasternEarlyModern, WingedHussar, EarlyModernHorse,
    NorthernInfantry, NorthernHorse, NapoleonicCentral, NapoleonicPolish, NapoleonicAustrian,
    NapoleonicIberian, NapoleonicHussar, NapoleonicCuirassier, NapoleonicLancer,
    LivonianKnight, CossackRider, RenaissanceCuirassier, NorthernCuirassier, LivonianRetainer, CamelRider,
    CrownSword, CrownSpear, CrownHalberd, CrownVeteranSword, CrownVeteranHalberd, CrownBow, CrownRider, CrownMage,
    GraveSword, GraveSpear, GraveHalberd, GraveVeteranSword, GraveVeteranHalberd, GraveBow, GraveRider, GraveMage,
    OrcSword, OrcSpear, OrcHalberd, OrcVeteranSword, OrcVeteranHalberd, OrcBow, OrcRider, OrcChief,
    ElfSword, ElfSpear, ElfHalberd, ElfVeteranSword, ElfVeteranHalberd, ElfBow, ElfRider, ElfWarden,
    CrownCrossbow, CrownHeavySwordRider, CrownVeteranSwordRider, CrownVeteranLanceRider,
    CrownLightSwordRider, CrownLightLanceRider, CrownBowRider, CrownCrossbowRider,
    GraveVeteranSpear, GraveZombie, GravePlagueZombie, GraveVeteranRider, GraveBowRider,
    OrcVeteranBow, OrcTroll, OrcVeteranRider, ElfVeteranBow, ElfBowRider,
    OrcWolfShaman, OrcTigerShaman, OrcAurochsShaman,
    GraveMageUncloaked, GraveZombieCrawler, GraveZombieDagger, GraveZombieFlail, GraveZombieBoard,
    GravePlagueZombieCrawler, GravePlagueZombieDagger, GravePlagueZombieFlail, GravePlagueZombieBoard,
    CrownNatureMage, CrownAirMage, CrownWaterMage, CrownIllusionMage, CrownThunderMage, CrownAbsoluteMage,
    ElfSorceress,
    BerserkerDualSwords, BerserkerSwordShield, BerserkerDualAxes, BerserkerAxeShield, BerserkerGreatsword,
    RoyalArtilleryCrew, GraveArtilleryCrew, OrcArtilleryCrew, ElfArtilleryCrew, GraveMountedNecromancer,
    ElfSwordMail,
    BansrotSword, BansrotChain, BansrotFlail, BansrotMarshal
};

inline bool RegimentBansrotFigure(ERegimentHistoricalFigure Style)
{
    using S = ERegimentHistoricalFigure;
    return Style >= S::BansrotSword && Style <= S::BansrotMarshal;
}

FVector RegimentBansrotProxyGrip(ERegimentHistoricalFigure Style);

struct FRegimentAncientPart
{
    ERegimentAncientPrimitive Primitive;
    ERegimentAncientMaterial Material;
    FTransform Transform;
    ERegimentAncientFeature Feature;
    ERegimentFigureAnchor Anchor = ERegimentFigureAnchor::Torso;
    bool bLiving = false;
};

struct FRegimentAncientFigure
{
    TArray<FRegimentAncientPart> Parts;
    FBox Bounds{ForceInit};
    bool bSimplified = false;
    bool bGenerateSimplifiedLod = false;
    bool bFaded = false;

    int32 Count(ERegimentAncientFeature Feature) const;
};

// Geometry is in centimeters with +X forward. Paint is a swap-in faction material.
FRegimentAncientFigure BuildRegimentAncientPlatform(battle::BattlePlatform Platform);
FRegimentAncientFigure RegimentPlatformSection(const FRegimentAncientFigure&, bool bLiving);
FRegimentAncientFigure BuildRegimentSiegeMantlet();
FRegimentAncientFigure BuildRegimentWingedDemonBody();
FRegimentAncientFigure BuildRegimentWingedDemonWing(double Side);
// Deck top is local Z=0, aligned with the caster's soles.
FRegimentAncientFigure BuildRegimentElfTimeSkiff();
FVector RegimentAncientLaunchSocket(battle::BattlePlatform Platform);
inline const FVector RegimentShieldGrip(-11, 0, 0);
FRegimentAncientFigure BuildRegimentAncientShield(ERegimentAncientShield Shield, bool bOfficerGrip = false);
inline constexpr double RegimentEraHeadgearAnchorHeight = 156.0;
inline FTransform RegimentEraHeadgearPose(const FTransform& Dress)
{
    return FTransform(Dress.GetRotation(), Dress.TransformPosition(FVector(0, 0, RegimentEraHeadgearAnchorHeight)),
        Dress.GetScale3D());
}
FRegimentAncientFigure BuildRegimentEraHeadgear(ERegimentEraVisual Style);
double RegimentEraFigureScale(ERegimentEraVisual Style);
double RegimentHistoricalFigureStature(ERegimentHistoricalFigure Style);
ERegimentAncientShield RegimentAncientShieldStyle(FStringView Faction);
double RegimentAncientPikeLength(FStringView Faction);
double RegimentAncientSpearLength(double BaseLength, uint64 Id);
ERegimentAncientShield RegimentPaintedShieldStyle(ERegimentAncientShield Shield, FStringView Faction, uint64 Id);
ERegimentHistoricalFigure RegimentHistoricalProfile(FStringView Profile);
ERegimentHistoricalFigure RegimentHistoricalStyle(ERegimentHistoricalFigure Profile, FStringView Faction,
    const battle::UnitSpec& Unit, FStringView Era);
ERegimentHistoricalFigure RegimentHistoricalOfficerStyle(FStringView Faction, const battle::UnitSpec& Unit,
    FStringView Era, bool bArmoured);
ERegimentHistoricalFigure RegimentSengokuStyle(const battle::UnitSpec& Unit);
TOptional<ERegimentAncientShield> RegimentHistoricalShield(ERegimentHistoricalFigure Style);
TOptional<ERegimentAncientShield> RegimentHistoricalShield(ERegimentHistoricalFigure Style, ERegimentEraShield FactionShield);
double RegimentHistoricalSpearLength(ERegimentHistoricalFigure Style);
inline constexpr double RegimentHistoricalRiderHeight = 54.0;
inline constexpr double RegimentSengokuSaddleHeight = 140.0;
double RegimentHistoricalSeatOffset(ERegimentHistoricalFigure Style);
FRegimentRiderTack RegimentHistoricalRiderTack(ERegimentHistoricalFigure Style);
FRegimentAncientFigure BuildRegimentHistoricalDress(ERegimentHistoricalFigure Style);
FRegimentAncientFigure RegimentHistoricalDressSegment(const FRegimentAncientFigure& Dress, ERegimentFigureAnchor Anchor);
FRegimentAncientFigure BuildRegimentAdjutantKit();
FRegimentAncientFigure BuildRegimentLeaderKit(bool bGeneral);
bool RegimentHeadgearCoversFace(ERegimentHistoricalFigure Dress, ERegimentEraVisual Visual);
bool RegimentHistoricalHasCustomFace(ERegimentHistoricalFigure Dress);
enum class ERegimentCostumeFace : uint8 { Open, Covered, Roman, Count };
ERegimentCostumeFace RegimentCostumeFaceStyle(ERegimentHistoricalFigure Dress, ERegimentEraVisual Visual);
FRegimentAncientFigure BuildRegimentCostumeFace(ERegimentCostumeFace Style);
FRegimentAncientFigure BuildRegimentHistoricalProxy(ERegimentHistoricalFigure Style,
    ERegimentSarissaRank Sarissa = ERegimentSarissaRank::None, bool bFlying = false);
FRegimentAncientFigure BuildRegimentAncientMusicianProxy(ERegimentHistoricalFigure Style,
    const FRegimentInstrumentHold& Hold, const FRegimentAncientFigure& Instrument);
FRegimentAncientFigure BuildRegimentHistoricalTack(ERegimentHistoricalFigure Style);
FRegimentAncientFigure BuildRegimentHistoricalMount(ERegimentHistoricalFigure Style, bool bFlying = false);
bool RegimentOrcSkinFigure(ERegimentHistoricalFigure Style);
FRegimentAncientFigure BuildRegimentLooseWeapon(battle::RangedWeapon Weapon);
FRegimentAncientFigure BuildRegimentSengokuWeapon(ERegimentHistoricalFigure Style);
ERegimentHistoricalFigure RegimentFantasyMageStyle(FStringView Faction,
    battle::MagicSchool School = battle::MagicSchool::None);
bool RegimentFantasyMageFigure(ERegimentHistoricalFigure Style);
bool RegimentRoyalMageFigure(ERegimentHistoricalFigure Style);
bool RegimentFantasyMountedLance(ERegimentHistoricalFigure Style);
FRegimentAncientFigure BuildRegimentFantasyWeapon(ERegimentHistoricalFigure Style);
bool RegimentUsesFantasyBow(ERegimentHistoricalFigure Style);
inline bool RegimentZombieFigure(ERegimentHistoricalFigure Style)
{
    using S = ERegimentHistoricalFigure;
    return Style == S::GraveZombie || Style == S::GravePlagueZombie ||
        (Style >= S::GraveZombieCrawler && Style <= S::GravePlagueZombieBoard);
}
ERegimentHistoricalFigure RegimentZombieStyle(ERegimentHistoricalFigure BaseStyle, uint64 UnitId);
ERegimentHistoricalFigure RegimentGraveMageStyle(uint64 UnitId);
inline bool RegimentCrawlingZombie(ERegimentHistoricalFigure Style)
{
    using S = ERegimentHistoricalFigure;
    return Style == S::GraveZombieCrawler || Style == S::GravePlagueZombieCrawler;
}
inline bool RegimentSkeletonArcher(ERegimentHistoricalFigure Style)
{
    using S = ERegimentHistoricalFigure;
    return Style == S::GraveBow || Style == S::GraveBowRider;
}
inline constexpr double RegimentOrcBowCantDegrees = -53.0;
inline const FVector RegimentOrcProxyBowGrip(19, -29, 93);
inline const FVector RegimentOrcProxyAxeGrip(19, 29, 93);
inline constexpr double RegimentOrcArrowLengthScale = 2.25;
inline constexpr int32 RegimentSengokuBannerVariantCount = 4;
int32 RegimentSengokuBannerVariant(uint64 UnitId);
FRegimentAncientFigure BuildRegimentSengokuBanner(int32 Variant);
UStaticMesh* MakeRegimentAncientMesh(UObject& Owner, const FRegimentAncientFigure& Figure,
    UMaterialInterface* MaterialParent, int32& PaintSlot, int32* TintSlot = nullptr, ERegimentAncientMaterial TintMaterial = ERegimentAncientMaterial::Hide);
