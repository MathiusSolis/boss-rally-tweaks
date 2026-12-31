# boss-rally-tweaks

> **Hecho con IA.** Todo el trabajo técnico de este repositorio lo hizo Claude, el asistente de IA de Anthropic: la
> ingeniería inversa, el código y la documentación. Trabajamos juntos sobre el juego en vivo: yo probé cada paso y
> decidí cómo tenía que quedar, y el resultado es lo que buscaba. No revisé el código en detalle; soy programador, pero
> no especialista en bajo nivel/x86 ni en mods de juegos. Por eso dejé aquí todo lo necesario para revisar, recompilar
> o mejorar el trabajo, por si alguien con esa experiencia quiere revisarlo o llevarlo más lejos.

[English](README.md) · **Español**

**boss-rally-tweaks** mejora **Boss Rally** (PC, 1999, Boss Game Studios / SouthPeak Interactive), la versión de PC de
Top Gear Rally de Nintendo 64: fluido por encima de los 60 cuadros, en pantallas anchas, con el escenario dibujado mucho
más lejos y con la música del CD.

> [!IMPORTANT]
> boss-rally-tweaks no hace que el juego funcione en sistemas actuales: eso lo hace
> [dgVoodoo 2](https://github.com/dege-diosg/dgVoodoo2), que se encarga del renderizador 3dfx (Glide) del juego.
> boss-rally-tweaks se suma encima y solo funciona con ese renderizador. Con dgVoodoo y el mod solo se ha probado en
> Linux (Wine/Proton); en Windows todavía no.

## Qué hace

### Más de 60 cuadros por segundo

La lógica del juego corre a 30 pasos por segundo, como en Nintendo 64, y el propio juego sabe dibujar cuadros
intermedios (interpolación). Lo que lo dejaba en 60 era la sincronización vertical. El mod la desactiva y marca el ritmo
con su propio limitador, a la tasa que elijas. La velocidad del juego no cambia.

- Sin interpolación (30 cuadros por segundo, los propios del juego), o a 60, 75, 90, 100, 120 (por defecto), 144, 165,
  180, 240 o 360.

### Pantallas anchas

La imagen 4:3 del juego se estira sobre la pantalla.

- La vista 3D conserva la altura original y muestra más a los lados (Hor+).
- El HUD y los menús conservan su forma 4:3, centrados.
- El **campo de visión** se puede ajustar de 30° a 150°. Por defecto es el que corresponde a tu pantalla (39° en 4:3,
  51° en 16:9, 87° en 32:9).
- Al ver más a los lados, el juego se quedaba sin espacio: faltaban trozos de terreno, aparecían polígonos enormes
  cruzando la pantalla y había cosas lejanas que no se dibujaban. El mod lo corrige.

Probado en un monitor 32:9 (3840x1080). La forma de la imagen se lee de `dgVoodoo.conf` (ver
[Forma de la imagen](#forma-de-la-imagen)).

### Distancia de dibujado

El juego solo dibuja hasta 400 unidades por delante, así que cerros, casas y objetos aparecen de golpe mientras
manejas. El mod puede llevar esa distancia hasta 7,25 veces más, que es la pista completa (por defecto). Dibujar más
cuesta rendimiento. En carreras con niebla, nieve o de noche, la niebla del juego sigue tapando lo lejano.

### Música del CD

Bajo Wine, el modo de música que el juego usa por defecto no suena. El mod hace que use su otro modo de CD de audio y
corrige lo que fallaba en él:

- Al salir de una carrera vuelve a sonar la música de los menús.
- Después de la pausa, la canción sigue donde iba.
- La última pista del disco ya no se salta, y la música no se queda callada al terminar una pista.

En este modo el volumen de la música solo funciona como encendido o apagado (0 la apaga).

### Menú de pausa

El menú de pausa de las carreras suma **Boss Rally Tweaks**, con las opciones del mod (en inglés):

| Opción (en el menú) | Clave del `.ini` | Qué hace                                                                                            |
| ------------------- | ---------------- | --------------------------------------------------------------------------------------------------- |
| INTERPOLATION       | `FrameRate`      | 30 FPS (nativos, sin interpolación) o de 60 a 360.                                                  |
| FIELD OF VIEW       | `FieldOfView`    | De 30° a 150°, de 5 en 5.                                                                           |
| DRAW DISTANCE       | `DrawDistance`   | 1X, 1.5X, 2X, 3X, 4X, 5X, 6X o 7.25X.                                                               |
| HUD                 | `Hud`            | 4:3 o estirado a toda la pantalla.                                                                  |
| MUSIC FROM FILES    | `MusicFiles`     | Música desde archivos o desde el CD. Solo si están los [archivos](#música-desde-archivos-opcional). |
| VSYNC               | `VSync`          | La sincronización vertical del juego.                                                               |

Izquierda y derecha cambian el valor, y «- DEFAULT» marca el valor por defecto. **Cada cambio se aplica al instante y
se guarda en el `.ini`**, y si cambias estas opciones en el `.ini` con el juego abierto, se aplican en menos de un
segundo.

Además, pulsar Esc durante la pausa ya no hace que el menú vuelva a abrirse justo después de continuar (un error del
juego original).

## Versión compatible

boss-rally-tweaks está hecho para la versión de PC en CD, edición de Estados Unidos:

| Archivo       | Tamaño        | SHA-256                                                            | Fecha de compilación |
| ------------- | ------------- | ------------------------------------------------------------------ | -------------------- |
| `BRGlide.dll` | 880.640 bytes | `07cf01c923162471cd3d34b0aa92ea506f6ed73ce1e2514cca133d03b667e048` | 1999-03-30           |
| `BRally.exe`  | 8.192 bytes   | `c558aca4ae4080b0eb54bde1e6d3d88587cd224352da7844a142c36184fe9ef2` | 1999-03-20           |

No se ha probado con otras ediciones. Los arreglos revisan el código del juego antes de tocarlo, y si no coincide no
lo aplican; el log indica lo que no se pudo aplicar. El mod cambia el juego solo en memoria: no modifica sus archivos.

## Instalación

Descarga `BossRallyTweaks-1.0.zip` desde [Releases](https://github.com/MathiusSolis/boss-rally-tweaks/releases/latest)
y descomprímelo. Trae `BossRallyTweaks.asi`, `BossRallyTweaks.ini`, `README.md`, `README.es.md`, `LICENSE`,
`tools/boss-rally-cd.sh` y `tools/extract-music.sh`. Si prefieres, puedes
[compilarlo desde el código](#compilar-desde-el-código).

Requisitos:
- El juego instalado y [su CD](#el-cd-del-juego) (sirve una imagen montada que incluya las pistas de audio).
- Un cargador de ASI: [Ultimate ASI Loader](https://github.com/ThirteenAG/Ultimate-ASI-Loader/releases/latest), la
  versión de 32 bits ([descarga directa](https://github.com/ThirteenAG/Ultimate-ASI-Loader/releases/latest/download/Ultimate-ASI-Loader.zip)).
  Cambia el nombre de su `dinput8.dll` a **`winmm.dll`**.
- [dgVoodoo 2](https://github.com/dege-diosg/dgVoodoo2/releases) **versión 2.79.3**, para el renderizador 3dfx. Las
  versiones posteriores se caen con Proton.

Pasos:
1. Copia `winmm.dll`, `BossRallyTweaks.asi` y `BossRallyTweaks.ini` en la carpeta del juego, junto a `BRally.exe`.
2. Del zip de dgVoodoo 2.79.3, copia en la misma carpeta `3Dfx/x86/Glide2x.dll` y `dgVoodooCpl.exe`.
3. Abre `dgVoodooCpl.exe`, elige la carpeta del juego (así se crea `dgVoodoo.conf` ahí) y ajusta:
   - **General → Scaling mode:** `Stretched` (la imagen llena la pantalla).
   - **Glide → Resolution:** `Desktop` (el 3D se dibuja a la resolución de tu pantalla).
   - **Glide → Force vertical sync:** desactivado.
   - **FPS limit:** `0`, sin límite (`FPSLimit = 0`, en la sección `[GeneralExt]` de `dgVoodoo.conf`). El ritmo lo marca
     el mod; un segundo limitador lo estorba.
4. Abre `SetVideo.exe`, en la carpeta del juego, y elige **3Dfx Voodoo2 (use Glide)**.
5. **Linux (Wine, Proton, Lutris):** agrega estas variables de entorno (en Lutris: Opciones del sistema, Variables de
   entorno):
   - `WINEDLLOVERRIDES` = `winmm=n,b`, para que Wine use el `winmm.dll` de la carpeta.
   - `PROTON_USE_XALIA` = `0`, porque Xalia colgaba la creación de la ventana.
6. Abre el juego y revisa `BossRallyTweaks.log`, que aparece junto al `.asi`, por ejemplo:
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

Para desinstalar el mod, borra `BossRallyTweaks.asi`.

Probado solo en **Linux** (CachyOS, Lutris con GE-Proton), en un monitor 32:9 (3840x1080). En Windows no se ha probado
todavía.

**Todavía no se ha jugado el juego de principio a fin con el mod**; lo seguiré probando. Si encuentras un problema, ver
[Errores y colaboración](#errores-y-colaboración).

### Forma de la imagen

Con `Aspect = auto`, el mod lee en `dgVoodoo.conf` lo que dgVoodoo va a mostrar. Para jugar **más angosto que la
pantalla** (por ejemplo, 21:9 en un monitor 32:9), pon en dgVoodoo el Scaling mode en `centered_ar` o `stretched_ar` y
una resolución fija en Glide (por ejemplo, 2560x1080). También puedes forzar una forma con `Aspect` en el `.ini`; eso
cambia la vista 3D y el HUD, no lo que dgVoodoo muestra.

### Instalar el juego en Linux

El instalador del CD es antiguo. Así funcionó con Lutris:

1. Monta el CD o su imagen (una imagen BIN/CUE con pistas de audio se puede montar con `cdemu`).
2. Crea un prefijo de 64 bits y pon la versión de Windows en Windows 98 (clave `HKEY_CURRENT_USER\Software\Wine`,
   valor `Version` = `win98`).
3. Ejecuta `SETUP.EXE` del CD. Puede que el último cuadro del instalador no se dibuje: para entonces los archivos ya
   están copiados.
4. Como ejecutable del juego usa `BossRally.exe` (muestra la intro y abre `BRally.exe`).

## El CD del juego

El juego necesita su CD: el campeonato comprueba que el disco esté puesto y la música es audio de CD. Usa tu propio
disco o una imagen de él (cue/bin, con las pistas de audio; una imagen ISO no las incluye, así que no habría música).

**Linux:** `tools/boss-rally-cd.sh` monta tu imagen mientras el juego está abierto y la desmonta al salir.

1. Crea una carpeta `CD` dentro de la carpeta del juego y deja ahí el `.cue` con sus `.bin`.
2. Pon el script delante del comando del juego:

   | Lanzador | Dónde | Qué poner |
   |---|---|---|
   | Lutris | Opciones del sistema → Prefijo de comando | `/ruta/a/boss-rally-cd.sh` |
   | Steam | Opciones de lanzamiento | `/ruta/a/boss-rally-cd.sh %command%` |
   | Heroic | Wrapper | `/ruta/a/boss-rally-cd.sh` |
   | A mano | Terminal | `boss-rally-cd.sh wine "/ruta/a/BossRally.exe"` |

Necesita [CDEmu](https://cdemu.sourceforge.io/) (con el módulo `vhba`) y `udisks2`. Para usar una imagen que está en
otro lado: `--image <archivo>` o la variable `BOSS_RALLY_IMAGE`. Se ha probado con Lutris.

**Windows:** no hay script. Monta la imagen o pon el disco a mano antes de jugar.

## Música desde archivos (opcional)

El mod también puede tocar la música desde archivos Ogg, con el control de volumen completo. Quedó pensado para una
futura instalación sin CD; **hoy el juego sigue necesitando el disco**. Con una imagen cue/bin y ffmpeg instalado,
ejecuta desde la carpeta donde descomprimiste el zip:

```sh
sh tools/extract-music.sh <imagen.cue> "<carpeta del juego>/Music"
```

Crea los archivos `Track02.ogg` a `Track13.ogg`. Con los doce y `MusicFiles = auto`, la música sale de ellos y el log
dice `Music: from the files in Music`; si falta alguno, se usa el CD.

## Problemas conocidos y pendientes

- A veces el video de la intro muestra una ventana en blanco. Pasa de forma aleatoria y todavía no está solucionado (el
  mod no actúa en el programa que reproduce la intro).
- **Huecos a lo lejos que no son errores del mod:** en algunos lugares se ve cielo entre el suelo cercano y un cerro
  distante. Ese escenario no existe en la pista: el juego original dibujaba 400 unidades en una vista 4:3, y lo que
  nunca se iba a ver no se modeló. Es distinto de los errores que aparecían con la vista ancha, que sí se corrigieron.
- El renderizador Direct3D (`BRD3D.dll`) todavía no es compatible: solo Glide.
- El menú del mod no está en el menú principal: el fondo de ese menú es una imagen y la página del mod tiene más texto
  del que cabe en ella. Queda como mejora futura.
- El HUD por ahora se queda en 4:3, centrado (o estirado, con `Hud = stretched`). A futuro podría haber una opción para
  adaptarlo a la pantalla ancha o ubicarlo. Centrado sigue siendo lo predeterminado porque, en una pantalla
  ultrapanorámica, un HUD en los bordes obliga a girar la cabeza.
- Las partidas de dos jugadores y en red no se han probado con el mod.
- Los scripts para copiar la música o automatizar la instalación en otras plataformas quedan para más adelante.

## Ajustes (`BossRallyTweaks.ini`)

Cada opción está explicada en el propio archivo:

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

| Clave          | Significado                                                                           |
| -------------- | ------------------------------------------------------------------------------------- |
| `FrameRate`    | `native` (30, sin interpolación) o 60, 75, 90, 100, 120, 144, 165, 180, 240 o 360.    |
| `VSync`        | `off` (por defecto): manda `FrameRate`. `on`: como el juego original, no más de 60.   |
| `Aspect`       | `auto` (según `dgVoodoo.conf`), `ancho:alto` (como `21:9`) o un número (como `2.37`). |
| `FieldOfView`  | `auto` o grados horizontales, de 30 a 150.                                            |
| `Hud`          | `4:3` o `stretched`.                                                                  |
| `DrawDistance` | Veces la distancia del juego, de 1 a 7.25.                                            |
| `MusicFiles`   | `auto` = desde los archivos de `Music`, si están los doce; `off` = siempre el CD.     |

Todas se aplican con el juego abierto menos `Aspect`, que se lee al arrancar. `FrameRate` reemplaza a `Interpolate` de
`BossRally.ini`.

## Compilar desde el código

En Arch / CachyOS:

```sh
sudo pacman -S mingw-w64-gcc
make          # compila BossRallyTweaks.asi
```

Al compilar, `make` revisa además que GCC no haya dejado código fuera (`__builtin_unreachable` o `__builtin_trap`); si
lo hace, la compilación falla. En otros sistemas sirve cualquier compilador i686 de MinGW-w64. El mod está en
`src/bossrallytweaks.c`.

## Cómo funciona (versión corta)

- El ASI parchea `BRGlide.dll` en memoria, que es donde está el juego completo para Glide.
- **Cuadros:** desactiva la sincronización vertical y espera antes de cada `grBufferSwap` lo que corresponda a la tasa
  elegida. La interpolación es la del propio juego.
- **Pantallas anchas:** ensancha la proyección 3D y el descarte, angosta el 2D hacia el centro y agranda las listas de
  celdas y matrices del juego.
- **Distancia:** mueve el plano lejano y usa una lista de dibujo más grande.
- **Música:** responde a las órdenes de CD del juego (MCI) y las completa.

El detalle está en el comentario al inicio de `src/bossrallytweaks.c` y en [docs/RESEARCH.md](docs/RESEARCH.md).

## Errores y colaboración

Si encuentras un error, algo que no funciona bien o un problema nuevo, abre un
[issue](https://github.com/MathiusSolis/boss-rally-tweaks/issues) en este repositorio. Ayuda mucho indicar:
- en qué parte del juego pasa, y cuándo;
- tu resolución y tasa de cuadros, y si juegas en Windows o en Linux;
- si también pasa sin el mod;
- el archivo de log del mod (`BossRallyTweaks.log`).

Si quieres arreglarlo tú, los pull requests son bienvenidos. La idea es reunir las mejoras aquí, para que le sirvan a
todos.

## Relacionados

Parches para otros juegos: [pc-game-tweaks](https://github.com/MathiusSolis/pc-game-tweaks).

## Créditos

- [Ultimate ASI Loader](https://github.com/ThirteenAG/Ultimate-ASI-Loader), de ThirteenAG.
- [dgVoodoo 2](https://github.com/dege-diosg/dgVoodoo2), de Dege.
- [stb_vorbis](https://github.com/nothings/stb), de Sean Barrett (dominio público o MIT), para reproducir la música
  desde archivos.
- [CDEmu](https://cdemu.sourceforge.io/), que usa el script de Linux.
- Herramientas: Ghidra, GNU binutils / MinGW-w64.

## Licencia

GPL-3.0-only, ver [LICENSE](LICENSE). Boss Rally y el juego pertenecen a sus respectivos dueños. Este repositorio no
contiene archivos del juego.
