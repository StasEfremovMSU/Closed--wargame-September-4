#include "RegimentBookElementEffects.h"

namespace RegimentBookMagic
{
namespace
{
struct FElementCue
{
    const TCHAR* Id;
    FSpellVisual Visual;
};

// Radius and height are in world centimetres. Count drives the shared instance batch.
const FElementCue ElementCues[] =
{
    // Fireball, ring of fire and fire sword have dedicated animations.
    {TEXT("fire_wall"),           {EGesture::Sweep,  EShape::Wall,      270.f, 180.f, 11}},
    {TEXT("fire_armor"),          {EGesture::Gather, EShape::Crest,      66.f, 108.f,  6}},
    {TEXT("fire_pillar"),         {EGesture::Raise,  EShape::Column,     76.f, 220.f, 12}},
    {TEXT("fire_light_immunity"), {EGesture::Ward,   EShape::Halo,       87.f, 165.f,  6}},
    {TEXT("fire_dispel"),         {EGesture::Press,  EShape::Disperse,  133.f,  78.f,  9}},
    {TEXT("fire_serpent"),        {EGesture::Point,  EShape::Thread,    173.f,  62.f, 12}},

    {TEXT("air_haste"),           {EGesture::Hurl,   EShape::Echo,      117.f,  44.f,  5}},
    {TEXT("air_wind_shield"),     {EGesture::Ward,   EShape::Veil,      148.f, 164.f,  7}},
    {TEXT("air_tornado"),         {EGesture::Raise,  EShape::Spiral,    124.f, 215.f, 12}},
    {TEXT("air_teleport"),        {EGesture::Gather, EShape::Echo,       60.f, 198.f,  3}},
    {TEXT("air_strong_wind"),     {EGesture::Sweep,  EShape::Thread,    258.f,  76.f,  8}},
    {TEXT("air_hurricane"),       {EGesture::Hurl,   EShape::Shards,    224.f, 138.f, 11}},
    {TEXT("air_dispel"),          {EGesture::Sweep,  EShape::Disperse,  178.f, 119.f,  7}},
    {TEXT("air_wind_howl"),       {EGesture::Press,  EShape::Shockwave, 208.f,  48.f,  4}},
    {TEXT("air_light_immunity"),  {EGesture::Raise,  EShape::Halo,      107.f, 155.f,  8}},

    {TEXT("water_double_burden"), {EGesture::Lower,  EShape::Crest,      65.f, 147.f,  2}},
    {TEXT("water_mirror_armor"),  {EGesture::Ward,   EShape::Shards,     81.f, 132.f,  8}},
    {TEXT("water_deflect"),       {EGesture::Sweep,  EShape::Arc,       105.f, 136.f,  5}},
    {TEXT("water_stupor"),        {EGesture::Press,  EShape::Ground,     91.f,  27.f,  6}},
    {TEXT("water_redirect"),      {EGesture::Point,  EShape::Arc,       211.f, 194.f,  9}},
    {TEXT("water_dispel"),        {EGesture::Lower,  EShape::Disperse,  110.f, 142.f, 10}},
    {TEXT("water_compulsion"),    {EGesture::Gather, EShape::Thread,     88.f, 167.f,  4}},
    {TEXT("water_light_immunity"),{EGesture::Ward,   EShape::Ring,      103.f, 111.f,  7}},
    {TEXT("water_accuracy"),      {EGesture::Point,  EShape::Glyph,      54.f, 152.f,  4}},
};
}

bool DescribeElementEffect(FStringView SpellId, FSpellVisual& Out)
{
    for (const FElementCue& Cue : ElementCues)
    {
        if (SpellId == FStringView(Cue.Id))
        {
            Out = Cue.Visual;
            return true;
        }
    }
    return false;
}
}
