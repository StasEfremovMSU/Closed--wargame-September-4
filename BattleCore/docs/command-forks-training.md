# Offline command fork readiness

Run the read-only check on JSONL files from `battle_cli command-forks`.

```powershell
python -B BattleCore/tools/train_command_forks.py --dry-run path/to/command-forks.jsonl
```

Supply any number of files to check them together. Use a consistent scenario family label for related starts and seeds. The trainer hashes the family label into fixed training, validation and test partitions. Rows with conflicting labels for the same scenario fingerprint or battle are excluded. The report shows effective pairs, team and family coverage, exclusions and blockers for Army, Group and Regiment.

The pairwise label compares task execution (25%), opposing losses (35%) and friendly preservation (40%). An executed holding order must stay within its assigned area to earn credit. Other executed orders earn task credit for approach toward their goal. The ranker receives first-person observations and proposed actions. Rollout results, timestamps, identifiers and scenario names are absent from its feature vector.

Once fitting is authorized and all levels pass the readiness check, `--fit --output path/to/new-offline-rankers.json` fits three independent pairwise rankers with NumPy. The procedure fixes the parameters and fits on training families before evaluating validation and test families. The output is an offline artifact, and release decisions remain manual.
