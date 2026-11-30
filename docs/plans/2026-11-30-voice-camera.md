# A default camera for voice lines

**Status:** planned 2026-11-30, pressure-tested and revised the same day (see "Review").
Steps 1 to 4 done and played. The cameras work with `stage: copy`. `stage: cameras`
walked Shepard anyway, to a mark vanilla's shots don't expect, and was removed (see
"Progress").

## Goal

- A voice line, spoken by a speaker with no actor in the level
  (`docs/plans/2026-11-29-voice-speakers.md`), shows a good shot with no work from the
  author.
- In game, a voice line with no camera track pointed the camera at the voice's invisible
  actor above the stage, which showed a starfield. A switch to one of the stage's cameras
  (`cam2_1_0`) framed Tali well.
- The study's graphs use `stage: owner`, which binds no stage. Stage cameras need one.

## What is known

From LEC scans of every LE3 package, 2026-11-30 (scratchpad `cams/` and
`pressure-camera/`). Counts take one copy of each file, patches first, and leave out mods
and other languages: 1,490 starts. Inferred claims are marked.

- **A stage's cameras** are bones of its skeletal mesh, listed by name (`nmCameraTag`) in
  `m_aCameraList` on the stage's archetype.
    - Each of the 623 placed stages that starts link has its archetype as an export in
      the level, with its mesh. 4 list no cameras.
    - The placed stage's binary holds overrides of some cameras' settings, keyed by name
      (`BioStage.cs` in LEC). It lists no cameras of its own.
    - Vanilla switch tracks name a camera in the bound stage's list 12,596 times, and one
      not in it 572.
- **Camera names** are `cam<A>_<B>_<C>`, any case, but only roughly meaningful:
    - A is the node framed for 91% of 3,190 cameras (the bone's axis within 27° of it).
      B is nearer the camera than A for 76%.
    - C is a variant, not a distance: it rises with distance in 430 of 681 groups. Some
      are two digits (`cam1_2_21`) or not numbers (`cam2_1_2b`).
    - Tali's stage in engineering stacks Node1, Node2 and Node3 within 70 units.
      `cam2_1_0`, about 1,770 units away, frames the cluster with Tali in it.
- **Nodes are bound on the start.** `SFXSeqAct_StartConversation` has links `Owner`,
  `Stage`, `Node1` up to `Node60`, `Puppet1_1` to `Puppet2_2` and `Extras`.
    - The number of node links equals `m_nbNodes` on every start. Our writer sets
      `m_nbNodes` to 4 whatever the host has (`conversation_writer.cc`).
    - The player is on Node1 on 554 starts. The owner is on Node2 on 343 of the 466 that
      bind both. No start puts the owner or the player on two nodes.
    - The numbers are per stage: Tali's start binds Tali to Node3 and the player to
      Node4. Both of Adams's bind the player to Node1 and Adams to Node2.
    - Binding a node walks an actor to its mark (inferred: the study saw `copy` walk
      Shepard to Node4's mark, and `owner`, binding no node, moved no one).
- **Starts by what they bind:** no stage 815; Stage with Node1 and Node2 466; Stage and
  Node1 121; **Stage and no node 45**; others 43.
    - The 45 are mostly cinematic scenes, but 6 are ordinary dialogues (on Tuchanka, the
      Citadel and Earth). Their lines use the stage's switch cameras heavily, so stage
      cameras work with no node bound. Whether anyone is walked is unknown.
- **What vanilla frames:**
    - Shepard's replies' switch cameras frame node 1 about two times in three; owner
      lines' frame node 2 about half the time.
    - Radio-like voices on stage-bound starts: 175 of 244 lines use a matinee of their
      own (a director track). 52 name a stage camera, always with the player as
      listener; 40 of those frame the listener's node. No vanilla voice line on a
      stage-bound start addresses the owner. The study's do.
- **Vanilla's own shots are usually there:** of 598 stage-bound starts, the conversation
  names a stage camera on the owner's lines for 411, and on Shepard's replies for 467.
  For engineering:
    - Tali: `cam2_1_0` on both, and `cam3_0_4` on 4 of Tali's lines. `Cam4_0_6`, which
      frames Node4 (Shepard), is never used.
    - Adams (`nor_adams_d`): `cam2_1_3` on his lines, `cam1_2_3` and others on replies.
- **Vanilla's node Kismet is in the `_LOC_` package,** beside the conversation: the
  `BioSeqEvt_ConvNode`s and their `InterpData`. Engineering itself has none. melevel
  writes its own conversations' nodes into the level, which plays.
- **The engine picks cameras natively.** `BioCameraBehaviorConversation` has a
  procedural camera, used when no stage camera applies (inferred). `BioStage` has height
  adjustment from the speaker's feet and eyes (`m_bDoHeightAdjustment`, per camera
  `bDisableHeightAdjustment`), which a POI speaker could upset (unverified; vanilla
  voices with height adjustment on float 171 to 4,059 units above their stages).

## Design

- **When:** every entry spoken by a voice speaker gets a switch-camera track, keyed at 0,
  unless the probe gives the node a `switchCamera`. Other lines are unchanged.
- **The stage:** the start's `Stage` link, which must be a `BioStage` placed in the host
  with an exported archetype. Its cameras are the archetype's `m_aCameraList` names.
- **The nodes:** from `startLike`'s start in the host. The player's node is the one
  holding `SeqVar_Player`. Another actor's is the one holding the same variable as
  `Owner`, or a `BioSeqVar_ObjectFindByTag` with their tag (ignoring case).
  `SFXSeqVar_Hench` and the rest resolve to no node.
- **Vanilla's shots:** from `startLike`'s conversation in the template, each line's node
  (`BioSeqEvt_ConvNode` by resource id and node id, in the template, else the host), and
  the first camera of each switch track on its `InterpData`, if it is in the stage's list.
  Ambient lines are skipped.
- **The camera,** for a line spoken to the listener L:
    1. The cameras vanilla's shots use on L's own lines: Shepard's replies when L is the
       player, the owner's entries when L is the owner.
    2. Among them, those whose name frames L's node, if any.
    3. The most used, then the name.
    4. If vanilla gives none: by name, a camera framing L's node; B the other
       principal's node first, then 0, then any; then the lowest numeric C, then the
       name. Then the same for the other principal's node.
    5. Otherwise none.
    - L another speaker: steps 4 and 5 with that speaker's node, if any.
- **Reasons the output gives:** `vanilla` (with the count), `name`, or none for:
  `no stage bound`, `no stage in the level`, `no cameras`, `no camera frames the
  listener`.
- **`m_nbNodes`:** the writer copies it from `startLike`'s start, or leaves it at the
  class default (2) when that start does, so it matches the links it copies, as on every
  vanilla start. It was always 4. Of the study's builds, only Legion's level changes:
  its starts have two node links and no `m_nbNodes`.
- **A new stage mode, `cameras`** (withdrawn after the play test): it bound `Owner` and
  `Stage` only, as 45 vanilla starts do, so that Shepard wouldn't be walked. The study
  agreed, and named it. In game Shepard was walked anyway, to a mark vanilla's shots
  don't expect, so the mode was removed; conversations with voice lines use `copy`.
- **`stage: owner`:** no camera, reason `no stage bound`. Voice lines keep the starfield
  there, until the study moves those conversations to `copy`.
- **The checks:**
    - The start binds what its mode binds of `startLike`'s links, and has its
      `m_nbNodes`.
    - The chosen cameras go to the writer and the check as if probed, so each voice line
      has its switch track. They come from the stage's list.
    - The choice itself is checked by unit tests, not by running the same function
      twice.

## The in-game test

`tests/graphs/tali-camera.json` and its probe, on `Save_0038`: Tali's conversation with
`stage: cameras`, then again with `copy`. Each line but the last is followed by a
Shepard line, untracked.

1. **Tali,** a control. Is Shepard left where he stands?
2. **A voice to Shepard:** `cam2_1_0`, from vanilla (5 of Shepard's replies). What does
   Shepard's reply after it show?
3. **The voice to Tali:** `cam3_0_4`, from vanilla (4 of Tali's lines), a close camera.
4. **Tali on `cam3_0_4`,** through the probe: a real speaker on line 3's shot, to tell
   look-at and height adjustment from the choice.
5. **A second voice to Tali, at floor height** (the probe's location): `cam3_0_4`. Its
   actor stands on the stage, not 200 units up, to isolate height adjustment.
6. **Tali,** untracked, then the end.

- Adams was dropped from the test: his dialogue start sits behind plot conditionals, and
  on this save talking to him likely plays an ambient line. A stage of the usual shape
  (the player on Node1, the owner on Node2) is left untested in game.
- If a shot is wrong, the output names the camera and its reason.

## Steps

1. **The reader:** the stage's cameras, the nodes, and vanilla's shots, in `app`. Unit
   tests on the choice: names and counts in, camera and reason out, Tali's and Adams's
   cases among them.
2. **The writer, `m_nbNodes`, the output and the check.**
3. **The `stage` mode,** after the study agrees.
4. **The test graphs,** built and checked; then installed with the user's go-ahead, and
   played.
5. **Tell the study** the result.

## Progress

- **Steps 1 and 2,** 2026-11-30: `app/voice_camera.h` (the reading and the choice, with
  `test_app_voice_camera`), `app/export_reader.h` (the reading shared with the voices),
  the writer's `m_nbNodes`, the output's `voiceCameras`, and the start check.
    - The first build chose by name: vanilla's nodes weren't found in the level. They're
      in the `_LOC_` package (`docs/debugging.md`).
    - The study's four graphs build as before but Legion's (`m_nbNodes`).
      `tali-two-voice` with `stage: cameras` gets `cam2_1_0` for the voice to Shepard and
      `cam3_0_4` for the one to Tali.
- **Step 3,** 2026-11-30: `stage: cameras` in the spec check, the writer and the check.
- **Step 4:** `tali-camera.json` builds with every check passing, undo and redo exact;
  in `le3_graphs_check`. Committed `eba9393`, installed as `talicam` and played,
  2026-11-30:
    1. Tali: Shepard walked to stand beside Tali at the console. **Binding `Stage`
       alone walks the player**, so the inference behind `cameras` is wrong.
    2. The voice to Shepard: Shepard's reply after it framed Shepard.
    3. The voice to Tali, `cam3_0_4`: an over-the-shoulder shot from behind both,
       framing Shepard, not Tali.
    4. Tali on `cam3_0_4`: the same shot as line 3. The POI speaker isn't the cause; the
       camera frames whoever stands on node 3's side, and Shepard now stands there
       (inferred: unbound, he takes a mark among the stacked Node1 to Node3, not
       Node4, where vanilla's shots expect him).
    5. The floor-height voice: the same shot, but both characters tilt their heads down
       toward it, and Shepard keeps the tilt through his reply. **Listeners look at the
       voice's actor**, so it belongs at head height; at 200 units above the stage
       (line 3) nobody looked up or down noticeably. Height adjustment changed nothing.
    6. Tali, untracked: the dramatic shot with the pipes and the drive core's glow,
       chosen by the game. At the end Shepard was left at the drive core console.
- **The same test with `stage: copy`,** 2026-11-30: the same cameras chosen, every check
  passing (level `fa565e2d9e0409d5`), installed as `talicam` and played:
    1. Tali: a tight shot of Tali. Shepard went to the same spot wherever the
       conversation was started, not to Tali's console (Node4's mark, inferred).
    2. The voice to Shepard, `cam2_1_0`: a wide shot. In his reply, Shepard looks off to
       the left, presumably at the voice's actor.
    3. The voice to Tali, `cam3_0_4`: Tali framed tightly, over Shepard's shoulder, his
       back and head in shot: the shot vanilla uses. Shepard again looks left in his
       reply.
    4. Tali on `cam3_0_4`: the same shot. Shepard looks at her, and faces forward in his
       reply.
    5. The floor-height voice: the same framing, with both looking at the floor.
    6. Tali: a close-up of her head, chosen by the game. The conversation ends with
       Shepard at the drive core, alone.
    - `stage: cameras` was removed, and `tali-camera.json` now uses `copy`.

## Open questions

- Answered in game: `Stage` alone walks the player; listeners look at a POI speaker;
  height adjustment showed no effect.
- Where a voice's actor should stand: listeners turn to look at it, so a voice above
  the stage's centre draws Shepard's eyes off to one side.
- A voice shared by two conversations on different stages has one POI, above the first
  one's stage. The listener looks toward it.
- Starts with no stage (815): no camera, and the voice sits at the origin.
- A stage of the usual shape, such as Adams's, in game.
- Choosing by the camera's geometry (its axis against the node), which would handle names
  that mislead. Every stage's mesh is in its level, so it's possible, but the reader
  doesn't parse skeletal meshes yet.

## Review

A fresh agent tried to falsify the first draft, 2026-11-30, with its own LEC probes over
the game files.

- **Broke:**
    - C as distance: it isn't (430 of 681 groups). The name rule is now only a fallback,
      and it takes the lowest numeric C.
    - `nCameraIntimacy` picking the variant: the spread is the same at every value.
      Dropped.
    - Counts: they included patched duplicates and other languages. Now one copy each:
      45 Stage-only starts, not 89, and links up to Node60, not Node13.
    - Tali's stage: the name rule would have picked `Cam4_0_6` for a voice to Shepard, a
      camera vanilla never uses there; its nodes are stacked. Vanilla's own shots now
      come first, which give `cam2_1_0`.
    - `m_nbNodes`: the writer's fixed 4 disagrees with the links it copies on hosts such
      as Adams's (2). It now copies the host's.
- **Held:** cameras in the archetype's list as exported bones; A as the framed node for
  most cameras; nodes from the start's links; engineering's bindings; Adams's expected
  cameras, by geometry; switch cameras working on Stage-only starts.
- **Changed in the test:** separate voice tags per conversation; controls for height
  (a POI at stage height) and look-at (a real speaker on the same shot); watching
  Shepard's untracked reply and, in `stage` mode, whether he's walked.
- **Not checked:** whether `Stage` alone walks anyone; height adjustment and look-at with
  a POI speaker; where Tali stands unwalked; which of engineering's three copies the game
  mounts (the tests have always used `DLC_EXP_Pack001`'s, and it played).
- **Not taken:** choosing by geometry, for now (see "Open questions").
