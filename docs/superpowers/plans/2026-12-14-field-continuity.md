# Field command continuity implementation plan

**Goal:** Reduce repeat issuance of impossible near-identical field movements and restore justified initiative late in field battles.
**Architecture:** Trace movement directives through the active command layers. Fix the earliest faulty decision, retaining authority and real navigation checks. Correct an idle decision in the gameplay logic only after identifying the specific cause in a real mirrored trial.
**Tech Stack:** BattleCore C++20, MSVC, CTest, existing replay and duel utilities.
**Spec:** Approved follow-up to 2026-12-13-movement.md. Recheck both the 190-second Waterloo sequence and frozen D paired trials.

## Global Constraints
Do not train, change policies, reward, outcomes, scenarios, player orders, siege or spell logic. Preserve valid holds, retreats and new reachable orders. No remote updates. No new public interfaces or serialization changes. Local commits only. Use separate build directories.
## Review Focus
Watch for suppressing real intent changes, losing route retries, forcing defenders to charge, cheating visibility, bypassing diplomacy, and making prior metrics incomparable.
### Task 1: Stop repeat failed movements
**Files:** BattleCore/src movement or command issuer and its regression test. Identify owner via real trace.
- [ ] Inspect failed orders for regiments 16,26,28 in Waterloo. Isolate responsible producer and reproduce in a failing test.
- [ ] Correct the cause with bounded reevaluation or meaningful fallback as appropriate. Confirm actual progress where possible, no change to explicit player orders.
- [ ] Run affected tests, review and commit.
### Task 2: Late field initiative
**Files:** BattleCore/src applicable command or battle logic and matching tests.
- [ ] Reproduce a passive late state from the real field-duel cohort. Diagnose which units could still act.
- [ ] Add failing coverage, fix the decision while respecting legitimate holds and fallback roles. Run affected tests and commit.
### Task 3: Integrated verification
**Files:** External results and this plan.
- [ ] Run native tests, replay independent starts and long Waterloo, compare paired trials against frozen previous build. Verify Windows linkage and final patch.

## Outcome

Tasks 1 and 2 completed in ebff8bb, f62d6c6, 67ca5a4 and a6cfd82. Final verification completed on the combined sources. The public API and saved data formats did not change.
- 38/38 CTest suites green, clang-tidy checked three translation units, linked Windows client matched the native rollout at tick 160. Original model D remained frozen.
- 190-second Waterloo replay. Near-repeat refusals fell from 1814 to 15 and failures for 16, 26 and 28 from 2320 to 2. All three progressed farther. Blocked-segment samples rose from 70 to 101. Single paired CPU measurement rose from 224 to 243 seconds. These are unresolved costs, not an FPS result.
- 24 paired starts, 600 seconds. Stagnant assaults fell from 36 to 11 across 48 trials. On a further 24 paired starts, timeouts with 120 loss-free seconds dropped from 32 to 15. Most trials still timed out. Both series recorded more casualties and fewer opening assignments satisfied at the end. No fitting or promotion is justified by activity alone.
