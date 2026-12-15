# Umbrelstadt masonry revision

**Goal** Clean the two composite 2x2 facades and footings, reduce upper court by one tower.
**Architecture** Reuse the terrain-aware dynamic masonry mesh and UV scale. Layout specifies meaningful terrace heights, gameplay and rendering use same surface. No new cooked assets.
**Tech stack** UE 5.8 C++, offline Windows.
**Spec** Unreal/AgeOfBattlesStas/docs/superpowers/specs/2026-12-16-umbrelstadt-masonry-design.md

## Global Constraints
- Game E:/CodexBuild/aob-mergon-20261215/source only for tracked changes. Branch codex/mergon-chapters-20261215 base 1b71d8d. No master, push, unrelated edits, BattleCore changes, credentials, GUI Editor, networking, overwriting releases, agent spawning by workers. QA alone runs builds/test executables on known guarded scripts and isolated snapshots.
- Golden Lion scenario 18627BCD68974E3CA25685F0263244F1 only. Original exact preview E:/CodexBuild/aob-umbrelstadt-heights-20261216/previews-1b71d8d/02-river-and-three-tiers.png shows red and cream horizontal stripes and vertical stripes at 5m quadrant joints. Remove the grid on BOTH composite 10x10 towers and repeated decorative stripes on foundations of walls and towers, including lower plinths. Preserve normal masonry joints, consistent stone size, top parapets and battlements. Keep gates, bridges, upper walls, moat, river, all XY, roster and lower tiers unchanged. Upper court +1140 cm from +1900 cm (one 7.6 m tower by original 2.5-tower brief), move attached upper two rounds and two squares, walls and arches down in sync. Regrade both stair routes to climb monotonically from +750 west landing / ground lower gate. No floating parts, gaps or mismatched clicks.
- Quality review compare matching in-game views especially composite facades and foundations from oblique and side views, both slopes and 2.4m corridors. Preserve 15 prior test paths and prior guards. Scratch work reports in assigned SDD files.

### Task 1: Game revision
- [ ] Inspect RegimentFieldScenery.cpp DressUmbrelstadt, RegimentMergon.cpp/.h BuildMasonry, presentation and tactical tests, mesh materials. Test-first RED for true deck and new heights, slope continuity, rendered continuous full-width masonry replacing strip-stacked lifts. Retain meaningful quadrant, arch, feet, camera, edge-ray (adjust rays to new height), gates, connectivity, upper and lower height checks. Commit RED and coordinate QA exact validation.
- [ ] Implement via shared base profiles or equivalent in existing stone mesh with repeat UV, contiguous sides and no z-fighting or decorative lifts. Retain appropriate crown silhouettes. Retune grade stations and arcade supports, check opening view. Update docs/mergon-chapters.md. Commit GREEN and coordinate exact QA. Inspect captures, correct issues, diff-check, self-review and report.

### Task 2: Isolated validation
- [ ] Reuse E:/CodexBuild/aob-umbrelstadt-heights-20261216 QA tooling under fresh E:/CodexBuild/aob-umbrelstadt-masonry-20261216. Preflight exact 1b71d8d snapshot binaries, native inputs/libraries and immediate prior release integrity. C minimum 1.1GiB, D and E 1GiB free. No old package writes. Keep offline checks as before. No unrelated release audits required.
- [ ] Coordinate test-only RED then GREEN. Exact 15 UE scoped Mergon, Sinena, Hill.SurfacePicking, Presentation.CursorZoom, native comparisons, exact cooked exports, capture matching original 02 and main gallery plus complementary side view of both clean composite towers. Verify captures and exposure, advise immediately. Compile Shipping on green. Stage full independent Windows copy with controller signoff, smoke 30s+, verify previous and new manifest after smoke. Keep result.json, QA-report.md, verified previews and task report.
