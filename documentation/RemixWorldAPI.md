# Remix World API

How a game integration tells Remix which world or cell the game shows, and how it learns which objects it need not draw.
Both are `SetGameValue` / `GetGameValue` conventions (see
[`RemixApi.md`](../docs/RemixApi.md#game-state--setgamevalue--getgamevalue)); there is no typed function for them.

Games that reuse the same coordinates for several worlds need it. In Fallout 4 and New Vegas every interior cell
sits near the origin, so without it a zone made for one interior would also apply in every other interior and at
the same spot outdoors.

## Key

| Key | Value | Not set | Read by |
|---|---|---|---|
| `__world.id` | any text that names the world or cell the game shows, for example a cell or worldspace name | no world known | Zones with "Only in world" set (`remix:zone:world`, [`RemixZones.md`](RemixZones.md#only-in-world)), while `rtx.zones.enable` is on |

The plugin chooses the names. They only have to match what mods write in `remix:zone:world`, so use names a modder
can read off the game (an editor ID, a cell name), and keep them stable between versions. Set the value whenever
the world changes, before the first frame of the new world; the runtime reads it every frame on the render thread.
Erase it, or set it to an empty string, while no world is loaded.

A zone with a world set counts only while `__world.id` equals that text exactly (case matters). While the value is
not set, such zones do not count. Zones without a world always count.

## Objects the game need not draw in every frame

A mod or a wrapper that controls what the engine draws can leave out objects that do not change and draw each of them
only every few frames. With `rtx.antiCulling.object.framesToKeepStillObjects` (off by default) the path traced picture
shows such an object all the same. The rules are in [Anti-culling](AntiCullingSystem.md#still-objects-drawn-only-every-few-frames).

| Key | Value | Not set | Set by |
|---|---|---|---|
| `__world.framesToKeepStillObjects` | how many frames an object stays, counted from the frame it was last drawn in | the same as `0`: draw everything in every frame | the runtime. Read it with `GetGameValue` |

The value is `0` while the picture is not path traced, for example while shaders compile or when ray tracing is switched
off in the menu. The game's own picture then shows only what the game draws, so everything has to be drawn. Through the
bridge `GetGameValue` waits for the runtime, so do not ask in every frame. Ask once a second until the value is above 0,
and from then on only while the Remix menu is open (`GetUIState`).
