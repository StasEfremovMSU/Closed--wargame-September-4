# Offline command fork readiness

Run the read-only check on JSONL files from `battle_cli command-forks`.

```powershell
python -B BattleCore/tools/train_command_forks.py --dry-run path/to/command-forks.jsonl
```

Supply any number of files to check them together. Use a consistent scenario family label for related starts and seeds. The trainer hashes the family label into fixed training, validation and test partitions. Rows with conflicting labels for the same scenario fingerprint or battle are excluded. The report shows effective pairs, team and family coverage, exclusions and blockers for Army, Group and Regiment.

The pairwise label compares task execution (25%), opposing losses (35%) and friendly preservation (40%). An executed holding order must stay within its assigned area to earn credit. Other executed orders earn task credit for approach toward their goal. The ranker receives first-person observations and proposed actions. Rollout results, timestamps, identifiers and scenario names are absent from its feature vector.

`--level regiment`, `--level group` or `--level army` records the requested rank for a staged experiment; repeat the flag to select multiple ranks. Omitting it keeps the default selection of all ranks. Dry-run reports `requested_levels` while always checking readiness for Army, Group and Regiment. A selected fit still requires global readiness across every rank.

If staged fitting is later authorized, proceed Regiment, then Group, then Army. At each step, fit only that rank while holding its subordinates fixed. Collect fresh rollouts after each fitted rank before evaluating or fitting the next rank, so downstream data reflects the newly learned command behavior. The current ranker is a limited field-command experiment only: siege and magic are excluded. Fitting uses NumPy, fixed parameters and training families before validation and test evaluation. Any output is an offline artifact, and release decisions remain manual.
