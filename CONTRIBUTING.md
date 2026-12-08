# Contributing

## Layout

| Path | Contents |
|---|---|
| `loader/` | the loader: start-up, multiplayer guard, hooking, the shared decision layer |
| `include/wml/` | headers mods build against |
| `mods/` | included mods; `mods/graphs` runs node graphs, `mods/pincer` is the custom mission example |
| `templates/` | starting point for a new mod |
| `tests/` | offline tests and a stand-in program for the start-up test |
| `tools/` | Python scripts that generate headers and docs |

## Build and test

```powershell
powershell -ExecutionPolicy Bypass -File .\build.ps1
```

This builds everything and runs the start-up test. To also check hooks and mods against your
copy of the game, without starting it:

```powershell
.\dist\tests\wml_tests.exe "X:\path\to\WARNO\WARNO.exe"
```

Add full paths to mod DLLs to check those too. Check graph files with `--graph <files>`.

Offline tests show that hooks can be placed and the rules hold. They do not show that a mod
behaves well in a match: say in a pull request what you played.

## Releasing

`package.ps1 -Version x.y.z` builds and packs the download. Tag the same commit `vx.y.z`, so
the source of every released binary is available.

## Generated files

Do not edit these by hand. The scripts need Python 3 and take the repository folder:

| Command | Writes |
|---|---|
| `python tools/gen_api.py .` | `wml_ai_hooks.h`, `HOOKS.md`, `WHICH_HOOK.md` |
| `python tools/gen_slots.py .` | `wml_slots.h`, `METHOD_NAMES.md` |
| `python tools/gen_events.py .` | `mods/graphs/events.inc`, `events.tsv` |

Hook descriptions are in `tools/gen_api.py`, advice on use in `tools/hook_guidance.py`.

## Ground rules

- No game files or game code in the repository.
- Nothing for multiplayer, for hiding the loader, or for ownership, DLC, account or online code.
- Mods that change behaviour should use the shared decision layer where it covers the case.
- Contributions are under the [GPL-3.0](LICENSE).

If you change the node language, the editor in
[WARNO UltiMod](https://github.com/Samy109/WARNOUltiMod) needs the same change and a copy of the
new `events.tsv` and `graphs.dll`.
