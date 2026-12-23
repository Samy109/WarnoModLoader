# Getting started

From nothing to playing WARNO with mods. Single player only.

If you only want to make mods by wiring boxes, you can skip all of this: use the
**Runtime Mod Loader** step in [WARNO Studio](https://github.com/Samy109/WARNOStudio/releases/latest),
which has the loader built in and needs no compiler.

## 1. What you need

- Windows, 64-bit
- WARNO installed through Steam

To only play with mods, nothing else. To build the loader or write your own mods, see
[building from source](#building-from-source).

## 2. Download

Get `WarnoModLoader-<version>.zip` from the
[latest release](https://github.com/Samy109/WarnoModLoader/releases/latest).

Before extracting, right-click the zip, choose **Properties**, and tick **Unblock** if the box is
there. Then extract it somewhere you can write to (not inside the game folder or `Program Files`).

## 3. Open the folder

Open the extracted `WarnoModLoader-<version>` folder. To type the commands below, click the
address bar in File Explorer, type `powershell` and press Enter.

## Building from source

Skip this if you downloaded the release.

1. Install [Visual Studio](https://visualstudio.microsoft.com/downloads/) 2022 or later (the free
   Community edition is fine). In its installer, tick **Desktop development with C++**.
2. Get the source with `git clone https://github.com/Samy109/WarnoModLoader`, or on the
   repository page press **Code**, then **Download ZIP**.
3. In PowerShell in that folder, run:

```powershell
powershell -ExecutionPolicy Bypass -File .\build.ps1
```

It ends with `Start-up test passed` and `Build OK`. The result is in `dist\`. Nothing has touched
the game yet.

## 4. Play

Close WARNO, then double-click **`Play with mods.bat`**, or run:

```powershell
powershell -ExecutionPolicy Bypass -File .\play.ps1
```

This copies the loader into the game folder, starts WARNO through Steam, waits, and removes the
loader when you quit. A second, minimised window stands by: if you close the first one early, it
removes the loader once WARNO is closed. A loader you put in yourself with `install.ps1` is left
in.

If WARNO is not found through Steam, give its folder (the one containing `WARNO.exe`):

```powershell
powershell -ExecutionPolicy Bypass -File .\play.ps1 -Game "D:\SteamLibrary\steamapps\common\WARNO"
```

## 5. Check that it worked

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

## 6. Turn on a mod that changes something

As installed, no mod changes how the game plays. To try the example, open
`<WARNO>\wml\wml.ini` in Notepad, set:

```ini
[example_ai]
enabled=1
```

and play again. The computer plans more attacks, and new attacks wait for units. All settings are
in the [configuration reference](CONFIGURATION.md).

## 7. Add mods

| You have | Put it in |
|---|---|
| a mod `.dll` | `<WARNO>\wml\mods\` |
| a [node graph](GRAPHS.md) `.wmlgraph` | `<WARNO>\wml\graphs\` |
| a mod's source folder | `mods\` in the source, then [build](#building-from-source) |

The `wml` folder appears after the first install. A mod DLL is a program that runs inside the
game with your user rights: only use ones from people you trust, preferably with source.

## 8. Remove

`Play with mods.bat` already removes the loader when you quit, so starting WARNO from Steam runs
it without mods. If you used `install.ps1`, or both windows were closed (or the PC shut down)
mid-game:

```powershell
powershell -ExecutionPolicy Bypass -File .\uninstall.ps1
```

This removes `XINPUT9_1_0.dll` from the game folder. Your `wml` folder (settings, mods, graphs,
log) stays; delete it by hand if you want no trace of your settings.

**Uninstall before playing multiplayer.**

## 9. Update the loader

Download the new release and extract it to a new folder. Copy across any mods of your own. Your
`wml.ini`, mods and graphs in the game folder are kept.

From source: `git pull`, then run `build.ps1` again.

After a WARNO update, see [Game updates](UPDATING.md).

Something not working? [Troubleshooting](TROUBLESHOOTING.md). Ready to write one?
[Making mods](MAKING_MODS.md).
