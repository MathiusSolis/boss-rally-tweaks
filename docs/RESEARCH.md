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

- `BossRally.ini` reads `Interpolate=0|1` (at 0x100082CD, variable 0x100A5EAC, 1 by default; the only other reference is
  the test at 0x1001336C). With 0 every draw shows the newest state (t = 1) and always counts as drawn, so the wait
  loop redraws the same picture until the next step is due (30 different pictures a second; from the code).
- No interpolation when the camera jumps more than 10 units between two states (100 = squared distance), or when the
  logic is late.
- `grSstWinOpen` always asks for GR_REFRESH_60Hz (argument 0). Its pushes for the resolutions are at VA 0x1001DE03,
  DE23, DE43, DE63, DE83, DEA3, DEC3, DEE3, DF03, DF20, DF3D, DF5A and DF77 (smaller resolutions not listed).
- Built-in `%6.2f FPS` counter (0x10011EA0): flag 0x10B73538, toggled with the F key in a race (0x10070B9E).

## Frame pacing by the mod (since 0.4.0)

INI `FrameRate`: `native` or 60 to 360 (list), applied live. dgVoodoo's `FPSLimit` must be 0.

- **Hook**: `BRGlide.dll`'s `grBufferSwap` import. Every present goes through it: the present function 0x1001DD50 is
  called through the pointer at 0x106B7AB8 (end of the scene at 0x10023C1D, loading screen 0x1006CD06 / CD5E, and
  0x10041DBE).
- **Limiter** (before the swap): an even schedule on QueryPerformanceCounter, `next += 1/rate`, waiting with Sleep(1)
  (timeBeginPeriod(1)) and a spin for the last 2 ms. Less than a frame late: no wait, schedule kept (no drift, no
  burst). More than a frame late (loading, stall): new schedule from now.
- **Interpolation**: the draw (0x100131E0) takes t from the clock at its start, which is right after the previous
  swap, so evenly spaced swaps give evenly spaced pictures.
- **Logic**: untouched. Its target (0x105BCAF0) advances by 33, 33, 34 ms, so a step started late (at most about one
  frame, while the mod waits) does not drift. The forced draw after 4 steps or 333 ms is not reached by these waits.
- **Native**: the variable is 0 and the wait loop's draw call (0x1001C624) is hooked: each step is drawn once, then the
  mod waits on the game's clock (0x1006E280) until the next step is due and returns "drawn". The presents follow the
  logic's own schedule, with no second clock to beat against it; the swap limiter is left at 60 for other screens.
- The variable 0x100A5EAC is written each frame, since the game reads `BossRally.ini` after the mod is loaded.
- The only other use of the frame time measured after the present (0x10023C23 -> 0x105D17E0) is the FPS counter.
- With `VSync = on` the game's 60 Hz caps the rate at 60.

## Above 60 fps

- Live test: `BRGlide.dll` file offset 0x1D163, `01` -> `00` (bytes at 0x1D162: `6A 01 E8 09 4C 05 00`) turns vertical
  sync off; dgVoodoo `FPSLimit = 120` caps the rate (replaced by the mod's limiter in 0.4.0).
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

## Draw distance (0.2.0)

The track is in memory as a whole (objects per track: amazon 744, coast 673, desert 804, mine 597, mountain 615,
race 386, bonus 264; object count at offset 0x64 of the `.trk`, big-endian, kept at 0x106EED3C). What is drawn each
frame comes from a 64x64 grid of 32-unit cells around the track.

### What limits it by distance

| What | VA |
|---|---|
| Far distance, 400, only read by the scene (0x10011FA0): culling frustum (0x1002D362) and guPerspective (0x1002D534). Two players: x0.65; rear view mirror: x0.2 culling, x0.3 projection | 0x100AA040 |
| Frustum edges rasterised into the grid mask; coordinates clamped to the grid | 0x10034010, 0x10033D30, 0x10033CE0 |
| Visible cells sorted by distance; their objects listed once each (room for 2048) | 0x1000E320, list 0x1035E710 |
| Cells beyond 1 (or 9) cells squared: the object's display list as is; nearer ones go through 0x1000CBA0 | 0x102E16A8 |
| Cells farther than (3 - far/32) cells: geometry mode 0x800000 set | 0x102E170C, far kept at 0x106E72A0 |
| Cars, culled with the same grid mask | 0x10009FC0, 0x10033FD0 |

Not a distance limit: race mode flags (object +0x4C against 0x1035F7E0), left alone.

### What still left far scenery out (0.3.1)

| What | VA |
|---|---|
| Culling frustum: the four far corners are pulled to 0.75 of the far plane (the far centre is not), so the sides are culled from 3/4 of the distance | pushes of 0.75f at 0x1002D4AF, D4CB, D4E7, D503 |
| Hide bits of the track under the camera (object +0x4A; 0x1006EC30 finds it) | gathered at 0x1000E730-0x1000E79A into 0x10396EB4 |
| Test: object +0x48 & 0x10396EB4 -> not drawn | 0x1000F777-0x1000F785 (object in esi, index in edi) |
| Cell lists: 4097 u16 starts at [0x106EED44], u16 object numbers at [0x106EED40] | 0x100031D0, 0x10003280 |

The hide lists are authored per track piece and reach far: on desert and mountain a piece hides a median of 49 to 70
objects, half of them more than 450 units away. The game never showed those holes (its far plane is 400).

With `DrawDistance` above 1 the mod pushes 1.0 for the corners (the mask then matches the projection's far plane) and
replaces the hide test: an object is hidden only if it also has a visible cell within 400 units (13 x 13 cells
squared = 156), that is, only if the game would have considered drawing it. Within 400 units (tunnels, interiors)
nothing changes; beyond, everything is drawn and the depth buffer sorts it out. At 1 nothing is patched.

### Holes that are the track's own

The terrain is a ribbon along the road. Offline render of `tracks/*.trk` (header 0x230 bytes, big-endian; object count
at 0x64, objects of 0x54 bytes at the address in 0x60, file offset = address - 0x80025C00; display lists are F3DEX) from
the race track's start straight, with every object drawn, no culling and no hide test: the sky still shows between
the near ground (up to about 300 units) and a hill with a road 500 to 600 units away, left of the arch. There is no
geometry there. At 400 units the hill itself is not drawn, so the game never showed the hole. No setting can draw it.

The sky (0x10015630) is drawn first, without depth. No other background or horizon layer was found.

### Depth and fog

- Depth is a W buffer (grDepthBufferMode(2), 0x1001DFC8): its precision does not depend on the near and far planes,
  so only the far plane moves and the near one stays at 0.8.
- Fog only in weather (0x106ED6A8): a Glide fog table, linear in the eye distance (0x10023AA0), set per weather to
  -40..220, -100..300 or 60..200 units. It does not depend on the far plane, and it already covers what is beyond
  200 to 300 units: a longer draw distance shows only in clear weather.

### The display list

| What | VA |
|---|---|
| Frame's list: base + 0x200 + frame x 96000 (12000 commands), two frames | base 0x106E79D4, set once at 0x1002DEC9 |
| Frame start, computes the list's address; calls 0x1002BF2D, 0x1002BF41 | 0x1002B997 |
| Frame end: "HUGE_GLIST_ERROR" past 12000 commands (immediate at 0x1002D0DA) | 0x1002D0D4 |
| Most commands a frame has had | 0x106ED6F0 |

Each listed object adds a few commands, per view, so a whole track can pass 12000, and past the second buffer lie the
game's globals. With `DrawDistance` above original the mod sets the base at each frame start so that the list falls in
its own buffers (65536 commands each) and raises the check. The second display list, the vertex buffer (0x1000CB20)
only serve near objects, cars and skid marks.

`DrawDistance`: a multiple of the game's far plane, from 1 (400 units, nothing patched) to 7.25 (2900, the grid's
diagonal), the default since 0.5.2 (3 before). The log gives the track's objects and the peaks of commands, listed objects, cells and
matrices.

## Menus (0.5.0, 0.5.1)

### Input and pause menu (race)

| What | VA |
|---|---|
| Input reader: `int (int *, int *)`, returns the new presses of this logic step and stores them | 0x100706D0, call 0x10059E7D, stored at 0x118EEBE8 |
| Presses while paused (action numbers): left (0) 1, right (1) 2, accelerate (2) 4, up (12) 0x1000, down (13) 0x2000, accept (14) 0x8000; Esc (15) alone 0x4000 | 0x10070A09, 0x1007120B-0x1007126E |
| Pause logic, once per step: up/down (mod 6, item 1 skipped in network games), accept through a jump table (item <= 5), volumes | 0x1001BC37-0x1001C57A |
| Pause item (0 Continue, 1 Restart, 2 Music, 3 SFX, 4 Quit Race / Championship, 5 Quit Game) | 0x105BC8DC |
| "Open the pause menu" flag, set by Esc, taken only while racing (state 0) | 0x10226A50, taken at 0x1001C04B |
| Drawing, inside the scene: state 2 (quit question) 0x10012C57, state 1 (menu) 0x10012D33-0x10012F14 | 0x10012C46 |
| Text: string(n), plain colours, centred, size, draw(s, x, y), width(s, size); 320 x 240 | 0x1006D280, 0x10016820, 0x10016830, 0x100168B0, 0x100168C0, 0x10016980 |
| Colour prefixes: `%ry` item, `%y1` highlighted; strings of BRString.dll (0xF5-0x108 pause menu) | 0x100A6B60, 0x100A6B64 |

The font has capitals only (lower case maps to the same glyphs) and no parentheses or brackets (they draw as a full
stop). The pause menu plays no sounds.

Each bit is one action, and `BossRally.cfg` binds a key to several (keyboard: up arrow = accelerate and menu up, so it
sets 0x1004; down arrow = brake, which sets nothing while paused, and menu down). Gamepad layouts bind one button or
stick direction to accelerate and accept. The game takes accelerate only on Continue and only without a direction, so
it is not a cancel button; there is none. 0.5.0 left the mod's page on bit 4, so the up arrow closed it (user test).
0.5.1: on the page, Esc leaves; else a direction moves or changes; else accept; accelerate is ignored.

The mod hooks the input call (handles the whole menu's up/down, and every press while its page is open) and replaces the
drawing of state 1 with the same calls, the block moved 10 lines up and a seventh item, "Boss Rally Tweaks", between SFX
Volume and Quit Race. The game's own accept ignores item 6.

**Pause menu coming back after Continue** (the original game's, at any frame rate): Esc pressed while paused does
nothing visible but leaves the flag set, and the first step after Continue takes it. The mod clears the flag while
paused (not in network games, where other players use it).

All settings but `Aspect` apply live. `DrawDistance` is now patched at any value (list and hooks in place at 1 too); at 1
the far plane, the frustum corners (0.75) and the hide test are the game's. `FieldOfView` is read by the projection and
culling hooks every frame. The vertex and particle work is unchanged: particle sizes do not follow a zoomed or widened
field of view (only the screen's stretch).

### Front end (main menu), analysed, not patched

640 x 480 pictures from `Images\` (loaded by 0x10056260): background `work1a.BMP` (black, a blue blob of joined circles
from about y 40 to 295, the logo below from y 305), one icon per main menu entry drawn in the left circle (`qr`, `ta`,
`champ`, `mp`, `op`, 101 x 109), `bgdim.BMP`, `listbox*.BMP`.

The main menu is a text list, not a picture. Page builder 0x100425E0: title "Main Menu" at y 10; Championship,
Multiplayer, Time Attack, Quick Race, Options, Credits, Quit at x 195, y 125 to 239, every 19 (offsets -19 to -114 at
0x10077648..0x1007765C, shared with other pages). The central circle has room for one more row: above Championship
(y 106), or below Quit (y 258) over the background's "Made in Seattle" text; a clean insertion moves rows.

Each page is an object of the game's widget framework: page `operator new(200)` + 0x10041B60, builder at +4; dialog
`new(0x348)` + 0x100418C0; widgets `new(0x1E214)` + 0x10040B10, vtable +0x38 create(parent, x, y, flags, 2, 5, a, image),
+0x34 set text(string, 1, 1, colours), callbacks at +8 (action) and +0xC (focus); Options' action 0x1003E730 builds page
0x100451F0, Back 0x1003F9C0. An entry of the mod there needs a row in this builder and a page builder of its own with the
toggles, the back action and texts refreshed when the INI changes. The calling convention of the actions, the page's
lifetime and mouse handling are still to be confirmed.

## Music (0.3.0)

The CD is mixed mode: track 1 data, tracks 2-13 audio (12 tracks, about 46 minutes).

### The game's two music paths (`BossRally.ini`, `PlayMusic`, variable 0x1007B074, default 2)

| What | VA |
|---|---|
| Open / close / play track / pause / resume / volume / current track | 0x100028E0, 0x10003030, 0x10002AF0, 0x10002EB0, 0x10002F10, 0x10002D30, 0x10002C50 |
| `PlayMusic=2`: EAR "Interactive Around-Sound", loaded with LoadLibrary (`earias.dll`, else `earpds.dll`) | 0x10017910, 0x10017E30 (from the main loop, 0x10019763) |
| `PlayMusic=1`: MCI `cdaudio` from `BRGlide.dll`'s own thread (slot `mciSendCommandA`) | 0x10002980, 0x10002870 |
| Main loop, called once after the INI is read | call 0x1001CD2E -> 0x10019730 |
| MM_MCINOTIFY (success, device id matches, not paused): play the current track again | 0x10019618 - 0x10019647 |
| Device id, window, open count, current / first / last track, playing flag | 0x1021C770, C77C, C800, C804 / C774 / C768, C808 |
| Volume: table of 10 steps, 0 to 255 (255 = the game's loudest) | 0x100AD770 |

In MCI mode the game sends: open `"cdaudio"` (MCI_OPEN_TYPE), set TMSF, status number of tracks and current track,
play from the selected track to the start of the last one with MCI_NOTIFY, pause, stop, close. Resume plays the track
again from its start; volume only stops (0) or restarts.

`earpds.dll` is installed by the game's `iasinst.exe` in the prefix's `windows/syswow64` (not in the game folder). Its
code is packed and carries a notice against reverse engineering: it was not unpacked. Its import table (in clear) names
`mciSendCommandA`, the `mixer*` functions (it sets the CD volume through the mixer), `mmio*` and `time*`.

### The third-party "AudioCD" patch

- Its `earpds.dll` is the installed one with 19 bytes changed: the import of `WINMM.dll` becomes `_INMM.dll`, with the
  imported names starting with `_`.
- Its `_inmm.dll` plays no files: every function forwards to winmm (logging errors). Only `mciSendCommandA` does more:
  MCI_OPEN gets MCI_OPEN_SHAREABLE, and a command that fails with error 0x12F is retried after opening the CD drive
  again in the calling thread (an MCI device belongs to the thread that opened it on NT). The disc is still needed.

### What the mod does instead

`earpds.dll` is not touched. With `Music\Track02.ogg` to `Track13.ogg` present, the mod sets `PlayMusic=1` in memory
before the main loop (so EAR is never loaded and every music call is in `BRGlide.dll`, on one thread) and points
`BRGlide.dll`'s `mciSendCommandA` at its own CD drive: stb_vorbis + waveOut on a music thread.

- The last track is played to its end (the game asks up to its start, which leaves it out, and nothing at all when
  track 13 is the one picked). The range then repeats inside the mod.
- The volume function is hooked: the files' level is value / 255, so the game's maximum is the files' full level.
- The resume function is hooked, so that after a pause the track goes on from the same place.
- `MusicFiles` switches live (INI polled once a second from the buffer swap, with the other live keys): the drive being left is stopped, the game
  is given the other's device id and a MM_MCINOTIFY, so it plays its current track on it. `off` uses the disc through
  MCI, the game's own `PlayMusic=1` (volume only on/off), not EAR.
- Without all twelve files the disc is used (0.6.0).

### Silence after leaving a race (0.3.2, 0.3.3)

The music played in the game, but not after leaving a race from the pause menu. From the code of the race loop
(0x10019A70) and the mod's log:

| What | VA |
|---|---|
| Pause state: 0 running, 1 pause menu (entering it calls the music pause), 2 "quit?" question | 0x105CCB5C |
| Race exit reason, 0 while racing, cleared by the next race's setup: 1 restart or leave, 2 quit confirmed | 0x105CCB98 |
| Music resume: when the state goes back to 0 (0x1001C4C9), and from the pause item that sets exit 1 (0x1001BEB6) | |

- Confirming a quit (exit 2) never calls the resume.
- Leaving a Championship race (exit 1) calls it with the state still 1: the game then ignores its own
  MM_MCINOTIFY, so no play follows.

So the CD stayed paused, and nothing in the menus plays a track. The mod resumes its drive whenever it is paused and
the exit reason is not 0, and repeats a finished range itself instead of notifying. It logs the game's CD commands
(only changes, at most 300 lines). MCI stop and close come only from the game's exit function (0x100325B0 ->
0x10003030), where the music thread ends. The disc path has the same fix since 0.6.0 (see below).

### The disc (0.6.0)

With `PlayMusic=2` (EAR) nothing plays under Wine; with `PlayMusic=1` the CD plays (tested by the user with a mounted
image). So the mod now sets mode 1 whether or not the track files are there (`PlayMusic=0` is still respected) and,
without them or with `MusicFiles = off`, passes the game's commands to winmm with the same fixes the emulated drive
has:

- Leaving a race while paused: the menus' track (the first one played after start-up) is played from its start.
- After a pause the play goes on from the position read with MCI_STATUS_POSITION, also after volume 0.
- MCI_TO at the last track is dropped, so track 13 plays and the range is never empty.
- While the pause state is set the game drops MM_MCINOTIFY: the mod looks at the drive once a second and plays the
  track again if it has stopped.
- Errors of play, pause, stop and close are logged and not returned (on an error the game closes the device).

The volume on the disc stays on/off, as the game has it. The file path is kept as it was. The disc path is not tested
in the game yet.

