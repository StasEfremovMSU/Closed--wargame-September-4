# Umbrelstadt Heights Implementation Plan
> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development. Steps use checkbox syntax.

**Goal** A playable three-tier Umbrelstadt on its approved footprint.
**Architecture** Canonical heights, ramps, gates, moat, water and collision from Mergon layout. Unreal surface projection ties figures, clicks and markers to the traversable height. Reuse cooked kit and terrain materials.
**Tech Stack** UE 5.8 C++, offline Windows.
**Spec** Unreal/AgeOfBattlesStas/docs/superpowers/specs/2026-12-16-umbrelstadt-heights-design.md

## Global Constraints
- Local worktree E:/CodexBuild/aob-mergon-20261215/source only for tracked changes, branch codex/mergon-chapters-20261215, base c85356e. No push/master, no edits to BattleCore, credentials or other releases. Only QA runs isolated offline build, test and package scripts. No full Editor. No agents by workers. Reports in assigned SDD files.
- User plan E:/CodexBuild/aob-mergon-20261215/references/umbrelstadt-plan.png and umbrelstadt-cliffs-1.png through -3.png in same folder. View them. Only Golden Lion 18627BCD68974E3CA25685F0263244F1. Preserve XY plan, roster, goals, 6 small + 2 composite + 2 round. Central upper stone-paved courtyard between round pair and middle square pair is +19m FROM GROUND per user, with high walls and towers above. RIGHT lower ground entry replaces bare arch with open gatehouse and drawbridge across deep encircling moat, then climbing bridge up to top. LEFT existing gatehouse and wooden bridge size and height unchanged. Two adjacent square towers one full tower taller than west gate, foundations to river in former dry gorge, west 2x2 crenel tips meet start of higher towers' flare. Left yard climbs to intermediate ~7.5m and on to top. High masonry all around. Keep internal passages, use kit open gate pose. No unrelated changes or new siege controls.

## Review Focus
- Check silhouette vs model photos, distinct tiers, no floating buttresses, wall slivers or empty seams.
- No abrupt height step across traversable corridors, both entrances connected and lower route unbroken.
- Render figures, route and picking relative to elevated surfaces and bridge deck, avoid diving into moat.
- Grounded river, exposed banks and visible drawbridge across moat. No stale surfaces on other maps.
- Retain earlier tests except intentionally superseded arch count, dry bed and approach expectations.

### Task 1: Fortress assembly and height integration
- [ ] Read RegimentMergon.cpp/.h, RegimentMarchBoard.cpp, RegimentFieldScenery, RegimentBattleField.cpp session, RegimentMissionRuntime and RegimentBattleGround.h, screenshot tests and mesh kit. Commit test-only RED using ClientContext Mergon checks for rendered thresholds, two gates and bridges, +19 m paved floor, heightened towers, water, original west, connected route and separate impassable ditch. Give QA pin. Validate projection and surface continuity including elevation under figures, mouse and route preview.
- [ ] Add mission-specific surface heights with ramps including right stepped bridge, west rising court, moat profile and river. Build dedicated terrace/foundation masonry with repeated kit courses and arch clearances, dressed stone paving and new relief. Keep high walls and roofs intact. Use cooked assets, no texture stretch or floating water. Preserve plan and 2.4m ground traversal. Both gate leaves open, portcullises raised and bascules lowered across void. Do not mask an aperture with supports or earth.
- [ ] Use a consistent traversable surface function in battle foot placement, marker/camera framing, picking/route projection only for this preset, ground-level endpoints elsewhere. Test geometries and runtime projection. Keep simulation planar as elsewhere, no global combat rule changes. Update docs/mergon-chapters.md. Commit and send candidate to QA. Inspect game frames and correct any regressions. Run git diff --check. Write report and limitations.

### Task 2: Isolated validation and release
- [ ] Adapt QA from E:/CodexBuild/aob-umbrelstadt-cliffs-20261215 into fresh E:/CodexBuild/aob-umbrelstadt-heights-20261216. Preflight previous exact c85356e Editor and Shipping receipts and 231 native hashes and prior packages. Preserve originals. Use only proven snapshots on existing D caches. Minimum disk margins C1.1/D1/E0.8 GiB. Where necessary use hardlinks only for identical immutable cooked containers, avoid any in-place writes. Help agent run RED then GREEN.
- [ ] Exact GREEN Editor -game, Mergon, both Sinena and new scoped tests plus native byte comparisons. Capture live oblique hero overview similar to model photo showing all levels and west river, right moat/bridge rise and gate, close views both gates, upper pavement and overhead north-up, HUD. Assist developer visual checks. Verify cooked meshes.
- [ ] After controller go-ahead build Shipping, stage Windows, smoke 30s+, verify previous + new manifests, keep QA-report.md, result.json, curated previews with SHA and task-2-report.md.
