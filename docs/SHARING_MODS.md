# Sharing mods

Single player only. A code mod is a program that runs inside the game, so share source with it and
only install ones from people you trust.

## The quick way

- **Graphs, and mods you imported:** in UltiMod's Node Editor, **Export**.
- **A C++ mod you wrote:** `powershell -ExecutionPolicy Bypass -File .\share.ps1 mymod`. It builds
  the mod and puts `mymod.zip` (with source, licence and `mods\mymod\mymod.ini` if you have one) in
  your Downloads.

## What to send

| You made | Send |
|---|---|
| a node graph | the `.wmlgraph` file (from `%USERPROFILE%\.warno-mod-maker\graphs`) |
| a code mod | a zip, laid out as below |

```
MyMod.zip
  mymod.dll        the built mod (from dist\wml\mods)
  mymod.ini        optional: its [mymod] settings section, with defaults
  source\mod.cpp   its source
  LICENSE          GPL-3.0, as it is built against the loader's headers
  README.txt       what it does, which game version you tested, what is untested
```

The settings file and its `[section]` must have the same name as the DLL. Never include game files.

## How players install it

**With WARNO UltiMod** (easiest): Node Editor, **Import**, pick the zip, `.dll` or `.wmlgraph`,
press **Add to game**, then start WARNO from Steam. Settings are added to `wml.ini` the first
time; edit them there afterwards. Remove a code mod from the **Export** button's menu.

UltiMod checks what it imports. It refuses programs and scripts, packed libraries, and code mods
that use the network, start programs or touch accounts, so keep a mod to what a game mod needs.

**With the loader alone:** run `Play with mods.bat` once so the folders exist, then:

1. copy the `.dll` to `<WARNO>\wml\mods\`, or the `.wmlgraph` to `<WARNO>\wml\graphs\`
2. paste the settings section into `<WARNO>\wml\wml.ini`
3. run `Play with mods.bat` again

## Check before you share

- Remove test logging you do not want players to have.
- Try it on a fresh settings file, so your own tweaks are not hiding a bad default.
- Say plainly what has and has not been played in a match.
- Say whether it needs an NDF mod, or clashes with AI ones ([using both](NDF_MODS.md)).

`<WARNO>\wml\wml.log` is what to ask for when someone reports a problem.
