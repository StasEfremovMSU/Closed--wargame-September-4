# Magical Medieval controls and creatures

**Goal** Make monsters independent, keep game rules consistent with player controls, and make flight and time magic readable in battle.
**Architecture** Preserve save compatibility and separate the simulation, Unreal mission conversion, and presentation. Work on codex/monster-control-20261212. Use native and editor checks and an isolated Windows package.

1. Add explicit creature kinds to BattleCore. Test legacy snapshots, monster-specific targeting and wounds, Pegasus eligibility and accuracy, and dragon manual combat.
2. Convert old troll groups into individual autonomous beasts without command staff. Keep a single owner for each rendered figure, its faction and its model. Space out both orc rider grades.
3. Enable a dragon viewpoint and flight and attack controls. Show the sorceress a compact spell, crystal and skiff panel with current actions. Trace all eight Time effects and skiff trail, replace bead shapes and smooth visual turns and wingbeats. Leave Pegasus leg poses and troll knockback on the backlog.
4. Exercise the saved army gallery, compare runtime counts and positions, verify targeted native and editor suites and launch the staged package. Do not edit saved scenarios.
