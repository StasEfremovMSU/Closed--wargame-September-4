# Battlefield feedback implementation plan

**Goal** Improve the battle soundscape, visibility of enchanted arrows, formation weather and troop movement on the current Windows branch.

**Architecture** Preserve deterministic BattleCore and existing Unreal presentation. Use the existing event bus, positions and cue mixer. New open recordings or original sounds can ship as compact PCM data when asset cooking is unavailable.

## Global Constraints
Work only on codex/monster-control-20261212 based on da43c5b. Use D:/CodexBuild/aob-monsters-20261212 for temp and builds. No master, pushes, unrelated edits, saves or sign-in changes. No nested agents. Commit by path. Retain special mounts, personal effects, enemy and solid terrain collisions, existing damage, sound controls and pause. Test before and after each behavior fix.

### Task 1: BattleCore friendly passage and formation changes
- [ ] Inspect BattleCore/src/Navigation.cpp, Formation.cpp and actual slot motion. Capture regression in BattleCore/tests for a column passing a friendly regiment in a narrow gap (Waterloo Guard) and a mixed infantry formation swapping ranks/files (Agincourt). Verify movement after a bounded time. Use existing native build in native/msvc and local vcenv.
- [ ] Fix discovered shared or separate blockers. Same-regiment swaps should complete. Route acceptance through allies must match execution and prevent deadlocks, retaining enemy, obstacle and final occupancy protections. Do not paper over by disabling all collisions, teleporting or scripting maps.
- [ ] Run focused tests plus build and ctest on D. Keep changes confined to BattleCore. Communicate failures and completion.

### Task 2: Unreal battle presentation and cavalry
- [ ] Audit intermittent Blizzard duplication including ownership, playback and area rendering. Add tests for a real case and fix residual per-model status if found. Preserve independent heroes and monsters.
- [ ] Render visible fire on actual bow arrows under BookTigerFlamingArrows, using status at launch. Test enchanted, plain and non-arrow cases, expiration and cleanup. Leave damage unchanged.
- [ ] Loosen ordinary horse spacing at the common mission formation source, including Napoleonic mounts, retaining special mounts. Test footprint and ordinary horse spacing. Keep changes in RegimentBattleRuntime. Coordinate compilation with editor QA.

### Task 3: Audio
- [ ] Bring the open sound bank into the game including provenance, augment the existing cue system and add targeted tests. Handle orc deaths, growls, horns, shouts, musket variation, marching instrument cadence, intermittent magic wind and close river ambience from actual events or camera position. Respect pause, mixer limits, attenuation and avoid repeating or stacking.
- [ ] Verify playback selection, variance and attenuation in Unreal. Keep the package self-contained and include a reproducible bank builder if embedding data.

### Task 4: Delivery
- [ ] Verify native and UE tests, clean status, archived baseline, updated local Shipping package and isolated startup.
