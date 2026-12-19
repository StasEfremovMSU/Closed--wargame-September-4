# Waterloo combat and command interface implementation plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Keep an attack on its existing bearing where that reaches the target, explain cavalry momentum through play, let the officer move through friendly ranks and issue clear orders, and unify the command interface.

**Architecture:** BattleCore owns geometry, navigation, contact, command legality and simulation. The Unreal RegimentBattleRuntime module projects the same rules to the player, teaches with real events and presents controls using Slate.

**Tech Stack:** C++20, doctest, UE 5.8, MSVC 14.44.

**Spec:** Current Russian user request and six game screenshots, reproduced in these tasks. Continue the field-training work from commit 0d5436f0be21b343452bc60da37a251452253345 on codex/officer-presence-20261215. User delegated remaining decisions and requested immediate implementation.

## Global Constraints
- Local feature branch only. No account, release, installer or asset pipeline changes. Keep unrelated RegimentMergonScenariosTest.cpp untouched. Stage and commit only owned paths.
- Tests first. Deterministic simulation. Preserve saves, replay inputs, player bindings, authorization, campaign outcomes, real terrain and combat restrictions. No enemy disclosure. All changes concern virtual game units only.
- Unreal paths refer to Unreal/AgeOfBattlesStas/Plugins/RegimentBattle/Source/RegimentBattleRuntime/Private and matching Public headers. Use D:/CodexBuild/aob-hybrid-20261216 (B) for disposable builds, never compile on C. Only one UBT job at a time. Controller verifies integration and package.
- Keep F and Shift+F, E and Tab, numeric 3 Hold, numeric 4 MeleeAssault and voice Alt+3 Advance and Alt+4 CloseRanks distinct. User confirmed short Advance works. Do not silently repurpose actions.

## Review Focus
- Broad offset, narrow and oblique one-rank defenders, terrain and unrelated active formations.
- Real contact momentum and stable rider positions without repeated impact, collision tunneling or freezing.
- Preview and execution agree for M. Broken fleeing formations yield, formed opponents still block. Friendly foot officer transit does not grant hostile passage.
- The cavalry lesson must require achieved momentum and contact, remain recoverable after a failed attempt and preserve existing lessons.
- Critical actions, commander selection, operational orders, key labels and mission details legible at 1280×720 and larger.

### Task 1: Physical approach, mounted contact and movement

**Files** BattleCore/src/Navigation.cpp, Formation.cpp, LocalMelee.cpp, OfficerOrders.cpp and related core files as needed, BattleCore/tests/*.
**Interfaces** FindAttackRoute, FormationBlocks, FindGroundMarchRoute, CanContinueFormationMarch, CanYieldForOfficer, AdvanceMounted, existing charge and voice orders.
- [ ] Reproduce offset cavalry against a single thin rank from B/training/waterloo-probe/Probe.cpp and add failing native regressions for frontal infantry and cavalry including oblique bearings, offset targets, thin rank, active obstructions, contact motion. Cover M vs retreaters and friendly foot officer threading another allied regiment, enemy and terrain negatives. Verify failures.
- [ ] Prefer a direct reachable approach along the regiment's current travel/facing when its frontage intersects a target in front. Stop at proper contact distance. No detour to center or cardinal snap. When facing away or outside the frontage, retain a legal route. Respect observed geometry, terrain, other units, exceptional platforms and existing special maneuvers. Verify route is followed in real simulation.
- [ ] Stabilize mounted melee movement and turning after impact. Preserve momentum, legal shove on a legitimate charge against an unbraced line, circulation and recovery. No push without speed or guaranteed breakthrough. Check actual run-up, selected attack and impact against one-rank opponents. Keep voice Advance a distinct rush, inspect why short and make the mounted rush useful while avoiding unearned charge damage. Report exact rules and user-visible thresholds to controller.
- [ ] Make broken/panicking fleeing units cease blocking the whole rectangle in planning, arrival and movement including later ticks. Keep live enemies, controlled withdrawals while actively holding contact and obstacles meaningful. Let friendly foot officers move through a different friendly regiment with temporary yielding and restoration. Cover both directions of movement and preserve enemy collisions.
- [ ] Run affected tests, temporary real probe and full native regression or provide controller a native checkpoint to run the full suite. Self-review and commit.

### Task 2: Maneuver feedback and a dedicated cavalry lesson

**Files** RegimentOfficerOrders.cpp, RegimentBattleField.cpp, SRegimentBattleHud.cpp, RegimentMissionTutorial.cpp/.h, RegimentMissionPreset.h, mission menu/selection, helpers and related tests as needed.
**Interfaces** PreviewManeuver, real charge state and results, tutorial stage progress and report. Use task 1 rules.
- [ ] Reproduce width overdrag and preview discrepancies with regression tests. Cover new lesson access, actual run-up/impact vs failed attempts, recovery and finish.
- [ ] Show the actual M footprint, file count, width, distance and constraint or failure reason while aiming. Keep intended anchor stable beyond legal width, preserve facing, short click and valid formation restrictions. Match execution, allow true retreaters, avoid artificial range limits. Verify feedback in play.
- [ ] Add a separately selectable Russian cavalry practice session against thin single-rank infantry. Keep existing flank and reserve lesson. Teach gaining space and pace, heading, 4 and targeting, actual charge/impact, withdrawal and regrouping for a retry. Explain advance, hold, and how to read insufficient speed or distance. Base progression and feedback on real simulation, not elapsed time alone. Keep missed or slow attempts replayable and end in the normal report.
- [ ] Display charge readiness, measured run-up, contact/recovery or actionable reason for failure during normal cavalry play. Distinguish voice rush and attack. Verify accessible controls and existing lessons. Run UE tests, self-review and commit.

### Task 3: Historical command HUD and discoverable commander

**Files** SRegimentBattleHud.cpp, SRegimentOfficerPicker.cpp, SRegimentCommandPanel.cpp, SRegimentFieldOverlay.cpp, relevant Slate widgets, style helpers, tests and input wiring if needed.
**Interfaces** Existing hybrid officer strip, commander hierarchy, roster, command scopes, order validation, playback, crisis and objective states. Preserve task 2 displays.
- [ ] Test commander discovery, accessible commander actions, correct active scope, no authority escalation and compact bounds. Get baseline evidence. Protect all established controls, surrender and tooltips.
- [ ] Apply a coherent serious historical style matching the hybrid officer strip. Use existing serif heads, legible sans text, charcoal and muted brass, warm paper tones, fine rules, clear alignment and sparse symbols. Refresh tactical score/time, objective, urgent flank/decision and camera/possession controls, selected regiment, list and lower time/playback/settings strip. Avoid mission or country truncation, clutter, excessive scroll and collisions.
- [ ] Redesign G picker with unmistakable named commander action above scrolling groups when eligible, preserving normal selection, portraits, leadership and restrictions. Give the army commander a larger useful Tab workspace with immediate army/group/regiment access, real operational options including line advance, main effort, defense, reserves, withdrawal, delivery and selected orders when available. Put contextual voice commands and traits in secondary sections so they do not crowd out primary tasks. Show selection, readiness, command reach and statuses with concise reasons. No dead controls.
- [ ] Verify layouts at 1280×720 and the user's 1670×949 or equivalent. Run focused tests and provide a live QA window for offscreen screenshots, polish any clipped or overlapping states. Self-review and commit.
