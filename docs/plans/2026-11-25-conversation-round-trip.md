# Milestone 1: package round trip and one unvoiced LE3 conversation

Status: pressure-tested and revised, 2026-11-25 (see "Review"). Steps 0 and 1 are done:
the game loads an uncompressed level, and the dump settled which classes store file
offsets. Step 2 is done: melevel reads the container, the tables and every export's
tagged properties, matching LEC, apart from one class it can't find (see step 2). Step 3's
byte checks pass on all 13 packages, and both hosts play in game. Step 4 is done: every
stored offset is found and moved, on all 13 packages, and both hosts play in game with
their stale offsets corrected. Step 5 is done: both cases' edits run as coredcc commands,
and undo and redo exactly. Step 6 is done: every export of the 10 vanilla packages is
written back from the schemas byte-equal, the builder's classes included. Step 7 is done:
the conversation writer builds both cases from their specs, and each level matches
add-conversation's export by export, apart from one editor-only property. Step 9 is done
too: both levels play correctly in game. Step 8 is done: two more specs cover the options
the cases don't use, and match the builder's levels the same way. Step 10 is done: the
study's docs build conversation levels with melevel. Milestone 1 is complete.

## Goal

- Read an LE3 package, write it back unchanged, then build one unvoiced conversation and
  its start into a copy of a host level.
- The input is the `conversation-spec.json` that the study's `storylet compile` writes.
  The output replaces `me-gamedata-export`'s `add-conversation`, the first interim
  builder to be retired.
- The proof is in game: the conversation plays as the builder's did.

## Decided by the user

- **2026-11-25:** milestone 1 is this round trip, ending in one unvoiced LE3 conversation.
  LE2 comes straight after it. The visit query
  (`2026-11-24-level-tool-visit-slice.md`) moves to a later milestone.
- **2026-11-25, order of work** (study `docs/plans/2026-11-10-in-game-storylets.md`,
  `802fd06`): this tool does the round trip and LE3 conversation, then the LE2
  conversation route, in parallel with the study's engine, overlays and scene format.
  The study asked that an LE2 package join the round trip early if it is cheap (step 3).
- **2026-11-25, step 0:**
    - the LEC dump is a read-only `dump` command in `me-gamedata-export`;
    - `add-conversation` may be run for the baselines, into `build/` here;
    - the user runs the uncompressed-load test in game.
- **2026-11-25:** UnrealScript work is to use UDK, at `C:\UDK\UDK-2015-01`. No
  conditionals are written in this milestone.
- **2026-11-25:** an override of a base-game LE1 or LE2 conditional ships as `.pmu` text,
  which Mod Manager compiles. Not in this milestone.
- **Carried over** from the visit-slice plan and `CLAUDE.md`:
    - C++, LLM use first, through a CLI that prints JSON.
    - LEC isn't linked. It is used only outside the tool, to produce dumps for comparison.
    - The tool never writes to a game install. Oodle is loaded from the game's DLL
      (`Binaries\Win64\oo2core_8_win64.dll`).
    - The first edits bring coredcc in. The user says it has what this tool needs now.

## Test cases

Both are study change sets whose conversations `add-conversation` built and that were
played in game.

- **`changes/talitalks.yaml`:** Tali after peace. Host
  `DLC/DLC_EXP_Pack001/CookedPCConsole/BioD_Nor_405Engineering.pcc`, template conversation
  from its `_LOC_INT` package, spliced `after` conditional 847's False output,
  `stage: owner`, with diagnostic bools. Played on `Save_0038` (study
  `docs/plans/2026-11-21-tali-conversation.md`). The built level's sha256 starts
  `b5c17671`.
- **`changes/legion-ceasefire.yaml`:** host `BioD_Nor_204Gth.pcc` in `DLC_METR_Patch01`
  (the copy the game loads, not the base game's), spliced `beforeStart`, `stage: copy`,
  with transition 9000 on reply 9001402. Played on `Save_0032` (study
  `docs/plans/2026-11-24-legion-scene-transition.md`). Its built level isn't kept, so step
  0 rebuilds it.
- **Neither case covers:** a node with no bool, no diagnostics, given face sets,
  `REPLY_AUTOCONTINUE`, or a skippable entry. Step 8 deals with these.

## What the builder does

`me-gamedata-export`'s `ConversationBuilder.cs` (38 KB) is the reference. Its README
section "Adding a conversation to an LE3 level" has the rules.

- **The conversation:**
    - Copies the host level to the output folder and opens the copy.
    - Clones an entry struct and a `REPLY_STANDARD` reply struct from the template
      conversation, and edits them for each node.
    - Adds a `_D` package to the level with a `BioConversation` and its
      `Node_Data_Sequence`. It sets `m_StartingList`, `MatineeSequence`, the face sets,
      `m_pNonSpeakerFaceFXSet` and `m_nResRefID`.
- **Each node:** a `BioSeqEvt_ConvNode`, a `SeqAct_Interp` with an `InterpData` lasting
  the line's length, an `InterpGroup` (with `GroupName` and `GroupColor`) holding a
  `BioEvtSysTrackVOElements` track, a `BioSeqAct_EndCurrentConvNode`, and a
  `SeqAct_SetBool` if the node sets a bool.
- **The start:** splices a conditional check and a conversation start into the host's
  sequence.
- **Package details** (measured by the review on the builder's output):
    - New exports are appended. Source exports and imports keep their indices, and the
      source names are a prefix of the new name table.
    - About 10 new imports: the template's FaceFX anim sets, and the classes it creates
      (`SFXGame.BioConversation`, `Engine.SeqAct_SetBool` and others). It needs the host's
      existing `Engine.SeqVar_Object` import.
    - Flags: `ForcedExport` on everything under the `_D` package, the vanilla
      conversation, node-sequence and package flags, and 0x7000100000000 on sequence
      objects. NetIndex is 0 on new exports.
    - Object names are numbered package-wide, as the highest number in use plus one
      (LEC's `UnrealPackageFile.cs:325`), giving `SeqAct_Interp_44` and the like.
- **Defaults of new sequence objects** (LEC's `SequenceObjectCreator.cs:121-405`):
    - Only the four link arrays (input, output, variable and event links) come from the
      class-default chain.
    - Some values are hard-coded (`m_nIndex` 0 or -1, `bValue` 0).
    - `ObjInstanceVersion` comes from LEC's own table: `Sequence` 3, `SeqAct_Interp` 6,
      `SFXSeqAct_StartConversation` 5, the rest 1. No class package holds it. The
      vanilla instances have the same values.
    - The class defaults hold more than LEC copies; `Default__BioSeqEvt_ConvNode` sets
      `m_nNodeID` -1, for example. So "copy the defaults" wouldn't match the builder.
- **Checks:** reads the copy back against the spec, then compares it with the host export
  by export.
- **Saving:** `pcc.Save()` compresses LE packages by default (`PackageSaver.cs:53-61`).
  Every level played in game so far was Oodle-compressed.

## Package facts (LE3, measured by the review)

On the two hosts and their `_LOC_INT` templates:

- Every name is UTF-16. The dependency table is all zeros. Export data is in table order
  with no gaps. There is one generation and no `AdditionalPackagesToCook`.
- LEC's uncompressed save changes no export's data, keeps the name and import tables
  byte-equal, and changes only each export entry's data offset.
- Writing uncompressed means clearing the `Compressed` package flag (0x02000000) and
  dropping the chunk table.
- An unedited round trip never moves an offset: the uncompressed header is 142 bytes, the
  same as where the compressed file's chunks start.
- **Offsets that binary data records,** and which move once an edit grows the tables.
  Settled by the dump (step 0), on both hosts, both copies of `204Gth` and the three
  `_LOC_INT` packages:
    - **`ShaderCache`:** LEC's save fixes most (`MEPackage.cs:1303`; 89 in
      `405Engineering`), but not the `FVertexFactoryParameterRef` end offsets inside
      shaders (`Shaders/VertexFactories.cs`): 37 more in `405Engineering`, 1,389 in
      `204Gth`. The base game's `204Gth` has no ShaderCache.
    - **Inline bulk data** (flags, count, size on disk, offset in file):
        - `Texture2D` mips: 19 in `405Engineering`, 519 in `204Gth`. LEC fixes them only
          for ME1 (`MEPackage.cs:1274`).
        - `SkeletalMesh`: 1–3 records per mesh (3 in `405Engineering`, 16 in `204Gth`).
        - `StaticMesh`: 1 in `204Gth` and in each `_LOC_INT`.
        - `WwiseBank`: 1 per bank, in the `_LOC_INT` packages only.
    - **FaceFX is cleared,** and so are the other heuristic hits (`AnimSequence`, shader
      bytecode, small counts in `Material`, `BioConversation`, `SeqAct_Interp`): the
      same export at a different data offset in another vanilla copy never had them
      move. Every confirmed kind moved.
    - **LEC leaves them stale:** Tali's baseline has 59 stale offsets, Legion's 1,925.
      Both played.
    - No `WwiseStream` or `TextureMovie` data is stored in these packages.
- **Schemas:** every class and struct the builder creates is defined in
  `CookedPCConsole\SFXGame.pcc` or `Engine.pcc`, with a default object. Struct
  inheritance must be walked (`BioDialogEntryNode` and `BioDialogReplyNode` extend
  `BioDialogNode`). Transient members such as `SeqVarLink.CachedProperty` are skipped.
  Immutable structs (`Color`, `Vector`, `Guid`) are known from their struct flags.
- **`Package`** is intrinsic: no class package defines it, and LEC gives it class index 0.
- **Tags** (measured in step 6): a `ClassProperty` or `ComponentProperty` tag records the
  type `ObjectProperty`. Vanilla lists are in member link order: a class's own members,
  then its parent's.

## Design choices

- **Output is uncompressed.** Step 0 showed the game loads an uncompressed level as it
  does a compressed one.
- **Offsets:** every confirmed kind is fixed (`ShaderCache` with its vertex-factory
  offsets, and the bulk data of `Texture2D`, `SkeletalMesh`, `StaticMesh` and
  `WwiseBank`), so the file is correct rather than matching LEC's stale values. A class
  with offsets the tool can't fix yet stops the write, naming the export. Comparisons
  mask the fixed fields.
- **Properties are written in the class's property order,** as the engine writes them, not
  in LEC's insertion order. The byte test is against vanilla, not against LEC: every
  vanilla export of the builder's classes, read and re-serialised, must come out
  byte-equal. Objects built by LEC are compared by value.
- **New objects follow the builder's rules exactly:** its default selection,
  `ObjInstanceVersion` table, flags, names and numbering, so that step 7 can pair every
  export by path.
- **Edits are coredcc commands that store deltas.** coredcc's history budget defaults to
  256 MB and drops the oldest commands past it (`executor.h:144,201`). Snapshots of a
  26 MB level would overflow it after about 10 commands.

## Steps

0. **Before any code:**
    - **Uncompressed load, in game.** Install an uncompressed copy of Tali's baseline
      level (below) through the talitalks kit, in place of the compressed one. On
      `Save_0038` the level must load and our conversation must play as it did. This
      decides the first design choice.
    - **Baselines.** Rebuild both cases with `add-conversation` into `build/`. Tali's must
      reproduce `b5c17671`, which also shows the builder is deterministic. Record
      Legion's hash.
      Done 2026-11-25 with the exporter's Release build of `084be93`, twice per case
      into `build/baselines/`: both runs were byte-identical, Tali's is `b5c17671`, and
      Legion's `BioD_Nor_204Gth.pcc` is `62e910ca`.
    - The uncompressed copy for the in-game check is LEC's save of Tali's baseline,
      `build/baselines/talitalks/uncompressed/` (sha256 `12ed2ca6`). LEC changed no
      export data, name or import, and cleared the compression flag.
    - Installed 2026-11-25 as the library mod `talitalksuncompressed` (a copy of
      `talitalks` with only the level replaced), with Mod Manager's `--installmod`.
      Mod Manager left the uncompressed level hash-identical.
    - **Result, 2026-11-25:** the user played it on `Save_0038`, and it behaved the same
      as the compressed level. PlotHarness wrote no log that run (its last entry is from
      2026-11-24), so the plot writes weren't compared. Output is uncompressed.
    - **Dumps.** A read-only `dump` command in `me-gamedata-export`: a package's tables,
      properties and binary offsets, to compare with.
      Built 2026-11-25, and merged into the exporter's master (`ff8a08b`):
      `GameDataExport dump le3 <game dir> <package> <out.json>`. Dumps of the
      eleven packages are in `build/dumps/`, each byte-identical when run twice. LEC
      parsed every export, and its binary parsers round-trip every vanilla export
      exactly. Tali's compressed baseline and its uncompressed copy differ only in the
      header's compression fields and the file layout, with no offset moved.
1. **Build setup:** CMake 3.25 and C++20, like coredcc, with coredcc pinned to a commit.
   A test target runnable by `ctest`, using coredcc's test framework if it fits. Whether
   this tool builds without exceptions and RTTI, as coredcc does when it owns the build,
   is decided here.
   Done 2026-11-25:
    - **No exceptions and no RTTI** in every target, coredcc and litestl included (the
      user agreed, 2026-11-25). coredcc leaves the choice to its host, and off is the only
      setting its tests run with. The flags have to agree across translation units, so
      they are set once, before coredcc is added.
    - **coredcc** is a submodule at `extern/coredcc`, pinned to `c680c75` (its master,
      pushed). `melevel version` prints the pinned commit.
    - **Tests** use litestl's harness through coredcc's test support. It fits: one
      executable per test, under `ctest`.
    - **`ue3` has its own `Status` and `Result<T>`** (`source/ue3/result.h`), since it
      doesn't depend on coredcc. An error carries text, with context added by each layer.
    - **The CLI is `melevel`:** one JSON document per command, errors as
      `{"error": {"message": ...}}` with exit code 1. Only `version` exists.
    - **Presets** `native-clang` and `native-msvc`, debug and release, built through
      coredcc's `devshell.cmd`. All four build and pass the 4 tests.
2. **Read LE3 packages:** the header, Oodle chunks, the name, import and export tables,
   tagged properties, and class schemas from `SFXGame.pcc` and `Engine.pcc`. Compare
   with the LEC dump of both hosts and both templates.
    - **The container, done 2026-11-25:** `melevel dump <package> --game <dir>` reads the
      header, the chunks (through the game's Oodle, fuzz-safe), the four tables, and
      export data, and writes them with the exporter dump's keys.
      `tools/compare_dumps.py` compares every field both write. All 13 packages in
      `tests/le3_packages.json` match: both hosts and both `204Gth` copies, the
      `405Engineering` copies in the base game and `DLC_CON_END`, every one's `_LOC_INT`,
      and the Tali and Legion baselines, compressed and not. It is the ctest
      `le3_reader_matches_lec`, registered when `MELEVEL_LE3_DIR` and the dumps exist.
    - **Properties, done 2026-11-25:** `ue3/schema.h` builds classes, structs and
      properties from the packages' own script exports, and `ue3/properties.h` reads
      each export's prefix and tagged list with them. melevel writes the exporter
      dump's shapes, and the comparison covers every property field: about 288,000 in
      `204Gth` and a million in `405Engineering_LOC_INT`. All 13 packages match.
      - **Where melevel differs from LEC by design:** it takes binary-ness from each
        struct's flags (Immutable or ImmutableWhenCooked), array element types from the
        array's inner property, and member layouts from the struct's own chain. LEC
        uses a hard-coded name list and its own database for all three. They agree on
        every struct in these packages.
      - **Native-only classes** have no export to read: `Core`'s field and property
        classes, `Engine.Level`, `Model`, `World` and the like, and `StaticMesh` and
        `FracturedStaticMesh`. melevel lists them, with `Core.Object` as parent;
        `FracturedStaticMesh`'s one array is declared by hand.
      - **One gap:** `SFXGameContentLiveKismet.BioSeqAct_GiveMissionXP` (one export in
        `405Engineering`) is defined only inside another level, which LEC finds through
        its database. melevel reports the export as unreadable. `tests/le3_packages.json`
        lists it as known, so the test still fails on anything else. Finding such
        classes needs an index of every package's classes, an open question below.
      - Every tag must end where its size says, and a binary struct must fill its tag,
        or the export is reported as unreadable: LEC checks neither.
3. **Write a package back unchanged,** uncompressed. Check:
    - each export's data, the name table and the import table equal the source's;
    - in game, both hosts still load and their usual talk plays.
    - **The bytes, done 2026-11-25:** `Package::writeUncompressed`
      (`source/ue3/package_write.cc`) writes from the parsed tables, not by copying the
      image: the header with the compression fields cleared, the four tables, then the
      export data in table order, with counts and offsets recomputed. The header size and
      the import/export GUID offset are where the export data starts, as in every game
      file measured.
        - `melevel resave <package> <output>` writes it, reads the file back, and compares
          it with the source: the header field by field, the name, import, export and
          dependency tables byte for byte, and every export's data. All 13 packages
          pass (ctest `le3_resave_unchanged`, `tools/check_resave.py`, 2–4 s).
        - Independently, melevel's resave of Tali's compressed baseline is byte-equal to
          LEC's uncompressed save of it, without the 12-byte `LECL` tag LEC appends.
          melevel drops that tag when resaving LEC's file, and reports it.
        - A write that would move any export's data failed until step 4 fixed the
          offsets inside export data. A package with a thumbnail table, import or export
          GUIDs, or more than one generation still fails: none of the 13 has them.
        - `resave` refuses to write over its input, or anywhere inside a game install (a
          folder above the output holding both `BioGame` and `Binaries`). The test checks
          both refusals on a fake install.
    - **In game: done 2026-11-26.** The user played both. Each level loaded and its
      conversation played. Legion doesn't turn to face Shepard; the builder adds no
      facing or other cinematic detail, and this file's export data is the builder's
      unchanged, so it isn't the round trip's doing.
    - Each case's library mod was
      copied with only its level replaced by melevel's resave of the baseline:
      `talitalksmelevel` (level `cacc0f43`) and `legionceasefiremelevel` (`37479226`).
      Both were installed 2026-11-25 with Mod Manager's `--installmod`, which left each
      level hash-identical. This tests the hosts loading with the conversation built
      in; melevel's resaves of the vanilla hosts are also in `build/resave/hosts/`.
    - **LE2, if cheap:** read and write back one LE2 level the LE2 route will use, with
      the same byte checks. The study's ME2 route needs LE2 writes early. Not needed to
      finish this milestone.
4. **Shifted round trip:** add one name and one empty export, so every offset moves. Check
   every confirmed offset against its export's new position, at the positions the dump
   lists. LEC's save of the same edit is a second check only for the `ShaderCache`
   offsets it fixes.
   Done 2026-11-26:
    - **Finding them** (`source/ue3/offsets.h`): each class that stores offsets has its
      binary layout walked, after its properties. The layouts are learnt from LEC.
        - Bulk data records: one per `Texture2D` mip, one per `SkeletalMesh` LOD, one in a
          `StaticMesh` LOD, and one in each `WwiseBank`, and in a `WwiseStream` whose
          audio is in the package. A record whose payload is in another file stores no
          position here.
        - `ShaderCache`: each shader's end and each material shader map's end. For a
          vertex shader, also the end of its vertex factory parameters. Where they start
          depends on the shader type, and their length on the vertex factory type (two
          tables).
        - Each offset gets a target, the position in the export it points to. The writer
          stores the export's new data offset plus the target, which also corrects stale
          values.
    - **Other classes:** the dump showed 31 more classes with binary data and no offsets
      (the property classes, `Class` and `Function` among them). They, and the rest of
      the Core field classes, are listed as free of offsets. Any other export must have
      nothing after its properties, or the write stops, naming it.
        - An export whose class the schemas can't resolve
          (`BioSeqAct_GiveMissionXP`, in Tali's host) must be only a NetIndex and tagged
          properties.
    - **Why a table and not a pattern:** a prototype that took any known vertex factory
      name in a shader as a reference found two false hits, in pixel shaders in `204Gth`.
      Only vertex shaders are searched now, at the position their type gives.
    - **`melevel offsets`** lists them. `tools/compare_offsets.py` (ctest
      `le3_offsets_match_lec`) compares each export with the dump's confirmed offsets.
      All 13 packages match on position, target, and which are stale.
        - Stale: Tali's baseline has 59, Legion's 1,925, as the dump measured.
        - Vanilla packages have none.
    - **`melevel resave --shift`** adds a name and an empty `Core.Package` export. Every
      export's data then moves by 110 bytes: a 38-byte name entry, a 68-byte export entry,
      and a 4-byte dependency entry. melevel reads the file back and checks:
        - the header, as the source's adjusted for the added entries;
        - the tables, as the source's plus the added entries;
        - each export entry, with only the data offset moved;
        - each export's data, outside its offsets;
        - the offsets found afresh: the same positions and targets, none stale.
    - **Against the dump, not melevel's walk:** `tools/check_resave.py` (ctest
      `le3_resave_round_trip`, the former `le3_resave_unchanged`) also checks, in each
      shifted file, that every offset the dump confirms holds its export's new data offset
      plus LEC's target. All 13 packages pass: 11,680 offsets.
    - **The checks can fail:** a writer that skipped the vertex factory offsets failed
      both melevel's check (37 stale) and the dump's (37 wrong values) on
      `405Engineering`.
    - **Plain resaves change:** a resave now corrects stale offsets. So Tali's resave
      equals LEC's save apart from LEC's tag and the 59 offsets melevel corrected, and
      the test masks exactly those. `resave` now needs `--game`, since the schemas say
      where properties end.
    - **In game: done 2026-11-26.** Plain resaves of both baselines, with the stale
      offsets corrected, as the library mods `talitalksoffsets` (level `4912244d`, 59
      corrected) and `legionceasefireoffsets` (`0e4ff528`, 1,925). Installed with
      `--installmod`, hash-identical. The user played both: each level loaded and its
      conversation played, as with the stale offsets.
    - **Not done:** LEC's save of the same edit, as a second check on the shader cache.
      The dump's positions check every kind, the shader cache's included, so it would add
      little, and it needs a new exporter command.
    - **Limits, each an error, none hit by the 13 packages:**
        - a `StaticMesh` with more than one LOD;
        - a skeletal mesh LOD with vertex influences or packed positions;
        - a vertex shader type outside the table;
        - a shader frequency other than vertex or pixel;
        - a subclass of a listed class, such as `LightMapTexture2D`.
5. **Edits through coredcc:** adding names, imports and exports, and setting properties,
   are commands. Undoing every command gives back step 3's bytes, for both cases' full
   edit lists.
   Done 2026-11-26:
    - **coredcc fits, without its document model.** A survey of its API, and a sketch
      compiled and run against it, showed that commands need no Library, blocks or
      provider. A `Context` takes no Library, and `CommandExecutor::runInstance` runs a
      command built by the host, which holds a pointer to the package. So the package
      isn't a coredcc block. That settles the open question below.
    - **The edits** (`ue3/package.h`): add a name, an import or an export (with its
      data), and replace an export's data. Each has an exact inverse. Edited data is held
      apart from the image.
    - **The commands** (`source/level/editor.h`, `PackageEditor`): one per edit, in a
      `LinearHistory`. Each keeps only its delta: an added entry is popped on undo, and
      replaced data keeps the bytes it replaced. A bad index is refused by `canRun` and
      nothing is recorded. The history's budget is unlimited, since a dropped step would
      break undo.
    - **Setting properties** is replacing an export's data for now. Step 6 writes the
      data from property values; a property command can then build on the same command.
    - **Both cases' full edit lists:** `ue3/package_diff.h` finds the edits between a
      host and the level `add-conversation` built from it. Each case's list:
        - Tali: 65 names, 10 imports, 80 exports, and 2 exports' data replaced
          (`BioSeqAct_PMCheckConditional` 278 and `Sequence` 789);
        - Legion: 79 names, 13 imports, 80 exports, and 2 `Sequence`s replaced (2854,
          2855);
        - a `ShaderCache` that differs only in its stored offsets isn't an edit;
        - no entry changes except in data size, and no header field changes.
    - **`melevel replay <host> <built> <out>`** (`tools/check_replay.py`, ctest
      `le3_edits_replay`) runs the list as commands: 157 for Tali, 174 for Legion, about
      79 KB of undo each. Every check is exact:
        - the edited package is written byte-equal to melevel's resave of the built level;
        - with every command undone, byte-equal to the host's resave (step 3's bytes);
        - with every command redone, the built level again.
    - The edited outputs are `4912244d` and `0e4ff528`, the corrected-offset levels
      played in step 4.
    - **The checks can fail:** an undo that left replaced data in place failed both the
      replay (the undone package differed from the host's resave) and the unit test.
    - **`test_level_editor`** covers each command, the refusals, undo and redo to the
      original and edited bytes, a replacement replaced again, and a second editor on one
      `Runtime`.
6. **Write tagged properties** from the schemas. Check: every vanilla export of the
   builder's classes in both hosts re-serialises byte-equal.

   **Done 2026-11-26:**
    - **The writer** (`ue3/property_writer.h`) takes only values from its input. Each
      tag is built from the schema: name, type, size, struct or enum name, and its place.
      So writing what the reader read tests the schema, not a copy.
    - **Order:** a class's own members in link order, then its parent's, as binary
      structs are; a static array's elements by index. Every vanilla list is in this
      order.
    - **Tag types:** a `ClassProperty` or `ComponentProperty` records itself as an
      `ObjectProperty`. Those were the only two misses on the first run.
    - **Native-only classes** (`StaticMesh`; `StructDef::nativeOnly`) have no script, so
      a scalar property they lack is written as its tag recorded it, and the list keeps
      its order. One export in `204Gth` needs this. A script class's unknown property is
      still an error.
    - **`melevel reserialise <package> [--built <built>]`** writes every export's list
      and compares the bytes. Where they differ it reads the written data back, and an
      export with the same values in another order counts as reordered
      (`ue3::sameValues`). With `--built`, it names the classes the builder added or
      changed.
    - **Results** (`tools/check_properties.py`, ctest `le3_properties_reserialise`):
        - all 10 vanilla packages, 41,023 exports, byte-equal;
        - in each built level, LEC's 63 new objects whose order differs read back with
          the same values; the rest are byte-equal, apart from one below;
        - **LEC writes `ObjName` on its `Node_Data_Sequence`,** a property the cooked
          `Engine.Sequence` schema lacks: it is editor-only, so cooking strips it, and no
          vanilla `Sequence` has it. The writer can't write it, so `reserialise` writes
          that export without it and compares the rest by value. The test accepts only
          extras listed in `tests/le3_packages.json` (`knownExtraProperties`), and fails
          without the entry;
        - the builder's 14 classes over the vanilla packages, all byte-equal: for example
          72 `BioConversation`s, 2,645 `BioEvtSysTrackVOElements`, 2,619
          `BioSeqEvt_ConvNode`s and 2,643 `SeqAct_Interp`s. The conversation's own
          classes occur only in the `_LOC_INT` packages, so the check counts over every
          vanilla package and fails a class with no vanilla export.
    - **Not written:** the 1 export per 405Engineering copy the reader can't read
      (`BioSeqAct_GiveMissionXP`, step 2), and class exports, which have no list.
    - **The checks can fail:** writing every Int one too high made all of LEC's
      reordered objects differ by value, naming the property.
    - **`test_ue3_property_writer`** covers each kind of tag against hand-made bytes, the
      order, the refusals, a native-only class, the name lookup and `sameValues`.
    - **Not yet:** a property command. Setting properties is still replacing data (step
      5); step 7 builds the data with this writer.
7. **The conversation writer:** everything in "What the builder does", from the same spec,
   with the same checks against the spec and the host. Then compare with step 0's
   baselines export by export: same paths and classes, equal property values, object
   references compared by path. Expected differences: property order, the fixed offsets,
   compression, and the editor-only `ObjName` that LEC sets on the node sequence (step 6).

   **Done 2026-11-26:**
    - **`melevel add-conversation <spec> <output folder> [--like <built level>]`** reads
      the spec, the host and the template from the game folder, writes the edits as
      commands, and writes the level uncompressed. Then it checks:
        - the level read back against the spec, as the builder's `Check` does: each node's
          struct and links, its line, length and bool, and the start branch;
        - against the host, by value: nothing removed, and only the splice changed (the
          builder's `Compare`);
        - every command undone gives back the host's bytes, and redone, the level's.
    - **A failed check** prints `"ok": false` and exits 1, as `resave` and `replay` do,
      so a pipeline stops. The level stays in the output folder for inspection.
    - **Against add-conversation's levels** (`tools/check_conversation.py`, ctest
      `le3_conversation_matches_builder`), export by export by value, object references
      by path:
        - Tali: 1,158 of 1,159 exports equal, the same 10 imports;
        - Legion: 3,445 of 3,446 equal, the same 13 imports, with `beforeStart`,
          `stage: copy` and the transition on reply 9001402;
        - the one difference in each is `ObjName` on the node sequence, listed in
          `tests/le3_packages.json`. A difference not listed fails, and so does a listed
          one that doesn't occur.
    - **The checks can fail:** writing each line's string id one too high failed the
      spec check on all 7 nodes, and the comparison named the property and both values.
    - **LEC's rules, read from its source** (commit `9e3cdfb`) and confirmed by the
      levels:
        - names are numbered one past the highest number any export with the name has,
          package-wide;
        - a class is found by name among the imports, then the exports, else imported
          from its script package; ExpectedType classes are ensured the same way, which
          is how Legion gains `Engine.SequenceVariable` and four other class imports;
        - export flags come from the outer; object flags are LoadFor and Transactional;
        - a sequence op's link arrays come from the class default objects of its class
          chain, up to SequenceOp, the first of each found, empty ones dropped; sequence
          variables get fixed defaults; `ObjInstanceVersion` from LEC's table;
        - `SeqVarLink`'s default is the struct's members, transient ones dropped, at the
          struct's own defaults from `Engine.pcc`;
        - an InterpGroup is green (B 0, G 128, R 0, A 255) and its track has no
          properties until the builder sets them.
    - **The layers:** `ue3/compare.h` (value comparison), `ue3/package_builder.h`
      (additions as values, written at the end into `PackageEdits`), `kismet/builder.h`
      (LEC's object creation), `app/` (the JSON and spec readers, the writer and its
      checks). The schemas now give a class's default object and a struct's defaults.
    - **The specs** are copied beside the baselines (`build/baselines/<case>/`): sha256
      `91b651cc` (Tali) and `0549cfd8` (Legion), the study's `build/mod` copies.
    - **`test_app_conversation_spec`** covers the JSON reader and each of the spec's
      refusals. The writer itself needs the game's script packages, so its test is the
      ctest.
    - **Played** in game on 2026-11-26: see step 9.
8. **Paths the cases don't cover:** a node with no bool, no diagnostics, given face sets,
   `REPLY_AUTOCONTINUE`, and a skippable entry. Each is built by both tools from a small
   spec and compared as in step 7, or dropped from the writer and from the spec.

   **Done 2026-11-26:** none was dropped. Two specs on Tali's host, in
   `tests/conversations/`, cover between them:
    - `tali-variants.json`: a skippable entry, a transition on an entry (Legion's is on
      a reply), a `REPLY_AUTOCONTINUE` reply with no string, nodes with no bool, no
      diagnostics, and given face sets. The face sets are `norhen_tali_ambs_a`'s, from a
      package the host doesn't import yet, so its package import is created too.
    - `tali-diagnostics.json`: only the `Failed` diagnostic, `stage: copy` after a check
      (Legion's copy is before a start), and one entry with no replies and no bool.
    - **Results:**
        - Built by both tools, they match export by export by value, with the same
          imports, apart from `ObjName`: 1,116 of 1,117 exports equal, and 1,095 of 1,096.
        - A dump of our levels shows each option set, so a match isn't from an option
          being ignored by both tools.
        - Both are cases of the ctest `le3_conversation_matches_builder`.
    - **The builder's levels** are in `build/baselines/<case>/run1/`. Each was built twice
      with byte-identical results (`a5307d09`, `d6db7e51`). The exporter was built at
      `ff8a08b` into `build/exporter/`, leaving that repo's `bin/` alone. That build
      reproduces Tali's step 0 baseline byte for byte (`b5c17671`).
    - **Not played.** Neither level has been in game; the builder's README describes how
      LE3 plays an autocontinue reply and a skippable unvoiced line.
9. **In game:** each case on its save, with the interim builders' other outputs installed
   (strings from `add-strings`, the `.cnd`, and for Legion the startup package with
   transition 9000).
    - Compare PlotHarness's log with the builder's runs: which bools were written, and
      their order. Gaps between writes must match the `InterpData` lengths within a
      tolerance, since timing doesn't repeat exactly.
    - Tali's case first.

   **Done 2026-11-26,** before step 8, on the user's request:
    - **Mods:** library mods `talitalksconv` and `legionceasefireconv` in Mod Manager.
      Each is step 4's mod with only the level replaced: `97b93e5b` (Tali) and `a10865f2`
      (Legion), both as `add-conversation` wrote them. Each installed level matched by
      sha256.
    - **The user's result:** both conversations played correctly.
    - **PlotHarness, session 31 of `plot-log.jsonl`,** against step 4's runs of the
      builder's levels (sessions 28 and 30):
        - the same bools in the same order: the check true, the played bool, each node's
          bool, then the start's `Out` diagnostic, for both conversations;
        - each gap between bools matches the node's `InterpData` length within 0.1 s.
          The exceptions are gaps that end at the reply wheel, which include the player's
          choice: Legion's 9001301 (+2.2 s) today, and 9001302 (+1.3 s) in step 4;
        - on a second visit the check came out false, and the conversation didn't play
          again;
        - transition 9000 left no line, as in step 4, because the save already holds its
          values (study `docs/debugging.md`). Its presence on reply 9001402 is checked by
          the spec check and the comparison with LEC's level.
10. **Retire `add-conversation`:** study `docs/compiling.md` points at this tool. Removing
    the builder from the exporter happens in that repo, when asked.

    **Done 2026-11-26:** the study session made the change at the user's request (study
    `d8b956d`).
     - `docs/compiling.md` documents `melevel add-conversation`, `MELEVEL_LE3_DIR`, the
       output, the exit codes, version 1 specs, and where the binary is built.
     - `docs/modding.md`, and the README that `storylet compile` writes, give the
       command.
     - The exporter's builder is untouched. Removing it is a separate decision.

## Done when

- **In-game load:** settled on 2026-11-25: the game loads an uncompressed level.
- **Round trip:** both hosts and both templates write back byte-equal in data and tables,
  both hosts load in game, and the shifted round trip has correct offsets.
- **Properties:** every vanilla export of the builder's classes in both hosts
  re-serialises byte-equal.
- **Conversation:** both cases pass the spec and host checks, match the baselines apart
  from the listed expected differences, and play in game with the same bool writes in the
  same order as the builder's runs.
- **Coverage:** every spec field the writer accepts was built and compared in step 7 or 8.

## Out of scope

- TLK strings, `.cnd` files and transitions: the interim builders keep writing them.
- LE1, LE2 conversations and conditionals. LE2 reading and writing may start (step 3).
- Voiced lines, cinematics, and the visit query.
- Writing compressed packages: step 0 showed they aren't needed.
- The scene format's new needs: the writer reads today's `conversation-spec.json`
  (version 1) here. The study's scene format (study
  `docs/plans/2026-11-25-scene-format.md`, `c03c77d`) replaces it afterwards with
  `conversation-graph.json` (version 2):
    - The study lowers scenes itself: silent entries and auto-continue replies arrive
      in the graph, so the writer allocates no ids. This replaces step 0's speaker
      research proposal that the writer add them.
    - Checks sit on nodes, and bools, transitions and diagnostics only on nodes that
      play.
    - The graph groups conversations by host level, so each level is built once.
    - Two features wait on this tool: a voice speaker (an invisible actor added to the
      host level, tagged `mod_<overlay>_<speaker>`) and gendered text (the TLK's female
      section). The user's decision (2026-11-25): yes to both, after milestone 1. The
      voice speaker is spawned from Kismet at run time, with an in-game test that the
      game finds a speaker spawned that way; gendered text comes with this tool's TLK
      writer. Tell the study session when either lands, since its compile refuses both
      until then.

## Open questions

- **Settled by the dump (2026-11-25):** the heuristic offset hits. `SkeletalMesh`,
  `StaticMesh` and `WwiseBank` store offsets; FaceFX doesn't. The write still refuses a
  class it doesn't know to be free of offsets.
- **Classes defined only in other levels** (step 2's gap). An index of the install's
  class exports would find them, but building one reads every package, about half a
  minute; it would need a cache. Not needed for the builder's classes.
- **Settled by step 5 (2026-11-26):** whether coredcc's document model fits package
  edits. It isn't needed: commands run on host data through `runInstance`, with no
  Library.
- **One writer per package per build:** the TLK, `.cnd` and transition builders write
  other files, so no file is written by both serialisers here.

## Review

By an agent with fresh context, 2026-11-25. It read the builder, LEC and coredcc, and
measured the four packages and the builder's Tali output with a read-only LEC probe
(output in the session scratchpad only). The author checked findings 1 and 4 in LEC's
source.

| #   | Finding                                                                                  | Resolution                                                       |
| --- | ---------------------------------------------------------------------------------------- | ---------------------------------------------------------------- |
| 1   | LEC compresses LE saves by default; no uncompressed level has been played                | Step 0: the game loads it (2026-11-25)                           |
| 2   | An unedited round trip moves no offset, so the offset check couldn't fail                | Step 4, a shifted round trip                                     |
| 3   | `ShaderCache` and `Texture2D` record absolute offsets; LEC leaves `Texture2D` stale       | Fix every confirmed kind; refuse unknown ones; mask in compares  |
| 4   | New objects' defaults are LEC's selection plus a version table, not the class defaults   | "What the builder does" lists the rules; the writer copies them  |
| 5   | LEC writes properties in insertion order, so byte-matching LEC tests nothing useful      | Class order; byte test against vanilla re-serialised             |
| 6   | The builder does more than the plan listed (imports, flags, naming, conversation fields) | Listed under "Package details"                                   |
| 7   | Legion's built level isn't kept, and Tali's builder output may not be reproducible        | Step 0 rebuilds both and checks Tali's hash                      |
| 8   | In-game timing doesn't repeat                                                            | Step 9 compares bool writes and order, gaps within a tolerance   |
| 9   | Both cases leave several spec paths untested                                             | Step 8                                                           |
| 10  | Missing: build setup, the dump tool's home, install of the round-trip level              | Steps 0 and 1; the dump is an exporter command (user)            |
| 11  | coredcc's 256 MB history would drop commands if they hold snapshots                      | Commands store deltas                                            |

- **Survived:** a byte-preserving round trip is possible (LEC's uncompressed save of all
  four packages changed no export data); the schemas are in two class packages; new
  exports are appended; Oodle ships with the game; the test cases match their specs; one
  writer per file holds.
- **Not checked by anyone:** whether the game loads an uncompressed level; whether the
  builder is deterministic; the heuristic offset hits; coredcc's document model; Mod
  Manager's handling of an uncompressed file; anything written in C++.
