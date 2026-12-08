# Troubleshooting

First look at `<WARNO>\wml\wml.log`.

## Building and installing

| Message or symptom | What to do |
|---|---|
| `Visual Studio with the C++ x64 tools was not found`, or `vswhere.exe` not recognised | install Visual Studio with **Desktop development with C++** |
| `running scripts is disabled on this system` | use the full `powershell -ExecutionPolicy Bypass -File ...` form |
| `build failed: <name>` | read the compiler error above it; `<name>` is the mod or part that failed |
| `WARNO was not found through Steam` | add `-Game "X:\path\to\WARNO"` |
| `Close WARNO before installing` / `WARNO is already running` | quit the game; check Task Manager for `WARNO.exe` |
| `XINPUT9_1_0.dll already exists and was not installed by this loader` | another tool uses the same file; remove that tool first |
| `XINPUT9_1_0.dll is missing` | from source: run `build.ps1`; from the release: download it again, and check your antivirus |
| `WARNO did not start` | start Steam, sign in, and run it again |
| Antivirus removes the DLL | loaders that run code inside a game are often flagged; the source is public and you can build it yourself; decide whether to allow it |

## No `wml.log`

- The loader is not installed. `Play with mods.bat` removes it when you quit; start the game
  with it, not from Steam.
- `[loader]` `enabled=1` is missing from `<WARNO>\wml\wml.ini`. Without it the loader does
  nothing, on purpose.

## Messages in `wml.log`

| Message | Meaning |
|---|---|
| `start-up complete` | all is well |
| `<mod>: disabled in wml.ini` | its section has `enabled=0` |
| `LoadLibrary failed` | not a 64-bit DLL, or it needs a library you do not have |
| `no WmlModInit export` | the DLL is not a mod, or `WML_EXPORT` is missing |
| `WmlModInit failed` | the mod returned 0; the lines above say what was refused |
| `refused: only possible inside WmlModInit` | the mod tried to register too late |
| `there is no hook called '...'` | wrong name given to `watch` |
| `conflict: ... wants to decide ...` | two mods replace the same decision; set [`order`](CONFIGURATION.md) or disable one |
| `... has a raw hook on ...` | a warning that one mod could override others there |
| `not found in this game version, hook skipped` | WARNO changed; see [Game updates](UPDATING.md) |
| `changed in this game version: hook refused` | the same |
| `is newer than the tested` | a warning: check your mods still behave |
| `cannot tell multiplayer apart` | the safety check failed, so no mods load |
| `guard: multiplayer session, mod hooks switched off` | expected online |
| `orders: sending ...` | normal, for the first orders of a match |
| `unit panel: showed a weapon with no details as empty` | the loader caught a case that would have crashed the game |
| `unit orders are not available` | WARNO changed: orders and custom missions are off until a loader update |
| `custom missions are not available` | the same |
| `create_mission: not a computer player and a mission descriptor` | the mod passed the wrong objects |
| `create_mission: limit of 50 reached` | no more are started this match |

## In the game

| Symptom | What to do |
|---|---|
| Nothing different | the included mods only log until you [turn one on](GETTING_STARTED.md#6-turn-on-a-mod-that-changes-something); the AI runs only in a match against it |
| A graph does nothing | look for its file name in the log; check it is in `wml\graphs\` |
| Crash | disable mods one at a time with `enabled=0`; to rule the loader out, run `uninstall.ps1` |
| A custom mission's units stand still | orders repeated every tick restart them; space them out. Check the target positions in the log |
| Slow | turn off `tracer` and `probe`; keep callbacks on danger and path cost tiny |

## Reporting a problem

Open an [issue](https://github.com/Samy109/WarnoModLoader/issues) with the `wml.log`, the WARNO
version, and which mods were on. Check the log for anything private before posting it.
