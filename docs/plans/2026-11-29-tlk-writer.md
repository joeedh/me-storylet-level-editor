# A TLK writer, for gendered text

**Status:** planned 2026-11-29, pressure-tested and revised the same day (see "Review").
Done, 2026-11-29: both Shepards played the test correctly, and the study was told.

## Goal

melevel writes a mod's strings itself, male and female, so that a line can read
differently for a male and a female Shepard. The user chose this as the next feature on
2026-11-29.

- The study's graph already gives each string `{id, text, female}`, with `female` null
  when the text isn't gendered. Both go under one id, in the TLK's male and female
  sections (study `schema-evolution.md`, "Text").
- Today the exporter's `add-strings` writes the strings, and it can't write female text.
  Our graph reader refuses a non-null `female`, and checks the strings but keeps none.
- This replaces `add-strings` for conversations, as `CLAUDE.md` plans. Emails' strings
  aren't in the graph, so `add-emails` still writes those; LEC's route keeps the female
  entries already in a file.

## What is known

From the research and the review of 2026-11-29, over all 430 LE3 and 305 LE2 TLKs. Their
scripts, an LEC dumper and two independent Python readers are in the session's
scratchpad (`tlk/`, `pressure-tlk/`).

- **The file, all little-endian int32:**
    - a 28-byte header: magic `0x006B6C54`, version 3, minimum version, then the male
      count, female count, node count and the stream's length in bytes;
    - the male table, then the female table: `(id, bit offset)` pairs;
    - the Huffman tree: `(left, right)` pairs;
    - the bit stream, and nothing after it. Size = 28 + 8 × (male + female + nodes) +
      length, on all 735 files.
- **The minimum version** is 2 in every shipped and mod file. Vanilla's `*_Test` files
  have `0x80000002`, and its `*_NonShip` files `0x40000002`.
- **Table order:** each section is strictly ascending by `id & 0x7FFFFFFF`, LEC's
  `CalculatedID`, on 735 of 735 files. Ordering by plain id fails on all 8 base-game
  TLKs.
    - Placeholder entries, id `0x80000000 | n` with offset -1, sit where `n` would. They
      are only in male sections, and no `n` equals a real id. LEC reads them as no
      text.
    - Mod Manager checks the same order, and the game is said to stop reading at the
      first id out of it.
- **The tree:** node 0 is the root, and every child is numbered after its parent. A
  child ≥ 0 is a node; a child < 0 is a leaf for character `-1 - child`, so -1 is the
  terminator. Bit 0 goes left.
    - Leaves = nodes + 1, with no leaf twice, on 735 of 735 files. The deepest tree is
      22.
    - Two numberings ship: LEC's breadth-first, right child first (323 files,
      `BIOGame_INT` among them), and another (412 files, FRA, DEU and JPN among them).
      So the game takes more than one.
    - With only the terminator there are no nodes, and LEC's reader crashes on such a
      file. One dummy leaf beside the terminator fixes it.
- **The stream:** bit i is `(data[i / 8] >> (i % 8)) & 1`. A string is its characters'
  codes, then the terminator's. Offsets are bit offsets, and the last byte is padded
  with fewer than 8 zero bits. A reader decodes from the offsets.
- **Characters** are UTF-16 code units from 0x0001 to 0xFFFF. No file has a surrogate or
  a CR. Newlines are a bare LF, and tabs, non-breaking spaces and markup such as
  `<CUSTOM0>` must survive unchanged.
- **Male and female:**
    - A female entry exists only for a gendered id; female ids are a subset of male ids,
      and never with the same text (735 of 735).
    - Most ids have none, even in gendered languages: FRA has 1,191 female of 104,383
      male. So the game must show the male text when an id has no female entry. That's
      inference.
    - **English never uses the female section:** INT's only female entry is BioWare's
      marker, 134217731 ("Male" and "Female"), and no INT DLC TLK has one. French DLCs
      have 5 to 269 each.
    - Three vanilla female entries are empty (DEU 664033, ITA 700524, JPN 614377).
- **No comparison can be byte for byte:** vanilla shares strings and points into the
  middle of others, and LEC's tree depends on .NET's unstable sort. Tests compare
  content: each section's ordered `(id, text)` list, the header, and the structure.
- **What a mod's TLKs hold:**
    - `<DLC folder>_<LANG>.tlk` for INT, DEU, ESN, FRA, ITA, JPN, POL and RUS, loose in
      `CookedPCConsole`.
    - The starter kit's entries, at the Mount's TLK id N (61250200 here): the internal
      name at N, the folder name at N + 1, the language code at N + 2 (the only entry
      that differs between languages; JPN's is `jp-jp`), and "Male" at N + 3, with
      "Female" in the female section.
    - Mod Manager reports a missing Mount id and languages whose ids differ, but only in
      its deployment checklist, not when installing from its library. Nothing checks our
      TLKs but us.
- **What `add-strings` does,** for each `DLC_MOD_*_<LANG>.tlk`: removes the input ids from
  both sections, adds each string, male only, rewrites the file with LEC and reads each
  id back. Its input goes through XML, which turns CRLF into LF. The same English text
  goes into every language.
- **The female save,** `Save_0044`: a copy of `Save_0038` with its gender switched in the
  Trilogy Save Editor, made by the user. Its plot tables differ from 38's only in the
  three gender bools (66, 14639, 17662) and Loco for Lola (19578, 19579). The player's
  female flag isn't in those tables.

## Design

- **`ue3/tlk.h`:** the format, with no game knowledge and no coredcc.
    - `TlkFile`: the header's minimum version, and the male and female entries, each an
      id and its text as UTF-16, or none for a placeholder.
    - `readTlk(bytes)` refuses:
        - a bad magic or version, or sizes that don't add up;
        - a table not strictly ascending by `CalculatedID`;
        - a female id with no male entry, or a placeholder outside the male section;
        - a positive id with offset -1, or a placeholder with an offset;
        - a child at or past the node count, a node referred to twice or before its
          parent, a leaf below -65536, or a leaf twice;
        - an offset outside the stream, or a string without a terminator.
    - `writeTlk(file)` refuses the same table rules, then:
        - **the tree:** from the characters' counts, terminators included, with a dummy
          leaf beside the terminator when it is the only one. The two lowest-weighted
          items are joined, the first as the left child; ties go to the lower order,
          where a leaf's order is its character code and a joined node's is 65,536 plus
          the order it was made in. Nodes are numbered breadth-first from the root, left
          child first. So the same input always gives the same file;
        - **the stream:** each entry written once, in table order, male then female;
          placeholders keep offset -1;
        - **the header:** the file's minimum version, 2 for a new file.
    - `utf8ToUtf16le` (`ue3/text.h`) does the conversion, with a check refusing U+0000,
      CR, and characters outside the BMP.
- **The graph:**
    - `ConversationSpec` keeps its strings, each `{id, text, female}`.
    - The reader accepts `female`, which must be non-empty and differ from `text`, and
      refuses CR in any text.
    - Across a graph's conversations, one id must have one text, and no conversation's
      silent id may be another's string.
- **`app/mod_strings.h`:** the game knowledge, applied to the 8 files in memory.
    - The kit's id N comes from the mod's `Mount.dlc` (its format from LEC's
      `MountFile`); a graph id from N to N + 3 is refused, as is any id of 2^27 or more.
    - **Before:** the 8 languages must hold the same ids in both sections, and no TLK may
      hold any of the graph's silent ids (one left by an earlier `add-strings` would make
      a silent entry show text).
    - **The edit:** remove the graph's ids from both sections, insert each string's male
      text and, if gendered, its female text, at their `CalculatedID` places. Every
      language gets the same English text.
    - **After,** on each file written to bytes and read back:
        - every graph string is there, male and female;
        - every other entry is unchanged, in order;
        - the languages hold the same ids;
        - no silent id is there.
    - TLK edits aren't coredcc commands, so they have no undo or replay.
- **`melevel write-strings <graph> <mod CookedPCConsole> <output folder>`:**
    - the output must differ from the input (`refuseOutput`) and lie outside a game
      install;
    - all 8 files are built and checked in memory, and written only if every one passes,
      so a failure leaves nothing half written;
    - it prints the counts and every check as JSON, and exits 1 on any failure.
- **Independent checks:**
    - `tools/tlk_dump.py`, a reader of our own in Python that shares no code with
      melevel's.
    - `tools/check_tlk.py`, a ctest that needs game files, compares:
        - a round trip of vanilla `BIOGame_FRA.tlk` (1,191 female entries, and
          placeholders), content-equal, with its minimum version kept;
        - a round trip of a `*_Test` file with `0x80000002`;
        - `write-strings` on the kit's TLKs, against the expected content. The kit's
          files are copied from Mod Manager's library into `build/baselines/tlk/`, like
          the other baselines;
        - the structure: leaves = nodes + 1, every offset decoding to a terminator, the
          size formula.
    - A one-off comparison, recorded here, of melevel's output read by the research's
      LEC dumper. The dumper stays in the scratchpad, since LEC is never part of this
      repository.

## The in-game test

- **The graph:** `tali-speakers.json` with three lines gendered, as
  `tests/graphs/tali-gendered.json`, in library mod `taligender`: a copy of `talispeak`
  whose TLKs are written by `write-strings`.
    - Gendered: line 1 ("...to a male Shepard" / "...female"), Shepard's line after it,
      and line 4, EDI's. Each line lasts as long as its longer text needs: 1.5 seconds,
      and one more per 15 characters.
    - Not gendered: every other line, which a female Shepard should see as the male text.
    - One line carries non-ASCII text: an accented letter and a non-breaking space.
    - **The control,** first: a line whose text is vanilla's 134217731. It shows "Male"
      or "Female" from the base game's own TLK, independent of ours, so it tells whether
      the game treats the save as female. A probe setting, `externalText`, lets the graph
      use an id it has no string for.
- **As a male Shepard,** on `Save_0038`: every line shows the male text, and the control
  "Male". That also shows the game loads a TLK whose tree melevel built.
- **As a female Shepard,** on `Save_0044`, after restarting the game: the control shows
  "Female", the gendered lines the female text, and the others the male text.
    - If the control shows "Male", the save isn't female to the game, and the rest tells
      nothing.
    - The male face on a female body may look wrong. If loading the save crashes, the
      user removes its head morph in the save editor.

## Steps

1. **`ue3/tlk.h`,** with unit tests on hand-made files (the one-character tree among
   them), and the Python reader.
2. **The round trips:** vanilla `BIOGame_FRA.tlk`, a `*_Test` file, and the kit's TLKs,
   compared by `tools/check_tlk.py`, plus the one-off LEC comparison.
3. **The graph's strings and `female`,** `app/mod_strings.h`, and `write-strings`.
4. **The test graph and its mod,** installed with the user's go-ahead, and played as each
   Shepard.
5. **Tell the study** that `write-strings` writes gendered text, so its compile can write
   the mod.

## Progress

- **Step 1,** 2026-11-29: `ue3/tlk.h`, and `test_ue3_tlk`, whose hand-assembled file
  fails when the reader's bit order is reversed.
- **Step 2,** 2026-11-29: `melevel resave-tlk`, and `le3_tlk_round_trip`
  (`tools/check_tlk.py`):
    - content-equal round trips, by `tools/tlk_dump.py`, of `BIOGame_FRA` (1,191 female
      entries and 47,746 placeholders), `BIOGame_JPN` (6,646 female, a tree numbered
      unlike LEC's), a Test file (`0x80000002`), a NonShip file (`0x40000002`), and the
      kit's INT file;
    - each in under a second;
    - the one-off comparison: the research's LEC dumper reads melevel's FRA, JPN and mod
      files with the same content as the sources.
- **Step 3,** 2026-11-29:
    - the graph keeps its strings, and `write-strings` writes them;
    - `le3_tlk_round_trip` checks `write-strings` on `talispeak`'s TLKs: in every
      language, the 10 strings and 3 female texts, the other entries unchanged, and no
      silent id. Given the kit's unedited TLKs instead, the check reports all 104
      missing texts;
    - the probe's `externalText` names the control's id, 134217731. The graph check
      builds the gendered level too.
- **Step 4,** 2026-11-29: library mod `taligender`, installed and played by the user as
  each Shepard, the female run after restarting the game. Everything showed as expected
  in both runs, the control line included. The graph is
  `tests/graphs/tali-gendered.json`:
    - the control line;
    - line 1, Tali's, gendered, and Shepard's line after it;
    - line 2, Adams's, not gendered;
    - line 3, with é, a non-breaking space and an em dash;
    - line 4, EDI's, gendered;
    - line 5, Tali's, not gendered.

What the play showed:
- the game loads a TLK whose tree melevel built, numbered left child first, unlike either
  numbering vanilla ships;
- a female Shepard sees the female text, and the male text where an id has no female
  entry, which had been inference;
- `Save_0044`, switched in the save editor, is female to the game: the control showed
  "Female".

- **Step 5,** 2026-11-29: the study's session was sent the command, the rules its
  strings must keep, and the observation that English never used the female section.

## Open questions

- How the game picks the female text: by the player's flag or a plot bool, and when.
  Only a save switched in the save editor, loaded after a restart, was tried.
- What the game does when a language's TLK is missing. The kit always writes all 8.
- A gendered wheel paraphrase isn't in the test.
- Non-English languages get the English text until the study has translations.

## Review

Pressure test, 2026-11-29: a fresh subagent was given the first draft and the code, and
tried to falsify it. Each finding, and how the plan changed:

- **"Each table sorted by id" broke:** vanilla sorts by `id & 0x7FFFFFFF`, and plain
  order fails on all 8 base-game TLKs, so the round trip would have been refused. The
  reader, the writer and the insertion use `CalculatedID`.
- **"Minimum version 2" was incomplete:** Test and NonShip files set high bits. The
  reader keeps what it reads, and the round trip of a Test file checks it.
- **A tree with only the terminator** has no node 0, and LEC crashes on it. The writer
  adds a dummy leaf.
- **The tie-break didn't order a leaf against a node** or say which child goes left, and
  the numbering wasn't fixed. Both are specified now.
- **"The game takes any valid tree" was overstated:** two numberings ship, both with
  children after parents. The writer keeps that property.
- **Mod Manager doesn't check TLKs on install,** so our checks must be complete.
- **The female test had no control:** English never uses the female section. Added the
  control line with vanilla's 134217731, a restart before the female run, and a way out
  if the face crashes the game.
- **Writing in place could leave the languages disagreeing,** and `refuseOutput` refuses
  an output equal to the input anyway. All 8 are built and checked in memory first, and
  the output is a separate folder.
- **A silent id already in a TLK** would make silent entries show text. Checked before
  and after.
- **Ids across conversations** weren't checked. Now one id has one text across the
  graph, and no silent id is another conversation's string.
- **CR and empty female text:** refused.
- **Languages already disagreeing** would have been found only after writing. Checked
  before.
- **Gendered line timing:** each gendered test line lasts as long as its longer text.
- **The strings never reached the command:** the graph reader dropped them. The spec
  keeps them now.
- **Emails' strings aren't in the graph:** `add-emails` still writes them, and LEC keeps
  our female entries.
- **How the kit's ids are found** was unspecified: from `Mount.dlc`, with ids of 2^27 or
  more refused.
- **The reader's refusals** were incomplete; listed now.
- **The kit's TLKs** for `check_tlk.py` come from `build/baselines/tlk/`.
- **Layering:** the format in `ue3/tlk.h`, the game knowledge in `app/mod_strings.h`.
- **No undo:** stated.
- **The surrogate check:** `utf8ToUtf16le` would write surrogates silently, so the new
  check refuses them.

What survived:
- the file layout and size formula;
- the leaf encoding and bit order (an independent decoder matched LEC on all 105,574
  FRA entries);
- the padding, and the placeholders' rules;
- female ids a subset of male ids, never with the same text;
- the kit's entries, and `add-strings`' behaviour;
- the save editor's gender switch;
- female falling back to male, as inference.

Not checked by anyone: how and when the game picks female text, that it stops at an id
out of order, and any limit on code length. That the game takes a numbering vanilla
doesn't use was checked in play (step 4).
