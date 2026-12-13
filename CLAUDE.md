# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## Project rules

### Game data

- Generated output and anything else derived from game files stays in `build/`, which is
  gitignored. Never commit it.
- The tool never writes to a game install. Edited packages go to an output folder.
- Oodle is loaded from the game's own DLL at run time. Never commit or redistribute it.
- Formats and logic may be learned from Legendary Explorer (LEX), but the code here is our
  own. Its core library (LEC) isn't linked, and is used only outside the tool, to produce
  dumps for comparison.

### Plans

- One file per plan in `docs/plans/`, named `YYYY-MM-DD-short-topic.md`.
- Keep the plan updated as the work proceeds: its status, and decisions that changed.
- Record the pressure test in a "Review" section of the plan, before starting the work:
  each finding, how it was resolved, what survived, and what nobody checked.

### Docs

- The only Markdown files outside `docs/` are `Readme.md` and this file.
- Markdown is wrapped at 90 columns.
- Don't copy styling between docs. Write each doc in the structure and format its own
  content calls for.
- When you diagnose a non-obvious problem, add it to `docs/debugging.md`. Correct entries
  that turn out to be wrong instead of appending contradictions.

### Other

- Before finishing a task, list leftover temporary comments with
  `git grep -n "CLAUDENOTE:" -- ":!CLAUDE.md"`.
- Don't put model identifiers in commits or other repository content.

## Project status

A headless C++ tool that loads Mass Effect Legendary Edition levels, analyses their Kismet
and answers spatial questions, and makes undoable edits. LLMs use it first, through a CLI
that prints JSON.

It owns writing mods (the user's decisions, 2026-11-24 and 2026-11-25):

- conversation authoring. The MVP is custom unvoiced conversations; advanced dialogue and
  cinematic sequences come later;
- Kismet edits;
- conditionals: LE3's `.cnd` files, and LE1's and LE2's, which are compiled UnrealScript;
- transitions, TLK strings and a mod's Coalesced file;
- building the packages.

Until each writer exists, `me-gamedata-export`'s builders do that job.

- **Current plan:** `docs/plans/2026-12-13-shepard-audio.md`: Shepard's spoken lines,
  with a male and a female recording, then audio in the study's graph (version 4).
- **Done:** `docs/plans/2026-11-30-voice-audio.md`: spoken audio for entries, from a WAV
  or WEM, by vanilla's sound-object route, with no lip sync yet (the user's order,
  2026-11-30). Played in game.
- **Done:** `docs/plans/2026-11-30-voice-camera.md`: a default stage camera for voice
  lines, from vanilla's own shots on the start, which need `stage: copy` (the user's
  request, 2026-11-30). Played in game.
- **Done:** `docs/plans/2026-11-29-voice-speakers.md`: speakers with no actor in the
  level, each an invisible point of interest melevel adds (the study's request, and the
  user's choice, 2026-11-29), played in game. Graph version 3 gives speakers a `name`.
- **Done:** `docs/plans/2026-11-29-tlk-writer.md`: melevel writes a mod's TLKs, with male
  and female text (the user's request, 2026-11-29), played in game as both Shepards.
- **Done:** `docs/plans/2026-11-26-speakers.md` (speakers besides the owner) and
  `docs/plans/2026-11-26-skippable-lines.md` (unvoiced lines the player can skip that
  still end by themselves), both played in game.
- **Done:** `docs/plans/2026-11-26-conversation-graph-features.md`: checks on nodes,
  several starts, silent nodes and several conversations per level, all played in game.
- **Done:** `docs/plans/2026-11-25-conversation-round-trip.md`, milestone 1: an LE3
  package read and write round trip ending in one unvoiced conversation, built by
  melevel and played in game. LE2 was to come next (the user's decision, 2026-11-25).
- **Later:** `docs/plans/2026-11-24-level-tool-visit-slice.md`, the read-only visit query,
  and the other later milestones it lists.
- **Layers planned:** `ue3` → `level` → `kismet` → `app` → CLI. `ue3` doesn't depend on
  coredcc.

### Layout

- `source/<layer>/`, include root `source/`. So far:
    - `ue3/`: packages. `result.h` is its error type (`Status`, `Result<T>`, `UE3_TRY`),
      since `ue3` can't use coredcc's. `package.h` reads a package's header, chunks and
      tables; `reader.h` is a bounds-checked reader whose first error sticks; `oodle.h`
      loads the game's DLL. `schema.h` builds classes and structs from the script
      packages' exports (and lists the native-only classes); `properties.h` reads an
      export's tagged properties with them. `writer.h` is the reader's counterpart, and
      `package_write.cc` writes a package back uncompressed
      (`Package::writeUncompressed`). `offsets.h` finds the file offsets stored in
      export data (bulk data, the shader cache), which the writer sets from each export's
      new position; a class not known to be free of them stops the write.
      `property_writer.h` writes a tagged list back, building each tag from the schema.
      `compare.h` compares lists and whole packages by value, pairing exports by path and
      class. `Package`'s edits (add a name, import or export, replace an export's data)
      each have an exact inverse. `package_diff.h` finds the edits between a package and
      one built from it; `package_builder.h` builds additions as values on a copy of a
      host and writes them into such edits. `values.h` makes property values by hand.
      `tlk.h` reads and writes talk files (`.tlk`), keeping their content, not their
      bytes. `level.h` reads a Level's actor list and appends to it. `wwise.h` reads and
      writes Wwise's ids, WEMs and version 134 banks.
    - `level/`: `editor.h`'s `PackageEditor` runs those edits as coredcc commands, each
      holding only its delta, in a linear history. The package isn't a coredcc block:
      commands hold a pointer to it and run with `runInstance`, so no Library is needed.
      The `Runtime`'s registries are freed only when it is destroyed, so a test lets it
      go out of scope before `test_end()`, which reports leaks. `apply` runs a whole
      `PackageEdits` as commands.
    - `kismet/`: `builder.h` creates sequence objects, links and Matinee data as
      Legendary Explorer does (its numbering, class imports, flags and defaults), so a
      level built here pairs export by export with one LEC built.
    - `app/`: the conversation writer (`conversation_writer.h`), its spec
      (`conversation_spec.h`, the study's `conversation-spec.json`), the study's
      conversation graph (`conversation_graph.h`, `conversation-graph.json`, which adds
      checks, several starts and silent nodes), its checks (`conversation_check.h`),
      probes of node settings the graph lacks (`conversation_probe.h`), voice speakers'
      actors (`voice_speakers.h`), cameras (`voice_camera.h`) and audio
      (`voice_audio.h`), reading a level before
      writing to it (`export_reader.h`), a mod's strings in its eight TLKs
      (`mod_strings.h`), and a small JSON reader with a field reader (`json_fields.h`).
    - `cli/`: `melevel`. Every command prints one JSON document; errors are
      `{"error": {"message": ...}}` with exit code 1. `--out <file>` writes the result
      to a file instead. `dump` uses the keys of `me-gamedata-export`'s dump. `offsets`
      lists the stored offsets. `resave` writes a package back, with its stored offsets
      corrected, and checks the result against the source; `--shift` first adds a name
      and an empty export so that every export's data moves. `replay` rebuilds a built
      package from its source through the editor, then undoes and redoes every edit,
      checking each result. `reserialise` writes every export's properties back from the
      schemas and compares them. `compare` compares two packages by value.
      `add-conversation` builds a spec's conversation into a copy of its host and checks
      it; `--like` compares it with add-conversation's level. `build-conversations`
      builds a conversation graph, each level once with all of its conversations, and
      `--probe` adds a probe's settings. `resave-tlk` writes a talk file back and
      checks it; `write-strings` writes a graph's strings into a mod's TLKs, all eight
      checked in memory before any is written. Commands that write a package refuse a
      path inside a game install (`cli/load.h`).
- `extern/coredcc/`: coredcc as a submodule, pinned to a commit. Its own submodule is
  litestl. Clone with `--recursive`, or run `git submodule update --init --recursive`.
- `tests/`: one executable per test on litestl's harness (`test_init`, `test_assert`,
  `return test_end()`), registered with `melevel_test` (`cmake/MelevelHelpers.cmake`).
- **No exceptions and no RTTI,** in every target, coredcc and litestl included (the
  user's decision, 2026-11-25). Use the `error_code` overloads of `std::filesystem` and
  `std::from_chars`, never anything that reports failure by throwing.
- Our targets build with `/W4 /WX`.
- **Tests that read game files** (`le3_reader_matches_lec`, `le3_offsets_match_lec`,
  `le3_resave_round_trip`, `le3_properties_reserialise`, `le3_edits_replay`,
  `le3_conversation_matches_builder`, `le3_graphs_check`, `le3_tlk_round_trip`) are
  registered only when `MELEVEL_LE3_DIR` (a CMake cache variable, or the environment at
  configure time) names the LE3 game folder and `build/dumps/` holds the exporter's dumps
  of the packages in `tests/le3_packages.json`. `tools/compare_dumps.py`,
  `tools/compare_offsets.py`, `tools/check_resave.py`, `tools/check_properties.py`,
  `tools/check_replay.py`, `tools/check_conversation.py`, `tools/check_graphs.py` and
  `tools/check_tlk.py` run them; `tools/tlk_dump.py` is a TLK reader sharing no code with
  melevel's. The TLK test needs the kits' TLKs and `Mount.dlc` copied into
  `build/baselines/tlk/<mod>/`. The conversation and graph tests also need each case's
  spec copied into `build/baselines/<case>/`, and for the specs in `tests/conversations/`,
  add-conversation's level of each in `build/baselines/<case>/run1/`. Tests that need a
  package without the game use `tests/hand_made_package.h`.

### Build and test

Through coredcc's `extern\coredcc\tools\devshell.cmd`, which loads the Visual Studio 18
environment (from Git Bash, set `MSYS_NO_PATHCONV=1`, or use PowerShell). Presets are
`native-clang` (clang-cl) and `native-msvc`, Ninja Multi-Config, with `-debug` and
`-release` (RelWithDebInfo) build and test presets. Output goes to `build/<preset>/`.

- Configure: `extern\coredcc\tools\devshell.cmd cmake --preset native-clang
  -DMELEVEL_LE3_DIR=<LE3 game folder>`
- Build: `extern\coredcc\tools\devshell.cmd cmake --build --preset native-clang-debug`
- Test: `extern\coredcc\tools\devshell.cmd ctest --preset native-clang-debug`
- Before committing code, build and test all four presets.

## Related repos

All are local checkouts in `C:\dev`. Other sessions may be working in them, so make
changes there only when asked, and in a worktree.

- `mass-effect-storylet-study`: the narrative graph and storylets. It owns the meaning of
  plot logic and the storylet compiler, which produces the edits this tool makes.
  `docs/gamedata.md` there defines the JSON schemas our output matches.
- `me-gamedata-export`: the C# exporter built on LEC. It owns reading the games: the JSON
  exports and its inspection commands. Its mod builders (`add-conversation`,
  `write-transitions`, `override-transitions`, `add-strings`, `add-emails`,
  `compile --write-cnd`) are interim: they stay in use until this tool replaces each, and
  get no new features.
- `coredcc`: the C++20 DCC library that edits use for commands and undo. The user says it
  has everything this tool needs now (2026-11-25), so the fit test doesn't hold up
  designing the first writer.
- `LegendaryExplorer`: LEX and LEC source, for reference.

The user has also installed UDK, at `C:\UDK\UDK-2015-01`, for the UnrealScript tooling.

<!-- default-rules:start (generated by the create-claude-md skill; edit Project rules instead) -->
## Default rules

### Code comments

- Ordinary code comments (not doc comments) are at most 5 lines.
  - Exception: about one longer comment per 200 lines of code is allowed, for things like a
    section overview or an explanation of a tricky algorithm.
- Doc comments (docstrings, JSDoc, Doxygen, `///`, and the like) have no length limit.
- Math-heavy comments (derivations, formulas, numerical reasoning) have no length limit.
- Temporary comments have no length limit, but must start with `CLAUDENOTE:` so they can be
  found and stripped later (`grep -rn "CLAUDENOTE:"`).

### Documentation and plans

- Documentation goes in `docs/`.
- Plans go in `docs/plans/` and must be committed to the repo, not left in a scratch folder
  or only in the conversation.
- Pressure-test every plan before implementing it, which means trying to falsify it. Always
  do this in a fresh subagent: give it the plan and the code, but not your reasoning, so its
  attempt is not anchored on the author's view. Tell it to:
  - List the claims the plan depends on (about the code, the data, performance, APIs) and
    try to prove each one false: read the code, run a quick experiment, or find a
    counterexample.
  - Construct concrete inputs or scenarios that would make the plan fail.
- Record in the plan file which claims survived, which broke, and how the plan changed.
- Keep a running debugging guide in `docs/debugging.md`. When a bug takes real effort to
  track down, add an entry: symptom, cause, fix, and how to spot it next time.

### File size

- When a source file grows past 35 KB, split it into smaller files.
- Split along real boundaries of responsibility, and give the pieces a subdirectory structure
  that reflects them (for example `parser/lexer.ts`, `parser/ast.ts`), not `foo1.ts` and
  `foo2.ts`.
- Generated files, vendored code, lockfiles, and data files are exempt.
<!-- default-rules:end -->
