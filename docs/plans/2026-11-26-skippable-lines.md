# Skippable unvoiced lines that end by themselves

**Status:** planned 2026-11-26, pressure-tested and revised the same day (see "Review").
Done: `bNonTextLine` works, and the writer sets it on skippable spoken entries. The
study's compiler is to mark its lines skippable.

## Goal

An unvoiced NPC line that the player can skip, and that ends by itself after its length
if they don't. The user asked for this on 2026-11-26.

Today the writer makes every spoken entry unskippable (`bSkippable` false), because a
skippable entry with no VO stays up until the player skips it (study `debugging.md`,
probe 2). So the player can't skip our lines.

## What is known

From the research and the review of 2026-11-26. Their scripts and data are in the
session's scratchpad (`skip-research/`, `pressure-skip/`); the findings are copied here.

- **The global setting.**
    - `SFXGame.BioConversationController` has `var config bool
      m_bAutoAdvanceSkippableLinesWithNoVO`.
    - The base `Coalesced.bin` sets it false: `BioGame.xml`, section
      `sfxgame.bioconversationcontroller`. No official DLC changes it.
    - Nothing in SFXGame's UnrealScript reads it, or `bNonTextLine`, `bSkippable` or
      `bAlwaysHideSubtitle`: they are native. The exe is encrypted (EA `.ooa`), so how
      any of them works can only be seen in game. The same config section has
      `m_fSubtitleTimingMinimum` 2.0 and `m_fSubtitleTimingModifier` 0.5, which may
      time a line from its text.
- **What the global setting would change in vanilla:** probably very little. The
  research counted 63 skippable entries with text and no VO, but it looked only for
  `WwiseStream` exports. 54 of the 63 play VO through `VO_<id>_m/f_Play` events, and
  the combat tutorial's audio is in a WwiseBank. That leaves 9 with no VO: 8 in
  `tempsf_citadel_docking_v`, a "temp" conversation, and one blank Leviathan line. What
  the native code counts as VO is unknown.
- **Overriding config from a DLC mod.**
    - The mod's `Default_DLC_MOD_<name>.bin` is a Coalesced file. Official DLCs override a
      base scalar with value type 0 (overwrite).
    - Mod Manager merges any `ConfigDelta-*.m3cd` in a DLC's `CookedPCConsole` into that
      DLC's `Default_<DLC>.bin` at install. Section names are like
      `BioGame.ini SFXGame.BioConversationController`, and `>` overwrites. This is from
      its source; it hasn't been seen to work.
- **`bNonTextLine`, a per-line lead.**
    - 1,351 vanilla skippable entries with no text and no VO set it, and have a ConvNode.
      In 343 sampled, the Kismet is ours: ConvNode → Interp → `EndCurrentConvNode` on
      Completed and Reversed. Each also has a VOElements track holding its `srText`.
      Their matinees carry cameras and gestures too.
    - That these end by themselves is inferred (they're in cutscenes), not seen.
    - No vanilla entry has real text and the flag. LEX's tooltip calls it a
      "non-textline where only Matinee plays no vocals".
- **Subtitle tracks.** 27 `BioEvtSysTrackSubtitles` tracks are in conversation
  matinees, in 17 LOC packages, all on voiced lines.
    - `m_aSubtitleData` items are `{nStrRefID, fLength, bShowAtTop,
      bUseOnlyAsReplyWheelHint}`, and `m_aTrackKeys` keys are named `SubTitle`.
    - `citpar_wakeup_relaxed_a` entry 5 has `[VOElements, Subtitles]` in one group.
    - `citapt_tali_m` entry 11 (Tali's song) is skippable, sets `bAlwaysHideSubtitle`,
      and shows four strings from its track over 52 s.
- **Replies:** a skippable unvoiced reply ended by itself in probe 2, though nobody tried
  to skip one. Replies have `bUnskippable`, not `bSkippable`.

## The probe

**Two runs** of one conversation, on the save the graph test used:
- **Hands-off:** touch nothing. A line that waits gets 20 s, then one press.
- **Skip:** press skip once, about 2 s into each of Tali's lines.

A refused skip plays the `ConvError` sound, which tells "refused" from "not pressed".
Every node gets a bool when it starts (its `sets`), and each of Tali's lines a second
bool when its Interp completes. So the log shows how long each line was up, whether
its matinee finished, and whether a line was dropped without playing.

**The conversation:** Tali's lines, each followed by a no-wheel Shepard line.
- Each Tali line's text names it ("Probe 2: non-text line").
- Each has a distinct `InterpLength`, 7 s and up, far from any time computed from such
  short text. A line that ends at its length was ended by its matinee; one that ends
  at about 2 s was ended by a native text timer.

In order, with the waiting variant late so it can't strand the others:

1. **Control:** `bSkippable` false, as today. Ends at its length; skip refused.
2. **Non-text:** `bSkippable` true, `bNonTextLine` true.
3. **Non-text with a subtitle track:** as 2, plus a subtitle track in the line's group,
   showing a different string ("Probe 3: track subtitle") for the line's length. Seeing
   one, both or neither string tells which draws the subtitle.
4. **No VO track:** `bSkippable` true, and no VOElements track in its InterpData.
5. **Skippable only:** `bSkippable` true. Expected to wait until skipped (probe 2).
6. **A wheel:** as 2, with two replies, since the wheel is timed against VO.
7. **The last line:** as 2, with no replies, since the last line has its own timing
   (`m_fShowLastLineOffset` 5.0).

A Shepard line whose duration comes out short was skipped too, so a press carried over.

**Success:** a variant works if it ends within 0.3 s of its length when untouched, ends
at the press with no `ConvError` when skipped, and its subtitle shows.

**Probe 2, only if no per-line way works:** the same level with a `ConfigDelta-*.m3cd`
setting `m_bAutoAdvanceSkippableLinesWithNoVO` to true. Since vanilla barely uses
unvoiced skippable lines, adopting it is less risky than first thought, but it's
game-wide, so it's the user's decision.

## Building it

Nothing in the graph says `bNonTextLine`, a subtitle track, a missing VO track or a
`Completed` bool. They are experiments, kept out of the study's schema until one is
proven. `skippable` is already in the graph, so the probe graph sets it there.

- **`--probe <file>`** on `build-conversations`:
    - `{"version": 1, "conversations": {"<package>.<name>": {"<node id>": {...}}}}`,
      since node ids repeat across conversations;
    - per spoken node: `nonTextLine` (entries), `subtitle` (a string id: entries),
      `voTrack: false` (entries), `completedSets` (a bool: entries and replies);
    - refused: an unknown conversation or node, a silent node (it has no Kismet), and
      entry-only settings on a reply.
- **Applied as the node is written:** `entryStruct` and `addNode` both work by node id.
  An empty probe changes nothing, so the fit tests stay byte-equal.
- **Checked:** each setting is in the written level, and the output lists the probe's
  settings, so a probe level is never mistaken for a plain one.
- **The probe graph** goes in `tests/graphs/` with its probe file beside it, and is a
  case of `le3_graphs_check`.

## The test setup

- **Mod:** library mod `taliskip`, a copy of `talitwo` with its level replaced. It
  reuses `talitwo`'s `.cnd`: conditional 9004, whose played bool is 30057. Installing it
  replaces `talitwo`'s files.
- **Bools:** 30024 to 30044, 21 of them. In the graph test's save the table ends at
  30048, so PlotHarness can clear them; the game grows it for 30057. The probe has no
  diagnostics: the last line's bools mark the end.
- **Strings:** the probe's own, 61250100 to 61250116, with 61250199 as the silent id,
  added to the mod's TLKs with `add-strings`. They're below the Mount's TLK ID,
  61250200. The study allocates ids, so it is told.
- **Before each run,** the watcher clears 30024–30047 and 30057.
- **If a line is stuck,** pressing skip or reloading recovers it.

## Steps

1. **Measure** the conversation subtitle tracks above: the group's tracks, the key, and
   each property's value.
2. **`--probe`:** its reader with a unit test, the writer's settings, and the checks.
3. **Build the probe level** and install it, with the user's go-ahead. The user plays
   the two runs.
4. **Decide** with the user, from what the probe shows:
    - a per-line way works: it becomes a graph field, agreed with the study;
    - none works: probe 2, and the user decides on the global setting.

## Progress

- **Step 1, measured 2026-11-26:** the 20 subtitle tracks in the review's 14 sampled
  conversation packages.
    - Every track has the flags of our VO tracks (`0x0007000100000000`, the same as all
      1,664 VO tracks there) and two properties, `m_aSubtitleData` then `m_aTrackKeys`.
      One track has neither, and shows nothing.
    - One key per subtitle, `{KeyName: SubTitle, fTime}`, and one item per key,
      `{nStrRefID, fLength, bShowAtTop, bUseOnlyAsReplyWheelHint}` in that order.
      `bShowAtTop` is always false; 9 of 22 items are reply wheel hints, which the probe
      doesn't use.
    - Two tracks sit in a group named `Conversation` holding only `[VOElements,
      Subtitles]`, which is our group plus the track. The rest are in actor groups.
    - The subtitle's string often differs from the VO track's (Joker's `788467` shows
      `788468`), and is often shorter than the line (2 s at 13.04 s into a 15.7 s line).
      So variant 3's distinct string has vanilla precedent.
    - The probe's track: in the `Conversation` group after the VO track, one key at
      `fTime` 0, `fLength` the line's length, both flags false.
- **Step 2, built 2026-11-26:** `app/conversation_probe.h` reads and fits the probe, and
  `build-conversations --probe` applies it.
    - `checkConversation` checks each setting, and now checks `bNonTextLine` on every
      node, false where the probe doesn't set it.
    - A tamper test got each setting wrong in the writer (with every name still in use, so
      it compiled): all 13 probed settings were reported, and the build exited 1.
    - The probe graph is `tests/graphs/tali-skip.json`, made with its probe file by a
      one-off script, and is a case of `le3_graphs_check`. Its level is `5a95e1da`.
    - Without a probe, builds are unchanged: the fit tests are still byte-equal.
- **Step 3, played 2026-11-26** with library mod `taliskip`, on `Save_0038`.
    - Times from PlotHarness, from each line's start bool to the next node's:

      | Probe | Length | Hands-off | Skip run |
      |---|---|---|---|
      | 1, unskippable | 7 s | 7.0 s | 7.0 s, refused |
      | 2, non-text | 8 s | 8.0 s | 2.1 s |
      | 3, non-text, subtitle track | 9 s | 9.0 s | 2.7 s |
      | 4, no VO track | 10 s | 29.1 s, until skipped | 10.0 s |
      | 5, skippable only | 11 s | 19.2 s, until skipped | 6.4 s |
      | 6, non-text, wheel | 12 s | chosen at 30.7 s | chosen at 9.8 s |
      | 7, non-text, last | 13 s | 13.0 s | 3.1 s |

    - **`bNonTextLine` with `bSkippable` works:** the line shows its text, ends by
      itself after its `InterpLength`, and can be skipped (2, 3 and 7). With a wheel
      (6), the wheel showed while the line was still up, as on voiced lines. Each
      Completed bool came at the line's end or at the skip.
    - **The VO track draws the subtitle.** Probe 3 showed only Tali's line, never the
      track's string; probe 4, with no VO track, showed no text.
    - **A plain skippable line waits for a skip, though its matinee completes** (5, and 4
      in the hands-off run): the controller ignores `Completed` for it, as probe 2 of the
      study found.
    - **Probe 4's skip at 2 s did nothing visible,** and the line ended at its matinee's
      end. In the hands-off run, a skip after the matinee ended it at once. So with no VO
      track, a skip seems to wait for the matinee.
    - **No `ConvError` sound** when probe 1's skip was refused, so the review's way to
      tell a refused skip from no press doesn't hold. The times told them apart instead.
    - Shepard's lines kept their 2.5 s in both runs, so no press carried over.
- **Step 4, decided 2026-11-26** (the user's choice): the writer sets `bNonTextLine` on
  every spoken entry the player can skip, and the graph doesn't change. So the study's
  compiler only needs to mark its unvoiced lines `skippable: true`.
    - `entryNonTextLine` (`app/conversation_probe.h`) holds the rule, and the checks
      expect it. A probe's `nonTextLine` overrides it, so that probes 4 and 5 still build
      as played: the probe level is still `5a95e1da`.
    - The step-8 spec `tali-variants` has a skippable entry, so its level now differs from
      the exporter's build in that entry's `bNonTextLine`. The case lists it as expected.
    - The rejected option was a `nonTextLine` field in the graph: more control, but a
      schema change for a flag that always goes with `skippable`.

## Open questions

- **Skipping a non-text line with a wheel:** untried. The user waited for the wheel.
- **Skipping replies:** untried; the user didn't press during Shepard's lines.
- **Other effects of `bNonTextLine`:** none seen, but the native code is unread. Vanilla
  uses it only on lines with no text.

## Review

Pressure test, 2026-11-26: a fresh subagent was given the first draft and the code, and
tried to falsify it. Each finding, and how the plan changed:

- **"Subtitle tracks: none in LOC conversations" broke.** 27 are in conversation
  matinees. Step 1 measures those, and Tali's song shows `bAlwaysHideSubtitle`, now an
  open question.
- **"63 vanilla lines, mostly the combat tutorial" broke.** The VO test missed Wwise
  events and banks, and only 9 have no VO. The global setting's risk is restated.
- **The probe's own `skippable` setting** would have duplicated the graph's and failed
  the checks. Dropped: the graph sets it.
- **One run can't show both behaviours,** so there are two runs, a hands-off one and a
  skip one, with a sound that tells a refused skip apart.
- **Equal lengths couldn't tell matinee timing from a text timer,** so each line has a
  distinct length well above 2 s.
- **A Completed bool on one variant only was a confound,** and a dropped line looked like
  a short one. Every node now has a start bool and every Tali line a Completed bool.
- **Lines in sequence can strand or carry a skip.** The waiting variant goes late, and
  short Shepard lines show a carried press.
- **A subtitle track showing the line's own string was ambiguous,** so it shows a
  different one, and every line's text names it.
- **The wheel and the last line were untested.** Variants 6 and 7 cover them.
- **Untried candidates:** no VO track is now variant 4; `SkipConversation` is an open
  question.
- **Gaps filled:** the probe file's format and refusals, the bools' range and clearing,
  the mod and the `.cnd`, the strings, recovery, success criteria, and registration.

What survived:
- the `bNonTextLine` counts and Kismet shape;
- no vanilla entry with real text and the flag;
- the global setting's base value, and that no script reads it;
- Mod Manager's `.m3cd` merge, from its source;
- that `--probe` fits the writer and leaves an empty build unchanged.

Not checked by anyone: what the native code does with any of the flags, that
`bNonTextLine` beats end by themselves in game, and that the `.m3cd` merge works.
