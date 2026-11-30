# me-storylet-level-editor

`melevel` is a headless C++ tool for modding Mass Effect Legendary Edition levels. It
loads a level's packages, analyses their Kismet and makes undoable edits, then writes the
edited packages to an output folder. Its main users are LLMs, so every command prints one
JSON document.

It is the writing half of
[mass-effect-storylet-study](https://github.com/joeedh/mass-effect-storylet-study). The
study owns the narrative graph, the storylets and the meaning of plot logic; its storylet
compiler decides which edits to make, and `melevel` makes them.

## What it does

Working today, on LE3, each played in game:

- Reads packages and writes them back, uncompressed, with their stored file offsets
  corrected. Round trips are checked against the source.
- Builds custom unvoiced conversations from the study's conversation graph:
    - checks on nodes, several starts, silent nodes and several conversations per level;
    - speakers besides the owner, including speakers with no actor in the level;
    - lines the player can skip that still end by themselves.
- Writes a mod's TLK files, with separate male and female text.

Planned: LE2 support, Kismet edits, conditionals, transitions, a mod's Coalesced file,
building whole mods, and read-only spatial queries such as "what can the player reach from
here". `docs/plans/` holds the plan for each piece of work.

## Rules it keeps

- It never writes to a game install. Commands that write refuse a path inside one.
- Nothing derived from game files is committed. Generated output goes in `build/`.
- Oodle is loaded from the game's own DLL at run time and is never redistributed.
- Formats are learned from
  [Legendary Explorer](https://github.com/ME3Tweaks/LegendaryExplorer), but the
  code is our own and doesn't link its libraries.

## Building

Requirements: Windows, Visual Studio 2026 (version 18) with clang-cl, CMake and Ninja.

Clone with submodules, since [coredcc](https://github.com/joeedh/coredcc) (the undo and
command library) is one:

```
git clone --recursive https://github.com/joeedh/me-storylet-level-editor.git
```

Run the build through coredcc's dev shell, which loads the Visual Studio environment:

```
extern\coredcc\tools\devshell.cmd cmake --preset native-clang -DMELEVEL_LE3_DIR=<LE3 dir>
extern\coredcc\tools\devshell.cmd cmake --build --preset native-clang-debug
extern\coredcc\tools\devshell.cmd ctest --preset native-clang-debug
```

- Presets: `native-clang` and `native-msvc`, each with `-debug` and `-release` builds.
- Output goes to `build/<preset>/`.
- `MELEVEL_LE3_DIR` is optional. Without it, the tests that read game files aren't
  registered. Those tests also need dumps from `me-gamedata-export` in `build/dumps/`;
  see `CLAUDE.md` for the details.

## Usage

```
melevel <command> [args] [--out <file>]
```

Every command prints JSON. Errors print `{"error": {"message": ...}}` and exit with
code 1. `--out` writes the result to a file instead of standard output.

| Command | What it does |
|---|---|
| `dump` | Dumps a package, using the keys of `me-gamedata-export`'s dumps |
| `offsets` | Lists the file offsets stored in export data |
| `resave` | Writes a package back and checks the result against the source |
| `reserialise` | Rewrites every export's properties from the schemas and compares them |
| `replay` | Rebuilds a built package through the editor, undoing and redoing every edit |
| `compare` | Compares two packages by value |
| `add-conversation` | Builds one conversation spec into a copy of its host level |
| `build-conversations` | Builds a conversation graph, each level once |
| `resave-tlk` | Writes a talk file back and checks it |
| `write-strings` | Writes a graph's strings into a mod's eight TLKs |
| `version` | Prints the tool and coredcc versions |

## Layout

- `source/ue3/`: Unreal Engine 3 packages: reading, writing, schemas, properties, TLKs.
- `source/level/`: the package editor, whose edits are undoable coredcc commands.
- `source/kismet/`: creates Kismet sequence objects, links and Matinee data.
- `source/app/`: conversation and string writers, and the study's input formats.
- `source/cli/`: the `melevel` command line.
- `tests/`: one executable per test.
- `tools/`: Python scripts that run the game-file tests and compare outputs.
- `docs/`: design notes, plans and a debugging guide.

## Related projects

- [mass-effect-storylet-study](https://github.com/joeedh/mass-effect-storylet-study): the
  narrative graph, storylets and storylet compiler. Its `docs/gamedata.md` defines the
  JSON formats `melevel` reads and prints.
- `me-gamedata-export`: a C# exporter built on Legendary Explorer's core library. It
  exports game data as JSON, and its mod builders do the jobs `melevel` doesn't do yet.
- [coredcc](https://github.com/joeedh/coredcc): the C++20 library behind the editor's
  commands and undo.

## License

MIT. See `LICENSE`.
