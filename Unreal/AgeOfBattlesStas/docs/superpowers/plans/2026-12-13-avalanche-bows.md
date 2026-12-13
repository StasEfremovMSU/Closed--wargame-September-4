# Avalanche archers implementation plan

**Goal** Let orc bowmen shoot from any position in their own Avalanche. The shape identifies this special orc formation in battle data.

**Architecture** Use the shared BattleCore tactical shot-lane check for designations and automatic fire. Allow an eligible foot archer to loft over same-regiment ranks at any depth, without the usual minimum loft distance. Keep all normal trajectory and accuracy rules for arcing. Do not ignore contested allies or other troops.

## Global Constraints
Use existing codex/monster-control-20261212 based on 0830426. No master, remote, user data or unrelated edits. Build/temp D:/CodexBuild/aob-monsters-20261212 only. No nested agents. Commit by path. Retain all other constraints including friendly lines, terrain, range, ammunition, melee and wind, no ABI or snapshot changes.

## Review Focus
All files and ranks, obstructed close shots vs distance, real projectiles and manual designation consistency, allied interference and non-Avalanche controls.

### Task 1: Own-rank shooting
- [ ] In BattleCore/tests/FormationShapeTests.cpp or RegimentFireOrderTests.cpp build a reproducible fail under ordinary combat with a deep checkerboard of bowmen and a clear in-range opponent. Exercise front, inside, rear beyond third rank, an own non-archer blocker, hostile target, selected and automatic fire. Verify other regiments and real obstructions remain solid, another shape or non-bow control cannot use the exception.
- [ ] Modify BattleCore/src/Combat.cpp narrowly. Use active Avalanche shape and regular foot archers, follow existing Bow/legacy semantics. No matching unit names. Preserve penalties already paid for loft and do not give extra range or shooting through own melee. Audit actual events and preview.
- [ ] Run focused tests red then green. Commit isolated changes when focused green, then full pwsh native/Build-MonsterNative.ps1 -Jobs 2 against clean new HEAD. Report evidence to controller.

### Task 2: Package
- [ ] Verify and archive existing local Windows build, then incrementally package new BattleCore with official scripts. Check stamps, 112 files, and isolated startup.
