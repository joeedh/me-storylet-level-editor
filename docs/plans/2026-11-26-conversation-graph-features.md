# Conversation graphs: checks, several starts, silent nodes

**Status:** planned 2026-11-26, pressure-tested and revised the same day (see "Review").
Done 2026-11-26: `melevel build-conversations` builds the graphs, every check passes, and
the feature graph plays correctly in game (step 6).

## Goal

melevel builds the study's `conversation-graph.json` (schema version 2, study
`src/storylet/compile/convgraph.ts`), which holds more than the version 1 spec:

- **Checks on nodes:** a line's `if:`, and a choice's `requires`, on its reply.
- **A starting list** of more than one entry, tried in order.
- **Silent nodes:** entries with no line, and auto-continue replies with no text.
- **Several conversations in one level,** each level built once.

The user's decision (2026-11-26): these come next, after milestone 1.

## Context

- **The graph is the input.** The study's design (`docs/plans/2026-11-25-scene-format.md`,
  and the header of `convgraph.ts`) makes the graph the writer's input. `compile` writes a
  version 1 spec only when the graph fits one; otherwise it says the graph needs this
  tool. So the new features are read from the graph, not added to the spec.
- **The graph isn't on disk yet.** The study's step 8 writes the file and freezes the
  schema; its types and its reader (`readGraphFile`, `graphProblems`) exist now. This
  plan follows those, and sends the study what it needs before step 8 (step 1 below).
- **Spec version 1 is unchanged.** `add-conversation` and its four
  `le3_conversation_matches_builder` cases stay as they are.
- **No reference builder.** `add-conversation` in `me-gamedata-export` gets no new
  features, so nothing builds these with LEC to compare against. What stands in:
    - vanilla's shapes, measured below;
    - the writer's checks, extended;
    - a graph that fits version 1, built both ways, which must give the same level;
    - play in game, with PlotHarness.
- **Agreed with the study session** (2026-11-26):
    - a silent node has no ConvNode and no InterpData;
    - its `srText` is an id no TLK holds, which the graph supplies (`silent`);
    - a conditional check passes argument -1, since the study refuses conditions that
      take one.

## Vanilla's shapes

Measured in the two template packages (`BioD_Nor_405Engineering_LOC_INT`,
`BioD_Nor_204Gth_LOC_INT`: 27 conversations, 838 entries); the review re-measured each
count. Game-wide counts are from the study's LE3 export (2,239 conversations, 49,523
entries).

- **`aSpeakerList`:**
    - every starting-list entry has a non-empty one, 116 of 116; `[-1]` alone in 69;
    - no other entry has one, 722 of 722.
    - So each start gets `[-1]` (owner only), not just entry 0.
- **Checks:**
    - **A bool check:** `nConditionalFunc` the bool, `nConditionalParam` 1 or 0,
      `bFireConditional` false. 72 entries (62 with 1, 10 with 0) and 1 reply. That the
      param is the value the bool must have fits the data and the exporter's reading,
      but isn't confirmed by LEX; the in-game test covers both values.
    - **A conditional:** `nConditionalFunc` the id, `bFireConditional` true; the param
      is -1 in 160 entries and 11 replies, and something else in 69 entries.
    - Unchecked: func -1, param -1, `bFireConditional` true, as the writer does now.
- **Starting lists:**
    - in all 2,239 LE3 lists, starts are ascending and the first is entry 0;
    - the last start is unchecked in 26 of the 27 template lists. Checked-first is not
      universal: 6 template lists have more than one unchecked start, and across LE3,
      425 lists end on a checked start (389 have no unchecked start at all, barks among
      them).
- **Nodes without Kismet:**
    - none of the 509 `REPLY_AUTOCONTINUE` replies has a ConvNode; all 136
      `REPLY_STANDARD` replies have one. The builder gives every node one.
    - 134 template entries have no ConvNode; all 134 are `bSkippable` true (as are all
      704 with one). 33 of them run a transition.
    - The study's count over 20 LOC packages: 1,740 of 7,272 entries have a string id no
      TLK holds; 1,505 of those have no ConvNode.
    - No entry has `srText` -1 or 0, in 49,523.

## Reading the graph

`app/conversation_graph.h` reads the file into the writer's model, which grows from
`ConversationSpec`.

- **As the study's reader does:** unknown keys refused, every key required, null for
  none. So `text: null` is a silent node, and a missing `text` is an error.
- **`version`** must be 2.
- **What this plan builds, and refuses otherwise:**
    - `game` "le3";
    - `speakers` empty: entries spoken by the owner (-1) to Shepard (-2). Speakers come
      with the speaker work;
    - reply types `REPLY_STANDARD` and `REPLY_AUTOCONTINUE`. The study never produces
      `REPLY_DIALOGEND`.
- **Starts:**
    - not empty, each an entry index, ascending with no repeats, as in vanilla;
    - the last unchecked. The start sets `played` before it starts the conversation, so
      if every start's check failed, the storylet would be used up and nothing would
      play.
- **Checks:** `{bool, value}` or `{conditional}`, ids not negative.
- **Silent nodes** (`text` null):
    - entries, and `REPLY_AUTOCONTINUE` replies. A silent `REPLY_STANDARD` is refused:
      vanilla has none without a ConvNode;
    - no `sets` or `transition`, as the graph requires. Vanilla does run transitions
      from nodes without Kismet (33 template entries), since the struct carries them, so
      this is the graph's restriction, not the game's;
    - `seconds` 0, which the graph always writes;
    - a silent entry is skippable. Vanilla's all are, and the only in-game sight of one
      (study `debugging.md`, the 7b probe) was skippable. The graph writes `skippable`
      false today; the study is asked to write true for silent entries (step 1);
    - the conversation's `silent` id is given, positive, and not any node's `text`. It may
      equal a paraphrase, as the study uses it for no-wheel paraphrases. Today `silent`
      isn't in the graph, and is allocated only for a no-wheel paraphrase; the study is
      asked to add it and allocate it whenever a node is silent (step 1).
    - at least one spoken node.
- **Diagnostics,** when given, are all three bools, as the graph types them.
- **Strings:** ids positive and unique; `female` null. Every node's `text` has one, and
  every paraphrase but `silent`; `silent` has none.

## Writer changes

- **Several conversations per level.** `writeConversation` runs once per conversation
  in the file's order, each on the level the previous one produced; the level is
  written once.
    - Two starts in one sequence chain: the second splices onto the first's check
      (`after` on the same output, or `beforeStart` before the same start).
    - The checks below run once per conversation on its own intermediate level, then the
      host comparison once on the final level, allowing the union of the changes.
- **`m_StartingList`** from `starts`; **`aSpeakerList`** `[-1]` on each start, `[]`
  elsewhere. Version 1 has only entry 0 as a start, so its output is unchanged.
- **The node's check, then its transition,** in place of `ClearPlot`'s fixed values:
    - unchecked: func -1, param -1, `bFireConditional` true;
    - bool: func the bool, param 1 or 0, `bFireConditional` false;
    - conditional: func the id, param -1, `bFireConditional` true.
- **Silent nodes** skip `addNode`; their struct has `srText` the `silent` id.
- **Not** in this plan: speakers, gendered text, voice.

## Checks

`checkConversation` grows to match:

- `m_StartingList` equals `starts`; each start's `aSpeakerList` is `[-1]`, every other
  entry's empty.
- Each node's check fields, as above.
- Silent nodes have no ConvNode; the counts of ConvNode, Interp, InterpData and
  EndCurrentConvNode in the node sequence each equal the number of spoken nodes.

## The command

`melevel build-conversations <conversation-graph.json> <output folder> [--game <LE3
dir>]`:

- for each level: load its host once, write each conversation, write the level to
  `<output folder>/<host file name>`, read it back and check it;
- one JSON document; any failed check gives `"ok": false` and exit 1, as
  `add-conversation`.

## Steps

1. **Ask the study** for, before its step 8 freezes the schema:
    - a `silent` field on each conversation, allocated whenever any node is silent;
    - `skippable` true on silent entries;
    - confirmation that a version 2 file is the input it means to hand over.
   Record the answers here.

   **Answered 2026-11-26** by the study session: yes to all three, in its step 8.
    - The version 2 file is the input, with `convgraph.ts`'s shapes as of `d8b956d`, plus
      `silent` (null when no node is silent) and skippable silent entries. Its step 7
      (gendered text, `22a54b3`) changes no graph shape.
    - `silent` is allocated after all of a scene's strings, so it is never a node's text.
      It is the no-wheel paraphrase, which also links to every auto-continue reply.
    - The lowering always ends a starting list on an unchecked entry, and adds starts in
      ascending order, so the reader's start rules hold for everything it produces.
    - **Strings:** at the study's suggestion, each conversation also carries its strings,
      `strings: [{id, text, female}]`, for a later TLK writer. The reader checks them
      (below) and refuses a gendered string for now, as `compile` does.
2. **The graph reader,** with a unit test covering each refusal above, on hand-written
   graphs.
3. **The writer, its checks and the command.** Check:
    - the four builder cases still pass;
    - **the fit test:** each builder case's graph (a hand-written version 2 file holding
      what the version 1 spec does) builds a level byte-equal to the one
      `melevel add-conversation` builds from the spec;
    - two conversations on one level: both pass their checks, and the level its host
      comparison;
    - graphs using each new feature pass the writer's checks.
4. **Tamper tests,** done by hand as in step 7 of milestone 1: change one line of the
   writer per check (for example a start's `aSpeakerList`, a check's param, a silent
   node given a ConvNode), rebuild, and the check must fail; then restore it.
5. **Tests:** `tools/check_graphs.py` and a ctest `le3_graphs_check`, registered like the
   other game-file tests (only with `MELEVEL_LE3_DIR` set). Graphs live in
   `tests/graphs/`; they hold no game data. The fit test needs the builder cases'
   baselines, as now.
6. **In game,** on Tali's save, with a test graph. Installing it needs the user's
   go-ahead, and the user plays it. The graph's `played` is 30003 (talitalks'), so that
   conditional 9001 is false once the conversation has started. Before each re-run,
   clear `played` and the test's bools with `plot set`. It covers:
    - two starts: the first checked by a bool not set, so the second plays; then set,
      so the first plays;
    - bool checks with `value` true and with `value` false;
    - a reply needing a bool, shown or hidden on the wheel;
    - an entry checked by 9001, false at that point, so its unchecked sibling plays;
    - a Shepard line with `if:`: a checked no-wheel standard reply, then an
      auto-continue sibling (vanilla has this shape 206 times);
    - a silent entry between two auto-continue replies, a silent start leading to a
      Shepard line, and a silent entry carrying the wheel.
    - PlotHarness logs which node bools fire; the plan records them.

### Played, 2026-11-26 (step 6)

- **Mod:** library mod `talifeatures`, the step 9 Tali mod with only its level replaced,
  by `tests/graphs/tali-features.json`'s (`0dc6e509`). The user played it on Tali's save;
  PlotHarness logged each run, split by `plot mark`.
- **Setting bools needed a save of its own.** In `Save_0038` the bool table ends at
  25,120, below every test bool, and PlotHarness refuses to grow it (`docs/debugging.md`).
  After one play the game had grown it to 30,048; the user saved there, and each run
  loaded that save and cleared the played and test bools first.
- **Runs,** each matching the graph in the user's view and in the log, every line on
  screen for its `seconds`:
    - **A,** no bools: the checked start skipped; the silent start and Shepard's line;
      one passing reply, played without a wheel; "With a window", a check for false
      passing.
    - **A2,** 30042: the same silent entry's wheel, with both choices. Then the
      conditional entry skipped for its sibling, Shepard's checked line skipped, and two
      pass-throughs and a silent entry with no pause.
    - **B,** 30040, 30041 and 30042: both starts passing, and the first played; a spoken
      wheel with both choices; a check for false failing, so its sibling played.
    - **D,** 30040, 30042 and 30043: Shepard's checked line playing.
    - **C,** 30040: a spoken wheel with one passing reply.
- **Found: a wheel with one passing reply doesn't show,** on silent and spoken entries
  alike (runs A and C, against A2). A game rule, not a writer problem; recorded in
  `docs/debugging.md`. The study tells authors (its `schema-evolution.md`, `15483f4`).
- **Two conversations on one level,** played 2026-11-26: the study's change set
  `tali-two` (study `ce985bc`), two conversations after 847 False in Tali's sequence.
    - Built end to end: the study's compile, the exporter's `compile --write-cnd` (with
      `--allow-modded`, since our DLC mods were installed) and `add-strings`, then
      `build-conversations` (`5067c18e`), in library mod `talitwo`. It reuses the
      talitalks folder, whose Internal Name TLK ID (61250200) is above the strings, as
      the study's README requires.
    - On `Save_0038`, as expected: first 9003 passed and the first conversation played to
      its `Out`; at the next check 9003 failed and 9004 passed, so the second played;
      after that both failed.

### Done, 2026-11-26

- **The reader** (`app/conversation_graph.h`) reads the study's shapes plus `silent` and
  `strings`. The rules it shares with the spec reader are `checkConversationSpec`; the
  field reader both use is `app/json_fields.h`. `test_app_conversation_graph` covers each
  refusal above, and that two conversations in a level need distinct packages, resource
  ids and conditionals.
- **The writer:** starts, a start's `aSpeakerList`, checks, and no Kismet for silent
  nodes. A version 1 spec's level is unchanged: both real cases still build the levels
  played in step 9 of milestone 1 (`97b93e5b`, `a10865f2`), and the four builder cases
  still pass.
- **The command,** `melevel build-conversations`: each conversation is checked on the
  level as it stood after it, before a later one splices in front of its start. Then:
    - the level, read back, must equal the one in memory;
    - each change to the host must be one some conversation makes;
    - undo and redo must be exact.
- **Graphs,** in `tests/graphs/`, run by `tools/check_graphs.py` (ctest
  `le3_graphs_check`):
    - **fit tests:** `talitalks.json` and `legion-ceasefire.json`, the real cases as
      graphs, build levels byte-equal to their specs';
    - `tali-features.json`, the step 6 graph: 10 entries and 7 replies, 5 of them
      silent. 125 exports: each of the 12 spoken nodes' objects and bools, the start
      branch and the diagnostics, and nothing for the silent nodes;
    - `tali-two.json` and `legion-two.json`: a second conversation on each level, after
      the same check and before the same start.
    - The test graphs were made with a one-off script from the real cases' specs and the
      study's `tlk-strings.xml`; they hold the mod's text, no game data.
    - **Against the study's own output** (study `b1a6aa1`, its step 8): `storylet compile`
      of `talitalks` and `legion-ceasefire`, run with `-o` into our `build/`, writes graph
      files identical to the fit tests' `tests/graphs/` files. Built, they give the same
      levels, and every check passes.
- **Tamper tests,** each one line of the writer changed, rebuilt and restored, on
  `tali-features.json`. Each was caught:
    - only entry 0's `aSpeakerList` set: "entry 9001801: speakers";
    - a bool check's param inverted: 3 nodes' checks;
    - a silent entry given Kismet: the object counts, and "is silent but has a ConvNode";
    - the starting list cut to its first entry: "the starting list";
    - a conditional written with `bFireConditional` false: "entry 9001806: check".
- **Found, then settled: which of two starts at one splice is tried first.**
    - As first built, an `after` splice went in front of the ones already there
      (847 False → 9005 → 9001), and a `beforeStart` splice behind (9002 → 9006 → the
      start). So when both conditionals passed, the later conversation won in one mode
      and the earlier in the other.
    - **The study's decision:** the earlier in the file wins, in both modes. The engine
      breaks ties by content order, and the author sets the order of a change set's
      `conversations:`. Its compile doesn't stop two conversations at one splice from
      both passing.
    - **Now:** `build-conversations` writes `beforeStart` conversations in file order,
      then `after` ones in reverse. Tali's chain is 847 False → 9001 → 9005.
    - **A new check,** `checkSplicePriority`: where two conversations splice at the same
      place, the later one's check must be reached from the earlier one's `False`.
      Building in plain file order fails it: "talitalks_D splices in where talisecond_D
      does, but isn't tried first".

## Open questions


- **Speakers on starts:** vanilla's longer lists (`[-1, 0]` and the like) name extra
  speakers. They come with the speaker work.
- **One `silent` id per conversation:** vanilla never repeats a silent node's text id
  within a conversation. Whether sharing one matters is unknown; the in-game test has
  several silent nodes sharing it.
- **Which start the game picks:** settled in game: with both starts passing, the first
  played (run B).

## Review

Pressure test, 2026-11-26: a fresh subagent was given the first draft and the code, and
tried to falsify it. Each finding, and how the plan changed:

- **The plan extended the version 1 spec, but the study makes the graph file the input**
  (grouped by host level, a spec only when the graph fits). Confirmed in the study's
  plan and `convgraph.ts`. The plan now reads the graph, builds several conversations per
  level, and leaves version 1 alone. Step 1 asks the study to confirm.
- **`silent` isn't in the graph,** and is allocated only for no-wheel paraphrases, so a
  silent start could come with no id. Step 1 asks the study to add it and always
  allocate it; the reader refuses a silent node without it.
- **Silent nodes were underspecified:**
    - `seconds`: 0 is accepted;
    - missing `text` and `text: null` are now different (every key required);
    - silent `REPLY_STANDARD` is refused;
    - `REPLY_DIALOGEND` is refused (the study never makes one);
    - the `silent` id must be positive and not any node's text.
- **Silent entries in vanilla are all skippable;** an unskippable one was never seen. The
  plan now requires skippable, and step 1 asks the study for it.
- **"A silent node can't run a transition" is the graph's rule, not the game's:**
  vanilla has 33 such entries. Kept as a restriction, and labelled as one.
- **Starting lists:** an unsorted list, one with no unchecked last start, and an empty
  list were undefined. All three are refused. The claim that vanilla's lists are
  checked-first then one unchecked broke (6 of 27 templates, many across LE3); the plan
  no longer says it, and keeps only the rule it needs.
- **Negative check ids** would read as unchecked in game but as a check in the checks:
  refused.
- **The in-game test was missing** `value: false`, the Shepard-line `if:` shape, a silent
  entry with the wheel, clearing bools between runs, and the dependence on `played`
  30003. All added.
- **The C# builder ignores unknown keys,** so a version 2 spec would have built wrong
  there without error. Moot now: version 2 is a different file the builder never reads.
- **Checks and tests:** stray Interps for silent nodes, an all-silent conversation, the
  check script's required `like`, the ctest's gating and how tamper tests are done were
  unspecified. Now: counts of every node object, at least one spoken node, a separate
  script and ctest, gated like the others, and tamper tests by hand.

What survived: every vanilla count the plan relies on (re-measured); version 1 output
unchanged by the new code paths; `checkHostChanges` unaffected; the `check` and `starts`
shapes equal to the graph's.

Not checked by anyone: how the game treats a shared `silent` id, which start it picks
when several pass, and the female-text fallback (out of scope). The study's silent-entry
counts sum to 3 fewer than its total.
