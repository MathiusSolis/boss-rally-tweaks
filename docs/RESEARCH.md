# Boss Rally research notes

Boss Rally (PC, 1999, Boss Game Studios / SouthPeak Interactive; CD USA), a port of the Nintendo 64 Top Gear Rally.
Notes from the reverse engineering for boss-rally-tweaks. Addresses are for `BRGlide.dll` (MD5
5d6417cd547097fd00954c6874f85e97), image base 0x10000000; in `.text`, file offset = VA - 0x10000C00.

## Start-up

`BRally.exe` reads `Driver` from `BossRally.ini`, loads `BRGlide.dll` (Glide 2) or `BRD3D.dll` (Direct3D 6) and calls
their export `RallyMain`. Each DLL is a whole build of the game for one renderer. `BossRally.exe` launches `BRally.exe`
and the intro video.

## Frame rate: fixed 30 Hz logic, interpolated drawing

The game logic runs at a fixed 30 steps per second, as on the Nintendo 64, and the drawing is interpolated between the
last two steps. The game has no frame cap of its own: the 60 fps it shows come from vertical sync at the 60 Hz that it
asks Glide for. Tested live (2026-12-30): with vertical sync off and dgVoodoo's FPSLimit at 120, the game shows about
120 fps at the right speed, with the race clock and the cars unchanged.

| What | VA |
|---|---|
| Main loop | 0x10019A70 |
| Millisecond clock (QueryPerformanceCounter, else timeGetTime) | 0x1006E280 |
| 30 Hz accumulator: target += {33, 33, 34} ms | 0x1001C583 (table 0x100A95B8) |
| Wait: while now < target, draw | 0x1001C5F9 - 0x1001C646 |
| A frame is forced after 4 steps without one, or 333 ms | 0x1001C5BD, 0x1001C601 |
| Game state copied to a triple buffer | 0x10013F20 |
| Interpolated drawing: t += ms * 0.03, clamped to 0..1 | 0x100131E0 (constant 0x100772A8) |
| Whole scene | 0x10011FA0 |
| Present: waits for grBufferNumPending() == 0, then grBufferSwap(1) | 0x1001DD50 (the push of 1 at 0x1001DD62) |
| Game and race clock: +33/33/34 ms per logic step | 0x1006E360 / 0x1006E3B0 / 0x1006E350 |
| Measured time per step, in seconds | 0x1002E186 -> 0x106E9D8C |

- `BossRally.ini` reads `Interpolate=0|1` (at 0x100082CD, variable 0x100A5EAC, 1 by default). With 0 the game is
  drawn at the logic's 30 fps.
- No interpolation when the camera jumps more than 10 units between two states (100 = squared distance), or when the
  logic is late.
- `grSstWinOpen` always asks for GR_REFRESH_60Hz (argument 0). Its pushes for the resolutions are at VA 0x1001DE03,
  DE23, DE43, DE63, DE83, DEA3, DEC3, DEE3, DF03, DF20, DF3D, DF5A and DF77 (smaller resolutions not listed).
- Built-in `%6.2f FPS` counter (0x10011EA0): flag 0x10B73538, toggled with the F key in a race (0x10070B9E).

## Above 60 fps

- Live test: `BRGlide.dll` file offset 0x1D163, `01` -> `00` (bytes at 0x1D162: `6A 01 E8 09 4C 05 00`) turns vertical
  sync off; dgVoodoo `FPSLimit = 120` caps the rate.
- Possible cosmetic side effect: sliding panels and screen wipes (0x100186E0) move once per drawn frame by the logic
  step's time, so they run faster the more frames are drawn.
- Not reviewed yet: the menus' timing and `BRD3D.dll`.
