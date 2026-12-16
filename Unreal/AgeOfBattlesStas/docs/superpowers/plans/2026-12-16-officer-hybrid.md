# Officer and staff HUD implementation plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal** — Implement approved hybrid 2 + 3 for Age of Battles, then package a playable local Windows game.
**Architecture** — One officer-only presentation with two modes sharing real visible state, existing Slate overlays and input. Preserve the existing command sheets and map gameplay semantics.
**Tech Stack** — UE 5.8 Slate, C++20, Win64.
**Spec** — Approved 16 Dec 2026 in chat. See E:/Ковчег/Tabletop/OfficerHUD-2026-12-16/03-Regiments.png for possessed view and 02-Headquarters.png for Tab. General's health, changing position effects, legible morale/cohesion/fatigue, headcounts, world regiment banners with crisis priority, voice order shortcuts and open center during play. A dark ink officer's staff strip with ivory type, fine muted brass, red health, live map and status on Tab, existing orders actionable. Compact or omit nonessential labels in crowds. Mock values, counts, flags and names are examples only.

## Global Constraints
Use real game data and only information known to the player. Keep existing controls, battle rules, authentication and non-officer cameras intact. No publication. No editing or staging unrelated files including RegimentMergonScenariosTest.cpp. C: is low on space. All builds and temporary binaries go to D:/CodexBuild/aob-hybrid-20261216. Only controller runs Unreal builds. Coordinate fixes with controller.

## Review Focus
- No overlapping officer HUD and team scores, crisis card, help, mission UI or input capture at 1280x720 and 1920x1080.
- No disclosure of unseen enemies. Labels stay readable when regiments overlap, move off screen or disband.
- Health and strength distinct. Absent commander, no stats and dead units produce no fabricated readings.
- Camera and Tab transitions preserve controls, crisis priority and existing orders.
- Frame-time overhead bounded with many regiments and UI scale respected.

---

### Task 1: Integrated field and staff views
**Files** — Unreal/AgeOfBattlesStas/Plugins/RegimentBattle/Source/RegimentBattleRuntime/Private/SRegimentBattleHud.cpp, SRegimentFieldOverlay.cpp, new private SRegimentOfficer* or RegimentOfficer* files, Public/RegimentBattleField.h and Private/RegimentBattleField.cpp only as needed. Add focused behavioral tests in the module or Unreal/AgeOfBattlesStas/Tests/OfficerHybrid following conventions.

**Interfaces** — Consume existing ARegimentBattleField officer state, view projection and player-known regiment locations. Expose one presentation path guarded by existing officer participation and command sheet visibility. No new gameplay commands.
- [ ] Red. Add and run failing focused tests for label selection and layout under crowded or invalid inputs, crisis priority or responsive placement. Prefer pure C++ logic callable using cl from VS if Unreal unavailable during implementation.
- [ ] Implement a polished hybrid close to the provided comps. Replace old conflicting widgets when appropriate. Officer lower left with thick red health and readable percent, name, live presence effects. Regiment readouts and bound hotkeys, live projected allied markers with standard, status, counts, clear crisis emphasis. On Tab use an integrated full-width headquarters strip with true map, officer, unit, other formations and compatible command panels. Keep officer input reachable, suppress duplicate clutter, support small and large screens. Test personal and command transitions. Do not copy a mockup into game.
- [ ] Green. Run tests, git diff --check and inspect diff. Give controller an early heads-up when ready to compile. Commit only task implementation and tests with git commit --only, self-review and record results.
- [ ] Controller will compile and run separate Windows package smoke, review actual screen captures, review fixes and verify the build points at final source.
