# Eastern Daykan and army command implementation plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development to implement this plan task-by-task.

**Goal:** Bring the missing Eastern Daykan scenery to the verified officer build. Keep ladders moving after losses, give the army commander real group controls, improve protection, horse sound and the appearance of fallen mounts. Verify actual battle progression.

**Architecture:** BattleCore C++20 owns deterministic formations and roles. Unreal Engine 5.8 RegimentBattleRuntime owns the battlefield, Slate, procedural presentation and audio. Restore the three specific historic changes, keep the current gameplay, verify cooked inputs against the existing Windows package.

**Spec:** Current Russian user request, 20 December, following the Waterloo build a088e9b4b44a994e3e7996c7c6a5a6c01d9389b7. Four spaces per ladder with two required. No glass on Daykan homes, recover missing terrain commits. The general should see flanks/brigades instead of having to choose a regiment like Yari Ashigaru. Hoofbeats should be audible and horses keep different coats in death. Actual bodyguards should stay near the general between him and the nearest opponent, excluding standard bearer and other aides. Establish where combat went.

## Global Constraints
- Local codex/officer-presence-20261215 checkout only. Preserve previous training, officer combat, voice keys, historical command styling and restrictions. No account, release, installer or asset pipeline changes. Leave unrelated dirty RegimentMergonScenariosTest.cpp exactly as found, never stage it. Stage and commit only owned paths.
- Tests first. Deterministic gameplay, stable saves, replay and simulation invariants. No teleportation, awareness of hidden enemies, invulnerability, hard-coded mission exceptions for general rules, or forced damage. Preserve troop and officer control and do not weaken unrelated tests.
- Private refers to Unreal/AgeOfBattlesStas/Plugins/RegimentBattle/Source/RegimentBattleRuntime/Private and corresponding Public headers. Use D:/CodexBuild/aob-hybrid-20261216 (B) for disposable builds, never compile on C. Only one UBT job at a time. Controller owns final integration, native suite and Windows packaging. Use existing cooked resources and no new Unreal reflection unless agreed with controller.

## Review Focus
- Check actual traversal with one casualty, two casualties and too few carriers, not just recruitment. Respect occupied crew stations and distinct roles.
- No false staff command, enemy leak, inaccessible officer actions or single regiment as the general's primary recipient. Usable controls at 1280×720 and 1670×949.
- Keep gameplay unchanged while restoring scenery. Stable horse identity across live and fallen representations, real audible positional hoofbeats without a per-unit voice storm.

### Task 1: Ladder reserves and the general's escort

**Files** BattleCore/src/FortressEquipment.cpp, ArmyStaff.cpp, associated state/validation and battle tests as needed.
- [ ] Reproduce loss of a ladder carrier. Test real dispatch and hauling, four distinct positions when staffed, survival after 4→3→2→1, exactly two at start, replacement, safe resumption and delivery for standard and outer ladder variants. Exercise snapshot consistency. Preserve ram rules.
- [ ] Make room for up to four eligible nearby troops on each ladder, two required. Prevent one casualty stopping a sufficiently staffed team. No remote or duplicate helpers, no orphaned controls or blocked lifting. Reflect the crew state consistently in existing presentation inputs. Preserve assault routing, walls and handoff.
- [ ] Test bodyguard orientation at rest, approaching from another side, movement, no threat, turn/stability, death or departure of guards, non-guard duties. Make actual general's bodyguards screen the closest legitimate threat at a short distance with distinct slots and stable ordering, while retaining formation around the general, existing combat and collision limits. Standard bearer, messengers, ordinary accompanying staff and similar roles retain their jobs.
- [ ] Run affected native tests, diagnose regressions, self-review and commit. Report measurements, crew slots and changes consumers must know.

### Task 2: Recover Daykan scenery and restore mounted presentation

**Files** Private/RegimentDaykanTown.cpp/.h, RegimentMarchBoard.cpp, RegimentBattleAudio.cpp/.h, RegimentBattleField.cpp, RegimentFigureAppearance.h and related presentation helpers and tests.
- [ ] Verify missing scenery vs a088e9b and old screenshots. Integrate exactly the existing history through 1e22bd9 (27c40d2, f74f628, 1e22bd9), preserving both new and old mission, practice field, bridge and scenery logic. No merge of the other 44 changes in the scenery branch. Resolve context in the three files only. Prove conditions on actual Daykan map, no generic house glass, wooded crags and turf transition. Preserve non-Daykan behavior.
- [ ] Inspect arm of the horse audio path in the real game including existing cooked wave assets, listener, gating, budget, distances and scheduling. Test current failures. Restore audible, rhythmic moving and charging mounts including player mount and nearby groups, controlled density, distance, mute and pause rules. Avoid per-soldier sound floods. Confirm the selected source actually plays. Verify with a real game audio probe if possible.
- [ ] Reproduce and correct lost horse appearance in mounted casualties. Use deterministically varied natural horse coats with consistent appearance from living state through falling and persistent corpse including alternate presentation paths. Avoid recoloring equipment and unrelated creatures. Test material/appearance behavior. Check for any obsolete two-carrier rendering assumptions and correct if needed.
- [ ] Run focused UE tests, provide DLL for real captures, self-review and commit. Supply live verification clues.

### Task 3: Army commander by wing and brigade

**Files** Private/SRegimentBattleHud.cpp, SRegimentOfficerDisplay.cpp, RegimentBattleField.cpp, officer/staff order helpers, input, overlays and related tests as needed.
- [ ] Reproduce real general offered a single regiment in Daykan or representative command fixture. Cover group selection, army scope, available group actions, receiver changes, role boundaries and stale selection. Retain regular officer command and group leader functions.
- [ ] For an army commander remove player-facing regiment selection and direct regiment commands everywhere including Tab, bottom display, overlays, shortcut R and other inputs. Present actual army and wing/brigade groups with sensible names from hierarchy and live status, aggregate strength and losses, readiness or morale and current task or dispatch. Allow clear group selection by button and keyboard, actual group-level and army-wide orders including reserve, main effort and courier logic. Use a valid internal representative only when required by existing staff APIs. No hidden or dead regiment dependencies, authority escalation or mislabeled target. Retain personal combat, G, camera, time controls and surrender.
- [ ] Match historical style and make actionable information legible at both sizes. Verify normal officer paths, tests and offscreen, self-review and commit.

### Task 4: Keep siege advance orders inside the battlefield

**Files** BattleCore/src/CommandRuntime.cpp, CommandArmy.cpp, CommandGroup.cpp, CommandBrainCommon.cpp and matching native tests as needed.
- [ ] Reproduce the observed wide-army attack on a walled map. A real gate objective inside ±180 m × ±130 m yields an off-map army-to-flank advance and a failed off-map flank-to-regiment order. Include isolated group reproduction with a valid parent, and regression coverage for valid stations, fallback crowding and unaffected siege duties.
- [ ] Restore boundary checks specifically for siege advance MoveToArea orders at both levels. Fit the formation within the map for invalid advances or withhold impossible assignments safely. Preserve the objective, sensible ordering, limits and existing valid approach where possible. Do not silently clamp gameplay positions, prohibit approaching a wall or invalidate special handling for fortress defenders, breach, ladder and ram duties. Leave player orders, field combat and single-regiment tactics intact. No mission-specific heuristics, balance edits, forced victories or unrelated save changes.
- [ ] Run affected tests, reproduce the real decision chain using the scratch diagnostic if available, self-review and commit. Controller will repeat the actual historical mission without changes to its reinforcement schedule.

### Task 5: Resolve the ram relief discrepancy exposed by full integration

**Files** BattleCore/src/FortressEquipment.cpp, targeted BattleCore/tests/*EquipmentTests.cpp.
- [ ] Reproduce loss of replacement infantry after a ram is abandoned at a gate. The existing autonomous dogleg-court ram planner can recruit four reachable troops up to 22 m away while a matching assigned pickup ignores them until the regiment center reaches 11 m. Cover an active valid own approach with center outside the radius and enough nearby soldiers, too few people, panic, blocked approach, stale/replaced and player orders.
- [ ] Keep the existing autonomous pickup policy consistent for the same equipment during approach, respecting actually reachable members and current authority. No change to damage, battlefield placement, collision, player-controlled ranges, ladder rules or normal game settings. No teleportation, test relaxation, scenario-ID checks or attempt to guarantee a winner.
- [ ] Check the actual full garrison input with the historical seed and both player auto-facing settings. Compare both rams and gate phases on the test and live settings, avoid expensive per-tick searches. Self-review and commit only owned files.
