# Regiment weather
Blizzard and Wolf Satiety affect formed regiments as a whole based on their existing center marker. Resolve true solo targets individually. Preserve direct effects, failed casts, werewolves, terrain and per-figure hazards.
1. Reproduce split formation in native and Unreal tests. Align modifier and AI queries with the shared regiment anchor. Collect each active aura once at that anchor, deduplicating repeat names and clearing expired effects.
2. Run focused regressions, verify the existing Windows package updated from the correct branch without touching saves.
