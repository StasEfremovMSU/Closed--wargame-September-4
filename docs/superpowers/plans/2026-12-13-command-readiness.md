# Command readiness for field battles
User-approved audit of 2026-12-13. Exclude siege and magic training, fitting or updating weights, promotion, publishing. Preserve default gameplay, player orders, replay and v3 compatibility. Each task starts with a failing test, implements minimal behavior, runs the test and checks its negative path.
- [x] G. CommandGroup.cpp, CommandRuntime.cpp, new opt-in instrumentation and tests. Variable group size support via legal per-wing candidate evaluation, bounded and deconflicted. Observe, compare, count and opt in. Preserve v3 baseline.
- [x] R. Reusable D/C inference in battle_io. Same first-person observation contract for campaign and actual army, opt-in shadow decision logs and integration in UE. Missing/corrupt weights must be inert. Compare native outputs against reference.
- [x] F. Make campaign emit late, eligible multilevel decisions and meaningful asymmetric task outcomes. Preserve legacy command line. Test deterministic field exercise with normal army and group tasks active and player constraints.
- [x] T. Training selection, split discipline and release checks. Keep continuations and held out starts separate, assess each role. No training.
- [x] H. Real scenario collection and reproducible hierarchical decision evaluation, snapshot and replay. Verify authority, legal alternatives and non-interference.
- [x] V. Build relevant binaries, exercise field scenarios, compare control and shadow and record acceptance by category, signed off only on measured evidence.

Implementation and verification tasks completed. The data checks are independent of this checklist. Their results determine whether the experiment is ready. No training or promotion was performed. See [field protocol](../../../BattleCore/docs/field-readiness.md).
