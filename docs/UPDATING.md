# Game updates

The loader holds no fixed addresses for its hooks: at every start it finds each function in your
copy of the game, by class name or by a byte pattern. After most WARNO updates nothing needs
doing.

1. Start the game as usual. Nothing needs rebuilding.
2. Read `<WARNO>\wml\wml.log`.

| You see | Meaning | What to do |
|---|---|---|
| `game build ... is newer than the tested` | a new version; hooks are being looked up | check your mod behaves |
| `NAME: not found in this game version, hook skipped` | that function changed | report it, or wait for a loader update |
| `CLASS changed in this game version: hook refused` | the class gained or lost methods | the same |
| `cannot tell multiplayer apart ...; no mods loaded` | the safety check cannot work | the same |

A skipped hook is logged; the rest of the game and other mods carry on. When a loader update
is out, [update your copy](GETTING_STARTED.md#10-update-the-loader).

**One risk remains:** an update may change how a game object is laid out while its functions
still match. Reading it through `Mission`, `Engine` or `Brain` would then give wrong values.
Test mods that read game state before relying on them.
