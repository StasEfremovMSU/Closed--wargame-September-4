# Eastern Daykan fortress topology

From the repository root, build the native exporter with CMake and run it with
an output path. A Visual Studio build places the binary under the selected
configuration. On a single-configuration generator, omit that directory.

```powershell
cmake -S BattleCore -B build/battle-core
cmake --build build/battle-core --config Release --target battle_daykan_graph
.\build\battle-core\Release\battle_daykan_graph.exe daykan-graph.json
```

With no output path the executable writes JSON to standard output. The reusable
C++ entry point is `battle::BuildDaykanFortressGraph()` in `battle/DaykanGraph.h`.

Render the export with Python, Pillow, and a Cyrillic-capable Segoe UI or
DejaVu Sans font:

```powershell
python BattleCore/tools/draw_daykan_graph.py daykan-graph.json daykan-fortress-graph.png
```

The export uses BattleCore's full-size `EasternDaykan` field, 360 by 260 metres
centred on (0, 0). All anchors are in battle coordinates and elevations are in
metres above ground. The stock scenario seals all three gates. In the alternate
view, only the outer west gate at (-50, -20) opens. The outer north gate at
(-30, 65) and citadel west gate at (-5, -20) stay closed.

## JSON version 1

- `map` supplies the field ID and its dimensions.
- `geometry.areas` contains the ground terrain footprints. Areas have `id`,
  `kind`, `min`, `max`, and `elevation` properties. A zero elevation does not
  set the height of buildings or masonry. Gate footprints remain present in both
  views so consumers can draw them with the matching edge state.
- `geometry.segments` contains wall, tower, and gate outlines represented by a
  centreline and `half_width`. IDs beginning with `siege-` use the stock
  one-based BattleCore siege segment IDs. Auxiliary curtain bays and towers have
  separate IDs. `geometry.decks` contains the walkable footprints and heights.
  Round tower decks are circular within their exported bounds.
- `nodes` contains ground components and elevated decks or roofs with stable
  IDs for the stock layout. Ground nodes have bounds and a `cell_count` from the
  coordinate arrangement. The bounds enclose the component and may contain
  obstacles. Elevated nodes reference their `deck_id` and `segment_id`.
- `edges` are undirected and reference node IDs in `from` and `to`. Their
  `start` and `end` are the actual portal anchors, which can differ from node
  positions. An optional `via` point describes a bend between same-height
  decks. `roof_lip` gives intermediate ladder waypoints in traversal order.
  Use `state` for the stock view and `west_open_state` for
  the alternate view. Traversal uses edges in state `open`.
- `hypothetical` marks individually checked wall breaches and illustrative
  emplacement links at the stock siege ladder and tower lanes. A breach edge
  describes the ground opening only. A collapse in the actual game also removes
  the associated walkable deck. The equipment edges describe a possible
  connection after deployment and do not model crew, deployment, or traffic.

Ground components come from side-adjacent cells in the arrangement of
movement-blocking terrain rectangles expanded by the 2 mm sweep tolerance.
Gate endpoints use a ground sweep with the individual obstruction removed.
Elevated walks and landings use the engine's deck path predicate and its stock
stairs and ladders. This graph describes ground and deck topology for individual
movement. BattleCore still handles formation clearance, traffic, and combat.

Run the graph tests with the existing `battle_tests` runner and the
`--test-case=fortress.daykan_graph_*` filter.

## Runtime ground navigation

BattleCore caches the point-connectivity regions for the current gate and wall
state of the stock castle. Formation path requests between disconnected regions
can skip the terrain grid. Connected and unclassified requests still use the
normal clearance checks.

While a regiment moves through a narrow passage in files, BattleCore checks
the live bodies at passage height. An occupied file can be approached up to
the blocking body. A usable file has priority, and waiting preserves the move
order so that the regiment can continue when the passage clears. The PNG and
JSON describe the layout and the two gate states used for the illustration.
