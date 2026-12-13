# Debugging guide

Running notes on how to diagnose problems in this project. Add an entry whenever a bug
took real effort to find, or when you learn a diagnostic technique worth reusing.

## Entry format

- **Symptom:** what you saw
- **Cause:** what was actually wrong
- **Fix:** what changed (commit hash if useful)
- **How to spot it next time:** the check, log, or tool that reveals it

## Entries

### A line by a missing speaker never plays

- **Symptom:** a conversation stops early, at a line whose speaker's actor isn't loaded;
  the line's start bool is never set, and nothing after it plays.
- **Cause:** the game finds each speaker by tag when the line comes up, and drops the line
  when no actor has the tag. Seen with a control tag no actor has
  (`plans/2026-11-26-speakers.md`, step 4).
- **Fix:** a speaker must be loaded when their line plays: `existing` actors in the host
  or a level always loaded with it, and `party` members only when in the party.
- **How to spot it next time:** in PlotHarness, the last bool set is the node before the
  missing speaker's line. Check the tag against the level's actors and their archetypes'
  tags (many stunt actors take their tag from the archetype).

### A skippable unvoiced line never ends

- **Symptom:** an unvoiced entry with `bSkippable` true stays on screen until the player
  presses skip, though its matinee has finished: in PlotHarness, a bool on the Interp's
  `Completed` comes at the line's length, and the next node only at the skip.
- **Cause:** the conversation controller (native) ignores `Completed` for a skippable
  line with text and no VO, and `m_bAutoAdvanceSkippableLinesWithNoVO` is false.
- **Fix:** also set the entry's `bNonTextLine`. The line then shows its text, ends after
  its `InterpLength`, and can still be skipped (probe of 2026-11-26,
  `plans/2026-11-26-skippable-lines.md`). Leaving out the VO track doesn't help: the VO
  track is what shows the text.
- **How to spot it next time:** a line that waits, with its Completed bool set on time.

### A voiced line is silent and never ends

- **Symptom:** a line in a conversation with sound objects shows its text, plays no
  audio, and stays until the player skips it.
- **Cause:** its sound objects didn't play, and a line with `bNonTextLine` false waits
  for its VO (as in the entry above). Seen with sound objects imported from a vanilla
  `_LOC_INT` package (`plans/2026-11-30-voice-audio.md`, line 1 of the play test); why
  the import doesn't play isn't known.
- **Fix:** put the audio in melevel's own bank and AFC, from a WEM cut from vanilla's
  AFC. The probe's `soundEvents`, which imported vanilla events, was removed.
- **How to spot it next time:** look at the conversation's sound objects in a dump: an
  import there (a negative index) is the case above.

### A name with two numbers loses one

- **Symptom:** a stage camera written as `cam2_1_0` read back as `cam2_0`. The check
  caught it, as "the camera track's camera or key".
- **Cause:** `PackageBuilder::nameRef` splits the last number off ("cam2_1", number 1),
  then looked the base up with `NameIndex::find`, which splits numbers too. The table
  holds `cam2`, so the lookup returned `cam2` and its number was dropped.
- **Fix:** the base is looked up exactly (`NameIndex::exact`). The engine splits only the
  last number off a name, so `cam2_1_0` is `cam2_1` with number 1.
- **How to spot it next time:** a name ending in two numbers, such as a stage camera or a
  tag like `foo_2_1`, read back with one. Names with one number were never affected, which
  is why the LEC comparisons never showed it.

### Vanilla's conversation nodes aren't in the level

- **Symptom:** every voice line's camera was chosen by name, never from vanilla's shots,
  although vanilla's conversation on the start switches cameras on most lines.
- **Cause:** the code looked for vanilla's `BioSeqEvt_ConvNode`s (and so their
  `InterpData`) in the host level. Engineering has none: a vanilla conversation's node
  Kismet is in its `_LOC_` package, beside the `BioConversation`. melevel writes its own
  conversations' nodes into the level, which plays, so nothing had shown the difference.
- **Fix:** `voiceCameras` looks for the nodes in the template package first, then the
  host.
- **How to spot it next time:** anything reading vanilla's per-line matinees from a level
  finds no nodes. Look in the conversation's own package.

### A failed build still passes ctest

- **Symptom:** MSVC's build failed (a warning treated as an error), and then
  `ctest --preset native-msvc-debug` passed every test.
- **Cause:** ctest runs whatever executables are already in the build folder. The
  previous build's `melevel.exe` was there, so the tests checked old code.
- **Fix:** read the build's output before trusting a test run. CLAUDE.md's
  "Build and test" says to build and test all four presets; a build error in any one
  of them means its tests mean nothing.
- **How to spot it next time:** the build step prints `error` or `FAILED`; a test run
  that is suspiciously quick or unchanged after a code change.
- **The same trap in tamper tests** (2026-11-26, twice): a deliberate break that leaves a
  parameter or function unused fails to compile under `/W4 /WX`, so the run tests the
  unbroken binary and the check seems to miss the break. Grep the build output for
  ` error` before reading a tamper run, and write breaks that still use every name.

### The dev shell from Git Bash builds nothing, silently

- **Symptom:** after a code change, `cmd //c "extern\coredcc\tools\devshell.cmd cmake
  --build ..."` from Git Bash printed nothing, and the comparison gave the same results
  as before.
- **Cause:** not pinned down. Most likely the command line didn't reach `devshell.cmd`
  intact through Git Bash's argument conversion, so no build ran.
- **Fix:** run the dev shell from PowerShell, as coredcc's CLAUDE.md advises.
- **How to spot it next time:** a build that prints no `[n/m]` progress lines.

### Windows PowerShell adds a byte order mark

- **Symptom:** a source file edited with `Set-Content -Encoding utf8` in Windows
  PowerShell 5.1 started with the bytes `EF BB BF`. Separately, `melevel ... | python -c
  "json.load(sys.stdin)"` failed with "Unexpected UTF-8 BOM".
- **Cause:** Windows PowerShell's `utf8` encoding writes a BOM, and a pipe between two
  native programs re-encodes the text, adding one. melevel's own output has none.
- **Fix:** edit files with the editor tools or Python, not `Set-Content`, and strip a BOM
  that got in. To read melevel's JSON, use `--out <file>`, or run the pipe from Git Bash
  or inside the Python script (as `tools/` does with `subprocess`).
- **How to spot it next time:** `head -c 3 <file> | xxd`.

### PlotHarness won't set a mod's bools in a freshly loaded save

- **Symptom:** `plot set bool 30042 1` replied "past the end of the table (size 25120);
  not set", so a play test's checked lines couldn't be switched on.
- **Cause:** LE3 stores plot bools as a bit array sized to what the save holds. A save
  where no mod bool has been set yet has 25,120 bits. The game's own setter grows the
  array, in 32-bit words, when Kismet sets a bool past the end, but PlotHarness refuses
  to, since it doesn't know that the game's setter is safe to call there.
- **Fix:** play the conversation once, so its node bools grow the table (to 30,048 after
  bool 30037 was set), then save and use that save. Before each run, clear the played
  bool and the test bools with `plot set`, both to replay the start and because
  PlotHarness logs changes, not writes.
- **How to spot it next time:** `plot info` gives the table's size ("read as a bit array
  of ids 0..N"); a `plot set` past it fails with the message above.

### A wheel with one passing reply doesn't show

- **Symptom:** in the graph play test, a wheel never appeared; Shepard's reply played on
  its own after the line before it.
- **Cause:** a game rule, not a bug: when only one of an entry's replies passes its
  check, the game plays it without showing the wheel. It holds on silent and spoken
  entries alike (runs A and C); with two passing replies the same silent entry showed
  the wheel (run A2). Vanilla has 129 silent entries carrying wheels of two or more
  (study session's count).
- **Fix:** none needed. The study tells authors that a choice whose `requires` hides
  every other reply is taken without a wheel (its `schema-evolution.md`, `15483f4`).
- **How to spot it next time:** in PlotHarness's log, the reply's bool comes exactly the
  previous line's length after it, with no extra seconds for a choice.
