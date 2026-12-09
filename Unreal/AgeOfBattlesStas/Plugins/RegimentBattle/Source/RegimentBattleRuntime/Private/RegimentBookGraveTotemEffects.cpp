#include "RegimentBookGraveTotemEffects.h"

namespace RegimentBookMagic
{
namespace
{
struct FGraveTotemCard
{
    const TCHAR* Id;
    FSpellVisual Visual;
};

// Ordered as in the book. Each row describes one cast for the shared mesh batches.
const FGraveTotemCard Cards[] = {
    {TEXT("grave_raise_soldier"),    {EGesture::Raise,  EShape::Column,     52.f, 130.f, 4}},
    {TEXT("grave_raise_commander"),  {EGesture::Raise,  EShape::Crest,      88.f, 215.f, 5}},
    {TEXT("grave_steal_mana"),       {EGesture::Gather, EShape::Thread,     80.f, 125.f, 10}},
    {TEXT("grave_dark_strength"),    {EGesture::Press,  EShape::Crest,      115.f, 165.f, 6}},
    {TEXT("grave_temptation"),       {EGesture::Gather, EShape::Spiral,     68.f, 155.f, 9}},
    {TEXT("grave_sorrow_clouds"),    {EGesture::Lower,  EShape::Veil,       210.f, 115.f, 8}},
    {TEXT("grave_winged_demon"),     {EGesture::Hurl,   EShape::Arc,        220.f, 205.f, 6}},
    {TEXT("grave_death_hand"),       {EGesture::Point,  EShape::Shards,     76.f, 176.f, 5}},
    {TEXT("grave_poison_weapon"),    {EGesture::Sweep,  EShape::Thread,     110.f, 74.f, 7}},
    {TEXT("grave_venom_breath"),     {EGesture::Hurl,   EShape::Veil,       154.f, 84.f, 9}},
    {TEXT("grave_curse"),            {EGesture::Point,  EShape::Glyph,      80.f, 40.f, 6}},
    {TEXT("grave_magic_net"),        {EGesture::Gather, EShape::Glyph,      248.f, 78.f, 12}},
    {TEXT("grave_demon_portal"),     {EGesture::Raise,  EShape::Ring,       128.f, 200.f, 12}},
    {TEXT("grave_substitution"),     {EGesture::Sweep,  EShape::Echo,       165.f, 130.f, 2}},
    {TEXT("grave_weakness"),         {EGesture::Lower,  EShape::Spiral,     100.f, 105.f, 5}},
    {TEXT("grave_ghost_armor"),      {EGesture::Ward,   EShape::Halo,       91.f, 150.f, 8}},

    {TEXT("wolf_werewolf"),          {EGesture::Raise,  EShape::Echo,       120.f, 135.f, 3}},
    {TEXT("wolf_satiety"),           {EGesture::Sweep,  EShape::Veil,       175.f, 45.f, 10}},
    {TEXT("wolf_blizzard"),          {EGesture::Hurl,   EShape::Spiral,     252.f, 185.f, 12}},
    {TEXT("wolf_wild_chase"),        {EGesture::Point,  EShape::Ground,     195.f, 30.f, 8}},
    {TEXT("wolf_dispel"),            {EGesture::Sweep,  EShape::Disperse,   182.f, 96.f, 7}},

    {TEXT("tiger_flaming_arrows"),   {EGesture::Hurl,   EShape::Shards,     210.f, 168.f, 9}},
    {TEXT("tiger_claw"),             {EGesture::Sweep,  EShape::Arc,        96.f, 140.f, 3}},
    {TEXT("tiger_rage"),             {EGesture::Raise,  EShape::Burst,      151.f, 115.f, 8}},
    {TEXT("tiger_cat_eyes"),         {EGesture::Point,  EShape::Halo,       58.f, 152.f, 2}},
    {TEXT("tiger_dispel"),           {EGesture::Hurl,   EShape::Disperse,   123.f, 140.f, 3}},

    {TEXT("aurochs_stone_squall"),   {EGesture::Raise,  EShape::Wall,       250.f, 155.f, 10}},
    {TEXT("aurochs_might"),          {EGesture::Press,  EShape::Shockwave,  175.f, 50.f, 7}},
    {TEXT("aurochs_regeneration"),   {EGesture::Gather, EShape::Column,     75.f, 172.f, 6}},
    {TEXT("aurochs_granite_armor"),  {EGesture::Ward,   EShape::Shards,     96.f, 135.f, 8}},
    {TEXT("aurochs_dispel"),         {EGesture::Press,  EShape::Disperse,   205.f, 60.f, 6}},
};
}

bool DescribeGraveTotemEffect(FStringView SpellId, FSpellVisual& Out)
{
    for (const FGraveTotemCard& Card : Cards)
    {
        if (SpellId.Equals(FStringView(Card.Id), ESearchCase::CaseSensitive))
        {
            Out = Card.Visual;
            return true;
        }
    }
    return false;
}
}
