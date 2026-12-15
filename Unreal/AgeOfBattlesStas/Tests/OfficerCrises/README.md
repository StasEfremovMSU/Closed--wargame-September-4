# Tests for officer battlefield crises

From the repository root, run the observer against the existing MSVC x64
static BattleCore library.

```powershell
pwsh -NoProfile -File ./Unreal/AgeOfBattlesStas/Tests/OfficerCrises/Run-msvc.ps1
```

The runner uses the previously built native directory at
`D:/CodexBuild/aob-presence-20261215/native`. Pass `-Native` to point to
another compatible cache with `vcenv.cmd` and `msvc/battle_core.lib`.
The compiler, executable and test logs go to the observer scratch directory.
Pass `-Output` to use another writable directory outside the native cache.

The tests use published `battle::World` snapshots made with the real
BattleCore constructors and map geometry. They control positions and ticks so
the observation rules can be checked without gameplay AI moving the fixtures.
The Unreal integration tests cover the runtime session and the player action.
