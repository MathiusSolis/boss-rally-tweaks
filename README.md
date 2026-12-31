# boss-rally-tweaks

> **Made with AI.** All the technical work in this repository was done by Claude, Anthropic's AI assistant: the
> reverse engineering, the code and the documentation. We worked on the live game together: I tested every step and
> decided how it had to turn out, and the result is what I was after. I did not review the code in detail; I am a
> programmer, but not a specialist in low-level/x86 or game modding. That is why I left everything needed to check,
> rebuild or improve the work here, in case someone with that experience wants to review it or take it further.

**English** · [Español](README.es.md)

**boss-rally-tweaks** improves **Boss Rally** (PC, 1999, Boss Game Studios / SouthPeak Interactive), the PC version of
Top Gear Rally for the Nintendo 64: smooth above 60 frames per second, on wide screens, with the scenery drawn much
farther away and with the CD music.

> [!IMPORTANT]
> boss-rally-tweaks does not make the game run on current systems: [dgVoodoo 2](https://github.com/dege-diosg/dgVoodoo2)
> does that, handling the game's 3dfx (Glide) renderer. boss-rally-tweaks works on top of it, and only with that
> renderer. With dgVoodoo and the mod it has only been tested on Linux (Wine/Proton), not on Windows yet.

## What it does

### More than 60 frames per second

The game logic runs at 30 steps per second, as on the Nintendo 64, and the game itself can draw the frames in between
(interpolation). What held it at 60 was vertical sync. The mod turns it off and paces the frames with its own limiter,
at the rate you choose. The game speed does not change.

- No interpolation (30 frames per second, the game's own), or 60, 75, 90, 100, 120 (default), 144, 165, 180, 240 or
  360.

### Wide screens

The game's 4:3 picture is stretched over the screen.

- The 3D view keeps the original height and shows more to the sides (Hor+).
- The HUD and menus keep their 4:3 shape, centred.
- The **field of view** is adjustable from 30° to 150°. By default it is the one that matches your screen (39° on 4:3,
  51° on 16:9, 87° on 32:9).
- Seeing more to the sides, the game ran out of room: pieces of terrain were missing, huge polygons crossed the screen
  and some distant things were not drawn. The mod fixes that.

Tested on a 32:9 monitor (3840x1080). The picture shape is read from `dgVoodoo.conf` (see
[Picture shape](#picture-shape)).

### Draw distance

The game only draws up to 400 units ahead, so hills, houses and objects appear suddenly as you drive. The mod can take
that distance up to 7.25 times farther, which is the whole track (the default). Drawing more costs performance. In
foggy, snowy or night races the game's own fog still hides what is far away.

### CD music

Under Wine, the music mode the game uses by default plays nothing. The mod makes the game use its other CD audio mode
and fixes what was wrong with it:

- After leaving a race, the menu music plays again.
- After a pause, the song goes on from where it was.
- The last track of the disc is no longer skipped, and the music does not go silent when a track ends.

In this mode the music volume only works as on or off (0 turns it off).

### Pause menu

The race pause menu gets **Boss Rally Tweaks**, with the mod's options (in English):

| Option (in the menu) | `.ini` key | What it does |
|---|---|---|
| INTERPOLATION | `FrameRate` | 30 FPS (native, no interpolation) or 60 to 360. |
| FIELD OF VIEW | `FieldOfView` | 30° to 150°, in steps of 5. |
| DRAW DISTANCE | `DrawDistance` | 1X, 1.5X, 2X, 3X, 4X, 5X, 6X or 7.25X. |
| HUD | `Hud` | 4:3 or stretched over the whole screen. |
| MUSIC FROM FILES | `MusicFiles` | Music from files or from the CD. Only if the [files](#music-from-files-optional) are there. |
| VSYNC | `VSync` | The game's vertical sync. |

Left and right change the value, and "- DEFAULT" marks the default. **Every change applies at once and is saved to the
`.ini`**, and if you change these options in the `.ini` while the game is running, they apply within a second.

Also, pressing Esc during the pause no longer makes the menu open again right after you continue (a bug of the original
game).

## Supported version

boss-rally-tweaks is made for the PC CD version, USA release:

| File | Size | SHA-256 | Build date |
|---|---|---|---|
| `BRGlide.dll` | 880,640 bytes | `07cf01c923162471cd3d34b0aa92ea506f6ed73ce1e2514cca133d03b667e048` | 1999-03-30 |
| `BRally.exe` | 8,192 bytes | `c558aca4ae4080b0eb54bde1e6d3d88587cd224352da7844a142c36184fe9ef2` | 1999-03-20 |

It has not been tried with other editions. The fixes check the game's code before touching it, and are not applied
when it does not match; the log says what could not be applied. The mod changes the game in memory only: it does not
modify its files.

## Installation

Download `BossRallyTweaks-1.0.zip` from [Releases](https://github.com/MathiusSolis/boss-rally-tweaks/releases/latest)
and unzip it. It holds `BossRallyTweaks.asi`, `BossRallyTweaks.ini`, `README.md`, `README.es.md`, `LICENSE`,
`tools/boss-rally-cd.sh` and `tools/extract-music.sh`. If you prefer, you can
[build it from source](#building-from-source).

Requirements:
- The game, installed, and [its CD](#the-game-cd) (a mounted image that includes the audio tracks is fine).
- An ASI loader: [Ultimate ASI Loader](https://github.com/ThirteenAG/Ultimate-ASI-Loader/releases/latest), the 32-bit
  build ([direct download](https://github.com/ThirteenAG/Ultimate-ASI-Loader/releases/latest/download/Ultimate-ASI-Loader.zip)).
  Rename its `dinput8.dll` to **`winmm.dll`**.
- [dgVoodoo 2](https://github.com/dege-diosg/dgVoodoo2/releases) **version 2.79.3**, for the 3dfx renderer. Later
  versions crash under Proton.

Steps:
1. Copy `winmm.dll`, `BossRallyTweaks.asi` and `BossRallyTweaks.ini` into the game folder, next to `BRally.exe`.
2. From the dgVoodoo 2.79.3 zip, copy `3Dfx/x86/Glide2x.dll` and `dgVoodooCpl.exe` into the same folder.
3. Open `dgVoodooCpl.exe`, select the game folder (so `dgVoodoo.conf` is created there) and set:
   - **General → Scaling mode:** `Stretched` (the picture fills the screen).
   - **Glide → Resolution:** `Desktop` (the 3D is drawn at your screen's resolution).
   - **Glide → Force vertical sync:** off.
   - **FPS limit:** `0`, unlimited (`FPSLimit = 0`, in the `[GeneralExt]` section of `dgVoodoo.conf`). The mod paces the
     frames; a second limiter gets in the way.
4. Open `SetVideo.exe`, in the game folder, and choose **3Dfx Voodoo2 (use Glide)**.
5. **Linux (Wine, Proton, Lutris):** add these environment variables (in Lutris: System options, Environment
   variables):
   - `WINEDLLOVERRIDES` = `winmm=n,b`, so Wine uses the `winmm.dll` in the folder.
   - `PROTON_USE_XALIA` = `0`, because Xalia hung the creation of the window.
6. Start the game and check `BossRallyTweaks.log`, which appears next to the `.asi`, for example:
   ```
   BossRallyTweaks 1.0
   Frame rate: 120 frames per second, interpolated (FrameRate = 120)
   Picture shape 3.556 (desktop 3840x1080): dgVoodoo.conf, ScalingMode stretched: the desktop's shape
   VSync off
   Wide screen: Hor+ 3D, HUD and menus 4:3
   Draw distance: far plane 2900 (7.25 times the game's)
   Music: from the disc
   Menu: BOSS RALLY TWEAKS in the pause menu
   ```

To uninstall the mod, delete `BossRallyTweaks.asi`.

Tested only on **Linux** (CachyOS, Lutris with GE-Proton), on a 32:9 monitor (3840x1080). Windows has not been tested
yet.

**The game has not been played from start to finish with the mod yet**; I will keep testing it. If you find a problem,
see [Bugs and contributing](#bugs-and-contributing).

### Picture shape

With `Aspect = auto`, the mod reads from `dgVoodoo.conf` what dgVoodoo is going to present. To play **narrower than the
screen** (for example, 21:9 on a 32:9 monitor), set dgVoodoo's Scaling mode to `centered_ar` or `stretched_ar` with a
fixed Glide resolution (for example, 2560x1080). You can also force a shape with `Aspect` in the `.ini`; that changes
the 3D view and the HUD, not what dgVoodoo presents.

### Installing the game on Linux

The CD's installer is old. This is what worked with Lutris:

1. Mount the CD or its image (a BIN/CUE image with audio tracks can be mounted with `cdemu`).
2. Create a 64-bit prefix and set the Windows version to Windows 98 (key `HKEY_CURRENT_USER\Software\Wine`, value
   `Version` = `win98`).
3. Run the CD's `SETUP.EXE`. The installer's last dialog may not be drawn: by then the files are already copied.
4. Use `BossRally.exe` as the game's executable (it shows the intro and starts `BRally.exe`).

## The game CD

The game needs its CD: the championship checks that the disc is in, and the music is CD audio. Use your own disc or an
image of it (cue/bin, with the audio tracks; an ISO image does not include them, so there would be no music).

**Linux:** `tools/boss-rally-cd.sh` mounts your image while the game is running and unmounts it when you quit.

1. Create a `CD` folder inside the game folder and put the `.cue` and its `.bin` files there.
2. Put the script in front of the game's command:

   | Launcher | Where | What to enter |
   |---|---|---|
   | Lutris | System options → Command prefix | `/path/to/boss-rally-cd.sh` |
   | Steam | Launch options | `/path/to/boss-rally-cd.sh %command%` |
   | Heroic | Wrapper command | `/path/to/boss-rally-cd.sh` |
   | By hand | Terminal | `boss-rally-cd.sh wine "/path/to/BossRally.exe"` |

It needs [CDEmu](https://cdemu.sourceforge.io/) (with the `vhba` module) and `udisks2`. To use an image kept somewhere
else: `--image <file>` or the `BOSS_RALLY_IMAGE` variable. It has been tested with Lutris.

**Windows:** there is no script. Mount the image or insert the disc by hand before playing.

## Music from files (optional)

The mod can also play the music from Ogg files, with full volume control. It is kept for a future setup without the CD;
**today the game still needs the disc**. With a cue/bin image and ffmpeg installed, run this from the folder where you
unzipped the release:

```sh
sh tools/extract-music.sh <image.cue> "<game folder>/Music"
```

It creates `Track02.ogg` to `Track13.ogg`. With all twelve and `MusicFiles = auto`, the music comes from them and the
log says `Music: from the files in Music`; if one is missing, the CD is used.

## Known issues and pending work

- The intro video sometimes shows a white window. It happens at random and is not solved yet (the mod does nothing in
  the program that plays the intro).
- **Distant holes that are not the mod's errors:** in some places the sky shows between the near ground and a faraway
  hill. That scenery does not exist in the track: the original game drew 400 units in a 4:3 view, and what could never
  be seen was not modelled. This is different from the errors that showed up with the wide view, which were fixed.
- The Direct3D renderer (`BRD3D.dll`) is not supported yet: Glide only.
- The mod's menu is not in the main menu: that menu's background is a picture, and the mod's page has more text than
  fits in it. Left as a future improvement.
- The HUD stays 4:3 and centred for now (or stretched, with `Hud = stretched`). A future option could adapt it to the
  wide screen or place it. Centred remains the default because, on an ultra-wide screen, a HUD at the edges forces you
  to turn your head.
- Two-player and network games have not been tested with the mod.
- Scripts to copy the music or automate the setup on other platforms are left for later.

## Settings (`BossRallyTweaks.ini`)

Every option is explained in the file itself:

```ini
[BossRallyTweaks]
FrameRate = 120
VSync = off
Aspect = auto
FieldOfView = auto
Hud = 4:3
DrawDistance = 7.25
MusicFiles = auto
```

| Key | Meaning |
|---|---|
| `FrameRate` | `native` (30, no interpolation) or 60, 75, 90, 100, 120, 144, 165, 180, 240 or 360. |
| `VSync` | `off` (default): `FrameRate` decides. `on`: as the original game, no more than 60. |
| `Aspect` | `auto` (from `dgVoodoo.conf`), `width:height` (such as `21:9`) or a number (such as `2.37`). |
| `FieldOfView` | `auto`, or horizontal degrees from 30 to 150. |
| `Hud` | `4:3` or `stretched`. |
| `DrawDistance` | Times the game's own distance, from 1 to 7.25. |
| `MusicFiles` | `auto` = from the files in `Music`, if all twelve are there; `off` = always the CD. |

All of them apply while the game is running except `Aspect`, which is read at start-up. `FrameRate` replaces
`Interpolate` in `BossRally.ini`.

## Building from source

On Arch / CachyOS:

```sh
sudo pacman -S mingw-w64-gcc
make          # builds BossRallyTweaks.asi
```

While building, `make` also checks that GCC has not left code out (`__builtin_unreachable` or `__builtin_trap`); if it
has, the build fails. On other systems any i686 MinGW-w64 toolchain works. The mod is in `src/bossrallytweaks.c`.

## How it works (short version)

- The ASI patches `BRGlide.dll` in memory, which is where the whole game lives for Glide.
- **Frames:** it turns vertical sync off and, before each `grBufferSwap`, waits as long as the chosen rate calls for.
  The interpolation is the game's own.
- **Wide screens:** the 3D projection and culling are widened, the 2D is narrowed towards the centre and the game's
  lists of cells and matrices are enlarged.
- **Distance:** the far plane is moved and a bigger display list is used.
- **Music:** it answers the game's CD commands (MCI) and completes them.

The details are in the comment at the top of `src/bossrallytweaks.c` and in [docs/RESEARCH.md](docs/RESEARCH.md).

## Bugs and contributing

If you find a bug, something that does not work well or a new problem, open an
[issue](https://github.com/MathiusSolis/boss-rally-tweaks/issues) in this repository. It helps a lot to say:
- where in the game it happens, and when;
- your resolution and frame rate, and whether you play on Windows or Linux;
- whether it also happens without the mod;
- the mod's log file (`BossRallyTweaks.log`).

If you want to fix it yourself, pull requests are welcome. The idea is to gather the improvements here, so that they
are useful to everyone.

## Related

Patches for other games: [pc-game-tweaks](https://github.com/MathiusSolis/pc-game-tweaks).

## Credits

- [Ultimate ASI Loader](https://github.com/ThirteenAG/Ultimate-ASI-Loader) by ThirteenAG.
- [dgVoodoo 2](https://github.com/dege-diosg/dgVoodoo2) by Dege.
- [stb_vorbis](https://github.com/nothings/stb) by Sean Barrett (public domain or MIT), which plays the music from
  files.
- [CDEmu](https://cdemu.sourceforge.io/), used by the Linux script.
- Tools: Ghidra, GNU binutils / MinGW-w64.

## License

GPL-3.0-only, see [LICENSE](LICENSE). Boss Rally and the game belong to their respective owners. This repository
contains no game files.
