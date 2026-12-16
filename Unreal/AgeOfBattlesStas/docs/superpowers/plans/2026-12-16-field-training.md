# Age of Battles field training implementation plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Let a player learn the new officer actions through successful play and reach a debrief at will.

**Architecture:** BattleCore owns deterministic simulation. Unreal RegimentBattleRuntime owns presentation, control context, mission setup, exercise stages and debrief. Reuse existing inputs, events and HUD. Keep changes within native sources where possible.

**Tech Stack:** UE 5.8 Slate, C++20, MSVC 14.44, doctest, Unreal Automation.

**Spec:** User instructions of December 16, 2026 in this chat. Extend F and Shift+F, implement directly. The feature requirements are embedded in their respective tasks below. The base is dfcf53df9ce7cc15106fb2c4cc17da11159058de on codex/officer-presence-20261215.

## Global Constraints
- Local feature branch only. No account, release, installer or asset pipeline changes. Keep unrelated RegimentMergonScenariosTest.cpp untouched. Stage and commit only owned paths.
- Use actual game state and existing Russian control names. No fake awards, no global invulnerability. Preserve existing player bindings, commands and non-tutorial rules outside requested changes. No hidden adversary disclosure.
- Runtime paths below refer to Unreal/AgeOfBattlesStas/Plugins/RegimentBattle/Source/RegimentBattleRuntime/Private and matching Public headers. Tests first. Use D:/CodexBuild/aob-hybrid-20261216 (B) for disposable builds, never compile on C. Tests in UE may use the controller's B/Training-Test.ps1 -Tag NAME -Tests 'RegimentBattle.Exact.Name' -Files @('relative/path.cpp') from repo, after controller confirms harness. The controller performs complete integrated verification and packaging. Paths in commits use forward slashes.

## Review Focus
- Leadership unlink, reformation, retreat and ordinary distant follow keep ranks valid.
- No silent loss of the trainee in a waiting exercise or invisible gaps in a crossing.
- Independence of camera, input, and overlay state after exiting, dying, restarting or changing possession.
- A missed attack, wrong spell or unrelated heroic event never grants exercise credit.
- Props track animated hands. Double-clicking defeat or a late outcome never awards progress twice.

---

### Task 1: Officers occupying front and rear ranks

**Files** BattleCore/src/Formation.cpp, Control.cpp, corresponding headers and BattleCore/tests/*Follow* or existing officer tests, RegimentOfficerOrders.cpp, SRegimentBattleHud.cpp and relevant officer display/input as needed.
**Interfaces** Use existing following_officer, RegimentFollowPosition::BehindOfficer and RearRank, ERegimentPlayerOrder::Follow (F), FollowRearRank (Shift+F). Keep order identifiers stable. Teach the exact behavior in task 2.

- [ ] Add failing doctests using a controlled officer and formation. Check an actual gap for officer and staff in both ranks while turning and walking, regular file spacing, release restoring slots, small ranks, and distant follow. Run the existing MSVC test driver against base, show failure for old behavior.
- [ ] Make room on approach by displacing real formation slots for officer and command group. Keep them within front or rear rank, avoid overlap. F at front and Shift+F at rear allow marching with the player in that line. Same command releases. Honor existing distant follow, halt, navigation, deployment and guard states. Expose concise context hints, do not hardcode a new movement key.
- [ ] Run new tests and officer/follow regressions, inspect diff, commit only these changes.

### Task 2: Safe infantry crossing and interactive battery

**Files** RegimentMissionTutorial.cpp/.h, RegimentMissionTutorialTest.cpp, RegimentBattleField.cpp/.h, officer input and HUD, RegimentFieldScenery.cpp and BattleCore/src/MarchMission.cpp, Combat.cpp, navigation or terrain source as required.
**Interfaces** FRegimentTutorialProgress::UpdateInfantry and UpdateArtillery, manual game interaction context in ARegimentBattleField. Preserve existing eligibility and action pipeline, expose explicit current station to the exercise. Existing F and Shift+F behaviors from task 1.

- [ ] Add regressions and establish causes for idle tutorial losses, allied officer exposure, target geometry, partial redoubt, walking through the bridge structure and the old automatic station takeover. Run UE tutorial tests and relevant native tests against previous version.
- [ ] Protect practice phases from unintended casualties, arrange practice targets in one stable line, remove stray redoubt from exercise only, align crossing travel and figures with bridge deck/bounds including shared crossing rendering where affected. Teach new rank controls and visible order feedback through actionable steps.
- [ ] Require contextual E near an eligible friendly station to enter and leave. Anchor view to the selected game unit, consume primary input there only, preserve ordinary E turn elsewhere and avoid stuck input. Restore original view on invalidation. In battery tutorial require interaction and observed successful outcome, provide recovery. No real-world instruction.
- [ ] Test waiting, completion, wrong state, release, no stale camera, bridge alignment and target line. Run focused suites, self-review and commit.

### Task 3: Magic and heroism instruction

**Files** RegimentMissionTutorial.cpp/.h, RegimentMissionTutorialTest.cpp, RegimentHeroism.cpp/.h, RegimentBattleField.cpp/.h, officer, magic or monster HUD and associated tests.
**Interfaces** Reuse FRegimentTutorialProgress::UpdateMage, UpdateDragon, live magic state, heroic deed events and RegimentHeroism::Tip. Build on task 2 stages without clobbering them.
- [ ] Add failure cases for launch without effect, missed or wrong attack, held input, unrelated deed and actual successful action. Run focused Unreal tests before and after.
- [ ] Show readable fire mage spell information and actual activation, target/effect, availability, progress, cooldown or interruption and outcome in play and in lessons. Explain dragon flight and breath versus close attack and when it ends. Require a real breath effect, show completion and a separate player-controlled next step before results. Ensure retries work.
- [ ] Teach recent abilities in practical steps including a real heroic deed with observed effect, command presence, voice orders and status reading. Give actionable help for era-specific heroism via existing rules. Avoid automatic success or unwinnable gates. Check input, Russian copy, repeatability and successful finish. Self-review, commit.

### Task 4: Ancient officer and musician hand contact

**Files** RegimentAncientFigures.cpp, RegimentMusicians.cpp, RegimentFigureRig.cpp, corresponding tests and render assembly in RegimentBattleField.cpp if needed.
**Interfaces** Existing hand transforms and figure part hierarchy.
- [ ] Reproduce gap in the rendered transform chain with tests for shield grip and instrument hands on relevant ancient models. Measure world-space contact in rest, motion and playing poses. Run red tests.
- [ ] Align the shield and musical instrument to the hands through shared pose transforms, protecting unrelated figures. Verify handedness, no visible gap and motion via assertions and captures where feasible. Run green tests, self-review and commit.

### Task 5: Voluntary defeat to statistics

**Files** SRegimentBattleHud.cpp, RegimentMissionRuntime.cpp/.h, RegimentBattleField.cpp/.h, battle report and associated tests as needed.
**Interfaces** Reuse BattleReport observation, winner_team, terminal outcome and existing debrief. 
- [ ] Test cancel, correct losing side, double submit, no overwrite of a finished battle, pause and statistics once. Verify red.
- [ ] Show accessible «Завершить бой» in battle controls including officer Tab. Require explicit «Признать поражение» with cancel. End immediately even if paused, cease action, show ordinary report, no false campaign victory, no tutorial record. Retain normal win and replay behavior.
- [ ] Run affected tests, review state and UI, commit. Controller verifies native and UE regressions, captures and Windows staging from clean committed snapshot.

