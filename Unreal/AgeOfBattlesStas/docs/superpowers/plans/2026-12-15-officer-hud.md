# Officer presence HUD implementation plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development. Steps use checkbox syntax for tracking.

**Goal** Show players when and how their position affects the regiment they lead.
**Architecture** One read-only BattleCore query uses the current gameplay strengths. Unreal builds localized text in the existing officer HUD snapshot. Slate binds the snapshot in the compact and interactive command views.
**Tech stack** C++ BattleCore doctest, Unreal Engine 5.8 Slate, Windows Shipping.
**Spec** User-approved gold emblem beside the regiment name, position and main benefit, hover details with influence and modifiers. Existing rules in Unreal/AgeOfBattlesStas/docs/officer-presence.md.

## Global Constraints
- Local codex/officer-presence-20261215 worktree from e8224cf only. No master, remote, auth, network, other checkouts or subagents. Preserve existing game balance, timings, saves, input, help, targeting and HUD for nonparticipants.
- Keep the previous packaged Windows release and its out/Windows folder untouched. Use existing scratch builds under D:/CodexBuild/aob-presence-20261215 only. Preserve previous evidence, put new logs in hud/. No new game assets or content.
- Report verification limits accurately. Only the assigned implementer edits tracked code. No commits of logs or packaging files.

## Review Focus
Correct recipient including temporary selection, conditional and fading bonuses, snapshots on switch/death, cursor access, no empty spacing or truncated active effect on compact HUD. No balance drift or duplicate tuning in Unreal.

### Task 1: Implement the indicator and tests
- [ ] Inspect BattleCore/src/OfficerPresence.h and Control.cpp, Officers.cpp, Formation.cpp, Combat.cpp, RegimentDiscipline.cpp, LocalMelee.cpp. Extend BattleCore/tests/OfficerPresenceTests.cpp with a focused failing test of a read-only display projection, then verify GREEN. Cover rear/center/front/ahead, rotation, partial fade and loss, suspended/released/dead/switched, wrong regiment, shared march, no effect on simulation and sync with gameplay. Use real inputs.
- [ ] Expose the projection via BattleCore/include/battle/OfficerPresence.h using existing private presence data and shared helpers/constants for percentages, preserving exact formulas and caps. Numeric effects are current positional rates. Distinguish context-specific bonuses by wording or eligibility, suppress ineligible ones, never imply guaranteed hits. No duplicated coefficients in widgets.
- [ ] Update existing FRegimentOfficerHudState in Public/RegimentBattleField.h and populate in Private/RegimentBattleField.cpp for the correct displayed regiment. Add localized gold officer emblem beside its name (drawn Slate geometry or proven existing icon, no emoji), compact position + key benefit, and dynamic hover breakdown in Private/SRegimentBattleHud.cpp. Show in MakeCompactOfficerHud and Tab commands where tooltip can be hit, preserving previous CommandScope help and gameplay mouse pass-through. Keep gold legible, hierarchy tidy and width bounded. Collapse fully when inactive, including old tooltips. Avoid expensive per-frame scans and new UObjects. No reliance on a mouse hover in captured play.
- [ ] Use Russian titles «Личное командование» for the rear, «Опора строя» for the center and «Личный пример» for the front/advance. Include actual position (differentiate first rank and ahead), influence percentage, positive or negative percent with correct sign for each available modifier and any relevant conditions in the tooltip. Use an accurate neutral position when outside or on flank. Avoid misleading 0% or rounding up a weak effect to full. Explain Tab hover in docs/officer-presence.md.
- [ ] Run focused tests, self-review and commit locally, then run native/Build-MonsterNative.ps1 -Worktree <this game worktree> -Jobs 4 from the output root, verify exact git stamp and run entire battle_tests.exe. Notify parent of clean commit and native stamp immediately. Record results. Windows compilation and independent verification belong to Task 2.

### Task 2: Verify new Windows package
- [ ] Validate e8224cf native and Shipping baseline, new public header and UI file dependencies. Reuse local windows/Build-PresenceShipping.ps1 logic in separate hud scripts with verified paths and manifests. Keep old package intact. Recompile all affected Unreal translation units including dependents of changed headers and relink against exact committed native binaries. Use local cached intermediates only with proven matching inputs. No alterations outside scratch.
- [ ] Under hud/Windows produce separate playable Windows output, verify launcher, inner binary, approved source hashes, cooked content and package manifest. Exercise isolated local startup via existing smoke script, no stored credentials or online connections, no manipulating user windows. Test actual HUD when offline facilities permit, otherwise verify Slate integration by source inspection and note limits. Report evidence including logs and exact launcher path. No tracked changes.
