#include "RegimentBookRoyalEffects.h"

namespace RegimentBookMagic
{
namespace
{
struct FRoyalCard
{
    const TCHAR* Id;
    FSpellVisual Visual;
};

// Ordered as printed in the Masters of Illusions and Lords of Nature chapters.
// Radius and height are board-space centimetres used by the shared instance renderer.
const FRoyalCard RoyalCards[] = {
    {TEXT("illusion_blindness"),       {EGesture::Hurl,   EShape::Burst,     175.f, 145.f,  9}},
    {TEXT("illusion_phantom"),         {EGesture::Sweep,  EShape::Echo,      100.f, 180.f,  2}},
    {TEXT("illusion_heroism"),         {EGesture::Raise,  EShape::Crest,     145.f, 215.f,  5}},
    {TEXT("illusion_homesickness"),    {EGesture::Lower,  EShape::Thread,    225.f,  55.f,  3}},
    {TEXT("illusion_dread_vision"),    {EGesture::Raise,  EShape::Veil,      205.f, 220.f,  7}},
    {TEXT("illusion_hypnosis"),        {EGesture::Gather, EShape::Spiral,     85.f, 145.f, 12}},
    {TEXT("illusion_dispel"),          {EGesture::Sweep,  EShape::Disperse,  150.f, 125.f,  8}},
    {TEXT("illusion_light_immunity"),  {EGesture::Ward,   EShape::Halo,      110.f, 155.f,  6}},
    {TEXT("illusion_hatred"),          {EGesture::Press,  EShape::Shards,     90.f, 170.f,  5}},

    {TEXT("nature_living_grass"),      {EGesture::Gather, EShape::Thread,    160.f,  48.f, 12}},
    {TEXT("nature_wooden_skin"),       {EGesture::Ward,   EShape::Shards,     65.f, 120.f,  8}},
    {TEXT("nature_gain_mana"),         {EGesture::Gather, EShape::Column,     80.f, 210.f,  7}},
    {TEXT("nature_bear_strength"),     {EGesture::Press,  EShape::Crest,     165.f, 195.f,  4}},
    {TEXT("nature_termites"),          {EGesture::Point,  EShape::Ground,    170.f,  20.f, 12}},
    {TEXT("nature_absolute_protection"),{EGesture::Ward,  EShape::Wall,      390.f, 220.f, 12}},
    {TEXT("nature_dispel"),            {EGesture::Lower,  EShape::Disperse,  105.f,  80.f,  7}},
    {TEXT("nature_light_immunity"),    {EGesture::Raise,  EShape::Halo,      135.f, 120.f,  8}},
    {TEXT("nature_forest"),            {EGesture::Raise,  EShape::Column,    270.f, 220.f, 10}},
};
}

bool DescribeRoyalEffect(FStringView SpellId, FSpellVisual& Out)
{
    for (const FRoyalCard& Card : RoyalCards)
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
