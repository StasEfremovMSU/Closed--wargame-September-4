# Game audio sources

Source pages and their CC0 1.0 labels were checked on 2026-12-12. The WAVs are mono 16-bit PCM at 24,000 Hz. Source files are listed as hosted, including any numeric suffixes added by OpenGameArt. All clips were downmixed, resampled, filtered and peak-normalized. One-shots have short fades.

| Game WAV names | Source and author | Source file and changes |
| --- | --- | --- |
| `OrcDeath_01–02` | [Orc voice, Tim Rockk](https://opengameart.org/content/orc-voice) | Excerpts from `ORC DIES.wav` in `all_orc_commander_audio_files_0.zip`. |
| `OrcDeath_03–04` | [Monster Sound Effects Pack, Ogrebane](https://opengameart.org/content/monster-sound-effects-pack) | `monster-1.wav` and `monster-8.wav` from `monster_sfx_pack.zip`. Trimmed and pitched down slightly. |
| `Growl_01–02` | [Orc voice, Tim Rockk](https://opengameart.org/content/orc-voice) | Trimmed excerpts from `ORC GROWL.wav` and `ORC GROWL 2.wav` in `all_orc_commander_audio_files_0.zip`. |
| `Growl_03–04` | [Silent beast growls (4), pauliuw](https://opengameart.org/content/silent-beast-growls4) | `silent_beast_growl_1.mp3` and `silent_beast_growl_3.mp3`. Trimmed and pitch-adjusted slightly. |
| `Horn_01–03` | [War Horns, Eldritch Grim](https://opengameart.org/content/war-horns) | Three short horn phrases excerpted from `war_horns.mp3`. |
| `River_01` | [Park ambiences, Thimras](https://opengameart.org/content/park-ambiences) | `park_ambience_river.wav`, field recording of a small river in Adelaide. An 8.5-second section was shaped into an 8-second loop with a half-second equal-power crossfade. |
| `Swirl_01–04` | [Magic Spell SFX, JaggedStone](https://opengameart.org/content/magic-spell-sfx) and [Sand spell, qubodup (Iwan Gabovitch)](https://opengameart.org/content/sand-spell) | `magical_1_0.ogg`, `magical_3.ogg`, `magical_5.ogg`, and `magical_7_0.ogg` with pitched variations of `sand-spell.flac` and a shaped synthetic wind layer underneath. |
| `Musket_01–06` | [Gunshots, kurt](https://opengameart.org/content/gunshots) | Six single shots cut from `Black Powder.wav`. Each keeps its recorded attack and has damped reflections, a low boom and a spaced decay. The source page identifies black powder but doesn't specify the firearm model. |
| `Drum_01–03` | [Horde War Drums loop, William Hector](https://opengameart.org/content/horde-war-drums-loop) | Three short cues from `horde_war_drums_by_william_hector.wav`. |
| `Shout_01–05` | [Orc voice, Tim Rockk](https://opengameart.org/content/orc-voice) | Short solo cries from `ORC FIGHT.wav`, `ORC FIGHT 2.wav`, `ORC FIGHT 3.wav`, `ORC GRUNT 4.wav`, and `ORC GRUNT 5.wav`, with silences trimmed and minor pitch variation. |
| `HumanShout_01–02` | [Male Grunt/Yelling sounds, HaelDB](https://opengameart.org/content/male-gruntyelling-sounds) | Short nonverbal vocalizations from `1yell4.wav` and `1yell11.wav` in `yelling sounds.zip`. The source offers CC0 as one of its license options. |

[Creative Commons CC0 1.0](https://creativecommons.org/publicdomain/zero/1.0/)

## Reproduction

Keep `prepare_audio.py` and `inspect_audio.py` together. Put the files above in `raw/` with their original filenames or run `fetch_sources.ps1`. The river builder also accepts an initial WAV fragment in `raw/river_excerpt.wav` of at least 2,500,000 bytes. With FFmpeg on `PATH`, run `py -3.12 -B prepare_audio.py` from this folder. This generates `final/`, `RegimentFieldRecordings.inl`, `validation.tsv` and `field-preview.wav`. Pass `--pack-only` to rebuild from the edited WAVs. The embed concatenates the raw PCM data, base64-encodes it, stores offsets and byte lengths, and verifies decoded data matches each WAV. Copy the generated include to ../../Plugins/RegimentBattle/Source/RegimentBattleRuntime/Private/RegimentFieldRecordings.inl. Unreal builds the recordings into the runtime module.

The 30-second audition plays orc deaths, growls, horns, river, spell swirls, muskets, drums, orc shouts and human shouts in that order. The river excerpt used for the audition has fades for playback and the saved game loop uses the crossfaded seam.
