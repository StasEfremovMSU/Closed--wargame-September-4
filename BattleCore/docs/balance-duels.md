# Controlled battle balance duels

From the repository root, configure BattleCore and build the opt-in target. Use a Release build for the full series.

```powershell
cmake -S BattleCore -B out/battlecore -DBUILD_TESTING=ON -DCMAKE_BUILD_TYPE=Release
cmake --build out/battlecore --config Release --target battle_balance_duels
./out/battlecore/battle_balance_duels.exe Unreal/AgeOfBattlesStas/Content/Battle/eras
```

With a multi-config generator the executable is in `out/battlecore/Release/`. On Unix the executable has no `.exe` extension. The target is excluded from default builds and CTest. It reads the supplied game era directory and writes its report to stdout.

The default series uses seeds 20261214–20261225 and both placements, for 24 battles per condition. Pass a smaller seed count after the era directory for a smoke run. Every run checks that all match measurements are complete. Series thresholds apply at 12 seeds and above. An invalid invocation, incomplete measurement or failed check returns a nonzero exit code.

## Match conditions and measurements

Each condition uses 120 fighters per side on flat ground with fixed player orders. The report keeps profile order for Waterloo and the knight duels, and regiment ID order for the two phalanx orientations.

- Waterloo pits imperial fusiliers against British line infantry. Both hold two ranks at 50 m. The paired damage comparisons multiply both weapons by 0.85 or 1.15 in memory. Additional distance controls use 25 m and 75 m. Wave 1 counts shots launched on ticks 0–3. The first three complete cycles start at tick 0 and use each weapon's own cooldown. Wave and cycle statistics follow the selected shots to impact. One-minute losses use the state after 1,200 ticks and must agree with the projectile deaths resolved by then.
- Both pike formations advance from 35 m with 11 columns. The second placement rotates positions, headings and rally points by 180 degrees about the center. Regiment IDs, unit IDs and teams stay fixed. Loss and panic snapshots are taken at contact and 10, 30 and 60 seconds later. Contact starts at the first melee hit or cavalry impact. Each orientation reports these snapshots in regiment ID order and counts the first regimental panic through contact +60 seconds. Panic for both regiments on the first panic tick counts as simultaneous. Battles with no panic in the window count separately.
- The heavy-lance knights advance from 45 m into holding swordsmen. The second profile is either the undead legion or the living infantry control. Each defending side has a rear officer outside the count of 120. The undead officer must survive and provide continuous coverage while troops remain, and both matches must register a charge impact.

## Series checks

- For each Waterloo profile, average casualties must increase from the reduced damage setting through baseline to the increased damage setting for wave 1, the first three complete cycles and the opening minute. Individual pairs can tie or move in the opposite direction.
- In each phalanx orientation, at most 10% of runs may see either regiment panic through 10 seconds after contact. There must also be at least one combined casualty per run on average by that point. Each regiment must panic first on its own in at least one run through contact +60 seconds. The check allows unequal first-panic counts.
- At 60 seconds after contact, total undead losses divided by total knight losses must lie in the inclusive range 8–12, a 20% band around 10. The denominator must be positive. The rate of led undead panic at that checkpoint must be at most 10%.

These are deterministic checks of selected combat mechanics. The two placements share each seed. The first reaction phase in sustained infantry melee depends on the battle seed, and a replay uses the same phase. The ratios describe these game profiles, orders and time windows. The living infantry control changes the defending profile as well as leadership mechanics, so its result cannot isolate morale.
