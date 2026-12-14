# Dragon breath and flight

**Goal** Both dragons visibly breathe and a well aimed breath usually drops several ordinary foot troops. All high flyers automatically pass at separated apparent heights. Space raises, Ctrl lowers.

**Architecture** Preserve the deterministic simulation and separate its logical flight level from smooth temporary visual clearance. Use existing launch, impact and casualty signals. One breath costs one action. No asset-format or network protocol changes.

## Global Constraints
Existing isolated codex/monster-control-20261212, base 4290b01. No master, remote, destructive cleanup, unrelated edits or nested agents. Commit only assigned paths. Use D:/CodexBuild/aob-monsters-20261212/temp for scratch, reports in plan workspace. No concurrent ninja in same build dir. Coordinate shared files. Verify failing tests then green and self-review.

## Review Focus
Real secondary attack and aim path, manual and AI, both species. Check damage across infantry and no duplicate on primary. No nearby ally or terrain bypass. Multiple high flyers including opposing, manual control, unchanged low and ground. Keyboard conflicts, hints, visual lifetime and origin.

### Task 1: Breath combat
- [ ] Trace real ranged dragon attacks through BattleCore/src/Combat.cpp and game profiles. Test an actual controlled and automatic breath against clustered ordinary infantry including a gap, allies, isolated primary and unaffected melee/non-dragon.
- [ ] Implement local multi-target damage near impact, aim for 3-5 ordinary losses per good dense hit, no guaranteed kills of resilient targets. Preserve existing damage accounting, protections, ammunition, range and attack timing. One visual launch, no shared header changes. Measure both profiles. Own Combat.cpp and combat test source. Exclusive native/msvc ninja for focused tests until handed off to task 2.

### Task 2: High flight
- [ ] Trace movement for high flyers and test crossing and return including opposite teams, normal low blockers and multiple flyers. Prevent high-high blocking during actual movement, keeping legal world altitudes and stable replay. Add deterministic smooth vertical clearance visible as flyers approach and return. Cover all flight-capable units, including skiff when applicable.
- [ ] Own BattleCore movement except Combat.cpp, PegasusFlightTests, private rendering helper plus minimal RegimentBattleField.cpp wiring only for flight visual clearance. Coordinate hunks with task 3, no broad staging. Wait for native directory handoff before ninja or use isolated executable. Test visual calculations where possible.

### Task 3: Animation and controls
- [ ] Trace both manual and AI dragon shots and timing through Unreal RegimentBattleField.cpp, RegimentFantasyCreatures.cpp and tests, correct jaw/head/body motion and make sustained readable fire/frost stream start at moving mouth and reach impact even when flight event short. Keep unrelated effects unchanged.
- [ ] Space climb, either Ctrl descend on key press for directly piloted flyers, including skiff. Update hints. Preserve jump, unrelated inputs, spell paging and UI. Check simultaneous and held inputs. Own Unreal animation, controls, HUD and tests. Coordinate flight-only hunks in RegimentBattleField.cpp with task 2. No native or Shipping directory builds. Run focused independent checks.

### Task 4: Verification and Windows
- [ ] Preserve previous verified 4290b01 Windows build. Run native wrapper with all tests against clean new HEAD. Build incremental shipping using fresh native code, changed Unreal objects and archived content. Verify package, stamps, isolated startup and report.
