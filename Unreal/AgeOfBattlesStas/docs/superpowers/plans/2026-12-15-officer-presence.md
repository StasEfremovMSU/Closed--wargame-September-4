# Personal officer presence implementation plan

**Goal** Make leading a regiment personally feel more responsive and reward choosing where to stand.
**Architecture** Derive a bounded strength from current control, the officer and formation footprint. Consume it only at existing BattleCore decision points. Use existing event history for a witnessed commander loss. No new replicated or persistent state.
**Tech stack** C++ BattleCore and its existing tactical tests, Unreal Windows client.
**Spec** Player-approved stage one in chat, 15 December 2026. The seven maximum rates below are the agreed experimental balance. Position tuning is an initial implementation choice.

## Global Constraints
Isolated worktree codex/officer-presence-20261215 from f6cd566. Local only, no master edits, push, upload, distribution, external services or subagents. No edits to other checkouts or previously installed builds. External scratch and verification output under D:/CodexBuild/aob-presence-20261215. Preserve existing spells, magic, morale exemptions, staff bonuses, immediate or scheduled orders, charge rules, maximum range and zero chances. No increased health or attack damage. No bonuses to AI-only battles, personal attacks, independent monsters, or other regiments. No new interface, active skills or stage-two mechanics.

## Review Focus
Deterministic, derived and reversible. A real benefit at the point of use, no permanent stat edits, no accumulating or double application. Cover historical and fantasy rule sets, movement caps, formation rotation, shock, save/load, and both positive and negative controls. Check the game-generated direct order path, including protection of synchronized movement waits.

### Task 1: Implement the personal presence rule and regression tests
- [ ] Trace current direct officer commands, formation speed and slot filling, morale and ranged hit logic. Reproduce unchanged baseline in focused tests first. Add native tests under BattleCore/tests. Use existing private headers or a small internal module for common presence queries, keeping the public ABI intact.
- [ ] A living role 1 or 2 commander under active player control influences only their own field regiment with other living members. Exclude detached magical heroes without troops, lone creatures, invalid/dead/switched/suspended control. Use formation-local geometry and existing leadership reach, with continuous distance fade outside the footprint and no effect beyond reach. Avoid scanning every fighter per shooter. No scenario names or team hardcoding.
- [ ] At maximum boost speed of response to personal orders by 30% (one second base at 20 Hz becomes 15 ticks, using rounded division). Apply once at acceptance for own authorized direct orders. Preserve immediate timing, expiry and synchronized group routes, deliberate waiting and AI orders. Check Simulation.cpp and Officers.cpp. Improve formation reform / returning to assigned ranks up to 20%, normal movement up to 5%, without bypassing movement or equipment limits. Keep actual movement and estimates consistent.
- [ ] In RegimentDiscipline.cpp and LocalMelee.cpp improve cohesion recovery by up to 20%, resistance to panic by up to 15% via reduced failure probability, and recovery rate after melee up to 15%. Keep mandatory routing, leadership loss and undead behavior. In Combat.cpp improve ordinary regiment ranged accuracy by up to 5% relative, including the preview and actual resolution, no extra range, projectile damage or personal aim boost.
- [ ] Give location a tradeoff. Rear emphasizes order response and reform, inside the ranks emphasizes panic resistance, first rank mitigates morale pressure, ahead of the center of the advancing front enhances assault shock against morale/cohesion. Keep effects modest, interpolate between positions where practical. On nearby death of the controlled commander apply an extra one-time morale shock on top of existing commander loss without double checks. Use existing casualty and control events. Do not equate release with death. Report exact tuning.
- [ ] Prove real differences, non-beneficiaries and boundaries with native tests. Run focused RED and GREEN, full suite with the dedicated wrapper, commit only assigned files and record evidence. Document final rules briefly in Russian in Unreal/AgeOfBattlesStas/docs/officer-presence.md.

### Task 2: Independent play checks
- [ ] Use isolated baseline and final libraries with matched scripted inputs via public native APIs. Audit behavior before/after for a historical and a fantasy example, withdrawal/control switch, deterministic restore, and any suspect timing. No tracked changes or work in the implementation build directory. Preserve concise numbers and logs.

### Task 3: Local Windows test build
- [ ] Verify a compatible existing Windows release locally. Reuse unchanged cooked content and validated objects only if provenance and ABI checks permit. Rebuild and relink against the final native revision after approval, only under the assigned output folder. Do not modify previous releases.
- [ ] Verify final game package, launch and isolated smoke with no external connections and test one historical and one magical-medieval scenario when available. Record exact startup path, revision, checks and limitations. No tracked edits.
