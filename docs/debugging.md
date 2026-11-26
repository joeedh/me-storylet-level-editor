# Debugging guide

Running notes on how to diagnose problems in this project. Add an entry whenever a bug
took real effort to find, or when you learn a diagnostic technique worth reusing.

## Entry format

- **Symptom:** what you saw
- **Cause:** what was actually wrong
- **Fix:** what changed (commit hash if useful)
- **How to spot it next time:** the check, log, or tool that reveals it

## Entries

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
