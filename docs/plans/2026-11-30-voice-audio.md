# Spoken audio for custom lines

**Status:** planned 2026-11-30, pressure-tested and revised the same day (see "Review").
Steps 1 to 3 done; played in game 2026-12-13: melevel's audio plays, the vanilla control
doesn't (see "Progress"). Step 4 waits for the study.

## Goal

- A conversation line plays spoken audio from a WAV file. The first use is test audio
  from system text-to-speech, on voice speakers
  (`docs/plans/2026-11-29-voice-speakers.md`) and on the owner.
- No lip sync yet (the user's order, 2026-11-30: lip sync comes later).
- melevel doesn't depend on Wwise. The user has Wwise 2026.1.4; LEX uses 2019.1.6.7110 for
  LE3, which the user couldn't get.

## What is known

From two passes over LEC's source and the game's `_LOC_INT` packages, 2026-11-30
(scratchpad `audio/` and `pressure-audio/`). Inferred claims are marked.

- **Two vanilla routes to a line's voice.** Both are triggered by the node's
  `BioEvtSysTrackVOElements` (the subtitle's strref); the matinee has no audio track.
    - **FaceFX:** the conversation's face sets hold `FXA_<strref>_M`/`_F` lines, each
      naming a `WwiseEvent` by path and index into `ReferencedSoundCues`. Every vanilla
      line has curves (0 of 1,162 have none).
    - **Sound objects:** `m_aMaleSoundObjects`/`m_aFemaleSoundObjects` on the
      conversation list the `VO_<strref>_m_Play`/`_f_Play` events, and the conversation
      has no face sets. 64 of 733 `_LOC_INT` packages use it. In engineering,
      `norhen_tali_mr_citsam_a_dlg` (Tali, masked, and `radio_edi`, a POI) lists one
      event per entry, grouped by speaker, not in entry order; its replies have none.
      Inferred: the engine finds the event by strref or name.
- **The event:** `WwiseEvent VO_<strref>_m_Play`; properties `Relationships.Bank`, `Id`,
  `DurationSeconds`, `IsLocalised`; binary, a list of `WwiseStream`s (in vanilla, all of
  the bank's streams, on every event).
- **Ids** are FNV-1 32-bit hashes of the lower-cased object names (event, bank,
  language). Inferred: the engine may post by name, so an id must be its name's hash.
- **The bank:** `WwiseBank`, `Parent` = import `SFXWwise_Init.Init`, `Id`, `IsLocalised`;
  binary, a bulk header then a version 134 `.bnk` of BKHD and HIRC.
    - HIRC per line: Event → Play Action (whose last 4 bytes are the bank's id) → Sound
      (45 bytes: plugin, streamed, source id, `uInMemoryMediaSize`, language bit,
      parent) → the `WwiseStream`'s `Id`.
    - The Sounds' parent is a per-conversation actor-mixer, under shared mixers and two
      other kinds of object, all copied into every VO bank with the same ids. Each copy's
      `Children` lists only that bank's objects. Engineering loads Tali's two banks
      together, both with the shared mixers, and both play.
    - `uInMemoryMediaSize` varies per WEM (1,067 to 2,433 bytes for Vorbis). LEX never
      updates it when it replaces audio.
- **Audio:** every vanilla WEM sampled (12,600) is Vorbis, VO mono 44.1 kHz, in an
  external `.afc` named by the stream's `Filename` (which includes `_Int`). Mods ship
  AFCs in their DLC folder; Mod Manager rewrote `DLC_MOD_talitalks`'s
  `PCConsoleTOC.bin` on install, listing the folder's files.
- **Wwise 2026.1:** its Vorbis WEM matches vanilla's fmt, codebook id and block sizes,
  with an extra `hash` chunk and a seek table. Its banks are version 176, so it can't
  make the game's. Its PCM WEM is a simple RIFF (plugin `0x00010001`, inferred from the
  id scheme; the PCM decoder is in Wwise's core).
- **The node's `InterpLength`** is the audio's duration plus 0.52 to 0.57 s for 86% of
  581 nodes.

## Design

- **Route:** sound objects. A conversation with audio gets the two arrays and no face
  sets. Lip sync, later, will need the FaceFX route.
- **Input:** for now the probe gives an entry `audio`: a 16-bit PCM WAV (melevel writes a
  PCM WEM) or a WEM prepared outside (Vorbis from `WwiseConsole
  convert-external-source`, `hash` chunk stripped). Shepard's lines would need male and
  female audio; they're left out until the graph gets the field, with the study.
- **What melevel adds, per level with audio:**
    - an AFC `<first conversation package with audio>_VO_Int.afc` beside the level,
      written whole on each build (a conversation package belongs to one level);
    - a bank `<conversation>_vo`, localised like vanilla's VO banks (`IsLocalised`,
      language bit 1, BKHD language English(US)), so that only the ids differ from a bank
      known to play: BKHD from the template conversation's bank with the new id; HIRC with
      its other objects, each mixer's `Children` rewritten without its sounds, our
      sounds put in front of the mixer that held most of them and listed as its
      children, then per line two Play actions and two events;
    - per line a `WwiseStream` and two `WwiseEvent`s, each listing all of the bank's
      streams;
    - the conversation's sound-object arrays, and the node's `InterpLength` set to the
      duration plus 0.55 s.
- **Ids:** each the hash of its object's name; the names carry the mod, so they're
  unique to it. Checked against the template's and host's ids.
- **`uInMemoryMediaSize`:** copied from the template's sound. It isn't the WEM's header
  size, nor its header and setup packet (checked on 10 vanilla WEMs); LEX never updates
  it when it replaces audio, and those lines play. Whether PCM minds is for the test.
- **Checks:** read back each conversation's events through the bank to the AFC bytes;
  ids match names and are unique; durations agree.

## The in-game test

`tests/graphs/tali-audio.json` and its probe, in library mod `taliaudio`, on
`Save_0038`, in engineering. The audio is made by `tools/make_test_audio.py` into
`build/baselines/tali-audio/`. Each line checks one link, with the voice's line last, and
each but the last is followed by an unvoiced Shepard line:

1. **Control:** Tali's vanilla line 599834, its text and its vanilla events as the sound
   objects (imports, no bank of ours). The control is in the same conversation: with
   sound objects there are no face sets for it to share, so if it plays and the next
   lines don't, the fault is in what melevel wrote.
2. **Our bank and AFC, vanilla audio:** Tali's line 600361's WEM, cut from its AFC, in
   ours under a new source id.
3. **Wwise 2026 Vorbis:** text-to-speech, converted by WwiseConsole.
4. **PCM:** text-to-speech, written by melevel.
5. **An unvoiced Tali line,** in a conversation with no face sets.
6. **The voice speaker,** with line 2's recording.

## Steps

1. Readers and writers: WEM (PCM from WAV; a WEM's header), the AFC, the v134 bank
   (BKHD, HIRC objects), `WwiseStream`, `WwiseEvent`. Settle `uInMemoryMediaSize`.
2. The probe's `audio`, the writer and the check, with unit tests.
3. The test graphs built; installed with the user's go-ahead, and played.
4. The graph field, with the study.

## Progress

- **Steps 1 and 2,** 2026-11-30: `ue3/wwise.h` (ids, WAV, PCM WEM, WEM headers, the v134
  bank and its objects, with `test_ue3_wwise`), `PackageBuilder::setBinary`,
  `app/voice_audio.h` (reading the probe's audio, the bank, streams and events, and the
  check from each event to its bytes), the probe's `audio` and `soundEvents`, the
  writer's sound objects, and `build-conversations`' AFC and `audio` output.
- **Step 3:** `tali-audio.json` builds with every check passing, undo and redo exact
  (level `2bdee908347ce8e0`, AFC `741c3f26d1241dd0`); in `le3_graphs_check`. The bank
  holds the template's 14, 16 and mixer objects, our 8 sounds, and 8 action and event
  pairs. Vanilla's clip reads as 1.731 s, its event's length.
- **Played,** 2026-12-13, in `taliaudio` (commit `529f8ce`) on `Save_0038`:
    - Lines 2 to 6 played their audio and ended by themselves: vanilla audio through
      melevel's bank and AFC, Wwise 2026 Vorbis, melevel's PCM, the unvoiced line, and
      the voice speaker.
    - Line 1, the control, was silent and waited for the player to skip it. Its events
      are imports of `norhen_tali_relationship2_d_D.Audio.VO_599834_m/f_Play`, which
      are exports of the engineering `_LOC_INT` packages; the host already imports that
      package's conversation the same way. Not known whether the import resolves to
      nothing or the event can't play (its bank not loaded). The wait itself is the
      known one: a line with `bNonTextLine` false and no VO playing never ends
      (`docs/debugging.md`).
    - So the control says nothing against melevel's route, and an imported vanilla
      event isn't a safe way to reuse a vanilla line. Line 2's way works: the WEM
      copied into melevel's own bank and AFC.
    - So the probe's `soundEvents` was removed (the user's decision, 2026-12-13), and
      line 1 of `tali-audio` is now an unvoiced line with vanilla text.

## Open questions

- Answered by the play test: the 2019 engine plays PCM and Wwise 2026's Vorbis; a bank
  in a level package loads; a voice speaker plays audio; a stale `uInMemoryMediaSize`
  doesn't stop PCM.
- Does a non-localised VO bank play like a localised one?
- How the engine maps a node to its sound object (by position or by name: the test
  can't tell).
- Can a conversation mix face sets and sound objects?
- Why an imported vanilla event doesn't play.

## Review

A fresh agent tried to falsify the first draft, 2026-11-30, with probes over the game's
packages, LEC and Wwise 2026.

- **Broke:**
    - The first draft's only route was FaceFX with curveless lines, which no vanilla line
      has, and which may stop the audio at once. Vanilla's sound-object route needs no
      FaceFX; it's now the design.
    - Copying the hierarchy objects as they are: their `Children` name vanilla's Sounds.
      Now rewritten to ours.
    - One AFC per mod named `<mod DLC>_VO`: two levels would overwrite each other's. Now
      per level.
    - Ids from composite strings: they'd break id = hash of name. Now names' hashes.
    - The test: the control shared the slot that melevel's sets replaced; line 2 used a
      vanilla stream, never testing our AFC; a silent result couldn't be told apart.
      Restructured as above.
- **Added:** the Play Action's bank id, events listing all streams,
  `uInMemoryMediaSize`, male and female audio for Shepard, localisation.
- **Held:** the bank's version and chunks; the HIRC chain; ids as name hashes; the
  `InterpLength` rule; NPCs' `_m`/`_f` sharing a stream; the TOC rewritten on install;
  melevel's offsets already handling the audio classes.
- **Not checked:** the engine binary beyond its strings; mixing face sets with sound
  objects; how a node finds its sound object; whether 2019 plays 2026's Vorbis; other
  languages.
