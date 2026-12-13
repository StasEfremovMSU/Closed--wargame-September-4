# Dragon feedback and melee implementation plan

**Goal** Keep labels attached during fast movement, improve grounded dragon survival in melee and play a visible hit reaction.
**Architecture** Keep simulation authority in BattleCore. Use the existing presentation clock, render anchors and event stream in Unreal. Keep the two dragon rigs consistent.
**Tech stack** C++ BattleCore, Unreal Engine 5.8, local Windows Shipping.
**Spec** Player report in chat about fast unit icon judder, dragon deaths in melee and missing damage reaction.

## Global Constraints
Existing worktree codex/monster-control-20261212 based on f6fe0f7. No remote, master, new worktree or unrelated edits. Commit only assigned files. No subagents. Place external scratch under D:/CodexBuild/aob-monsters-20261212/temp. Preserve unrelated gameplay, controls, deterministic saves and replay. No new dependencies. Keep the previous build until a verified replacement is ready.

## Review Focus
Both fire and ice, low and high flight and ground, fast moving non-dragons, invalidation on death/reset. Measure combat before and after against the same opponents. Do not mask animation problems by changing simulation positions. Do not shift all infantry balance.

### Task 1: Grounded melee
- [ ] Trace actual dragon profile and combat against infantry via BattleCore/src/Combat.cpp and related code. Reproduce quick losses before editing production. Measure survival and lethality before/after in matching representative multi-infantry contacts for both profiles across multiple seeds. Report to controller early including any proposed nontrivial design decision.
- [ ] Add failing native regression tests under BattleCore/tests. Correct the root cause of excessively fast melee deaths and tune narrowly for noticeable extra staying power against ordinary infantry. Preserve meaningful accumulated wounds, risk of death, existing ranged, spell, breath, returned-dragon and non-dragon behavior. Prefer a local rule in BattleCore/src over a roster/schema change. Test grouped hits, limits and unaffected controls.
- [ ] Run focused tests red/green and commit on success. Run native/Build-MonsterNative.ps1 -Jobs 2 on clean HEAD (under D:/CodexBuild/aob-monsters-20261212) for CTest and stamped libraries. Provide evidence and reproducible before/after numbers. You own native build exclusively.

### Task 2: Moving labels
- [ ] Trace the actual floating unit icon/caption in RegimentBattleRuntime and compare camera, sim and displayed figure timing. Reproduce and add a focused failing Unreal automation regression in an existing test translation unit or tracked field tests.
- [ ] Anchor fast unit labels and icons together to the rendered/interpolated pose using consistent frame timing. Cover dragon flight, fast ground movement, camera changes, stopping, and reset. Keep group labels and picking correct, avoid visible follow lag. No gameplay changes.
- [ ] Run red/green using existing editor/Build-MonsterQa.ps1 and Run-MonsterQa.ps1 or equivalent, commit only relevant Unreal files. Record exact rebuild list and proof. Exclusive editor owner until done.

### Task 3: Hit response
- [ ] Trace incoming damage events into RegimentBattleField.cpp and RegimentFantasyCreatures.cpp for fire and ice. Add failing automation coverage in existing Unreal test units and run it before changing behavior.
- [ ] Feed confirmed damaging hits into bounded smooth body, head/neck and wing reactions with quick impact and recovery. Handle repeated hits, visual timing, nonlethal damage, misses, death, reset, grounded and flying. Preserve outgoing breath, strike and idle poses, HUD anchor and gameplay position.
- [ ] Run focused red/green on editor scripts with all affected translation units including task 2. Commit only relevant Unreal files. Record exact rebuild list and evidence. Exclusive editor owner until done.

### Task 4: Package and verify
- [ ] Archive and verify prior f6fe0f7 package first. After approval of all code changes rebuild stamped native, verify CTest and relink Windows Shipping, ensure all changed code and header dependents are rebuilt. Default scripts under D:/CodexBuild/aob-monsters-20261212 with archived Windows as cooked input.
- [ ] Verify package, manifest, launcher, isolated startup and offscreen graphics, and report hashes. No source edits.

### Task 5: Independent QA
- [ ] After code completion verify actual visuals or instrument representative frame behavior using existing Unreal fixtures. Check ground and flight reactions for both, fast icon attachment, and clean return to idle. Run related editor automation tests on final linked code. Document limitations. No tracked changes or shared build conflicts.
