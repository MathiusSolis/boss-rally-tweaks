/* BossRallyTweaks: fixes for Boss Rally (Boss Game Studios / SouthPeak Interactive, 1999, PC CD), Glide renderer.
 *
 * BRally.exe loads BRGlide.dll (the whole game) with LoadLibrary and calls its export RallyMain, so this ASI patches
 * BRGlide.dll in memory once it is there (see Install). Addresses are RVAs of BRGlide.dll; details in docs/RESEARCH.md.
 *
 * - Frame rate (INI FrameRate): the game interpolates its 30 Hz logic itself, and vsync held it at 60. Vertical sync
 *   is turned off and the mod paces the frames to the rate asked for, or draws each logic step once (native, 30).
 * - Wide screen (Hor+): the game's picture is stretched over the screen by dgVoodoo; the 3D projection is widened by
 *   the same factor (and its vertical view kept), the culling frustum with it, and the 2D (HUD, menus) is squeezed back
 *   to its 4:3 shape in the middle of the screen. The wider view shows more of the track than the game has room for,
 *   so the list of visible cells and the matrix pool are moved into bigger ones of ours.
 * - Draw distance: the game's far plane (400 units) culls the track and clips the projection; it can be moved up to
 *   the whole track, with a bigger display list of ours for the extra objects. The culling frustum then reaches it at
 *   the sides too, and the objects a piece of the track hides are only hidden within the game's 400 units.
 * - Menu: the pause menu has a BOSS RALLY TWEAKS line with a page of the settings, applied at once and kept in the INI.
 * - Music (INI MusicFiles): the CD's audio tracks 2 to 13 played from Music\TrackNN.ogg next to the mod
 *   (tools/extract-music.sh), without the disc. See "music" below.
 *
 * Credits. src/stb_vorbis.c is Sean Barrett's Ogg Vorbis decoder (https://github.com/nothings/stb), public domain or
 * MIT: the license is at the end of that file.
 */
#include <windows.h>
#include <mmsystem.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define STB_VORBIS_HEADER_ONLY
#define STB_VORBIS_NO_PUSHDATA_API
#include "stb_vorbis.c"

#define VERSION "1.0"
#define SECTION "BossRallyTweaks"

/* BRGlide.dll, RVAs */
#define RVA_SWAP_PUSH     0x1DD62u    /* push 1; call grBufferSwap */
#define RVA_DRAW          0x131E0u    /* int (force): draws one frame between the last two logic states; 0 = nothing */
#define CALL_LOOP_DRAW    0x1C624u    /* its call in the main loop's wait for the next logic step */
#define RVA_CLOCK         0x6E280u    /* the game's millisecond clock */
#define RVA_STEP_DUE      0x5BCAF0u   /* when the next logic step is due, on that clock; +33, 33, 34 a step */
#define RVA_INTERPOLATE   0xA5EACu    /* int, BossRally.ini Interpolate */
#define RVA_INTERP_TEST   0x1336Cu    /* cmp [Interpolate], ebx */
#define RVA_PERSPECTIVE   0x29FE0u    /* guPerspective(mtx, perspNorm, fovy, aspect, near, far, scale) */
#define CALL_PERSPECTIVE  0x2D5F1u
#define RVA_VEC_SCALE     0x34360u    /* (dst, vector, scale): the culling frustum's half width and height */
#define CALL_CULL_RIGHT   0x2D3D9u
#define CALL_CULL_UP      0x2D3F1u
#define RVA_VIEWPORT      0x2C0F3u    /* (x, y, width, height, scissor); a negative width mirrors */
#define RVA_FILL_RECT     0x1E380u
#define RVA_DRAW_CLIPPED  0x1EE70u    /* (vertex, vertex, vertex): clips and draws one triangle */
#define RVA_PARTICLES     0x11300u    /* world sprites as texture rectangles */
#define CALL_PARTICLE_W   0x1147Bu    /* its ftol of the sprite's half width */
#define RVA_FTOL          0x74560u
#define RVA_SCREEN_W      0xA7514u    /* the Glide resolution in use */
#define RVA_SCREEN_H      0xA7518u
#define RVA_SCISSOR_X0    0x5D17BCu   /* the display list's scissor, as drawn */
#define RVA_SCISSOR_X1    0x5D17B8u
#define RVA_RECT_W        0xA9A54u    /* w of texture rectangles (GBI command 0xDE); 1 for the HUD */
#define RVA_DLIST         0x6E7710u   /* next free display list command */

static const unsigned int g_viewport_calls[] = {0x12137, 0x1264E, 0x129FA, 0x130E2};
static const unsigned int g_fill_calls[] = {0x1E371, 0x1E75A};
static const unsigned int g_texrect_calls[] = {0x21962, 0x2197C, 0x2199E, 0x219B8};
static const unsigned int g_particle_calls[] = {0x11854, 0x11887, 0x118C0, 0x118DC, 0x11C3E};
#define RVA_MATRIX        0x62500u    /* returns room for one matrix of this frame: 256, then all share one */
#define RVA_MATRIX_COUNT  0xB24FA0u
#define RVA_FRAME         0x6ED67Cu   /* 0 or 1: which of the two frame buffers is being built */
#define RVA_VERTICES      0x5CE318u   /* the interpreter's vertices: 64 of 0x68 bytes, a GrVertex first */
#define VERTEX_STRIDE     0x68
#define VERTEX_W          0x58        /* clip space w */
#define OOW_NO_DEPTH      0x37800080u /* the oow (1/65535) it gives geometry drawn without the depth buffer */
#define RVA_FAR           0xAA040u    /* float, 400: far plane of the views (culling and projection) */
#define RVA_FRAME_START   0x2B997u    /* (views, mode): starts the frame's display list */
#define RVA_DLIST_BASE    0x6E79D4u   /* a frame's list starts at base + 0x200 + frame * 96000 */
#define DLIST_STRIDE      96000
#define RVA_DLIST_CHECK   0x2D0D4u    /* cmp [commands], 12000: the game's "HUGE_GLIST_ERROR" */
#define RVA_DLIST_COUNT   0x6E8200u
#define RVA_DLIST_PEAK    0x6ED6F0u   /* the most commands a frame has had */
#define RVA_OBJECTS       0x6EED3Cu   /* objects of the loaded track */
#define RVA_LISTED        0x35FB9Cu   /* objects of the visible cells of the last view (room for 2048) */
#define RVA_VISIBLE       0xE320u     /* lists the visible cells, by distance, and their objects */
#define CALL_VISIBLE      0xEB82u
#define RVA_ZONE_TEST     0xF777u     /* object +0x48 against the hide bits of the track under the camera */
#define RVA_ZONES         0x396EB4u   /* those bits */
#define RVA_CELL_IDS      0x6EED40u   /* the objects of the grid's cells, one after another */
#define RVA_CELL_OFFSETS  0x6EED44u   /* where each cell's begin (64 x 64 + 1) */
#define NEAR_CELLS2       156         /* (400 units / 32 a cell) squared */
#define MAX_OBJECTS       2048        /* the game's own limit */
#define DLIST_COMMANDS    65536       /* per frame (the game has room for 12000) */
#define FAR_GAME          400.0f
#define DEFAULT_DISTANCE  7.25f       /* DrawDistance's default: the whole track (2900 units) */
#define ALL_FACTOR        7.25f       /* the most: 2900 units, the diagonal of the 2048 x 2048 track grid */
#define CELLS             4096        /* visible cells of the 64x64 track grid (the game has room for 192) */
#define MATRICES          4096
/* The operands in the game's code that address its list of visible cells: {RVA of the operand, what it points to}.
 * The list is one of (x, y, distance) entries at 0x35F7E8, 192 of them. */
static const struct { unsigned int at, to; } g_cell_refs[] = {
    {0xE354, 0x35F7E9}, {0xE359, 0x35FAE9}, {0xE387, 0x35F7E8}, {0xE38F, 0x35F7E9},
    {0xE3CB, 0x35F7E9}, {0xE407, 0x35F7E8}, {0xE492, 0x35F7E8}, {0xE4A9, 0x35F7EA},
};
#define CELLS_AT          0x35F7E8u
#define CELLS_END         0x35FAE9u

static const unsigned int g_frame_calls[] = {0x2BF2D, 0x2BF41};
/* The culling frustum's four far corners are pulled in to 3/4 of the far plane: push 0.75f. */
static const unsigned int g_corner_pushes[] = {0x2D4AF, 0x2D4CB, 0x2D4E7, 0x2D503};

#define COUNT(a) (sizeof(a) / sizeof(a)[0])

static const int g_rates[] = {60, 75, 90, 100, 120, 144, 165, 180, 240, 360};

static char g_ini[MAX_PATH], g_logpath[MAX_PATH];
static unsigned char *g_base;           /* BRGlide.dll */
static float g_shape = 4.0f / 3.0f;     /* width / height of the picture on the screen */
static float g_fov;                     /* INI FieldOfView in degrees; 0 = auto */
static int g_vsync, g_hud_43 = 1;
static int g_rate = 120;                /* INI FrameRate: frames per second, 0 = native (30, no interpolation) */
static int g_interp_ok, g_draw_hooked;  /* the game's Interpolate variable and its wait loop's draw are ours */
static float g_distance = 1.0f;         /* INI DrawDistance, as a factor of the game's */
static int g_distance_ok, g_far_ok;     /* the far plane can be moved; the far scenery's culling is ours */
static int g_vsync_ok;                  /* the swap interval is where it is expected */
static int g_room;                      /* the bigger cell list and matrix pool are in place */
static int g_narrow;                    /* the current viewport is a small one (rear view mirror), kept 4:3 */
static int g_2d;                        /* drawing a 2D rectangle */
float g_particle_scale = 1.0f;          /* used from assembly */
unsigned int g_ftol_addr;               /* used from assembly */

static void Log(const char *fmt, ...)
{
    FILE *f = fopen(g_logpath, "a");
    va_list ap;
    if (!f) return;
    va_start(ap, fmt); vfprintf(f, fmt, ap); va_end(ap);
    fputc('\n', f);
    fclose(f);
}

/* ---- writing the INI, keeping its comments and layout (from buggy-tweaks; for the in-game menu) ---- */

/* The value of "key" in [SECTION] replaced in the INI text "in" (n bytes), everything else byte for byte; a missing
 * key is added after the section's last line. Returns the new length, -1 if it does not fit. */
static int IniEdit(const char *in, int n, const char *key, const char *value, char *out, int cap)
{
    const char *const section = "[" SECTION "]";
    int at = n >= 3 && !memcmp(in, "\xEF\xBB\xBF", 3) ? 3 : 0;
    int inside = 0, found = 0, after = -1, klen = (int)strlen(key), vlen = (int)strlen(value), from = 0, to = 0, len;
    const char *nl = memchr(in, '\n', n);
    const char *eol = !nl || (nl > in && nl[-1] == '\r') ? "\r\n" : "\n";
    while (at < n && !found) {
        const char *end = memchr(in + at, '\n', n - at);
        int next = end ? (int)(end - in) + 1 : n, stop = end ? (int)(end - in) : n, i = at;
        if (stop > at && in[stop - 1] == '\r')
            stop--;
        while (i < stop && (in[i] == ' ' || in[i] == '\t'))
            i++;
        if (i < stop && in[i] == '[') {
            inside = stop - i >= (int)strlen(section) && !_strnicmp(in + i, section, strlen(section));
            if (inside)
                after = next;
        } else if (inside && i < stop && in[i] != ';') {
            after = next;
            if (stop - i > klen && !_strnicmp(in + i, key, klen)) {
                int j = i + klen;
                while (j < stop && (in[j] == ' ' || in[j] == '\t'))
                    j++;
                if (j < stop && in[j] == '=') {
                    j++;
                    while (j < stop && (in[j] == ' ' || in[j] == '\t'))
                        j++;
                    from = j;
                    to = stop;
                    found = 1;
                }
            }
        }
        at = next;
    }
    if (found) {
        int space = from == to && from > 0 && in[from - 1] == '=';     /* "Key =" with nothing after it */
        len = from + space + vlen + (n - to);
        if (len > cap)
            return -1;
        memcpy(out, in, from);
        if (space)
            out[from] = ' ';
        memcpy(out + from + space, value, vlen);
        memcpy(out + from + space + vlen, in + to, n - to);
        return len;
    }
    {
        char line[128];
        int pos = after < 0 ? n : after;
        int broken = pos > 0 && in[pos - 1] != '\n';
        int l = snprintf(line, sizeof line, "%s%s%s%s = %s%s", broken ? eol : "", after < 0 ? section : "",
                         after < 0 ? eol : "", key, value, eol);
        if (l < 0 || l >= (int)sizeof line || n + l > cap)
            return -1;
        memcpy(out, in, pos);
        memcpy(out + pos, line, l);
        memcpy(out + pos + l, in + pos, n - pos);
        return n + l;
    }
}

#define INI_MAX 65536

/* One key written to the INI; IniPoll then reads it back and applies it. */
static void IniSet(const char *key, const char *value)
{
    static char in[INI_MAX], out[INI_MAX + 256];
    char tmp[MAX_PATH + 8];
    FILE *f = fopen(g_ini, "rb");
    int n = 0, len, ok;
    if (f) {
        n = (int)fread(in, 1, sizeof in, f);
        fclose(f);
    }
    /* too long to be edited whole, or UTF-16: left alone */
    if (n >= INI_MAX || (n >= 2 && (unsigned char)in[0] == 0xFF && (unsigned char)in[1] == 0xFE)) {
        Log("INI: not written (%s = %s): too long or not an 8-bit text file", key, value);
        return;
    }
    len = IniEdit(in, n, key, value, out, sizeof out);
    snprintf(tmp, sizeof tmp, "%s.tmp", g_ini);
    f = len < 0 ? NULL : fopen(tmp, "wb");
    ok = f && fwrite(out, 1, len, f) == (size_t)len;
    if (f && fclose(f))
        ok = 0;
    if (ok && MoveFileExA(tmp, g_ini, MOVEFILE_REPLACE_EXISTING))
        Log("INI: %s = %s written", key, value);
    else {
        DeleteFileA(tmp);
        Log("INI: %s = %s could not be written", key, value);
    }
}

/* Screen shape (from buggy-tweaks) */
/* The value of "key" in [section] of an INI text, without surrounding spaces and quotes, in lower case; 0 if the key
 * is not there. Lines starting with ';' are comments. */
static int ConfValue(const char *text, const char *section, const char *key, char *out, int size)
{
    size_t slen = strlen(section), klen = strlen(key);
    int inside = 0;
    while (*text) {
        const char *end = strchr(text, '\n'), *stop, *p = text;
        if (!end) end = text + strlen(text);
        for (stop = end; stop > text && (stop[-1] == '\r' || stop[-1] == ' ' || stop[-1] == '\t'); stop--)
            ;
        while (p < stop && (*p == ' ' || *p == '\t'))
            p++;
        if (p < stop && *p == '[')
            inside = (size_t)(stop - p) >= slen + 2 && !_strnicmp(p + 1, section, slen) && p[slen + 1] == ']';
        else if (inside && (size_t)(stop - p) > klen && !_strnicmp(p, key, klen)) {
            p += klen;
            while (p < stop && (*p == ' ' || *p == '\t'))
                p++;
            if (p < stop && *p == '=') {
                int n = 0;
                for (p++; p < stop && (*p == ' ' || *p == '\t' || *p == '"'); p++)
                    ;
                while (stop > p && stop[-1] == '"')
                    stop--;
                for (; p < stop && n < size - 1; p++)
                    out[n++] = (char)tolower((unsigned char)*p);
                out[n] = 0;
                return 1;
            }
        }
        text = *end ? end + 1 : end;
    }
    return 0;
}

/* The fixed size of a [Glide] Resolution value ("1920x1080", "1920x1080@60", "h:1920, v:1080, refrate:60"). */
static int ConfSize(const char *value, int *w, int *h)
{
    const char *ph = strstr(value, "h:"), *pv = strstr(value, "v:");
    char *end;
    if (ph && pv) {
        *w = (int)strtol(ph + 2, NULL, 10);
        *h = (int)strtol(pv + 2, NULL, 10);
    } else {
        *w = (int)strtol(value, &end, 10);
        if (end == value || *end != 'x')
            return 0;
        *h = (int)strtol(end + 1, NULL, 10);
    }
    return *w > 0 && *h > 0;
}

/* Width / height of the picture dgVoodoo presents with these settings on a desktop of shape "desktop"; "why" gets
 * the setting that decided it. */
static double ConfShape(const char *conf, double desktop, char *why, int size)
{
    char mode[64] = "unspecified", res[128] = "unforced", full[16] = "true", window[128] = "";
    int w, h;
    ConfValue(conf, "General", "ScalingMode", mode, sizeof mode);
    ConfValue(conf, "General", "FullScreenMode", full, sizeof full);
    ConfValue(conf, "GeneralExt", "WindowedAttributes", window, sizeof window);
    ConfValue(conf, "Glide", "Resolution", res, sizeof res);
    /* The scaling applies to a full screen (or a window of the screen's size). */
    if (strcmp(full, "false") || strstr(window, "fullscreensize")) {
        if (!strcmp(mode, "stretched")) {
            snprintf(why, size, "ScalingMode stretched: the desktop's shape");
            return desktop;
        }
        if (!strncmp(mode, "stretched_4_3", 13)) {
            snprintf(why, size, "ScalingMode %s: 4:3", mode);
            return 4.0 / 3.0;
        }
    }
    if (ConfSize(res, &w, &h)) {
        snprintf(why, size, "Resolution %dx%d", w, h);
        return (double)w / h;
    }
    /* "max..." and "desktop..." take the screen's size, unless scaled by whole factors of the game's size (isf). */
    if ((!strncmp(res, "max", 3) || !strncmp(res, "desktop", 7)) && !strstr(res, "isf")) {
        snprintf(why, size, "Resolution %s: the desktop's shape", res);
        return desktop;
    }
    snprintf(why, size, "Resolution %s: the game's own 4:3", res);
    return 4.0 / 3.0;
}

/* INI Aspect: "w:h" or a number. 1 and the shape, or 0 if it is neither (or out of 1 to 8). */
static int AspectValue(const char *value, double *shape)
{
    char *end;
    double w = strtod(value, &end), h = 1.0;
    if (end == value)
        return 0;
    while (*end == ' ' || *end == '\t') end++;
    if (*end == ':') {
        const char *second = end + 1;
        h = strtod(second, &end);
        if (end == second)
            return 0;
        while (*end == ' ' || *end == '\t') end++;
    }
    if (*end && *end != ';')
        return 0;
    if (!(h > 0.0) || !(w / h >= 1.0 && w / h <= 8.0))
        return 0;
    *shape = w / h;
    return 1;
}

/* The shape of the presented picture (width / height): INI Aspect, or what dgVoodoo.conf next to the INI says. */
static float ScreenShape(void)
{
    static char conf[65536];
    int w = GetSystemMetrics(SM_CXSCREEN), h = GetSystemMetrics(SM_CYSCREEN);
    double desktop = w > 0 && h > 0 ? (double)w / h : 4.0 / 3.0, shape = desktop;
    char aspect[32], why[192], path[MAX_PATH], *s;
    FILE *f = NULL;
    GetPrivateProfileStringA(SECTION, "Aspect", "auto", aspect, sizeof aspect, g_ini);
    if (AspectValue(aspect, &shape)) {
        snprintf(why, sizeof why, "INI Aspect = %s", aspect);
    } else {
        if (aspect[0] && _strnicmp(aspect, "auto", 4))
            Log("Aspect = %s not understood (auto, w:h or a number from 1 to 8): auto used", aspect);
        strcpy(path, g_ini);
        s = strrchr(path, '\\');
        if (s && (size_t)(s - path) + sizeof "\\dgVoodoo.conf" <= sizeof path) {
            strcpy(s + 1, "dgVoodoo.conf");
            f = fopen(path, "rb");
        }
        if (!f) {
            snprintf(why, sizeof why, "no dgVoodoo.conf: the desktop's shape");
        } else {
            char setting[160];
            conf[fread(conf, 1, sizeof conf - 1, f)] = 0;
            fclose(f);
            shape = ConfShape(conf, desktop, setting, sizeof setting);
            snprintf(why, sizeof why, "dgVoodoo.conf, %s", setting);
        }
    }
    Log("Picture shape %.3f (desktop %dx%d): %s", shape, w, h, why);
    return (float)shape;
}

/* The game's picture, W x H, and how much dgVoodoo stretches it sideways to fill the screen. */
static int ScreenW(void) { return *(volatile int *)(g_base + RVA_SCREEN_W); }
static int ScreenH(void) { return *(volatile int *)(g_base + RVA_SCREEN_H); }

static float Stretch(void)
{
    int w = ScreenW(), h = ScreenH();
    return w > 0 && h > 0 ? g_shape * (float)h / (float)w : 1.0f;
}

/* How much the 2D is squeezed to keep its shape (1: left as it is). */
static float Squeeze(void)
{
    float k = Stretch();
    return g_hud_43 && k > 1.001f ? 1.0f / k : 1.0f;
}

/* ---- the 3D: projection, culling, viewports, particles ---- */

typedef void (__cdecl *PerspectiveFn)(void *, void *, float, float, float, float, float);
typedef void (__cdecl *VecScaleFn)(void *, const void *, float);
typedef void (__cdecl *ViewportFn)(int, int, int, int, int);

/* The zoom of INI FieldOfView: the tangent of its half angle over that of the screen's own view (the game's cameras
 * see 30 degrees up and down). The rear view mirror keeps the game's. */
static float Zoom(void)
{
    float own = tanf(15.0f * 3.14159265f / 180.0f) * g_shape;
    return g_fov > 0.0f && !g_narrow ? tanf(g_fov * 3.14159265f / 360.0f) / own : 1.0f;
}

/* The game gives guPerspective a vertical angle that shrinks as its resolution gets wider (Vert-), and the viewport's
 * own width / height as aspect. Keep the angle of 4:3 and give the aspect the picture has on the screen. */
static void __cdecl Perspective(void *mtx, void *norm, float fovy, float aspect, float zn, float zf, float scale)
{
    static int told;
    int w = ScreenW(), h = ScreenH();
    if (w > 0 && h > 0) {
        float half;
        fovy *= (float)w * 3.0f / ((float)h * 4.0f);
        half = tanf(fovy * 3.14159265f / 360.0f) * Zoom();
        fovy = atanf(half) * 360.0f / 3.14159265f;
        if (!g_narrow)
            aspect *= Stretch();
        if (!told && !g_narrow) {
            told = 1;
            Log("3D: game resolution %dx%d, vertical view %.1f degrees, horizontal %.1f", w, h, fovy,
                atanf(tanf(fovy * 3.14159265f / 360.0f) * aspect) * 360.0f / 3.14159265f);
        }
    }
    ((PerspectiveFn)(g_base + RVA_PERSPECTIVE))(mtx, norm, fovy, aspect, zn, zf, scale);
}

/* The track is culled with a grid mask made from the corners of a frustum: widen it as the view. */
static void __cdecl CullRight(void *dst, const void *v, float scale)
{
    float f = Zoom() * (g_narrow ? 1.0f : g_shape * 0.75f);
    ((VecScaleFn)(g_base + RVA_VEC_SCALE))(dst, v, f > 1.0f ? scale * f : scale);
}

static void __cdecl CullUp(void *dst, const void *v, float scale)
{
    float f = Zoom();
    ((VecScaleFn)(g_base + RVA_VEC_SCALE))(dst, v, f > 1.0f ? scale * f : scale);
}

/* Small viewports (the rear view mirror) are HUD: squeezed to their 4:3 shape like the frame drawn around them. */
static void __cdecl Viewport(int x, int y, int w, int h, int scissor)
{
    int screen = ScreenW(), width = w < 0 ? -w : w;
    float s = Squeeze();
    g_narrow = s < 1.0f && width < screen * 3 / 4;
    if (g_narrow) {
        float left = screen * 0.5f + ((float)x - screen * 0.5f) * s;
        x = (int)lroundf(left);
        width = (int)lroundf(width * s);
        w = w < 0 ? -width : width;
    }
    ((ViewportFn)(g_base + RVA_VIEWPORT))(x, y, w, h, scissor);
}

/* Particles (dust, smoke, snow) are placed with the projection matrix, so they are where they should be; only their
 * width has to make up for the stretch. The ftol of the half width is multiplied first. */
__asm__(".text\n"
        ".globl _ParticleWidth\n"
        "_ParticleWidth:\n"
        "    fmuls _g_particle_scale\n"
        "    jmp *_g_ftol_addr\n");
void ParticleWidth(void);

/* Each particle leaves its depth as the w of texture rectangles: put the HUD's 1 back, so that what follows is told
 * apart from them. */
static void __cdecl Particles(int a, int b, int c, int d, int e)
{
    unsigned int *volatile *list = (unsigned int *volatile *)(g_base + RVA_DLIST);
    unsigned int *before, *cmd;
    float s = 1.0f / Stretch();
    g_particle_scale = s < 1.0f ? s : 1.0f;
    before = *list;
    ((void (__cdecl *)(int, int, int, int, int))(g_base + RVA_PARTICLES))(a, b, c, d, e);
    cmd = *list;
    if (cmd != before) {
        cmd[0] = 0xDE000000u;
        cmd[1] = 0x3F800000u;
        *list = cmd + 2;
    }
}

/* ---- room for the wider view ---- */

static unsigned char g_cells[(CELLS + 1) * 4];
static unsigned char g_matrices[2][MATRICES][64];
static int g_peak_matrices;

/* In place of the game's allocator: past its 256 matrices, every further object got the same one, and was drawn with
 * the last object's matrix (huge polygons across the screen). */
static void *__cdecl Matrix(void)
{
    volatile int *count = (volatile int *)(g_base + RVA_MATRIX_COUNT);
    int n = (*count)++;
    if (n >= g_peak_matrices)
        g_peak_matrices = n + 1;
    if (n >= MATRICES)
        n = MATRICES - 1;
    return g_matrices[*(volatile int *)(g_base + RVA_FRAME) & 1][n];
}

/* ---- draw distance ---- */

static unsigned int g_dlist[2][DLIST_COMMANDS * 2];

/* Point the game's display list of this frame at ours: it computes base + 0x200 + frame * 96000 from it. */
static void __cdecl FrameStart(void *views, int mode)
{
    int frame = *(volatile int *)(g_base + RVA_FRAME) & 1;
    *(volatile unsigned int *)(g_base + RVA_DLIST_BASE) =
        (unsigned int)(UINT_PTR)g_dlist[frame] - 0x200u - (unsigned int)(frame * DLIST_STRIDE);
    ((void (__cdecl *)(void *, int))(g_base + RVA_FRAME_START))(views, mode);
}

/* How close a frame has come to the game's limits, for the log. */
static void DistancePeaks(void)
{
    static int told_commands = 6000, told_listed, told_objects;
    int commands = *(volatile int *)(g_base + RVA_DLIST_PEAK);
    int listed = *(volatile int *)(g_base + RVA_LISTED);
    int objects = *(volatile int *)(g_base + RVA_OBJECTS);
    if (objects != told_objects) {
        told_objects = objects;
        Log("Track with %d objects", objects);
    }
    if (commands > told_commands) {
        told_commands = commands + 999;
        Log("A frame used %d display list commands (the game has room for 12000)", commands);
    }
    if (listed > told_listed) {
        told_listed = listed + 99;
        Log("A view listed %d objects", listed);
    }
}

/* Once per frame: log when a frame first needed more than the game had room for, and each new high. */
static void Peaks(void)
{
    static int told_cells = 192, told_matrices = 256;
    int n = 0;
    while (n < CELLS && (g_cells[n * 4] != 0xFF || g_cells[n * 4 + 1] != 0xFF))
        n++;
    if (n < CELLS && n > told_cells) {
        told_cells = n + 31;
        Log("A frame saw %d track cells (the game has room for 192)", n);
    }
    if (g_peak_matrices > told_matrices) {
        told_matrices = g_peak_matrices + 63;
        Log("A frame used %d matrices (the game has room for 256)", g_peak_matrices);
    }
}

/* ---- the 2D: Glide calls of BRGlide.dll ---- */

#define VERTEX_SIZE 60                  /* GrVertex: x, y, z, r, g, b, ooz, a, oow, two TMUs */
typedef struct { float x, y, z, r, g, b, ooz, a, oow, tmu[6]; } Vertex;
_Static_assert(sizeof(Vertex) == VERTEX_SIZE, "GrVertex");

typedef void (WINAPI *TriangleFn)(const Vertex *, const Vertex *, const Vertex *);
typedef void (WINAPI *PolygonFn)(int, const Vertex *);
typedef void (WINAPI *ClipFn)(int, int, int, int);
typedef void (WINAPI *ClearFn)(unsigned int, unsigned int, unsigned int);
typedef void (WINAPI *SwapFn)(int);
static TriangleFn g_triangle;
static PolygonFn g_polygon;
static ClipFn g_clip;
static ClearFn g_clear;
static SwapFn g_swap;
static int g_cx0, g_cy0, g_cx1, g_cy1;     /* the clip window the game asked for */

static void WINAPI ClipWindow(int x0, int y0, int x1, int y1)
{
    g_cx0 = x0; g_cy0 = y0; g_cx1 = x1; g_cy1 = y1;
    g_clip(x0, y0, x1, y1);
}

/* 2D spanning the whole picture (clears, fades, sky colour) stays; the rest goes to the middle 4:3. */
static int Narrowed(float x0, float x1, float s)
{
    float w = (float)ScreenW();
    if (x0 < (float)g_cx0) x0 = (float)g_cx0;
    if (x1 > (float)g_cx1) x1 = (float)g_cx1;
    return s < 1.0f && !(x0 <= w * 0.03f && x1 >= w * 0.97f);
}

static float Moved(float x, float s)
{
    float c = (float)ScreenW() * 0.5f;
    return c + (x - c) * s;
}

static void ClipSqueezed(float s)
{
    g_clip((int)floorf(Moved((float)g_cx0, s)), g_cy0, (int)ceilf(Moved((float)g_cx1, s)), g_cy1);
}

static void ClipBack(void)
{
    g_clip(g_cx0, g_cy0, g_cx1, g_cy1);
}

/* 2D: a texture or fill rectangle, or geometry with an orthographic projection (w = 1 in every vertex). Geometry
 * drawn without the depth buffer (the speedometer needle, but also the sky) is given a fixed oow instead of 1/w: its w
 * is read from the interpreter's vertex. */
static int Flat(const Vertex *v)
{
    const unsigned char *p = (const unsigned char *)v, *list = g_base + RVA_VERTICES;
    unsigned int oow;
    if (g_2d || fabsf(v->oow - 1.0f) < 1e-5f)
        return 1;
    memcpy(&oow, &v->oow, 4);
    return oow == OOW_NO_DEPTH && p >= list && p < list + 64 * VERTEX_STRIDE &&
           *(const float *)(p + VERTEX_W) == 1.0f;
}

/* Copies of the vertices squeezed to the middle, or 0 if they are to be drawn as they are. */
static int Squeezed(const Vertex *const *in, Vertex *out, int n)
{
    float s = Squeeze(), lo, hi;
    int i;
    if (s >= 1.0f)
        return 0;
    for (i = 0; i < n; i++)
        if (!Flat(in[i]))
            return 0;
    lo = hi = in[0]->x;
    for (i = 1; i < n; i++) {
        if (in[i]->x < lo) lo = in[i]->x;
        if (in[i]->x > hi) hi = in[i]->x;
    }
    if (!Narrowed(lo, hi, s))
        return 0;
    for (i = 0; i < n; i++) {
        memcpy(&out[i], in[i], VERTEX_SIZE);
        out[i].x = Moved(out[i].x, s);
    }
    ClipSqueezed(s);
    return 1;
}

static void WINAPI Triangle(const Vertex *a, const Vertex *b, const Vertex *c)
{
    const Vertex *in[3] = {a, b, c};
    Vertex out[3];
    if (!Squeezed(in, out, 3)) {
        g_triangle(a, b, c);
        return;
    }
    g_triangle(&out[0], &out[1], &out[2]);
    ClipBack();
}

#define POLYGON_MAX 32
static void WINAPI Polygon_(int n, const Vertex *v)
{
    const Vertex *in[POLYGON_MAX];
    Vertex out[POLYGON_MAX];
    int i;
    if (n >= 3 && n <= POLYGON_MAX) {
        for (i = 0; i < n; i++)
            in[i] = &v[i];
        if (Squeezed(in, out, n)) {
            g_polygon(n, out);
            ClipBack();
            return;
        }
    }
    g_polygon(n, v);
}

/* Some fill rectangles are a clear of the clip window. */
static void WINAPI Clear(unsigned int color, unsigned int alpha, unsigned int depth)
{
    float s = Squeeze();
    if (g_2d && Narrowed((float)g_cx0, (float)g_cx1, s)) {
        ClipSqueezed(s);
        g_clear(color, alpha, depth);
        ClipBack();
        return;
    }
    g_clear(color, alpha, depth);
}

static void MusicFrame(void);   /* see music */
static void IniPoll(void);      /* reads the INI again when it has changed */

/* ---- frame pacing ----
 * The game draws as many interpolated frames as it is given time for, and each takes its place between the two logic
 * states from the clock when it is started. So an even schedule of swaps gives evenly spaced pictures. Its logic is
 * not paced here: its own 30 Hz schedule (STEP_DUE) has no drift, and a step is at most one frame late. */

typedef int (__cdecl *DrawFn)(int);
typedef unsigned int (__cdecl *ClockFn)(void);

static void TimerInit(void)
{
    static int done;
    if (!done) {
        done = 1;
        timeBeginPeriod(1);         /* Sleep(1) is then about 1 ms */
    }
}

/* Wait for this frame's turn at "rate" frames per second. */
static void Pace(int rate)
{
    static LONGLONG freq, next;
    static int paced;
    LARGE_INTEGER now;
    LONGLONG step;
    if (!freq) {
        LARGE_INTEGER f;
        QueryPerformanceFrequency(&f);
        freq = f.QuadPart;
        TimerInit();
    }
    if (rate != paced) {
        paced = rate;
        next = 0;
    }
    step = freq / rate;
    QueryPerformanceCounter(&now);
    /* The first frame, or more than a frame late (a stall, loading, nothing drawn): a new schedule from here. Less late:
     * no wait, and the schedule is kept, so no burst of frames follows. */
    if (!next || now.QuadPart - next > step)
        next = now.QuadPart;
    else
        while (now.QuadPart < next) {
            if (next - now.QuadPart > freq / 500)     /* more than 2 ms to go: give the CPU away */
                Sleep(1);
            else
                YieldProcessor();
            QueryPerformanceCounter(&now);
        }
    next += step;
}

/* The game reads its own Interpolate from BossRally.ini after the mod is in: the mod's setting is written each frame. */
static void SetInterpolate(void)
{
    if (g_interp_ok)
        *(volatile int *)(g_base + RVA_INTERPOLATE) = g_rate != 0;
}

/* The wait loop's draw. Without interpolation the game would draw the same state over and over until the next step:
 * native draws each step once and then waits, on the game's clock, for the next one to be due. */
static int __cdecl LoopDraw(int force)
{
    static unsigned int drawn;
    static int have;
    unsigned int due = *(volatile unsigned int *)(g_base + RVA_STEP_DUE);
    int result, i;
    SetInterpolate();
    if (!g_rate && have && due == drawn) {
        ClockFn clock_ms = (ClockFn)(g_base + RVA_CLOCK);
        TimerInit();
        for (i = 0; i < 100 && (int)(due - clock_ms()) > 0; i++)
            Sleep(1);
        return 1;                   /* as drawn: the loop goes on to the step */
    }
    result = ((DrawFn)(g_base + RVA_DRAW))(force);
    have = result != 0;
    drawn = due;
    return result;
}

/* Pace the frame and, with wide screen, black out the sides for the next one: screens that only draw their 4:3 would
 * keep old pictures there. */
static void WINAPI Swap(int interval)
{
    static int told_w, told_h;
    float s;
    int w, h;
    IniPoll();                      /* before the wait, which absorbs it */
    SetInterpolate();
    /* native: the wait loop paces its frames; 60 only holds back the other screens (loading) */
    Pace(g_rate ? g_rate : g_draw_hooked ? 60 : 30);
    g_swap(interval);
    MusicFrame();
    if (!g_room)
        return;
    s = Squeeze();
    w = ScreenW();
    h = ScreenH();
    Peaks();
    DistancePeaks();
    if (w != told_w || h != told_h) {
        told_w = w;
        told_h = h;
        Log("Game resolution %dx%d: stretch %.3f", w, h, Stretch());
    }
    if (s < 1.0f) {
        g_clip(0, 0, (int)floorf(Moved(0.0f, s)), h);
        g_clear(0, 0, 0xFFFF);
        g_clip((int)ceilf(Moved((float)w, s)), 0, w, h);
        g_clear(0, 0, 0xFFFF);
        ClipBack();
    }
}

/* A rectangle wider than the scissor on both sides fills the viewport (the sky colour in the rear view mirror): the
 * scissor is in its place already. */
static void __cdecl FillRect_(int x0, int y0, int x1, int y1)
{
    g_2d = !(x0 < *(volatile int *)(g_base + RVA_SCISSOR_X0) && x1 > *(volatile int *)(g_base + RVA_SCISSOR_X1));
    ((void (__cdecl *)(int, int, int, int))(g_base + RVA_FILL_RECT))(x0, y0, x1, y1);
    g_2d = 0;
}

/* Texture rectangles with w = 1 are HUD and menus; others are particles, already in place. */
static void __cdecl TexRectTriangle(void *a, void *b, void *c)
{
    g_2d = *(volatile float *)(g_base + RVA_RECT_W) == 1.0f;
    ((void (__cdecl *)(void *, void *, void *))(g_base + RVA_DRAW_CLIPPED))(a, b, c);
    g_2d = 0;
}

/* ---- patching ---- */

static int Write(void *at, const void *bytes, int n)
{
    DWORD old;
    if (!VirtualProtect(at, n, PAGE_EXECUTE_READWRITE, &old))
        return 0;
    memcpy(at, bytes, n);
    VirtualProtect(at, n, old, &old);
    FlushInstructionCache(GetCurrentProcess(), at, n);
    return 1;
}

static int Calls(unsigned int site, unsigned int target)
{
    const unsigned char *p = g_base + site;
    return p[0] == 0xE8 && site + 5 + *(const int *)(p + 1) == target;
}

static int AllCall(const unsigned int *sites, int n, unsigned int target)
{
    int i;
    for (i = 0; i < n; i++)
        if (!Calls(sites[i], target)) {
            Log("RVA %05X is not the expected call", sites[i]);
            return 0;
        }
    return 1;
}

static void Hook(const unsigned int *sites, int n, const void *to)
{
    int i;
    for (i = 0; i < n; i++) {
        unsigned char *p = g_base + sites[i];
        int rel = (int)((const unsigned char *)to - (p + 5));
        if (!Write(p + 1, &rel, 4))
            Log("RVA %05X could not be written", sites[i]);
    }
}

/* The IAT entry of "module" for the import "name" of "dll", or NULL. */
static void **Import(unsigned char *module, const char *dll, const char *name)
{
    IMAGE_DOS_HEADER *dos = (IMAGE_DOS_HEADER *)module;
    IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)(module + dos->e_lfanew);
    DWORD rva = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress;
    IMAGE_IMPORT_DESCRIPTOR *d;
    if (!rva)
        return NULL;
    for (d = (IMAGE_IMPORT_DESCRIPTOR *)(module + rva); d->Name; d++) {
        IMAGE_THUNK_DATA *names, *slots;
        if (_stricmp((const char *)(module + d->Name), dll) || !d->OriginalFirstThunk)
            continue;
        names = (IMAGE_THUNK_DATA *)(module + d->OriginalFirstThunk);
        slots = (IMAGE_THUNK_DATA *)(module + d->FirstThunk);
        for (; names->u1.AddressOfData; names++, slots++) {
            if (IMAGE_SNAP_BY_ORDINAL(names->u1.Ordinal))
                continue;
            if (!strcmp((const char *)((IMAGE_IMPORT_BY_NAME *)(module + names->u1.AddressOfData))->Name, name))
                return (void **)&slots->u1.Function;
        }
    }
    return NULL;
}

static void PatchVSync(void)
{
    unsigned char *at = g_base + RVA_SWAP_PUSH;
    unsigned char value = g_vsync ? 1 : 0;
    /* push 0 or push 1 (a file already patched by hand), then call */
    if (at[0] != 0x6A || at[1] > 1 || at[2] != 0xE8) {
        Log("VSync: bytes not as expected, left as it is");
        return;
    }
    if (Write(at + 1, &value, 1)) {
        g_vsync_ok = 1;
        Log("VSync %s", g_vsync ? "on" : "off");
    }
}

/* The swap (the limiter), the Interpolate variable and the wait loop's draw (native). */
static void PatchPacing(void)
{
    static const unsigned int loop[] = {CALL_LOOP_DRAW};
    void **slot = Import(g_base, "glide2x.dll", "_grBufferSwap@4");
    unsigned int variable = (unsigned int)(UINT_PTR)(g_base + RVA_INTERPOLATE);
    DWORD old;
    if (!slot || !*slot || !VirtualProtect(slot, sizeof *slot, PAGE_READWRITE, &old)) {
        Log("Frame rate: grBufferSwap not found, no frame limiter");
        return;
    }
    g_swap = (SwapFn)*slot;
    *slot = (void *)Swap;
    VirtualProtect(slot, sizeof *slot, old, &old);
    g_interp_ok = !memcmp(g_base + RVA_INTERP_TEST, "\x39\x1D", 2) &&
                  !memcmp(g_base + RVA_INTERP_TEST + 2, &variable, 4);
    if (!g_interp_ok || !AllCall(loop, 1, RVA_DRAW)) {
        Log("Frame rate: code not as expected, the game's interpolation setting is left to it");
        return;
    }
    Hook(loop, 1, (const void *)LoopDraw);
    g_draw_hooked = 1;
}

/* The bigger cell list and matrix pool. 1, or 0 if the code is not as expected (nothing changed). */
static int PatchRoom(void)
{
    unsigned char *matrix = g_base + RVA_MATRIX;
    unsigned char jump[5] = {0xE9};
    unsigned int i, value;
    int rel = (int)((unsigned char *)Matrix - (matrix + 5));
    /* mov ecx, [count]; cmp ecx, 0x100 */
    value = (unsigned int)(UINT_PTR)(g_base + RVA_MATRIX_COUNT);
    if (matrix[0] != 0x8B || matrix[1] != 0x0D || memcmp(matrix + 2, &value, 4) ||
        memcmp(matrix + 6, "\x81\xF9\x00\x01\x00\x00", 6))
        return 0;
    for (i = 0; i < COUNT(g_cell_refs); i++) {
        value = (unsigned int)(UINT_PTR)(g_base + g_cell_refs[i].to);
        if (memcmp(g_base + g_cell_refs[i].at, &value, 4))
            return 0;
    }
    memset(g_cells, 0xFF, sizeof g_cells);
    for (i = 0; i < COUNT(g_cell_refs); i++) {
        unsigned int to = g_cell_refs[i].to;
        value = (unsigned int)(UINT_PTR)g_cells +
                (to == CELLS_END ? CELLS * 4 + 1 : to - CELLS_AT);
        if (!Write(g_base + g_cell_refs[i].at, &value, 4))
            return 0;
    }
    memcpy(jump + 1, &rel, 4);
    return Write(matrix, jump, 5);
}

static void PatchWide(void)
{
    static const unsigned int persp[] = {CALL_PERSPECTIVE}, right[] = {CALL_CULL_RIGHT}, up[] = {CALL_CULL_UP},
                              width[] = {CALL_PARTICLE_W};
    static const struct { const char *name; void *hook; } glide[] = {
        {"_grDrawTriangle@12", (void *)Triangle}, {"_grDrawPolygonVertexList@8", (void *)Polygon_},
        {"_grClipWindow@16", (void *)ClipWindow}, {"_grBufferClear@12", (void *)Clear},
    };
    void **slot[COUNT(glide)];
    void *real[COUNT(glide)];
    unsigned int i;
    if (!AllCall(persp, 1, RVA_PERSPECTIVE) || !AllCall(right, 1, RVA_VEC_SCALE) || !AllCall(up, 1, RVA_VEC_SCALE) ||
        !AllCall(g_viewport_calls, COUNT(g_viewport_calls), RVA_VIEWPORT) ||
        !AllCall(g_fill_calls, COUNT(g_fill_calls), RVA_FILL_RECT) ||
        !AllCall(g_texrect_calls, COUNT(g_texrect_calls), RVA_DRAW_CLIPPED) ||
        !AllCall(g_particle_calls, COUNT(g_particle_calls), RVA_PARTICLES) ||
        !AllCall(width, 1, RVA_FTOL)) {
        Log("Wide screen: code not as expected (another version of BRGlide.dll?), left as it is");
        return;
    }
    for (i = 0; i < COUNT(glide); i++) {
        slot[i] = Import(g_base, "glide2x.dll", glide[i].name);
        if (!slot[i] || !*slot[i]) {
            Log("Wide screen: import %s not found, left as it is", glide[i].name);
            return;
        }
        real[i] = *slot[i];
    }
    if (!PatchRoom()) {
        Log("Wide screen: cell list or matrix pool not as expected, left as it is");
        return;
    }
    g_room = 1;
    g_triangle = (TriangleFn)real[0];
    g_polygon = (PolygonFn)real[1];
    g_clip = (ClipFn)real[2];
    g_clear = (ClearFn)real[3];
    g_cx1 = 4096;
    g_cy1 = 4096;
    g_ftol_addr = (unsigned int)(UINT_PTR)(g_base + RVA_FTOL);
    for (i = 0; i < COUNT(glide); i++) {
        DWORD old;
        if (VirtualProtect(slot[i], sizeof *slot[i], PAGE_READWRITE, &old)) {
            *slot[i] = glide[i].hook;
            VirtualProtect(slot[i], sizeof *slot[i], old, &old);
        }
    }
    Hook(persp, 1, (const void *)Perspective);
    Hook(right, 1, (const void *)CullRight);
    Hook(up, 1, (const void *)CullUp);
    Hook(g_viewport_calls, COUNT(g_viewport_calls), (const void *)Viewport);
    Hook(g_fill_calls, COUNT(g_fill_calls), (const void *)FillRect_);
    Hook(g_texrect_calls, COUNT(g_texrect_calls), (const void *)TexRectTriangle);
    Hook(g_particle_calls, COUNT(g_particle_calls), (const void *)Particles);
    Hook(width, 1, (const void *)ParticleWidth);
    Log("Wide screen: Hor+ 3D, HUD and menus %s", g_hud_43 ? "4:3" : "stretched");
    Log("Room for %d track cells and %d matrices per frame", CELLS, MATRICES);
}

/* ---- far scenery the game leaves out ----
 * Each piece of the track hides objects (the camera's piece, +0x4A, against the object's +0x48). The lists were made
 * for a view of 400 units; further out they leave holes. So an object is only hidden if the game would have seen it:
 * with a visible cell within 400 units. */

static unsigned char g_near[MAX_OBJECTS];   /* objects of the visible cells within 400 units */

/* After the game lists the visible cells (nearest first), mark the objects of the near ones. */
static void __cdecl Visible(int a, int b, int c)
{
    const unsigned short *offsets, *ids;
    int n;
    ((void (__cdecl *)(int, int, int))(g_base + RVA_VISIBLE))(a, b, c);
    offsets = *(const unsigned short *volatile *)(g_base + RVA_CELL_OFFSETS);
    ids = *(const unsigned short *volatile *)(g_base + RVA_CELL_IDS);
    memset(g_near, 0, sizeof g_near);
    for (n = 0; n < CELLS; n++) {
        const unsigned char *cell = g_cells + n * 4;    /* x, y, distance squared */
        unsigned short distance, at, count;
        memcpy(&distance, cell + 2, 2);
        if ((cell[0] == 0xFF && cell[1] == 0xFF) || distance > NEAR_CELLS2)
            break;
        if (cell[0] > 63 || cell[1] > 63)
            continue;
        at = offsets[cell[1] * 64 + cell[0]];
        for (count = (unsigned short)(offsets[cell[1] * 64 + cell[0] + 1] - at); count; count--, at++)
            if (ids[at] < MAX_OBJECTS)
                g_near[ids[at]] = 1;
    }
}

/* In place of the game's test of an object's hide bits. */
static int __cdecl __attribute__((used)) Hidden(const unsigned char *object, unsigned int index)
{
    unsigned short bits;
    memcpy(&bits, object + 0x48, 2);
    if (!(bits & *(volatile unsigned short *)(g_base + RVA_ZONES)))
        return 0;
    return g_distance <= 1.0f || index >= MAX_OBJECTS || g_near[index];     /* at 1: the game's own test */
}

/* The game has the object in esi, its number in edi, and jumps over it if the flags say "not zero". */
__asm__(".text\n"
        ".globl _ZoneTest\n"
        "_ZoneTest:\n"
        "    pushl %ecx\n"
        "    pushl %edi\n"
        "    pushl %esi\n"
        "    call _Hidden\n"
        "    addl $8, %esp\n"
        "    popl %ecx\n"
        "    testl %eax, %eax\n"
        "    ret\n");
void ZoneTest(void);

/* 1, or 0 if the code is not as expected (nothing changed). */
static int PatchFarScenery(void)
{
    static const unsigned int visible[] = {CALL_VISIBLE};
    unsigned char *test = g_base + RVA_ZONE_TEST;
    unsigned char code[14] = {0xE8, 0, 0, 0, 0, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90};
    unsigned int i, address = (unsigned int)(UINT_PTR)(g_base + RVA_ZONES);
    int rel = (int)((const unsigned char *)ZoneTest - (test + 5));
    /* mov eax, [zones]; mov dx, [esi + 0x48]; and edx, eax; test dx, dx; jne */
    if (!AllCall(visible, 1, RVA_VISIBLE) || test[0] != 0xA1 || memcmp(test + 1, &address, 4) ||
        memcmp(test + 5, "\x66\x8B\x56\x48\x23\xD0\x66\x85\xD2\x0F\x85", 11))
        return 0;
    for (i = 0; i < COUNT(g_corner_pushes); i++)
        if (memcmp(g_base + g_corner_pushes[i], "\x68\x00\x00\x40\x3F", 5))
            return 0;
    memcpy(code + 1, &rel, 4);
    Hook(visible, 1, (const void *)Visible);
    return Write(test, code, sizeof code);
}

/* The far plane and the culling frustum's far corners for this factor. On the game's thread, between frames. */
static void SetDistance(float factor)
{
    float value = FAR_GAME * factor, corner = factor > 1.0f ? 1.0f : 0.75f;
    unsigned int i;
    g_distance = factor;
    if (!g_distance_ok)
        return;
    if (!Write(g_base + RVA_FAR, &value, 4))
        Log("Draw distance: could not be written");
    for (i = 0; g_far_ok && i < COUNT(g_corner_pushes); i++)
        if (!Write(g_base + g_corner_pushes[i] + 1, &corner, 4))
            Log("Draw distance: a corner of the culling frustum could not be written");
    Log("Draw distance: far plane %.0f (%.2f times the game's)", value, factor);
}

/* Room for what a farther plane brings in, then the distance of the INI. Needs the bigger cell list of PatchRoom. Done
 * at 1 too, so that the distance can change while the game runs. */
static void PatchDistance(void)
{
    float *far_at = (float *)(g_base + RVA_FAR);
    unsigned char *check = g_base + RVA_DLIST_CHECK;
    unsigned int address = (unsigned int)(UINT_PTR)(g_base + RVA_DLIST_COUNT), limit = DLIST_COMMANDS - 512;
    /* cmp [count], 12000 */
    if (!g_room || *far_at != FAR_GAME || check[0] != 0x81 || check[1] != 0x3D || memcmp(check + 2, &address, 4) ||
        memcmp(check + 6, "\xE0\x2E\x00\x00", 4) || !AllCall(g_frame_calls, COUNT(g_frame_calls), RVA_FRAME_START)) {
        Log("Draw distance: code not as expected, left as it is");
        return;
    }
    Hook(g_frame_calls, COUNT(g_frame_calls), (const void *)FrameStart);
    if (!Write(check + 6, &limit, 4)) {
        Log("Draw distance: could not be written");
        return;
    }
    g_distance_ok = 1;
    g_far_ok = PatchFarScenery();
    if (!g_far_ok)
        Log("Draw distance: culling or hide test not as expected, far scenery may be missing");
    SetDistance(g_distance);
}

/* ---- music ----
 * The game has two ways of playing the CD (BossRally.ini PlayMusic): 2, the default, through the EAR library
 * (earpds.dll, packed; the third-party patch for today's Windows redirects its calls), and 1, MCI "cdaudio" calls
 * from the game's own thread. The mod has the game use 1 (nothing plays with 2 under Wine) and its mciSendCommandA
 * import leads to the mod, which drives either an emulated CD of 13 tracks played from Music\TrackNN.ogg (INI
 * MusicFiles = auto and all twelve files there) or the disc, through winmm; switchable while the game runs. The
 * game's commands: open "cdaudio", set the TMSF time format, status (number of tracks, current track), play
 * from a track to the start of the last one with a notification (on which the game plays its track again), pause, stop,
 * close. The game has no volume in this mode (0 pauses the music, anything else plays it), so its volume function is
 * hooked: 0 to 255, the game's own scale, 255 = the files' full level. A dedicated thread decodes and plays (waveOut,
 * 4 buffers of 40 ms; the disc only has on/off). The game plays its track again on the notification that a play
 * ended, but ignores it while its pause state is set, as it still is after leaving a race: the thread repeats the
 * files by itself, and the disc is looked at once a second.
 *
 * On the disc the game would also start a track over after a pause (the mod goes on from the paused position), and it
 * leaves the last track out (the mod plays to the end of the disc).
 *
 * Leaving a race from the pause menu leaves the CD paused: after a quit the game never resumes it, and leaving a
 * championship race it asks to, but with its pause state still set, so the request is dropped. The mod resumes, once
 * a frame, whenever the race has an exit reason. */
#define RVA_MESSAGE_LOOP  0x19730u    /* the game's main loop; it starts EAR when the music mode is 2 */
#define CALL_MESSAGE_LOOP 0x1CD2Eu
#define RVA_MUSIC_VOLUME  0x2D30u     /* (volume 0..255) */
#define RVA_MUSIC_RESUME  0x2F10u     /* after the pause menu or the window coming back */
#define RVA_MUSIC_MODE    0x7B074u    /* int, PlayMusic: 0 none, 1 MCI, 2 EAR */
#define RVA_CD_DEVICE     0x21C770u   /* the MCI device id the game holds */
#define RVA_CD_WINDOW     0x21C77Cu   /* the window notified when a play ends */
#define RVA_CD_OPEN       0x21C800u   /* times the game's music was opened */
#define RVA_CD_PLAYING    0x21C808u   /* set once the game has played a track */
#define RVA_CD_READY      0x21C76Cu   /* the drive opened and answered: nothing is played without it */
#define RVA_CD_FIRST      0x21C774u   /* the first and last track the game plays */
#define RVA_CD_LAST       0x21C768u
#define RVA_PAUSE_STATE   0x5CCB5Cu   /* race: 0 running, 1 pause menu, 2 its "quit?" question */
#define RVA_RACE_EXIT     0x5CCB98u   /* why the race is ending, 0 = it is not: 1 = restart or leave, 2 = quit */
#define MUSIC_LOG_LINES   300
static const unsigned int g_volume_calls[] = {0x1AB4E, 0x1BEC2, 0x1C4D5, 0x59E12};
static const unsigned int g_resume_calls[] = {0x1BEB6, 0x1C4C9};

#define MUSIC_FIRST    2              /* the first and last audio tracks of the CD */
#define MUSIC_LAST     13
static int g_menu_track;            /* the track the game plays in its menus (its first play) */
#define CD_DEVICE      0xCD01u        /* the emulated drive's device id */
#define MUSIC_RATE     44100
#define SECTOR_SAMPLES 588            /* a CD frame: 1/75 s */
#define MUSIC_BUFFERS  4
#define MUSIC_FRAMES   1764           /* 40 ms */

typedef MCIERROR (WINAPI *MciCommand)(MCIDEVICEID, UINT, DWORD_PTR, DWORD_PTR);
static MciCommand g_mci;              /* winmm's; not NULL: the import is hooked */
static int g_have_files;              /* all the track files are there */
static int g_music_files;             /* the CD is the files now (they are there and INI MusicFiles = auto) */
static int g_resume;                  /* the next play goes on from where the pause left it */
static int g_volume = 255;            /* as the game last set it */
static volatile LONG g_gain = 0x10000;
/* What the game has asked of the drive, the files or the disc. */
static struct {
    int playing, paused;
    int track;                        /* of the last play */
    DWORD position;                   /* TMSF where the disc was paused, 0 = not known */
} g_cd;

/* What the game's thread asks of the music thread. */
static struct {
    CRITICAL_SECTION lock;
    HANDLE wake, thread;
    unsigned int seq;                 /* one more for every play and stop */
    int playing, paused, repeat, quit;
    int track, end_track, current;    /* asked for, and being played */
    unsigned int offset;              /* samples into "track" */
} g_music;

/* What the game asks of the CD, for the log: a line only when it differs from the last one, and not without end. */
static void MusicLog(const char *fmt, ...)
{
    static char last[128];
    static int lines;
    char line[128];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);
    if (lines >= MUSIC_LOG_LINES || !strcmp(line, last))
        return;
    lines++;
    strcpy(last, line);
    Log("Music: %s [pause state %d, race exit %d]", line, *(volatile int *)(g_base + RVA_PAUSE_STATE),
        *(volatile int *)(g_base + RVA_RACE_EXIT));
}

static void TrackPath(int track, char *path)
{
    char *s;
    strcpy(path, g_ini);
    s = strrchr(path, '\\');
    s = s ? s + 1 : path;
    snprintf(s, MAX_PATH - (s - path), "Music\\Track%02d.ogg", track);
}

static stb_vorbis *OpenTrack(int track, unsigned int offset)
{
    char path[MAX_PATH];
    stb_vorbis *v;
    int error = 0;
    TrackPath(track, path);
    v = stb_vorbis_open_filename(path, &error, NULL);
    if (v && stb_vorbis_get_info(v).sample_rate != MUSIC_RATE) {
        stb_vorbis_close(v);
        v = NULL;
    }
    if (!v)
        Log("Music: %s could not be opened as a 44.1 kHz Ogg Vorbis file (error %d)", path, error);
    else if (offset)
        stb_vorbis_seek(v, offset);
    return v;
}

/* Decodes, sets the volume and queues. A waveOut buffer that is done, a new command and a change of pause wake it. */
static DWORD WINAPI MusicThread(void *arg)
{
    static short pcm[MUSIC_BUFFERS][MUSIC_FRAMES * 2];
    static WAVEHDR header[MUSIC_BUFFERS];
    WAVEFORMATEX format = {WAVE_FORMAT_PCM, 2, MUSIC_RATE, MUSIC_RATE * 4, 4, 16, 0};
    HWAVEOUT out = NULL;
    stb_vorbis *v = NULL;
    unsigned int seen = 0, offset = 0;
    int track = 0, first = 0, end_track = 0, repeat = 0, heard = 0, active = 0, held = 0, silent = 0, i;
    (void)arg;
    for (;;) {
        int start = 0, paused, queued = 0;
        WaitForSingleObject(g_music.wake, 100);
        EnterCriticalSection(&g_music.lock);
        if (g_music.quit) {
            LeaveCriticalSection(&g_music.lock);
            break;
        }
        if (g_music.seq != seen) {
            seen = g_music.seq;
            start = 1;
            active = g_music.playing;
            track = first = g_music.track;
            end_track = g_music.end_track;
            repeat = g_music.repeat;
            offset = g_music.offset;
        }
        paused = g_music.paused;
        LeaveCriticalSection(&g_music.lock);
        if (start) {
            if (out) {
                waveOutReset(out);
                waveOutRestart(out);    /* a known state; the pause is put back below */
                held = 0;
            }
            if (v)
                stb_vorbis_close(v);
            v = NULL;
            silent = heard = 0;
            if (active && !out) {
                MMRESULT r = waveOutOpen(&out, WAVE_MAPPER, &format, (DWORD_PTR)g_music.wake, 0, CALLBACK_EVENT);
                if (r != MMSYSERR_NOERROR) {
                    Log("Music: no sound output (waveOutOpen: %u)", r);
                    out = NULL;
                }
                for (i = 0; out && i < MUSIC_BUFFERS; i++) {
                    header[i].lpData = (LPSTR)pcm[i];
                    header[i].dwBufferLength = sizeof pcm[i];
                    waveOutPrepareHeader(out, &header[i], sizeof header[i]);
                }
            }
            if (active && out)
                v = OpenTrack(track, offset);
            silent = active && !v;      /* without output or file the drive stays "playing" */
        }
        if (!out)
            continue;
        if (paused != held) {
            if (paused)
                waveOutPause(out);
            else
                waveOutRestart(out);
            held = paused;
        }
        for (i = 0; i < MUSIC_BUFFERS; i++) {
            int got = 0, j, gain;
            if (header[i].dwFlags & WHDR_INQUEUE) {
                queued++;
                continue;
            }
            while (v && got < MUSIC_FRAMES) {
                int n = stb_vorbis_get_samples_short_interleaved(v, 2, pcm[i] + 2 * got, (MUSIC_FRAMES - got) * 2);
                if (n > 0) {
                    heard = 1;
                    got += n;
                    continue;
                }
                stb_vorbis_close(v);
                v = NULL;
                if (track < end_track || (repeat && heard)) {  /* "heard": not over empty files */
                    heard = 0;
                    track = track < end_track ? track + 1 : first;
                    v = OpenTrack(track, 0);
                    silent = !v;
                    EnterCriticalSection(&g_music.lock);
                    if (g_music.seq == seen)
                        g_music.current = track;
                    LeaveCriticalSection(&g_music.lock);
                }
            }
            if (!got)
                continue;
            gain = g_gain;
            for (j = 0; j < got * 2; j++)
                pcm[i][j] = (short)((pcm[i][j] * gain) >> 16);
            header[i].dwBufferLength = got * 4;
            if (waveOutWrite(out, &header[i], sizeof header[i]) == MMSYSERR_NOERROR)
                queued++;
        }
        if (active && !silent && !v && !queued) {       /* the last sample has been played */
            active = 0;
            EnterCriticalSection(&g_music.lock);
            if (g_music.seq == seen)
                g_music.playing = 0;
            LeaveCriticalSection(&g_music.lock);
        }
    }
    if (out) {
        waveOutReset(out);
        for (i = 0; i < MUSIC_BUFFERS; i++)
            waveOutUnprepareHeader(out, &header[i], sizeof header[i]);
        waveOutClose(out);
    }
    if (v)
        stb_vorbis_close(v);
    return 0;
}

/* The game closed its CD (as it quits): the thread ends and frees the sound output. */
static void MusicShutdown(void)
{
    if (!g_music.thread)
        return;
    EnterCriticalSection(&g_music.lock);
    g_music.quit = 1;
    LeaveCriticalSection(&g_music.lock);
    SetEvent(g_music.wake);
    if (WaitForSingleObject(g_music.thread, 1000) != WAIT_OBJECT_0) {
        Log("Music: the thread did not end");
        return;
    }
    CloseHandle(g_music.thread);
    g_music.thread = NULL;
    g_music.quit = 0;
    Log("Music: thread ended, sound output closed");
}

static void MusicCommand(int playing, int track, unsigned int offset, int end_track, int repeat)
{
    EnterCriticalSection(&g_music.lock);
    g_music.seq++;
    g_music.playing = playing;
    g_music.paused = 0;
    g_music.track = g_music.current = track;
    g_music.offset = offset;
    g_music.end_track = end_track;
    g_music.repeat = repeat;
    LeaveCriticalSection(&g_music.lock);
    if (playing && !g_music.thread) {    /* not in DllMain: under Wine a new thread starts under the loader lock */
        g_music.thread = CreateThread(NULL, 0, MusicThread, NULL, 0, NULL);
        if (g_music.thread)
            SetThreadPriority(g_music.thread, THREAD_PRIORITY_ABOVE_NORMAL);
    }
    SetEvent(g_music.wake);
}

static void MusicPause(int paused)
{
    EnterCriticalSection(&g_music.lock);
    g_music.paused = paused;
    LeaveCriticalSection(&g_music.lock);
    SetEvent(g_music.wake);
}

/* The emulated drive. */
static MCIERROR CdCommand(UINT msg, DWORD_PTR flags, DWORD_PTR param)
{
    switch (msg) {
    case MCI_SET:
        return 0;                    /* the time format: TMSF, the only one the game asks for */
    case MCI_CLOSE:
    case MCI_STOP:
        MusicLog("MCI %s", msg == MCI_STOP ? "stop" : "close");
        MusicCommand(0, 0, 0, 0, 0);
        if (msg == MCI_CLOSE)
            MusicShutdown();
        return 0;
    case MCI_PAUSE:
        MusicLog("MCI pause, track %d", g_music.current);
        g_resume = 0;
        MusicPause(1);
        return 0;
    case MCI_PLAY: {
        const MCI_PLAY_PARMS *p = (const MCI_PLAY_PARMS *)param;
        int track, end = MUSIC_LAST, resume = g_resume;
        g_resume = 0;
        if (!p || !(flags & MCI_FROM))
            return MCIERR_MISSING_PARAMETER;
        track = MCI_TMSF_TRACK(p->dwFrom);
        /* The game plays "to" the start of the last track, which would leave that one out (and be empty when it is
         * the one selected, as at some race starts): the last track is played to its end. */
        if ((flags & MCI_TO) && MCI_TMSF_TRACK(p->dwTo) < MUSIC_LAST)
            end = MCI_TMSF_TRACK(p->dwTo) - 1;
        if (track < MUSIC_FIRST || track > MUSIC_LAST)
            return MCIERR_OUTOFRANGE;
        if (end < track)
            end = track;
        MusicLog("MCI play %d to %d (flags %X, after resume %d, paused %d)", track, end, (unsigned int)flags, resume,
                 g_music.paused);
        if (resume && g_music.paused && g_music.playing && g_music.track == track) {
            MusicPause(0);
            return 0;
        }
        MusicCommand(1, track, ((MCI_TMSF_MINUTE(p->dwFrom) * 60u + MCI_TMSF_SECOND(p->dwFrom)) * 75u +
                     MCI_TMSF_FRAME(p->dwFrom)) * SECTOR_SAMPLES, end, (flags & MCI_NOTIFY) != 0);
        return 0;
    }
    case MCI_STATUS: {
        MCI_STATUS_PARMS *p = (MCI_STATUS_PARMS *)param;
        if (!p || !(flags & MCI_STATUS_ITEM))
            return MCIERR_MISSING_PARAMETER;
        switch (p->dwItem) {
        case MCI_STATUS_MEDIA_PRESENT:    p->dwReturn = TRUE; return 0;
        case MCI_STATUS_NUMBER_OF_TRACKS: p->dwReturn = MUSIC_LAST; return 0;
        case MCI_STATUS_CURRENT_TRACK:
            p->dwReturn = g_music.current ? g_music.current : MUSIC_FIRST;
            return 0;
        case MCI_STATUS_MODE:
            p->dwReturn = !g_music.playing ? MCI_MODE_STOP : g_music.paused ? MCI_MODE_PAUSE : MCI_MODE_PLAY;
            return 0;
        }
        break;
    }
    }
    Log("Music: MCI command %04X (flags %X) not emulated", msg, (unsigned int)flags);
    return MCIERR_UNSUPPORTED_FUNCTION;
}

/* A play on the disc: through winmm, to the end of the disc where the game stops at the last track's start, and
 * after a pause from where it was. A failed command is logged and not told to the game, which would close its CD. */
static MCIERROR DiscPlay(MCIDEVICEID device, DWORD_PTR flags, const MCI_PLAY_PARMS *p, int resume)
{
    MCI_PLAY_PARMS play = *p;
    MCIERROR error;
    if ((flags & MCI_TO) && MCI_TMSF_TRACK(play.dwTo) >= MUSIC_LAST)
        flags &= ~(DWORD_PTR)MCI_TO;
    if (resume && g_cd.paused && g_cd.track == MCI_TMSF_TRACK(p->dwFrom) && g_cd.position)
        play.dwFrom = g_cd.position;
    error = g_mci(device, MCI_PLAY, flags, (DWORD_PTR)&play);
    MusicLog("disc play from %d:%02d:%02d (flags %X, after resume %d, error %u)", MCI_TMSF_TRACK(play.dwFrom),
             MCI_TMSF_MINUTE(play.dwFrom), MCI_TMSF_SECOND(play.dwFrom), (unsigned int)flags, resume,
             (unsigned int)error);
    return 0;
}

/* The other commands to the disc. */
static MCIERROR Disc(MCIDEVICEID device, UINT msg, DWORD_PTR flags, DWORD_PTR param)
{
    MCIERROR error;
    if (msg == MCI_PAUSE) {
        MCI_STATUS_PARMS status = {0};
        status.dwItem = MCI_STATUS_POSITION;
        g_cd.position = 0;
        if (!g_mci(device, MCI_STATUS, MCI_STATUS_ITEM, (DWORD_PTR)&status) &&
            MCI_TMSF_TRACK(status.dwReturn) >= MUSIC_FIRST && MCI_TMSF_TRACK(status.dwReturn) <= MUSIC_LAST)
            g_cd.position = (DWORD)status.dwReturn;
    }
    error = g_mci(device, msg, flags, param);
    if (msg == MCI_OPEN)
        MusicLog("disc open (error %u)", (unsigned int)error);
    if (msg == MCI_PAUSE || msg == MCI_STOP || msg == MCI_CLOSE) {
        MusicLog("disc %s (error %u)", msg == MCI_PAUSE ? "pause" : msg == MCI_STOP ? "stop" : "close",
                 (unsigned int)error);
        if (msg == MCI_CLOSE)
            MusicShutdown();         /* left over from the files, if the option was switched */
        return 0;
    }
    return error;
}

/* In place of BRGlide.dll's mciSendCommandA. */
static MCIERROR WINAPI MusicMci(MCIDEVICEID device, UINT msg, DWORD_PTR flags, DWORD_PTR param)
{
    MCIERROR result;
    if (g_music_files && msg == MCI_OPEN && param && (flags & MCI_OPEN_TYPE) && !(flags & MCI_OPEN_TYPE_ID)) {
        MCI_OPEN_PARMSA *p = (MCI_OPEN_PARMSA *)param;
        if (p->lpstrDeviceType && !_stricmp(p->lpstrDeviceType, "cdaudio")) {
            p->wDeviceID = CD_DEVICE;
            MusicLog("MCI open");
            return 0;
        }
    }
    if (msg == MCI_PLAY && param && (flags & MCI_FROM)) {
        const MCI_PLAY_PARMS *p = (const MCI_PLAY_PARMS *)param;
        int track = MCI_TMSF_TRACK(p->dwFrom);
        if (!g_menu_track)
            g_menu_track = track;    /* the first play after start-up is the menus' track */
        if (device == CD_DEVICE) {
            result = CdCommand(msg, flags, param);
        } else {
            result = DiscPlay(device, flags, p, g_resume);
            g_resume = 0;
        }
        if (!result) {
            g_cd.playing = 1;
            g_cd.paused = 0;
            g_cd.track = track;
        }
        return result;
    }
    if (msg == MCI_PAUSE)
        g_resume = 0;
    result = device == CD_DEVICE ? CdCommand(msg, flags, param) : Disc(device, msg, flags, param);
    if (msg == MCI_PAUSE)
        g_cd.paused = 1;            /* after Disc, which read the position */
    else if (msg == MCI_STOP || msg == MCI_CLOSE)
        g_cd.playing = g_cd.paused = 0;
    return result;
}

/* Play from a track to the end of the CD, on whichever drive the game holds, as the game itself would ask. */
static void Replay(int track)
{
    MCI_PLAY_PARMS play = {0};
    play.dwCallback = (DWORD_PTR)*(HWND *)(g_base + RVA_CD_WINDOW);
    play.dwFrom = MCI_MAKE_TMSF(track, 0, 0, 0);
    MusicMci(*(volatile MCIDEVICEID *)(g_base + RVA_CD_DEVICE), MCI_PLAY, MCI_NOTIFY | MCI_FROM, (DWORD_PTR)&play);
}

static void GameVolume(int volume)
{
    /* The files take the level; the game is told "on", or it would pause the track at 0. The disc only has on/off. */
    ((void (__cdecl *)(int))(g_base + RVA_MUSIC_VOLUME))(g_music_files ? 1 : volume);
}

static void __cdecl MusicVolume(int volume)
{
    if (!g_music_files && !g_volume && (volume & 0xFF))
        g_resume = 1;                /* the disc goes on where volume 0 paused it */
    g_volume = volume & 0xFF;
    g_gain = (g_volume * 0x10000) / 255;
    MusicLog("volume %d", g_volume);
    GameVolume(g_volume);
}

static void __cdecl MusicResume(void)
{
    g_resume = 1;
    MusicLog("resume");
    ((void (__cdecl *)(void))(g_base + RVA_MUSIC_RESUME))();
}

/* Before the main loop: BossRally.ini has been read, EAR not yet started. */
static void __cdecl MessageLoop(void)
{
    volatile int *mode = (volatile int *)(g_base + RVA_MUSIC_MODE);
    if (*mode == 0)
        Log("Music: off in BossRally.ini (PlayMusic=0)");
    else {
        Log("Music: the game's PlayMusic=%d, MCI (1) used", *mode);
        *mode = 1;
    }
    ((void (__cdecl *)(void))(g_base + RVA_MESSAGE_LOOP))();
}

/* INI MusicFiles: auto (the files, if all are there) or off (the disc). */
static int WantFiles(void)
{
    char value[32];
    GetPrivateProfileStringA(SECTION, "MusicFiles", "auto", value, sizeof value, g_ini);
    return g_have_files && _strnicmp(value, "off", 3) != 0;
}

/* MusicFiles changed while the game runs: stop one drive, give the game the other's id, and play the track on it.
 * A paused one is played by the game when it resumes. */
static void MusicSwitch(int files)
{
    volatile MCIDEVICEID *device = (volatile MCIDEVICEID *)(g_base + RVA_CD_DEVICE);
    MCI_GENERIC_PARMS generic = {0};
    g_music_files = files;
    g_cd.position = 0;
    if (*(volatile int *)(g_base + RVA_CD_OPEN) <= 0 || *(volatile int *)(g_base + RVA_MUSIC_MODE) != 1)
        return;
    if (files) {
        g_mci(*device, MCI_STOP, 0, (DWORD_PTR)&generic);
        g_mci(*device, MCI_CLOSE, 0, (DWORD_PTR)&generic);
        *device = CD_DEVICE;
    } else {
        MCI_OPEN_PARMSA open = {0};
        MCI_SET_PARMS set = {0};
        MCIERROR error;
        MusicCommand(0, 0, 0, 0, 0);
        open.lpstrDeviceType = "cdaudio";
        error = g_mci(0, MCI_OPEN, MCI_OPEN_TYPE, (DWORD_PTR)&open);
        if (error) {
            Log("Music: the CD drive could not be opened (MCI error %u)", (unsigned int)error);
            *device = 0;             /* no drive: the game's commands fail, as without a disc */
            return;
        }
        set.dwTimeFormat = MCI_FORMAT_TMSF;
        g_mci(open.wDeviceID, MCI_SET, MCI_SET_TIME_FORMAT, (DWORD_PTR)&set);
        *device = open.wDeviceID;
    }
    /* what the game's own open leaves unset when the disc's drive did not answer */
    *(volatile int *)(g_base + RVA_CD_READY) = 1;
    *(volatile int *)(g_base + RVA_CD_FIRST) = MUSIC_FIRST;
    *(volatile int *)(g_base + RVA_CD_LAST) = MUSIC_LAST;
    if (g_cd.playing && !g_cd.paused)
        Replay(g_cd.track);
    GameVolume(g_volume);
}

/* Once per frame, on the game's thread. */
static void MusicFrame(void)
{
    static DWORD looked;
    MCI_STATUS_PARMS status = {0};
    DWORD now;
    if (!g_mci || !g_cd.playing)
        return;
    if (g_cd.paused) {
        if (*(volatile int *)(g_base + RVA_RACE_EXIT) != 0 && (g_music_files || g_volume)) {
            /* Back to the menus: their track from its start, as at start-up (the game never plays it again). */
            MusicLog("race left while paused: the menus' track %d from its start", g_menu_track);
            g_resume = 0;
            Replay(g_menu_track);
        }
        return;
    }
    /* While its pause state is set the game drops the notification that the disc's play ended. */
    now = GetTickCount();
    if (g_music_files || !*(volatile int *)(g_base + RVA_PAUSE_STATE) || now - looked < 1000)
        return;
    looked = now;
    status.dwItem = MCI_STATUS_MODE;
    if (!g_mci(*(volatile MCIDEVICEID *)(g_base + RVA_CD_DEVICE), MCI_STATUS, MCI_STATUS_ITEM, (DWORD_PTR)&status) &&
        status.dwReturn == MCI_MODE_STOP) {
        MusicLog("disc stopped: track %d again", g_cd.track);
        Replay(g_cd.track);
    }
}

static void PatchMusic(void)
{
    static const unsigned int loop[] = {CALL_MESSAGE_LOOP};
    void **slot = Import(g_base, "WINMM.dll", "mciSendCommandA");
    char path[MAX_PATH], name[MAX_PATH] = "";
    HMODULE owner = NULL;
    DWORD old;
    int i;
    g_have_files = 1;
    for (i = MUSIC_FIRST; i <= MUSIC_LAST && g_have_files; i++) {
        TrackPath(i, path);
        if (GetFileAttributesA(path) == INVALID_FILE_ATTRIBUTES) {
            Log("Music: %s is not there, the disc is used", path);
            g_have_files = 0;
        }
    }
    /* winmm's own function (the ASI loader's winmm.dll or the system's) */
    if (slot && *slot && GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
            GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)*slot, &owner))
        GetModuleFileNameA(owner, name, sizeof name - 1);
    _strlwr(name);
    if (!strstr(name, "winmm") || !AllCall(loop, 1, RVA_MESSAGE_LOOP) ||
        !AllCall(g_volume_calls, COUNT(g_volume_calls), RVA_MUSIC_VOLUME) ||
        !AllCall(g_resume_calls, COUNT(g_resume_calls), RVA_MUSIC_RESUME)) {
        Log("Music: code not as expected, left as it is");
        return;
    }
    InitializeCriticalSection(&g_music.lock);
    g_music.wake = CreateEventA(NULL, FALSE, FALSE, NULL);
    if (!g_music.wake || !VirtualProtect(slot, sizeof *slot, PAGE_READWRITE, &old))
        return;
    g_mci = (MciCommand)*slot;
    *slot = (void *)MusicMci;
    VirtualProtect(slot, sizeof *slot, old, &old);
    g_music_files = WantFiles();
    Hook(loop, 1, (const void *)MessageLoop);
    Hook(g_volume_calls, COUNT(g_volume_calls), (const void *)MusicVolume);
    Hook(g_resume_calls, COUNT(g_resume_calls), (const void *)MusicResume);
    Log("Music: %s", g_music_files ? "from the files in Music" : "from the disc");
}

/* ---- the pause menu ----
 * The game's pause menu (race state 1) has six items, 0 Continue to 5 Quit Game, moved through once per logic step
 * from the bits its input reader makes, and drawn in the scene's display list by the game's own text function. The
 * mod adds item 6, shown between SFX Volume and Quit Race, which opens a page of its settings: the mod takes the up and
 * down of the menu (and all of the input while its page is open) out of those bits, and draws the whole menu itself
 * with the game's text, colours and places. The game ignores item 6. Quit's "really?" question is left to the game.
 *
 * One key makes several bits, as each is the press of one of the game's actions and the same key can be bound to more
 * than one: the up arrow is both menu up and accelerate. So in the menu a direction goes before anything else, and the
 * accelerate bit, which the game only takes (without a direction) as a second "Continue", is never "back".
 *
 * Also here: Esc pressed while the game is paused sets the "open the pause menu" flag, which the game only takes while
 * racing: the menu came back right after Continue. The flag is cleared while paused. */
#define RVA_INPUT         0x706D0u    /* int (int *, int *): reads the input, returns and stores its new presses */
#define CALL_INPUT        0x59E7Du
#define RVA_INPUT_BITS    0x18EEBE8u
#define RVA_PAUSE_DRAW    0x12D33u    /* test eax, eax (race state); je past the pause menu */
#define RVA_PAUSE_AFTER   0x12F15u
#define RVA_PAUSE_SWITCH  0x1BDDCu    /* cmp item, 5; ja: nothing happens for a sixth item */
#define RVA_PAUSE_FLAG_AT 0x1C04Bu    /* mov edx, [flag] */
#define RVA_ITEM_AT       0x12DB0u    /* mov eax, [item] */
#define RVA_PAUSE_ITEM    0x5BC8DCu
#define RVA_PAUSE_FLAG    0x226A50u   /* "open the pause menu" (Esc) */
#define RVA_NETWORK       0x226A48u
#define RVA_RACE_MODE     0xA9360u    /* 0: championship */
#define RVA_MUSIC_LEVEL   0x0B71A6Cu  /* the two volumes as the menu shows them */
#define RVA_SFX_LEVEL     0x0B71A68u
#define RVA_COLOR_ITEM    0xA6B60u    /* "%.." prefixes: an item, the highlighted one */
#define RVA_COLOR_CHOSEN  0xA6B64u
#define RVA_VIEW_HEIGHT   0x6E9A2Cu   /* height of the 2D picture, 240 */
#define RVA_STRING        0x6D280u    /* (number): a string of BRString.dll */
#define RVA_TEXT_PLAIN    0x16820u    /* the game's text: colours from the string, */
#define RVA_TEXT_CENTRE   0x16830u    /* centred, */
#define RVA_TEXT_SIZE     0x168B0u    /* its height, */
#define RVA_TEXT          0x168C0u    /* (string, x, y): drawn */
#define RVA_TEXT_WIDTH    0x16980u    /* (string, height) */

#define IN_LEFT   0x0001u
#define IN_RIGHT  0x0002u
#define IN_GAS    0x0004u    /* accelerate */
#define IN_UP     0x1000u
#define IN_DOWN   0x2000u
#define IN_ESC    0x4000u
#define IN_ENTER  0x8000u
#define ITEM_MOD  6

enum { O_FPS, O_FOV, O_DISTANCE, O_HUD, O_MUSIC, O_VSYNC, O_BACK, O_N };
static int g_page, g_row;               /* the mod's page is open, and its highlighted row */

static int Global(unsigned int rva) { return *(volatile int *)(g_base + rva); }

/* The screen's own view in degrees across (FieldOfView = auto), rounded to 5: what the menu calls the default. */
static int FovDefault(void)
{
    int v = (int)lroundf(atanf(tanf(15.0f * 3.14159265f / 180.0f) * g_shape) * 360.0f / 3.14159265f / 5.0f) * 5;
    return v < 30 ? 30 : v > 150 ? 150 : v;
}

/* The next multiple of 5 degrees up (dir 1) or down (-1), round from 30 to 150. */
static int FovStep(int fov, int dir)
{
    int v = dir > 0 ? (fov / 5 + 1) * 5 : ((fov + 4) / 5 - 1) * 5;
    return v > 150 ? 30 : v < 30 ? 150 : v;
}

/* The option of "row" one step on (dir 1) or back (-1), applied and written to the INI. */
static void Change(int row, int dir)
{
    static const float distances[] = {1.0f, 1.5f, 2.0f, 3.0f, 4.0f, 5.0f, 6.0f, ALL_FACTOR};
    char value[16];
    int i, n, v;
    switch (row) {
    case O_FPS:                                 /* native (0), then the list */
        if (!g_draw_hooked) return;
        n = (int)COUNT(g_rates) + 1;
        for (i = 0; i < n - 1 && (i ? g_rates[i - 1] : 0) != g_rate; i++)
            ;
        i = (i + dir + n) % n;
        g_rate = i ? g_rates[i - 1] : 0;
        snprintf(value, sizeof value, "%d", g_rate);
        IniSet("FrameRate", g_rate ? value : "native");
        break;
    case O_FOV:
        if (!g_room) return;
        v = FovStep(g_fov > 0.0f ? (int)lroundf(g_fov) : FovDefault(), dir);
        g_fov = v == FovDefault() ? 0.0f : (float)v;
        snprintf(value, sizeof value, "%d", v);
        IniSet("FieldOfView", g_fov > 0.0f ? value : "auto");
        break;
    case O_DISTANCE:
        if (!g_distance_ok) return;
        n = (int)COUNT(distances);
        if (dir > 0) {
            for (i = 0; i < n && distances[i] <= g_distance; i++)
                ;
        } else {
            for (i = n - 1; i >= 0 && distances[i] >= g_distance; i--)
                ;
        }
        i = (i + n) % n;
        SetDistance(distances[i]);
        snprintf(value, sizeof value, "%g", distances[i]);
        IniSet("DrawDistance", value);
        break;
    case O_HUD:
        if (!g_room) return;
        g_hud_43 = !g_hud_43;
        IniSet("Hud", g_hud_43 ? "4:3" : "stretched");
        break;
    case O_MUSIC:
        if (!g_mci || !g_have_files) return;
        MusicSwitch(!g_music_files);
        IniSet("MusicFiles", g_music_files ? "auto" : "off");
        break;
    case O_VSYNC:
        if (!g_vsync_ok) return;
        g_vsync = !g_vsync;
        PatchVSync();
        IniSet("VSync", g_vsync ? "on" : "off");
        break;
    }
}

/* The next pause item in the order shown: Restart Race (1) is not there in a network game. */
static int NextItem(int item, int dir)
{
    static const int order[] = {0, 1, 2, 3, ITEM_MOD, 4, 5};
    int i, n = (int)COUNT(order);
    for (i = 0; i < n - 1 && order[i] != item; i++)
        ;
    do
        i = (i + dir + n) % n;
    while (order[i] == 1 && Global(RVA_NETWORK));
    return order[i];
}

/* The new presses of this logic step, as the game's menu is to see them. */
static unsigned int MenuInput(unsigned int bits)
{
    volatile int *item = (volatile int *)(g_base + RVA_PAUSE_ITEM);
    int state = Global(RVA_PAUSE_STATE);
    if (state && !Global(RVA_NETWORK))
        *(volatile int *)(g_base + RVA_PAUSE_FLAG) = 0;
    if (state != 1 || Global(RVA_RACE_EXIT)) {
        g_page = 0;
        return bits;
    }
    if (*item != ITEM_MOD)
        g_page = 0;                             /* a new pause starts at Continue */
    if (g_page) {
        if (bits & IN_ESC)
            g_page = 0;
        else if (bits & (IN_UP | IN_DOWN))
            g_row = (g_row + (bits & IN_UP ? O_N - 1 : 1)) % O_N;
        else if (bits & (IN_LEFT | IN_RIGHT))
            Change(g_row, bits & IN_LEFT ? -1 : 1);
        else if (bits & IN_ENTER) {
            if (g_row == O_BACK)
                g_page = 0;
            else
                Change(g_row, 1);
        }
        return 0;
    }
    if (bits & (IN_UP | IN_DOWN)) {
        *item = NextItem(*item, bits & IN_UP ? -1 : 1);
        return bits & ~(IN_UP | IN_DOWN | IN_GAS | IN_ENTER);
    }
    if (*item == ITEM_MOD && (bits & IN_ENTER)) {
        g_page = 1;
        g_row = 0;
        return 0;
    }
    return bits;
}

/* In place of the call of the game's input reader. */
static unsigned int __cdecl ReadInput(int *a, int *b)
{
    unsigned int bits = ((unsigned int (__cdecl *)(int *, int *))(g_base + RVA_INPUT))(a, b);
    bits = MenuInput(bits);
    *(volatile unsigned int *)(g_base + RVA_INPUT_BITS) = bits;
    return bits;
}

static void Text(const char *s, int x, int y)
{
    ((void (__cdecl *)(const char *, int, int))(g_base + RVA_TEXT))(s, x, y);
}

static void TextSize(int size)
{
    ((void (__cdecl *)(int))(g_base + RVA_TEXT_SIZE))(size);
}

static const char *String(int number)
{
    return ((const char *(__cdecl *)(int))(g_base + RVA_STRING))(number);
}

/* The game's colour prefix for an item or the highlighted one. */
static const char *Color(int chosen)
{
    return (const char *)(g_base + (chosen ? RVA_COLOR_CHOSEN : RVA_COLOR_ITEM));
}

/* A line of the mod's page, smaller if it would not fit across the picture. Its font has capitals only and no
 * parentheses, so " - DEFAULT" marks a value that is the default. */
static void Line(const char *s, int x, int y, int size)
{
    int (__cdecl *width)(const char *, int) = (int (__cdecl *)(const char *, int))(g_base + RVA_TEXT_WIDTH);
    while (size > 10 && width(s, size) > 600)          /* only if it would not fit on the 640-wide screen */
        size--;
    TextSize(size);
    Text(s, x, y);
}

static void OptionText(int row, char *out, int size)
{
    const char *d = " - DEFAULT", *name, *color = Color(row == g_row);
    char value[48];
    int ok = 1, def = 0;
    switch (row) {
    case O_FPS:
        name = "INTERPOLATION";
        ok = g_draw_hooked;
        def = g_rate == 120;
        if (g_rate)
            snprintf(value, sizeof value, "%d FPS", g_rate);
        else
            strcpy(value, "30 FPS - NATIVE, NO INTERPOLATION");
        break;
    case O_FOV:
        name = "FIELD OF VIEW";
        ok = g_room;
        def = !(g_fov > 0.0f);
        snprintf(value, sizeof value, "%d", g_fov > 0.0f ? (int)lroundf(g_fov) : FovDefault());
        break;
    case O_DISTANCE:
        name = "DRAW DISTANCE";
        ok = g_distance_ok;
        def = g_distance == DEFAULT_DISTANCE;
        snprintf(value, sizeof value, "%gX", g_distance);
        break;
    case O_HUD:
        name = "HUD";
        ok = g_room;
        def = g_hud_43;
        strcpy(value, g_hud_43 ? "4:3" : "STRETCHED");
        break;
    case O_MUSIC:
        name = "MUSIC FROM FILES";
        ok = g_mci && g_have_files;             /* not without all the track files */
        def = g_music_files;
        strcpy(value, g_music_files ? "ON" : "OFF");
        break;
    case O_VSYNC:
        name = "VSYNC";
        ok = g_vsync_ok;
        def = !g_vsync;
        strcpy(value, g_vsync ? "ON" : "OFF");
        break;
    default:
        snprintf(out, size, "%sBACK", color);
        return;
    }
    snprintf(out, size, "%s%s: %s%s", color, name, ok ? value : "-", ok && def ? d : "");
}

/* In place of the game's drawing of the pause menu; view: x, y, width, height of the picture. */
static void __cdecl __attribute__((used)) PauseDraw(const int *view)
{
    int x = view[0] + (view[2] >> 1), h = Global(RVA_VIEW_HEIGHT), item = Global(RVA_PAUSE_ITEM), i;
    /* the game's places, 10 up to make room for the seventh item */
    int title = h * 5 / 16 - 10, y = h * 5 / 11 - 10;
    char text[96];
    ((void (__cdecl *)(void))(g_base + RVA_TEXT_PLAIN))();
    ((void (__cdecl *)(void))(g_base + RVA_TEXT_CENTRE))();
    if (g_page) {
        snprintf(text, sizeof text, "%sBOSS RALLY TWEAKS", Color(1));
        Line(text, x, title, 0x28);               /* the sizes of the game's own pause menu */
        for (i = 0; i < O_N; i++) {
            OptionText(i, text, sizeof text);
            Line(text, x, y + i * 20, 0x14);
        }
        return;
    }
    TextSize(0x28);
    Text(String(0xF5), x, title);
    TextSize(0x14);
    Text(String(item == 0 ? 0xFB : 0xFC), x, y);
    if (!Global(RVA_NETWORK))
        Text(String(item == 1 ? 0xFF : 0x100), x, y + 20);
    snprintf(text, sizeof text, String(0x101), Color(item == 2), Global(RVA_MUSIC_LEVEL));
    Text(text, x, y + 40);
    snprintf(text, sizeof text, String(0x102), Color(item == 3), Global(RVA_SFX_LEVEL));
    Text(text, x, y + 60);
    snprintf(text, sizeof text, "%sBoss Rally Tweaks", Color(item == ITEM_MOD));
    Text(text, x, y + 80);
    if (!Global(RVA_RACE_MODE))
        Text(String(item == 4 ? 0x103 : 0x104), x, y + 100);
    else
        Text(String(item == 4 ? 0x105 : 0x106), x, y + 100);
    Text(String(item == 5 ? 0x107 : 0x108), x, y + 120);
}

static unsigned int __attribute__((used)) g_pause_after;

/* The game has the race state in eax and the view in ebp. */
__asm__(".text\n"
        ".globl _PauseStub\n"
        "_PauseStub:\n"
        "    testl %eax, %eax\n"
        "    jz 1f\n"
        "    pushal\n"
        "    pushl %ebp\n"
        "    call _PauseDraw\n"
        "    addl $4, %esp\n"
        "    popal\n"
        "1:  jmp *_g_pause_after\n");
void PauseStub(void);

/* 1 if "mov reg, [address]" (opcode of n bytes) at "rva" reads the game's variable at "variable". */
static int Reads(unsigned int rva, const char *opcode, int n, unsigned int variable)
{
    unsigned int address = (unsigned int)(UINT_PTR)(g_base + variable);
    return !memcmp(g_base + rva, opcode, n) && !memcmp(g_base + rva + n, &address, 4);
}

static void PatchMenu(void)
{
    static const unsigned int input[] = {CALL_INPUT};
    static const struct { unsigned int at, to; } calls[] = {
        {0x12D52, RVA_TEXT_PLAIN}, {0x12D57, RVA_TEXT_CENTRE}, {0x12D5E, RVA_TEXT_SIZE},
        {0x12D7E, RVA_STRING}, {0x12D87, RVA_TEXT}, {0x12F0D, RVA_TEXT},
    };
    unsigned char *draw = g_base + RVA_PAUSE_DRAW;
    unsigned char jump[8] = {0xE9, 0, 0, 0, 0, 0x90, 0x90, 0x90};
    int rel = (int)((const unsigned char *)PauseStub - (draw + 5));
    unsigned int i;
    for (i = 0; i < COUNT(calls); i++)
        if (!Calls(calls[i].at, calls[i].to)) {
            Log("Menu: RVA %05X is not the expected call, no menu entry", calls[i].at);
            return;
        }
    /* test eax, eax; je RVA_PAUSE_AFTER */
    if (memcmp(draw, "\x85\xC0\x0F\x84\xDA\x01\x00\x00", 8) || !AllCall(input, 1, RVA_INPUT) ||
        memcmp(g_base + RVA_PAUSE_SWITCH, "\x83\xFA\x05\x0F\x87", 5) ||
        !Reads(RVA_PAUSE_FLAG_AT, "\x8B\x15", 2, RVA_PAUSE_FLAG) || !Reads(RVA_ITEM_AT, "\xA1", 1, RVA_PAUSE_ITEM) ||
        !Reads(RVA_TEXT_WIDTH, "\xA1", 1, 0x6ED674u)) {
        Log("Menu: code not as expected, no menu entry");
        return;
    }
    g_pause_after = (unsigned int)(UINT_PTR)(g_base + RVA_PAUSE_AFTER);
    memcpy(jump + 1, &rel, 4);
    if (!Write(draw, jump, sizeof jump)) {
        Log("Menu: could not be written, no menu entry");
        return;
    }
    Hook(input, 1, (const void *)ReadInput);
    Log("Menu: BOSS RALLY TWEAKS in the pause menu");
}

static void Patch(const char *when)
{
    static int done;
    if (done)
        return;
    done = 1;
    g_base = (unsigned char *)GetModuleHandleA("BRGlide.dll");
    Log("BRGlide.dll at %p (%s)", g_base, when);
    PatchVSync();
    PatchPacing();
    PatchWide();
    PatchDistance();
    PatchMusic();
    PatchMenu();
}

/* ---- waiting for BRGlide.dll ---- */

typedef FARPROC (WINAPI *GetProcFn)(HMODULE, LPCSTR);
static GetProcFn g_getproc;

static FARPROC WINAPI GetProc(HMODULE module, LPCSTR name)
{
    if (!IS_INTRESOURCE(name) && !strcmp(name, "RallyMain")) {
        if (module == GetModuleHandleA("BRGlide.dll"))
            Patch("RallyMain asked for");
        else
            Log("Not the Glide renderer: nothing to patch (set Driver=Glide in BossRally.ini)");
    }
    return g_getproc(module, name);
}

/* BRGlide.dll is loaded and Windows has finished filling in its imports. */
static int Loaded(void)
{
    unsigned char *dll = (unsigned char *)GetModuleHandleA("BRGlide.dll");
    HMODULE glide = GetModuleHandleA("glide2x.dll");
    void **slot;
    if (!dll || !glide)
        return 0;
    slot = Import(dll, "glide2x.dll", "_grBufferSwap@4");
    return slot && *slot == (void *)GetProcAddress(glide, "_grBufferSwap@4");
}

static void Install(void)
{
    void **slot;
    DWORD old;
    if (Loaded()) {
        Patch("already loaded");
        return;
    }
    slot = Import((unsigned char *)GetModuleHandleA(NULL), "KERNEL32.dll", "GetProcAddress");
    if (!slot || !VirtualProtect(slot, sizeof *slot, PAGE_READWRITE, &old)) {
        Log("The game's GetProcAddress import was not found: nothing patched");
        return;
    }
    g_getproc = (GetProcFn)*slot;
    *slot = (void *)GetProc;
    VirtualProtect(slot, sizeof *slot, old, &old);
    Log("Waiting for BRGlide.dll");
}

static int Wanted(const char *key, const char *fallback, const char *word)
{
    char value[32];
    GetPrivateProfileStringA(SECTION, key, fallback, value, sizeof value, g_ini);
    return !_strnicmp(value, word, strlen(word));
}

/* ---- the settings that change while the game runs ---- */

/* INI FrameRate: native, off or 30 and below = 0; other numbers go to the nearest rate of the list. */
static void ReadRate(void)
{
    static char told[32] = "\n";          /* no value looks like this: the first one is logged */
    char value[32], *end;
    double asked;
    unsigned int i;
    int rate = 120, known = 1;
    GetPrivateProfileStringA(SECTION, "FrameRate", "120", value, sizeof value, g_ini);
    asked = strtod(value, &end);
    if (!_strnicmp(value, "native", 6) || !_strnicmp(value, "off", 3))
        rate = 0;
    else if (end == value || !(asked > 0.0))
        known = 0;
    else if (asked < 31.0)
        rate = 0;
    else
        for (rate = g_rates[0], i = 1; i < COUNT(g_rates); i++)
            if (fabs(asked - g_rates[i]) < fabs(asked - rate))
                rate = g_rates[i];
    g_rate = rate;
    if (!strcmp(value, told))
        return;
    strcpy(told, value);
    if (!known)
        Log("FrameRate = %s not understood (native, or 60 to 360): 120 used", value);
    if (rate)
        Log("Frame rate: %d frames per second, interpolated (FrameRate = %s)", rate, value);
    else
        Log("Frame rate: native, 30 frames per second, no interpolation (FrameRate = %s)", value);
}

/* INI FieldOfView: degrees across, 30 to 150; auto or 0 = the screen's own view. */
static void ReadFov(void)
{
    static char told[32] = "\n";
    char value[32];
    double degrees;
    GetPrivateProfileStringA(SECTION, "FieldOfView", "auto", value, sizeof value, g_ini);
    degrees = strtod(value, NULL);
    g_fov = !(degrees > 0.0) ? 0.0f : (float)(degrees < 30.0 ? 30.0 : degrees > 150.0 ? 150.0 : degrees);
    if (!strcmp(value, told))
        return;
    strcpy(told, value);
    if (g_fov > 0.0f)
        Log("Field of view: %.0f degrees across", g_fov);
    else
        Log("Field of view: auto");
}

/* INI DrawDistance: times the game's 400 units, 1 (the game's) to 7.25 (the whole track). */
static float ReadDistance(void)
{
    static char told[32] = "\n";
    char value[32];
    double factor;
    GetPrivateProfileStringA(SECTION, "DrawDistance", "", value, sizeof value, g_ini);
    factor = value[0] ? strtod(value, NULL) : DEFAULT_DISTANCE;
    if (strcmp(value, told)) {
        strcpy(told, value);
        if (!(factor >= 1.0 && factor <= ALL_FACTOR))
            Log("DrawDistance = %s: a number from 1 to %.2f is expected, %s used", value, ALL_FACTOR,
                factor > ALL_FACTOR ? "7.25" : "1");
        else
            Log("Draw distance: x%.2f asked for (the game's is 400 units)", factor);
    }
    return (float)(!(factor >= 1.0) ? 1.0 : factor > ALL_FACTOR ? ALL_FACTOR : factor);
}

/* The INI's values that can change while running; on the game's thread, between frames. */
static void ApplyIni(void)
{
    int vsync = Wanted("VSync", "off", "on"), files;
    float distance = ReadDistance();
    ReadRate();
    ReadFov();
    g_hud_43 = !Wanted("Hud", "4:3", "stretch");
    if (distance != g_distance)
        SetDistance(distance);
    if (vsync != g_vsync) {
        g_vsync = vsync;
        PatchVSync();
    }
    if (g_mci && (files = WantFiles()) != g_music_files) {
        Log("Music: %s from now on", files ? "the files" : "the disc");
        MusicSwitch(files);
    }
}

/* Once a second, from the buffer swap: ApplyIni if the file is not the one last seen. */
static void IniPoll(void)
{
    static DWORD last;
    static WIN32_FILE_ATTRIBUTE_DATA seen;
    WIN32_FILE_ATTRIBUTE_DATA now;
    DWORD tick = GetTickCount();
    if (tick - last < 1000)
        return;
    last = tick;
    if (!GetFileAttributesExA(g_ini, GetFileExInfoStandard, &now) ||
        (!CompareFileTime(&now.ftLastWriteTime, &seen.ftLastWriteTime) && now.nFileSizeLow == seen.nFileSizeLow))
        return;
    seen = now;
    ApplyIni();
}

/* dgVoodoo's own frame cap beats the mod's limiter: said in the log. */
static void CheckDgVoodooCap(void)
{
    static char conf[65536];
    char path[MAX_PATH], value[32], *s;
    FILE *f;
    strcpy(path, g_ini);
    s = strrchr(path, '\\');
    if (!s || (size_t)(s - path) + sizeof "\\dgVoodoo.conf" > sizeof path)
        return;
    strcpy(s + 1, "dgVoodoo.conf");
    f = fopen(path, "rb");
    if (!f)
        return;
    conf[fread(conf, 1, sizeof conf - 1, f)] = 0;
    fclose(f);
    if (ConfValue(conf, "GeneralExt", "FPSLimit", value, sizeof value) && atof(value) > 0.0)
        Log("dgVoodoo.conf has FPSLimit = %s: set it to 0, or it gets in the way of FrameRate", value);
}

static void ReadIni(void)
{
    g_vsync = Wanted("VSync", "off", "on");
    ReadRate();
    CheckDgVoodooCap();
    g_hud_43 = !Wanted("Hud", "4:3", "stretch");
    ReadFov();
    g_distance = ReadDistance();
    g_shape = ScreenShape();
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID reserved)
{
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) {
        char *s, exe[MAX_PATH];
        DisableThreadLibraryCalls(inst);
        /* The ASI loader loads the mod into every process of the game: only BRally.exe runs the game (BossRally.exe
         * plays the intro video and starts it). Elsewhere the mod does nothing, not even its log. */
        GetModuleFileNameA(NULL, exe, sizeof exe);
        s = strrchr(exe, '\\');
        if (lstrcmpiA(s ? s + 1 : exe, "BRally.exe"))
            return TRUE;
        GetModuleFileNameA(inst, g_ini, sizeof g_ini - 4);
        s = strrchr(g_ini, '.'); if (s) strcpy(s, ".ini");
        strcpy(g_logpath, g_ini); s = strrchr(g_logpath, '.'); if (s) strcpy(s, ".log");
        DeleteFileA(g_logpath);
        Log("BossRallyTweaks %s", VERSION);
        ReadIni();
        Install();
    }
    return TRUE;
}
