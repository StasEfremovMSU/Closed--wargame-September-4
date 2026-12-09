#include "battle/Magic.h"

namespace battle {
namespace {
constexpr BookSpellSpec Book[] = {
#define BOOK_NEW(Kind, School, Key, Name, Page, Mana, Upkeep, Range, Power, Target, Action, Check, Cycles, Magnitude, Attack, Strength, Defense, Ranged, Resist, Move, Morale, Flags, Circle) \
    {SpellKind::Kind, {MagicSchool::School, SpellTarget::Target, Mana, Upkeep, Range, Power}, Key, Name, Page, \
        BookAction::Action, BookCheck::Check, Cycles, Magnitude, {Attack, Strength, Defense, Ranged, Resist, Move, Morale, Flags}, Circle},
#define BOOK_EXISTING BOOK_NEW
#include "battle/MagicBook.def"
#undef BOOK_EXISTING
#undef BOOK_NEW
};

constexpr auto MakeBookIndex() {
    std::array<const BookSpellSpec *, size_t(SpellKind::Count)> index{};
    for (const auto &spell : Book)
        index[size_t(spell.spell)] = &spell;
    return index;
}
constexpr auto BookIndex = MakeBookIndex();
} // namespace

std::span<const BookSpellSpec> AllBookSpells() { return Book; }

const BookSpellSpec *FindBookSpell(SpellKind spell) {
    return size_t(spell) < BookIndex.size() ? BookIndex[size_t(spell)] : nullptr;
}
} // namespace battle
