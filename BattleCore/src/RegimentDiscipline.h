#pragma once

namespace battle {
class LocalMelee;
struct World;
void UpdateRegimentDiscipline(World &, const LocalMelee *contact = nullptr);
} // namespace battle
