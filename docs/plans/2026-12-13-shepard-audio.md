# Shepard's spoken audio, and audio in the graph

**Status:** planned 2026-12-13, pressure-tested and revised the same day (see "Review").
Steps 1 and 2 done; the test level is built, waiting to be played.

## Goal

- Shepard's lines (replies) play spoken audio, with different male and female
  recordings, by the sound-object route that entries already use
  (`docs/plans/2026-11-30-voice-audio.md`, played in game 2026-12-13).
- Any line's audio can differ by Shepard's gender: a recording each, or one for both.
- Then the study's graph carries each line's audio (version 4), replacing the probe's
  `audio`. The study agrees the format before melevel reads it.
- Still no lip sync.

## What is known

From scans of every vanilla `_LOC_INT` package with LEC, 2026-12-13 (scratchpad
`vo-replies/` and `pressure-shepard/`): 2,060 unique conversations, 99 of them on the
sound-object route; 2,279 unique banks.

- **Voiced replies on the sound-object route:** 11, in 6 conversations (such as
  `cat002_air_support_a_dlg`, 674274), all `REPLY_STANDARD`.
    - `VO_<strref>_m_Play` plays a `player_m` stream and `_f_Play` a `player_f` one,
      different recordings in the same AFC. Vanilla gives each line its own streams,
      even two lines with the same recording.
    - The male and female arrays have the same length and the same strref order in
      every conversation (168 of 168 exports).
    - Each reply has `bUnskippable` false, `bNonTextLine` false, and a VO track with its
      strref. None has a camera track.
- **Shepard on the FaceFX route** (8,866 voiced replies): the male set's `FXA_<sr>_M`
  plays `VO_<sr>_m_Play` on a `player_m` stream, the female set's `_F` plays `_f_Play` on
  a `player_f` stream, with no exceptions. 212 replies are voiced for one gender only:
  romance lines, gated by gender.
- **NPC entries:** `_m` and `_f` play one stream (or two same-named copies of it), on
  both routes. Vanilla has no gendered NPC text: every female TLK table holds only
  "Female".
- **Mixers:** Shepard's sounds have their own actor-mixers, one per gender, apart from
  the NPCs': in all 6 conversations above, and in 1,221 of 1,296 banks with player
  audio. Their chain differs from the NPCs' (another effect and RTPC). 983 banks have no
  player audio, `norhen_tali_mr_citsam_a` among them; 13 have one gender only. In 315
  banks the mixer holding most sounds has its own effect (a radio filter), and in 109 it
  is a player mixer.
- **A node's length:** a voiced reply's `InterpLength` is the longer recording plus
  0.537 to 0.549 s, in all 11 sound-object replies. In 8,822 FaceFX replies, 6,668 are
  within 0.45 to 0.65 s of the longer, 3,845 of the male.
- **Order in the arrays:** grouped by speaker index ascending (so Shepard first) in all
  99; within a group, in entry-list order in 64.
- **Lookup by name, inferred:** the executable has `.Audio.` followed by
  `%s%sVO_%d%s_Play`, so the engine likely posts `<package>.Audio.VO_<sr>_<g>_Play`,
  which is where melevel writes its events. Every vanilla event name is in exactly one
  bank. Nothing else in a node points at its audio: the entry and reply structs have no
  audio field, and `BioEvtSysTrackVOElements` holds only the strref.
- **No mixed routes:** no sound-object conversation has a face set.
- **melevel today:** replies get `bNonTextLine` false and always a VO track;
  `bUnskippable` comes from the template's reply (false in Tali's). A reply's length is
  the graph's `seconds`; audio is read and timed for entries only.

## Design

- **Per line,** one recording for both genders, or a male and a female one.
- **What melevel writes,** changed from the entry-only version:
    - streams: `<conversation>_<strref>_m_wav`, and `_f_wav` when a female recording is
      given (even the same file); today's `_wav` is renamed;
    - the bank's two sounds per line take their own sources: the male stream's, and the
      female stream's or the male's;
    - **mixers:** a Shepard line's male sound goes under the template bank's `player_m`
      mixer and its female sound under `player_f`'s, each placed before that mixer and
      modelled on one of its own sounds. An NPC's sounds go under the mixer holding most
      non-player sounds (today's choice, which could pick a player mixer, is fixed). A
      mixer's speaker is read from its sounds' stream names (`en-us,<speaker>,...`).
      Shepard audio is refused when the template has no mixer for a gender;
    - each event's `DurationSeconds` is its own recording's;
    - the node's length is the longer recording plus 0.55 s, for replies as for entries;
    - the arrays in vanilla's order: replies first, then entries grouped by speaker index
      ascending, each group in entry-list order.
- **Refused:** audio on a strref that another node in the build shows (lookup is by
  name, so both would play it); audio on a strref in `externalText` (vanilla's events
  have that name); an event id already in the template's bank.
- **The check** adds each sound's parent mixer.
- **The probe's `audio`** becomes a string (both genders) or `{"male", "female"}`, both
  required, and is allowed on replies. It is the test route until the graph has the
  field. A probe setting `reverseSoundObjects` (conversation level) writes the arrays in
  reverse, for the test only.
- **The graph, version 4,** proposed to the study:
    - every entry and reply has `audio`: null, a path (both genders), or
      `{"male": <path>, "female": <path>}`; paths relative to the graph file;
    - a silent node's audio is null;
    - a WAV (16-bit mono PCM) or a WEM, as the probe takes;
    - a voiced node's length is melevel's, from the audio; its `seconds` is ignored;
    - LE2 graphs may not carry audio (melevel refuses LE2 anyway);
    - where recordings come from is the study's to decide: its scenes have none today,
      and the graph is written into a regenerated folder, so paths must point outside
      it;
    - a Shepard line with one recording for both is allowed; the study may warn, since
      vanilla never shares one unless the line is gated by gender;
    - version 3 still reads, with no audio. The probe's `audio` is then removed, and the
      test graphs move to version 4.
- **Unvoiced lines** in a conversation with audio stay as they are: line 5 of
  `tali-audio` played and ended by itself.

## The in-game test

`tests/graphs/tali-shepard-audio.json` and its probe, in a library mod, played on
`Save_0038` (male) and `Save_0044` (female), with a restart between. Every recording says
its line number and, where gendered, its gender. Test speech from Windows' male and female
voices, made by `tools/make_test_audio.py`.

Conversation A:

1. Tali, one recording for both genders.
2. A wheel of two Shepard replies, both voiced with male and female recordings of
   different lengths. Only the one chosen plays; each is a test of the same kind.
3. Tali, before a reply with no wheel.
4. A Shepard reply with no wheel (the only reply), one recording for both.
5. Tali, before an unvoiced reply.
6. A Shepard reply with no audio.
7. A Tali line with a male and a female recording, the female much longer: the right
   one plays. (Male Shepard then hears a pause after it, since the node is timed by the
   longer.)

Conversation B, in the same level, with `reverseSoundObjects`, on the next talk to Tali
(conditional 9003; A has 9004, and is tried first): three Tali lines, each saying its
number. If the lines play in order, the engine finds events by name; if not, by
position.

## Steps

1. Pressure-test this plan. Done.
2. The writer and check: per-gender WEMs, replies, mixers, the arrays' order, the
   refusals; the probe's new `audio` and `reverseSoundObjects`; unit tests.
3. The test graph built; installed with the user's go-ahead; played as both genders.
4. Propose version 4 to the study; when agreed, read it, retire the probe's `audio`, and
   tell the study.

## Progress

- **Step 2,** 2026-12-13: `app/voice_audio.h` takes a male and an optional female
  recording per line, on entries and replies, picks the template's mixers by its
  streams' speakers, orders and (for the test) reverses the arrays, and refuses the
  strings above; the check follows each sound to its mixer. The probe's `audio` takes
  `{"male", "female"}`; `reverseSoundObjects` is new. `build-conversations` lays out
  both recordings and refuses a string voiced twice in a level.
- **Step 3, built:** `tali-shepard-audio.json` builds with every check passing, undo and
  redo exact, in `le3_graphs_check`. Read from the written file, A's bank has its
  replies' sounds under `player_m` (699543656) and `player_f` (654509828), three each,
  and Tali's eight under her mixer (227804566); B's six are under Tali's.

## Open questions

- Does the engine find a reply's event by name? Conversation B answers it for entries.
- Does a female Shepard get the `_f` array, or the `_f` name from either? With vanilla's
  layout both give the same result, so the design doesn't depend on it.

## Review

A fresh agent tried to falsify the first draft, 2026-12-13, with a scan of every bank's
HIRC (scratchpad `pressure-shepard/`).

- **Broke:**
    - Shepard's sounds under the mixer that holds most sounds: vanilla puts them under
      per-gender player mixers with their own chain, and in 315 templates the busiest
      mixer adds a radio filter. Now under the player mixers; refused without them.
    - The busiest mixer can be a player mixer (109 banks), which would put NPC lines
      under Shepard's today. Now the busiest non-player mixer.
    - A female-only shape `{"male": p, "female": null}` misnames the recording. Now a
      string or both.
    - Test line 5 couldn't fail: its length passes trivially, and a female game playing
      `_m` wasn't told apart. Now every recording names its gender.
- **Added:** refusing a strref shown twice, or in `externalText`; the parent check;
  replies' lengths; a wheel and a no-wheel reply; conversation B on lookup by position;
  the graph's notes on `seconds`, LE2, where recordings come from, and exact keys.
- **Held:** the 11 replies' flags, tracks and lengths; distinct `_m`/`_f` streams;
  per-line streams; one bank per event name; grouping by speaker; the `.Audio.` lookup
  string; melevel's reply flags and VO tracks; `Save_0044` being female.
- **Not checked:** how much the wrong mixer would change the sound; whether 253 banks
  whose player and NPC sounds differ in more than parent and source matter (Tali's
  template's don't).
