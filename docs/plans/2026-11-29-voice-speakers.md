# Voice speakers

**Status:** planned 2026-11-29, pressure-tested and revised the same day (see "Review").
Steps 1 to 5 done; voices played in game on 2026-11-30 (see "In game"). Next is a
default camera for voice lines.

## Goal

A conversation can have a speaker with no actor in the level: a voice on the radio or in
Shepard's head, the study's `voice` binding. The study asked for it, and the user chose it
next on 2026-11-29. Today the spec check refuses `voice`, so the study's scenes fall back
to vanilla tags through `existing`.

## What is known

From a research agent's LEC probe over the LE3 game files, 2026-11-29, and the pressure
test's. Their probes, scans and analyses are in the session scratchpad (`voice/`,
`pressure-voice/`). Inferred claims are marked.

- **The game finds a speaker by tag** among the loaded actors, and a line whose speaker
  isn't found is dropped, ending the conversation (`docs/debugging.md`).
- **Vanilla voices are placed actors:** an invisible `SFXPointOfInterest` with the
  speaker's tag. No vanilla level spawns one. Kismet can't either: the class is
  `bNoDelete` (inferred from UE3), and only `SFXSeqAct_AIFactory2` tags what it spawns,
  which are pawns.
- **The subtitle's name is the actor's,** `SFXSelectionModule.m_srGameName`, a string id
  on the POI's `SFXSimpleUseModule` (inferred: the subtitle code is native).
    - `radio_edi`'s module in engineering names 188353, "EDI", which the game showed.
      Adams's archetype names "Engineer Adams", which it also showed.
    - Each level names its own: `radio_edi` has 12 distinct ids across vanilla, all
      "EDI". So no table is keyed by tag, and a mod's TLK can hold the name.
    - The dream voices (`dream_ashley`, `dream_kaidan`) are POIs named "Whispers".
    - What a POI with no name shows is unknown. 93 vanilla speaker POIs have none, mostly
      announcers.
- **A vanilla POI,** of 1,985:
    - class `SFXGame.SFXPointOfInterest`, outer `PersistentLevel`, archetype 0, name
      `SFXPointOfInterest_N`;
    - object flags `0x0207000100000000` (all 1,985), export flags 0;
    - its data: a 26-byte state frame (Node and StateNode, both the class; ProbeMask, 8
      bytes of ones; LatentAction, a ushort; a state stack count of 0; Offset -1), then
      the NetIndex, then the properties, and nothing after. LatentAction is 0 on only 49;
      the rest hold what look like uninitialised bytes, and LEC writes 0;
    - properties: `Modules`, `location` and `Tag` on 1,123; `DrawScale` does nothing;
    - one module: an `SFXSimpleUseModule` named `tempSelectionModule`, outer the POI,
      archetype the import `SFXGame.Default__SFXPointOfInterest.tempSelectionModule`.
      Its flags are `0x0007000100000000` (1,498) or the same without Transactional
      (498). Its data is a NetIndex and the properties: `m_srGameName`, and
      `m_bTargetable` false on 670 of 706 speaker POIs (the default is true, which would
      let the player target it).
- **The level's actor list:**
    - The `Level` export's binary starts with `Self`, then `Actors`: a count and export
      indices. Engineering's Level has NetIndex 250, no properties, Self 430 and 33
      actors.
    - Every actor whose outer is the level is in it, across all 2,248 vanilla levels. The
      list isn't sorted.
    - Nothing else in the Level refers to POIs: the nav, cover and pylon lists and
      `CrossLevelActors` hold only navigation and cover points. `Level` holds no file
      offsets (`ue3/offsets.cc`).
    - Adding an actor is appending its index and adding 1 to the count. LEC does exactly
      that (`PackageExtensions.AddToLevelActorsIfNotThere`).
    - The pressure test had LEC add a POI to engineering this way. `melevel replay`
      found one name, two exports and the Level's data replaced, and undid and redid all
      of it exactly.
- **NetIndex:**
    - Every vanilla POI and module has one. The level's objects number 0 to 634, and the
      count is stored twice: in the header and in the level package's export entry.
    - LEX's Level Editor gives new actors -1, which UE3 registers nowhere, so it can't
      collide. That this works in LE3 is unchecked.
    - melevel already gives its Kismet objects 0, which collides with a vanilla object's,
      and those levels play.
- **Tags needn't be unique:** `radio_edi` POIs are in 42 levels, 11 of them Normandy
  sublevels that load together, and 78 vanilla levels hold one POI tag twice. A voice tag
  that another loaded actor also has would resolve to either.
- **Stages:**
    - Of 1,489 vanilla starts, 623 link a `BioStage` placed in their own level. 814 link
      nothing, 40 find one by tag in another sublevel, and 12 link a null object.
    - Engineering's Tali start links `BioStage_1`, at (-30, 7158, -1520).
- **The camera:**
    - Our nodes have no camera track, so the camera looks at the speaker's actor
      (inferred). EDI's POI is about 1,580 units from Tali's stage, and showed a
      starfield.
    - Vanilla places voice POIs near their stage: 40 to 1,000 units across and 75 to 300
      up, like a ceiling speaker.
    - 130 of 147 vanilla non-ambient voice lines have camera work: a director cut to a
      matinee camera, or a `BioEvtSysTrackSwitchCamera` key naming one of the stage's
      cameras. The other 17 have only the VO track.
    - A switch-camera track is in the node's "Conversation" group: `m_aTrackKeys`
      `{KeyName "Camera", fTime}`, paired with `m_aCameras` `{nmStageSpecificCam,
      bForceCrossingLineOfAction, bUseForNextCamera}`. Most keys are at 0 with
      `bUseForNextCamera` false.
    - Named stage cameras need a bound stage: starts with no Stage link almost never
      carry them (4 of 572), and starts with one usually do (503 of 619).

## Design

- **The graph,** version 3:
    - A speaker gains `name`: a string id from the graph's strings, or null.
    - Only a `voice` speaker may have a name, which the subtitle shows. Other speakers'
      actors carry theirs.
    - The reader takes version 2 (no `name`) and version 3 (`name` on every speaker), so
      older graphs still read. The study agrees the change before it lands.
    - It refuses a name with no string. A game TLK's name, such as EDI's, needs the study
      to give the text as a string of its own.
- **The spec check** accepts `voice`, and keeps its other rules: tags non-empty and unique
  ignoring case, and each speaker used. A voice tag may not also be an `existing` or
  `party` tag anywhere in the graph.
- **Face sets:** a voice has no face, so its slot reuses the owner's face sets (slot 1),
  unless the template package names some for its tag. That this is harmless is inferred:
  a POI has nothing to animate.
- **The level pass:** `build-conversations` adds the voice actors once per level, before
  its conversations, from every voice speaker in the level's conversations.
    - It refuses a tag the host already gives an actor (ignoring case), and two
      conversations in the level giving one tag different names or locations.
    - Each conversation's writer then finds the POI as it would an `existing` speaker.
    - `add-conversation`'s older specs can't have voice speakers.
- **The POI:**
    - as vanilla's, with properties `Modules`, `location` and `Tag`, the tag through
      `nameRef`, as the speaker list's;
    - LatentAction 0, NetIndex -1, flags `0x0207000100000000`;
    - the imports added when the host lacks them: `SFXGame.SFXPointOfInterest`,
      `SFXGame.SFXSimpleUseModule`, `SFXGame.Default__SFXPointOfInterest`, and its
      `tempSelectionModule`.
- **The module:** `tempSelectionModule`, with `m_srGameName` (when named) and
  `m_bTargetable` false, NetIndex -1, flags `0x0007000100000000`.
- **The location:**
    - by default, 200 units above the `BioStage` on the host `startLike` start's Stage
      link, when that is a placed actor in the host;
    - otherwise the level's origin, reported in the output as `placed: "origin"`, since
      the graph has no coordinates;
    - a probe's `location` overrides either.
- **The actor list:** every new POI's index is appended to `PersistentLevel`'s `Actors`,
  in one edit of the Level export.
- **`ue3`:**
    - `PackageBuilder::addExport` takes what goes before the properties: a NetIndex, and
      an optional state frame.
    - A new builder call edits a host export's binary after its properties, through a
      function given the bytes; several calls on one export compose. It's refused on an
      export whose properties are also edited.
    - `ue3/level.h` reads `Level`'s `Self` and `Actors` and appends actors. Only the start
      of the binary is read, and the rest stays as it was.
    - The edits are additions and a data replacement. `build-conversations` already
      undoes and redoes every command and compares the result, which covers them.
      `le3_edits_replay` replays fixed baselines, and isn't extended.
    - The NetIndex fallback would change the header and an export entry, which no edit
      can do yet. It would need edit types of its own.
- **The checks:**
    - `checkHostChanges` accepts the Level export changing only by actors appended to
      `Actors`, each a new POI.
    - `checkConversation`: for each voice speaker, exactly one actor in `Actors` with the
      tag, a POI, with its module's name and `m_bTargetable` false.
- **The probe** gains:
    - a speaker's `location`;
    - a node's `switchCamera`: a stage camera's name, keyed at 0 with `bUseForNextCamera`
      false, on a `BioEvtSysTrackSwitchCamera` track in the node's "Conversation" group.

## The in-game test

`tests/graphs/tali-voice.json`, in library mod `talivoice`, on `Save_0038`.

- It uses `stage: copy`, so Tali's stage is bound and its named cameras can work.
  Earlier tests used `owner`, so line 1 is the control for any change that makes.
- The diagnostics bools are on.
- Each line but the last is followed by a Shepard line.

1. **Tali:** an ordinary line, as a control.
2. **`melevel_voice`,** named "Melevel Voice", 200 units above Tali's stage: does the line
   play, what name shows, and where does the camera go?
3. **`melevel_voice`** with `switchCamera` `cam2_1_0`, a camera Tali's stage uses for
   Shepard: does the camera stay on the stage?
4. **`melevel_unnamed`,** a voice with no name, at the same place: what does its subtitle
   show? Its location is the default, so the probe's `locations` isn't tried in game.
5. **Tali,** last.

- If line 2 never shows and the conversation ends there, the POI wasn't found.
    - The causes could be NetIndex -1, the actor list, the state frame or the module.
    - The next step is a level where LEC added the POI (the pressure test's
      `eng-voice.pcc`), with the same conversation, to separate melevel's bytes from the
      approach.
- The result decides the default camera: if line 3's is the better shot, the writer gives
  voice lines a stage camera by default, when the start has a stage.

### In game

Played by the user on 2026-11-30, as a male Shepard. All five lines played, in order.

- **Line 2:** the game found the POI by tag, so NetIndex -1, the appended actor and the
  state frame all work. The subtitle showed "Melevel Voice", the module's
  `m_srGameName`. The camera showed a starfield: with no camera track, it points at the
  speaker, which floats 200 units above the stage.
- **Line 3:** the `cam2_1_0` switch framed Tali dramatically, with pipes in the
  foreground. It is clearly the better shot.
- **Line 4:** the unnamed voice's subtitle showed its tag, `melevel_unnamed`.
- **Lines 1 and 5:** no change from earlier tests, so binding the stage changed nothing
  visible.

So a voice line needs a stage camera by default; the POI's place matters only when no
camera is given. A voice with no name shows its tag, so authors should always name one.

## Steps

1. **`ue3`:** the builder's state frame, NetIndex and binary edit; `ue3/level.h`; unit
   tests on hand-made packages.
2. **The graph's `name`,** version 3, after agreeing it with the study; the spec check's
   `voice`; face sets.
3. **The level pass, the POIs and actor list,** the checks, and the probe's settings.
   `le3_graphs_check` builds the voice graph.
4. **The test mod,** installed with the user's go-ahead, and played.
5. **Tell the study,** with the camera's result.

## Progress

- **Step 1,** 2026-11-29: `ExportPrefix` and `PackageBuilder::editBinary`, and
  `ue3/level.h` with `test_ue3_level`. The builder needs the game's schemas, so its new
  paths are tested by the graph check, not by a unit test.
- **Step 2,** 2026-11-29: the study agreed version 3, and will name every voice, sharing
  one string id when two conversations share a voice. A voice with no face sets in the
  template takes the owner's.
- **Step 3,** 2026-11-29: `app/voice_speakers.h`, the level pass in
  `build-conversations`, the checks, and the probe's `locations` and `switchCamera`.
    - `tali-voice.json` builds with every check passing, undo and redo exact. Both voices
      sit 200 units above Tali's stage, at (-30, 7158, -1320).
    - LEC reads the level: 35 actors, both POIs among them, in vanilla's shape, and the
      Level binary writes back byte-equal.
    - The switch-camera check found a bug in `nameRef`: a name ending in two numbers lost
      one (`docs/debugging.md`). Fixed; no other output changed.
- **Step 4,** 2026-11-30: committed (`2b7d7bd`), installed as `talivoice` and played
  (see "In game").
- **Step 5,** 2026-11-30: the study was told melevel reads version 3, and the camera
  result.

## Open questions

- Which stage camera a voice line takes by default, and how to choose it for any stage.
  Line 3 used `cam2_1_0`, one of the cameras Tali's stage uses for Shepard, chosen by
  hand.
- Where to put a voice when the start has no stage, which is most vanilla starts.
- A voice tag that an actor spawned elsewhere also has resolves to either. The study
  prefixes its tags, and nothing here can see every spawn.
- LE2: its POIs and speaker lists differ (`BioDialogSpeaker`), and LE2 conversations
  aren't built yet.

## Review

Pressure test, 2026-11-29: a fresh subagent was given the plan and the code, and tried to
falsify it. Each finding, and how the plan changed:

- **Face sets broke the writer:** every speaker needs `FXA_<conv>_<tag>` face sets, which
  a new tag lacks. A voice reuses the owner's.
- **The state frame was 4 bytes off:** it is 26 bytes, then the NetIndex, as LEX and our
  reader have it. Fixed.
- **LatentAction is rarely 0 in vanilla.** We write 0, as LEC does, and check nothing
  about it.
- **The default location failed on most hosts:** only 623 of 1,489 starts link a stage
  in their level. The fallback is the origin, reported, instead of a refusal.
- **Line 3 couldn't answer with `stage: owner`,** which binds no stage. The test uses
  `copy`.
- **One POI per tag didn't fit the per-conversation writer:** the second conversation
  would find the first's POI and refuse. A level pass adds them first, and the writer
  treats them as existing speakers. Per-conversation probe locations must agree.
- **`checkHostChanges` would have failed the build** on the Level export. It now accepts
  appended actors only.
- **The NetIndex fallback can't be represented:** recorded as needing new edit types.
- **A graph key without a version change breaks the strict readers.** Version 3, with 2
  still read.
- **Names from the game's TLK** are ruled out; the study gives the text.
- **Tag collisions outside the host** can't all be seen. A voice tag may not be another
  speaker's tag in the graph; the rest is open.
- **`le3_edits_replay` replays fixed baselines,** so the plan relies on
  `build-conversations`' own undo and redo instead.
- **The imports** are listed, and the actor-list edit takes several actors at once.
- **The module's flags** vary only in Transactional.
- **`docs/conversation-speakers.md` said Kismet can tag actors;** only
  `SFXSeqAct_AIFactory2` can, for pawns. Corrected.
- **If line 2 fails, the cause is unclear.** The next step after a failure is LEC's
  level.

What survived:
- the Level layout, `Self` then `Actors`, on real bytes and in LEC's serializer, with
  nothing else referring to POIs;
- appending, in our edit model: LEC added a POI to engineering, and `melevel replay` undid
  and redid it exactly, with `compare` reporting only the two exports and the Level;
- the POI's and module's shape, over 2,107 POIs;
- NetIndex -1 as low risk;
- the test level's stage;
- the switch-camera key format;
- the name from the module, which line 2 tells apart from a table;
- a missing speaker dropping its line.

Not checked by anyone:
- anything in game;
- whether UE3 sorts the actor list at run time;
- some of the research's counts (706 speaker POIs, 93 unnamed, the placement ranges);
- whether saves or streaming rely on a placed actor's NetIndex.
