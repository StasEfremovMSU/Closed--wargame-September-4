#pragma once

namespace battle {
class LocalMelee;
struct World;
struct PersonalContribution;
void UpdateRegimentDiscipline(World &, const LocalMelee *contact = nullptr);
void UpdateRegimentDiscipline(World &, const LocalMelee *, PersonalContribution *);
} // namespace battle
