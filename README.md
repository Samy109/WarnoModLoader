# WARNO Mod Loader

Code mods for [WARNO](https://store.steampowered.com/app/1611600/WARNO/): change how the game's
AI actually decides, not only the NDF settings it reads.

- **[Custom missions](docs/CUSTOM_MISSIONS.md)**: run the computer's units with your own code
- **See the battlefield**: unit positions, kinds, owners, health, and which enemies the computer can
  see
- **Act on it**: order units, start or cancel missions, hold launches, change damage and routes
- **84 named, typed hooks** on the strategic AI and core gameplay, plus hooks without a signature
  for any class method or almost any function
- **Mods without code**: [node graphs](docs/GRAPHS.md), built visually in
  [WARNO Studio](https://github.com/Samy109/WARNOStudio)
- **Mods that don't collide**: the loader calls the game and combines what each mod asks for
- No game files are changed, and the loader removes cleanly

> **Status: early.** Windows, 64-bit, single player. Tested on WARNO build `1796897512`.
> Run in a skirmish on the previous build (1794999472): 76 of the 84 named hooks, custom missions and
> unit orders, unit health and positions, and starting a mission. The current build was checked against
> the program file only. Each has had little testing. The signature-free hooks have not
> run in a match. After a WARNO update most hooks are found again on their own; unit positions work
> only on the tested build.

## Download and play

Get the zip from the [latest release](https://github.com/Samy109/WarnoModLoader/releases/latest),
extract it and double-click **`Play with mods.bat`**. [Getting started](docs/GETTING_STARTED.md)
covers every step.

## Build from source

Only needed to write C++ mods or change the loader. Needs Visual Studio with **Desktop development with C++**.

```powershell
git clone https://github.com/Samy109/WarnoModLoader
cd WarnoModLoader
powershell -ExecutionPolicy Bypass -File .\build.ps1
powershell -ExecutionPolicy Bypass -File .\install.ps1
```

Then double-click **`Play with mods.bat`** whenever you want to play modded: it puts the loader in,
starts WARNO and takes the loader out when you quit. After a launch, read `<WARNO>\wml\wml.log`.

| Script | Does |
|---|---|
| `build.ps1` | builds the loader and mods into `dist\`, and runs the self-tests |
| `share.ps1 mymod` | packs one of your mods into a zip to send |
| `package.ps1` | packs the release zip |
| `Play with mods.bat` / `play.ps1` | installs, plays, and removes the loader when you quit |
| `install.ps1` | puts the loader in and leaves it there |
| `uninstall.ps1` | removes the loader; the game starts unmodified |
| `remove_after.ps1` | started by `play.ps1`: removes the loader if its window is closed early |
| `check_match.ps1` | after a match with the tracer on: which hooks ran |

## Documentation

| Read | For |
|---|---|
| [Getting started](docs/GETTING_STARTED.md) | every step from nothing to playing, and removing it |
| [Troubleshooting](docs/TROUBLESHOOTING.md) | errors and log messages |
| [Configuration](docs/CONFIGURATION.md) | every setting in `wml.ini` |
| [Making mods](docs/MAKING_MODS.md) | from nothing to a working mod, with recipes |
| [Node graphs](docs/GRAPHS.md) | mods without writing code |
| [How mods avoid colliding](docs/COMPATIBILITY.md) | watch, adjust, veto, replace, load order |
| [Which hook should I use?](docs/WHICH_HOOK.md) | by goal, and when to use each hook |
| [Sharing mods](docs/SHARING_MODS.md) | what to send, and how others install it |
| [With NDF mods](docs/NDF_MODS.md) | using both together, and avoiding conflicts |
| [Custom missions](docs/CUSTOM_MISSIONS.md) | missions with your own behaviour |
| [Examples](docs/EXAMPLES.md) | complete mods for each kind of hook |
| [API reference](docs/API.md) | every function a mod can call |
| [Hook reference](docs/HOOKS.md) | signatures, behaviour, confidence, object layouts |
| [How it works](docs/HOW_IT_WORKS.md) | the loader and the AI's structure |
| [Hook anything](docs/HOOK_ANYTHING.md) | things with no named hook |
| [Method names](docs/METHOD_NAMES.md) | named vtable slots per class family |
| [Game updates](docs/UPDATING.md) | what happens after a WARNO patch |
| [Contributing](CONTRIBUTING.md) | layout, tests, generated files |

## Included mods

| Mod | What it does | Changes the game? |
|---|---|---|
| `hello` | proves the loader runs | no |
| `mission_log` | logs every AI mission and its states | no |
| `tracer` | counts calls to every named hook (off by default) | no |
| `probe` | counts calls to any classes you name in `wml.ini` (off by default) | no |
| `graphs` | runs the [node graphs](docs/GRAPHS.md) in `wml\graphs` | only as your graphs say |
| `pincer` | a custom mission: attacks from two sides (off by default) | yes |
| `example_ai` | more attacks; new attacks wait for units (off by default) | yes |

## Fair play

**Single player only.** The loader switches every hook off while the game flags a multiplayer
session. It behaved in a solo skirmish but has **not been tested online**, so run
`uninstall.ps1` before playing multiplayer. Code for ownership and DLC checks, accounts, online
services and networking cannot be hooked. If you use `Play with mods.bat`, starting the game from
Steam afterwards runs it without the loader.

## Legal

An unofficial community project, not affiliated with or endorsed by Eugen Systems. WARNO is
their trademark and their work. This repository contains no game files or game code beyond short byte
patterns used to locate functions. Modding may be limited by the game's terms: check them, and use
this at your own risk.

Licensed under the [GNU General Public License v3.0](LICENSE).
