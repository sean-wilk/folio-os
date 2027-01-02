# Folio Arcade

Three original games for the Daily development build. Each press runs a short simulation and draws one new frame. Time stands still while you think. Physics and collision rules live in this firmware. The smaller Marketplace games still run in the JSON app player. An older Daily build needs a firmware update to get the three games here.

## Play without a reader

Build the preview with Node 22, Python 3 and Zig on your path.

```sh
node arcade/build.mjs
```

The tested Zig version is 0.12.0-dev.1286+cc394431a. Set `ZIG` to an absolute executable path to select a specific installation. Open **out/arcade/Folio Arcade.html** locally in a browser with WebAssembly enabled. It includes the simulation, controls and a source ZIP. You can take the single file offline. Switch games without losing your place. Closing or reloading clears the runs. Only each game’s best score stays in browser storage. If storage is unavailable the score lasts for this session.

## Controls

The browser uses the arrow keys and Space. On Daily, open **Games** with the side buttons. Use the front arrows for left and right, the two side keys for up and down, and Select for the main action. Press Back to see the controls. Select resumes, Back again saves and exits, and Right offers a restart with confirmation. The built-in games use independent card records.

| Game | Left and right | Up and down | Select or Space |
| --- | --- | --- | --- |
| Cold Orbit | Turn 15 degrees | Thrust or drift | Fire |
| Breakwater | Slide the paddle | Fine movement left or right | Serve or let the ball travel |
| Starboard | Set launch power, then flip left or right | Both flippers or coast | Launch, then nudge when available |

**Cold Orbit**. Try Fire, Coast, Coast. The first rock splits into two moving fragments. Thrusting four times from a fresh start catches a diamond. Spread fires three projectiles for each of four shots. Pulse gives six heavy shots. Aim and coast freely between shots. Your ship keeps its momentum and wraps around the edge of the screen.

**Breakwater**. Clear six walls. The part of the paddle that hits the ball changes the angle of the return. Long flights advance faster between decisions. Follow the landing arrow, catch striped pickups to widen the paddle and strike solid bricks twice.

**Starboard**. Launch and follow the trail down to a flipper. When a flipper darkens, press the matching arrow. Coast to roll a held ball towards the tip. Light all four bumpers to score a 500 point bonus. Each ball starts with two nudges. Completing a set can refill one.

## Develop a game

The renderer uses a 432 × 512 monochrome playfield. Each world implements `start`, `step`, `valid`, `draw` and `hud`. Keep state bounded, self-contained and safe to reload. Use integer coordinates with fixed substeps for fast objects. Render from state without changing it. Any change to saved layouts needs a record version change and a migration or a fresh slot. The browser and the reader compile the same headers. No game file can supply executable instructions.

With Clang and the address and undefined behaviour sanitizers installed, run the following from the source root.

```sh
node arcade/test.mjs
```

This runs the mechanics suites, builds the preview and compares every playfield pixel and HUD value for three command traces. For integration tests in the full firmware tree, also run `python3 core/test/check.py`. These tests cannot measure panel refresh, ghosting or physical button latency.

Distributed under GPLv3. See LICENSE.

## Test on the Classic

[Record game timings while unplugged](../core/GAME-TIMINGS.md) with **Settings → Developer tools**. Read them over USB later.
