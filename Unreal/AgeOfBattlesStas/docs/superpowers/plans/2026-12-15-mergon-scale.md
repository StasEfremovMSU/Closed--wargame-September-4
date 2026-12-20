# Mergon troop scale and Daykan implementation plan

> **For agentic workers:** REQUIRED SUB-SKILL: use superpowers:subagent-driven-development. Steps use checkbox syntax.

**Goal** Field real armies in five episodes and make the existing Daykan siege easy to find as a test.
**Architecture** Use existing UE extended six-slot blocks and per-faction individual slots. Keep existing map IDs and authored terrain. Distinct groups, lanes and reinforced scenarios with actual deployment clearance, no balance cheats. Expose one Daykan item immediately after the seven chapters through the same list used by game and editor.
**Tech stack** UE 5.8 C++, RegimentBattleRuntime, ClientContext automation, offline Win64 Shipping.
**Spec** Unreal/AgeOfBattlesStas/docs/superpowers/specs/2026-12-15-mergon-scale-design.md

## Global Constraints
- Local E:/CodexBuild/aob-mergon-20261215/source only on codex/mergon-chapters-20261215, base 37be8f69dc406a32aad4330ad6eaf90f1f24fd47. No remote, master, unrelated edits, credentials, network, full Editor, subdelegation or BattleCore changes. No other scenarios modified. QA alone runs builds via earlier scripts in E:/CodexBuild/aob-mergon-20261215 with isolated profiles, strict guards, approved D build caches only, new logs/receipts only. No overwrite of earlier releases or results. New final client E:/CodexBuild/aob-mergon-scale-20261215/Windows. Keep 2 GiB free.
- User approved 10–12 ordinary full regiments PER SIDE PLUS heroes/monsters on First Encounter, Time Cup, large So-Leyl, Mage Council, Blood Scorpion. Individual characters, monster units, single berserkers and magic groups never count towards minimum. Each army gets extra appropriate individual character(s), including monsters where supported. Mix troop roles. First Encounter march and concealed three-direction ambush and So-Leyl 0/55/110 waves stay, delayed regiments count once. Preserve identity, mission objectives, hero names, reachable routes, lane clearance and army control. No global caps changes. Do not change Golden Lion / Umbral fortress or Last Bridge / Sinena whatsoever. Daykan placement/label only, no army or rules edits there.
- Show existing MissionDaykanId exactly once prominently immediately following Mergon in common list, playable magical list and editor, marked «Тестовая осада» with title including «Восточного Дайкана». Keep legacy load, historical identity, no duplicate; it already exists far down catalog. Update Russian guide docs/mergon-chapters.md. Use actual world and list checks.

## Review Focus
Real armies vs padding, high ID routing and release, coincident starts, blocked routes, other missions and legacy IDs, real menu via visible labels, clear group tasks, runtime speed and build correspondence.

### Task 1: Enlarge and deploy both armies, expose test siege
- [ ] Inspect Private/RegimentMissionBuiltins.cpp, RegimentMergon.cpp, mission catalogs, progress, command IDs, authoring preview, existing tests. Add ClientContext test(s) in Private/RegimentMergonScenariosTest.cpp first. Commit test-only RED, tell QA+parent exact pin and filters, confirm expected failures on baseline. Coordinate only with QA for builds.
- [ ] Implement above via authored preset changes and targeted supporting code. Prefer 10 vs 10 in forest/raid, 10–12 each elsewhere, 12 attackers in 3 meaningful ford waves. Reuse tested large roster patterns; balance dimensions, groups and timing. Ensure hidden releases remain hidden in plans, route tests remain meaningful. Update conflicting test expectations only where intended. Verify multiple complete slot blocks, independent companies and specials in actual world, no placement overlaps/blocked routes, reachable goals, officer orders, no early victory. Preserve original Golden Lion and Last Bridge exact rosters. Update guide with counts, release times and test label.
- [ ] Commit scoped GREEN, coordinate actual rebuild and probes with QA. Report tests, commands, actual counts per side excluding specials, field sizes and limitations in task-1-report.md. No package writes.

### Task 2: Isolated validation and release
- [ ] Own build and test delivery, no tracked source edits. Verify current baseline 37be8f6 receipts, cache provenance, free space/guards. Reuse prior scripts, retain evidence for all pins. Run RED and GREEN for Task 1. Send errors promptly.
- [ ] On final pin verify Editor and Shipping builds, all Mergon + relevant legacy suite, Daykan load/playability, actual game frames of affected maps (including Daykan). Report known unrelated baseline fails separately. No full Editor. Avoid unneeded unrelated long runs. Preserve existing packages. When approved stage and smoke new client under E:/CodexBuild/aob-mergon-scale-20261215/Windows, verify package and create new manifest, captures, QA summary and task-2-report.md.
