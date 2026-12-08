# Getting started

From nothing to playing WARNO with mods. Single player only.

If you only want to make mods by wiring boxes, you can skip all of this: use the
**Nodes** workspace in [WARNO UltiMod](https://github.com/Samy109/WARNOUltiMod/releases/latest),
which has the loader built in and needs no compiler.

## 1. What you need

- Windows, 64-bit
- WARNO installed through Steam
- [Visual Studio](https://visualstudio.microsoft.com/downloads/) 2022 or later (the free
  Community edition is fine). In its installer, tick **Desktop development with C++**.

Visual Studio is needed because there is no ready-built download: you build the loader yourself.

## 2. Get the files

With git:

```powershell
git clone https://github.com/Samy109/WarnoModLoader
```

Without git: on the [repository page](https://github.com/Samy109/WarnoModLoader), press
**Code**, then **Download ZIP**, and extract it somewhere you can write to (not inside the game
folder or `Program Files`).

## 3. Open PowerShell in that folder

In File Explorer, open the `WarnoModLoader` folder, click the address bar, type `powershell` and
press Enter. All commands below are typed there.

## 4. Build

```powershell
powershell -ExecutionPolicy Bypass -File .\build.ps1
```

It ends with `Start-up test passed` and `Build OK`. The result is in `dist\`. Nothing has touched
the game yet.

## 5. Play

Close WARNO, then double-click **`Play with mods.bat`**, or run:

```powershell
powershell -ExecutionPolicy Bypass -File .\play.ps1
```

This copies the loader into the game folder, starts WARNO through Steam, waits, and removes the
loader when you quit. **Leave the window open while you play.**

If WARNO is not found through Steam, give its folder (the one containing `WARNO.exe`):

```powershell
powershell -ExecutionPolicy Bypass -File .\play.ps1 -Game "D:\SteamLibrary\steamapps\common\WARNO"
```

## 6. Check that it worked

Open `<WARNO>\wml\wml.log` (the `wml` folder inside the game folder). You should see lines
ending like these:

```
WML api 5, game build ..., ... classes indexed
loading hello
start-up complete
```

Then start a skirmish against the AI. With the default settings, `mission_log` writes every AI
mission to the same log. The main menu runs no AI, so nothing appears until a match starts.

The log is written afresh at each start of the game.

## 7. Turn on a mod that changes something

As installed, no mod changes how the game plays. To try the example, open
`<WARNO>\wml\wml.ini` in Notepad, set:

```ini
[example_ai]
enabled=1
```

and play again. The computer plans more attacks, and new attacks wait for units. All settings are
in the [configuration reference](CONFIGURATION.md).

## 8. Add mods

| You have | Put it in |
|---|---|
| a mod `.dll` | `<WARNO>\wml\mods\` |
| a [node graph](GRAPHS.md) `.wmlgraph` | `<WARNO>\wml\graphs\` |
| a mod's source folder | `mods\` in this repository, then run `build.ps1` again |

The `wml` folder appears after the first install. A mod DLL is a program that runs inside the
game with your user rights: only use ones from people you trust, preferably with source.

## 9. Remove

`Play with mods.bat` already removes the loader when you quit, so starting WARNO from Steam runs
it without mods. If you used `install.ps1`, or the window was closed early:

```powershell
powershell -ExecutionPolicy Bypass -File .\uninstall.ps1
```

This removes `XINPUT9_1_0.dll` from the game folder. Your `wml` folder (settings, mods, graphs,
log) stays; delete it by hand if you want no trace of your settings.

**Uninstall before playing multiplayer.**

## 10. Update the loader

```powershell
git pull
```

```powershell
powershell -ExecutionPolicy Bypass -File .\build.ps1
```

(Without git: download the ZIP again and copy your own `mods\` folders across.) Your `wml.ini`
in the game folder is kept. After a WARNO update, see [Game updates](UPDATING.md).

Something not working? [Troubleshooting](TROUBLESHOOTING.md). Ready to write one?
[Making mods](MAKING_MODS.md).
