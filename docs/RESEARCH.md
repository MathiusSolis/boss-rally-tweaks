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

## Wide screen

The game is a port of the N64 display lists: the scene (0x10011FA0) builds a GBI list and an interpreter
(0x1001E200-0x10021A00) draws it with Glide 2. Its picture has the size of the Glide resolution in use (0x100A7514 x
0x100A7518; 320x200 to 1600x1200, 856x480 among them), and dgVoodoo stretches it over the screen: at a 4:3 resolution on
a wide screen everything is stretched; at 856x480 the game itself is Vert-.

### 3D

| What | VA |
|---|---|
| guPerspective(mtx, perspNorm, fovy, aspect, near 0.8, far, 1.0), called from 0x1002D5F1 | 0x10029FE0 |
| Per view: fovy = (h/w) * camera fov * 4/3 * 57.296, aspect = w/h, of the viewport | 0x1002D534 |
| Camera: forward +0, right +0x10, up +0x20, position +0x30, fov +0x40 (radians, 0x100AA03C = pi/6) | |
| Far distance, 400 | 0x100AA040 |
| Culling frustum: half width sin(fov) * far (call 0x1002D3D9), half height = that * h/w (call 0x1002D3F1) | 0x1002D362 |
| Its corners flattened into a 64x64 grid mask: track and cars are culled with it | 0x10034010 |
| Viewport (x, y, width, height, scissor; negative width mirrors); calls 0x10012137, 0x1001264E (rear view mirror), 0x100129FA, 0x100130E2 | 0x1002C0F3 |
| Sky: 3D geometry with the same projection (or a fill rectangle) | 0x10015630 |

The vertical view at 4:3 is the camera fov itself (30 degrees), 39 across.

Hor+: at the guPerspective call, fovy is multiplied by (W*3)/(H*4) (W x H the game's resolution) and aspect by
k = screen shape / (W/H); the culling half width is multiplied by screen shape * 3/4.

### 2D

| What | VA |
|---|---|
| Fill rectangle (x0, y0, x1, y1), calls 0x1001E371, 0x1001E75A; clamps to the scissor (0x105D17BC left, 0x105D17B8 right) | 0x1001E380 |
| Texture rectangle, four calls of the triangle clipper at 0x10021962-0x100219B8 | 0x100215C0 |
| w of texture rectangles, GBI command 0xDE (1.0 for the HUD) | 0x100A9A54 |
| Triangle clipper | 0x1001EE70 |
| Orthographic projection (HUD geometry, w = 1) | 0x1002D72E |
| Particles: projected on the CPU with view * guPerspective (0x10396EB8), drawn as texture rectangles with w = their depth; calls 0x10011854, 887, 8C0, 8DC, 0x10011C3E; half width ftol at 0x1001147B | 0x10011300 |
| Loading screen, drawn with Glide directly | 0x1006C990 |

So 2D is: a rectangle (fill, or texture with w = 1), or a triangle whose vertices all have oow = 1. The mod squeezes
those into the middle 4:3 (scissor with them), except what spans the whole width (clears, fades).

The unused function 0x1002D62F (512x384, fovy 45) also calls guPerspective and is left alone.

### Limits the wider view runs into (0.1.0 -> 0.1.1)

The culled area grows about 2.7 times at 32:9, and two fixed buffers were too small for it.

| What | VA |
|---|---|
| Visible cells of the grid mask, (x, y, distance) x 192, filled row by row; past 192 the rest is dropped | 0x1000E320, list 0x1035F7E8 - 0x1035FAE9 |
| Its operands | 0x1000E354, E359, E387, E38F, E3CB, E407, E492, E4A9 |
| Matrix allocator: 256 per frame buffer (0x10B1CF20); every later request gets the same 257th | 0x10062500, count 0x10B24FA0, buffer 0x106ED67C |

- Dropped cells: terrain missing at the sides (the high-y rows go, wherever they are around the camera).
- Shared matrix: objects are drawn with another object's matrix, huge flat polygons across the screen.

The mod moves both into its own memory (4096 entries, the whole 64x64 grid). The display list interpreter takes raw
pointers (no N64 segments). Both causes come from the code; the log says when a frame goes past the old limits.
Not changed: objects also carry per-sector hide flags (object +0x48 against 0x10396EB4), authored for the 4:3 view.

### Geometry without the depth buffer

The vertex loaders used with the depth test off (0x10023110, 0x10023360) store oow = 1/65535 (0x37800080) instead of
1/w. The speedometer needle (0x100140B0, orthographic, untextured: triangles at 0x10020CF0 -> 0x1001FF60) is drawn
that way, as is the sky (perspective). The mod tells them apart by the clip w kept in the interpreter's vertex
(0x105CE318 + i * 0x68, w at +0x58): 1 for the orthographic projection.
