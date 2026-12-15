# Umbrelstadt Cliffs Implementation Plan
> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development. Steps use checkbox syntax.

**Goal** Make the agreed playable bridge over a dry ravine with gate tower in Golden Lion.
**Architecture** Describe the trench and bridge in the fortress layout, reuse for collision, terrain height and dressing. Use mission-local UE geometry and cooked kit.
**Tech Stack** UE 5.8 C++, offline Windows.
**Spec** Unreal/AgeOfBattlesStas/docs/superpowers/specs/2026-12-15-umbrelstadt-cliffs-design.md

## Global Constraints
- Local worktree E:/CodexBuild/aob-mergon-20261215/source only for tracked changes, branch codex/mergon-chapters-20261215, base 1e11f74. No push/master, no edits to BattleCore, credentials or other releases. Only QA runs isolated offline build, test and package scripts. No full Editor. No agents by workers. Reports in assigned SDD files.
- User plan E:/CodexBuild/aob-mergon-20261215/references/umbrelstadt-plan.png and umbrelstadt-cliffs-1.png through -3.png in same folder. View them. Only Golden Lion 18627BCD68974E3CA25685F0263244F1. Preserve plan, replace the western arch only with a real open gate tower as in photo 1, two neighboring towers stay. No extra gates. Keep both round and both composite towers, western bridge, three other passages, armies and goal. Deep dry gorge with exposed stone faces, grass, trees, sloped rocky plinth like photos, deck with timber supports. Cross chasm only by bridge. Independent access to lower gate. No unrelated changes.

## Review Focus
- Check passability matches actual edges and deck, no flat ground or texture through air or bridge.
- Gate tower has no closed door/mechanism, floats, buried ramps or blocked approach.
- Views from low and high show believable irregular rock and green land, no crop tiling on fort terrain.
- No changes on switching to other maps or in Sinena, preserve deployment and ground combat.
- No new uncooked dependency, no significant excess geometry or single-frame artefacts.

### Task 1: Fortress terrain and western gate
- [ ] Read layout in RegimentMergon.cpp/.h, board path in RegimentMarchBoard.cpp and RegimentFieldScenery.cpp, deployment, tests, kit and bridge bounds. Write ClientContext RED checks for board gate/bridge/cliff relief and barriers excluding bridge, clear lower approach, accurate preview, retaining safe starts and paths. Commit RED only and send QA/parent immutable pin for expected failure.
- [ ] Implement shared fortress-only ravine geometry, non-projectile blocking movement strips away from bridge, ground mesh below bridge and steep rocky ledges also along exposed fort, grass and foliage, unobstructed approaches. Use existing cooked kit, e.g. CliffLedge/Corner and bridge meshes. Avoid old flat or farmland underlay. Actual load-bearing supports extend down. Fit open FortGatehouse to western entrance using cooked open pose or visually equivalent kit assembly. Match door width to collision, deck and unit height. Keep both secondary towers, other approaches and three other arches. No duplicated walls. Retain tests for prior missions. Update docs/mergon-chapters.md. Commit and send candidate to QA. 
- [ ] Inspect actual views. Resolve defects with test/visual evidence and notify QA. Run git diff --check. Report commands, pins, results and any limitations.

### Task 2: Isolated validation and release
- [ ] Adapt QA from E:/CodexBuild/aob-umbrelstadt-20261215 into fresh E:/CodexBuild/aob-umbrelstadt-cliffs-20261215. Preflight previous exact 1e11f74 Editor and Shipping receipts and 231 native hashes and prior packages. Preserve originals. Use only proven snapshots on existing D caches. Minimum disk margins C1.1/D1/E1.2 GiB. Help agent run RED then GREEN.
- [ ] Exact GREEN Editor -game, Mergon, both Sinena and new scoped tests plus native byte comparisons. Capture live oblique hero view toward the open tower with depth visible as in photo 1, gorge and wooden pier detail, overview similar to model, overhead north-up, lower entry, HUD. Assist developer visual checks. Verify cooked meshes. 
- [ ] After controller go-ahead build Shipping, stage independent Windows, smoke 30s+, verify previous + new manifests, keep QA-report.md, result.json, curated previews with SHA and task-2-report.md.
