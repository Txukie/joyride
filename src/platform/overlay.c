/*
 * joyride - the in-game settings overlay, and the settings file.
 *
 * F1 (or L3+R3 on a controller) opens it over the game; in play the game
 * pauses while it is open (joyride_safe_point holds the game at its frame
 * limiter, 0x47DC80, and keeps the window showing). Up and Down pick a
 * setting, Left and Right change it, Enter applies a new screen size, F1
 * or Esc closes. On a controller (src/platform/pad.c turns it into those
 * keys): d-pad or left stick, A accepts, B goes back.
 *
 * Settings: the screen size in play (the game's own 1024x768, or any size
 * joyride's DirectDraw offers, widescreen included; src/hle/display.c),
 * texture filtering (src/hle/texfilter.c), smooth motion (frames between
 * the game's steps, src/hle/smooth.c), the presenter's scaling and
 * fullscreen, V-Sync; for GTA2 its frame rate (frames between its steps,
 * gta2_hooks.c), language and the cheats it has as debug flags (gta2.c).
 * They are kept in joyride.cfg next to the overlay directory,
 * one `key=value` a line; JOYRIDE_RES, JOYRIDE_FILTER, JOYRIDE_SMOOTH and
 * JOYRIDE_SCALE override the file for one run without changing it.
 *
 * Drawn on the CPU into the converted frame, with SDL's built-in 8x8 debug
 * font through a software renderer, scaled to the frame's height.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "win32hle.h"
#include "joyride_hle.h"

/* the defaults: the desktop's size (set on loading), bilinear textures,
 * sharp scaling, fullscreen, smooth motion, the GPU renderer, the modern
 * controller, the HUD's size by the screen's, drive-bys as the game has
 * them, failed missions retried, V-Sync on, GTA2 in English, no cheats,
 * GTA2 at its own 30 frames a second */
joyride_settings joyride_cfg = { 0, 0, 1, 0, 1, 1, 1, 1, 0, 0, 1, 1, 'e', 0, 30 };
static char g_path[4096];

/* ---- settings file ------------------------------------------------------- */

static int fps_valid(int f) { return f >= 120 ? 120 : f >= 60 ? 60 : 30; }

static uint32_t cheat_bits(const char *list) {
    char buf[256];
    uint32_t bits = 0;
    snprintf(buf, sizeof buf, "%s", list);
    for (char *t = strtok(buf, ","); t; t = strtok(NULL, ","))
        for (int i = 0; joyride_gta2_cheat_key(i); i++)
            if (!strcmp(t, joyride_gta2_cheat_key(i))) bits |= 1u << i;
    return bits;
}

void joyride_config_load(const char *path) {
    snprintf(g_path, sizeof g_path, "%s", path);
    FILE *f = fopen(path, "r");
    char line[256];
    int dw = 0, dh = 0;                            /* the desktop's size: the screen size unless one is set */
    hle_screen_desktop(&dw, &dh);
    if (joyride_display_valid(dw, dh)) joyride_cfg.res_w = dw, joyride_cfg.res_h = dh;
    while (f && fgets(line, sizeof line, f)) {
        char key[64], val[128];
        if (sscanf(line, " %63[^= ] = %127s", key, val) != 2) continue;
        if (!strcmp(key, "resolution")) {
            int w, h;
            if (!strcmp(val, "game")) joyride_cfg.res_w = joyride_cfg.res_h = 0;
            else if (sscanf(val, "%dx%d", &w, &h) == 2 && joyride_display_valid(w, h)) joyride_cfg.res_w = w, joyride_cfg.res_h = h;
        } else if (!strcmp(key, "filter")) joyride_cfg.filter = atoi(val) != 0;
        else if (!strcmp(key, "scaling")) {
            for (int i = 0; joyride_screen_scaling_name(i); i++)
                if (!strcmp(val, joyride_screen_scaling_name(i))) joyride_cfg.scaling = i;
        } else if (!strcmp(key, "fullscreen")) joyride_cfg.fullscreen = atoi(val) != 0;
        else if (!strcmp(key, "smooth")) joyride_cfg.smooth = atoi(val) != 0;
        else if (!strcmp(key, "renderer")) joyride_cfg.hwrender = !strcmp(val, "gpu");
        else if (!strcmp(key, "controller")) joyride_cfg.controls_modern = strcmp(val, "classic") != 0;
        else if (!strcmp(key, "hud")) joyride_cfg.hud = !strcmp(val, "auto") ? 0 : atoi(val) < 1 ? 1 : atoi(val) > 4 ? 4 : atoi(val);
        else if (!strcmp(key, "driveby")) joyride_cfg.driveby = !strcmp(val, "always");
        else if (!strcmp(key, "retry")) joyride_cfg.retry = atoi(val) != 0;
        else if (!strcmp(key, "vsync")) joyride_cfg.vsync = atoi(val) != 0;
        else if (!strcmp(key, "gta2_fps")) joyride_cfg.fps = fps_valid(atoi(val));
        else if (!strcmp(key, "gta2_language") && val[0] >= 'a' && val[0] <= 'z') joyride_cfg.language = val[0];
        else if (!strcmp(key, "gta2_cheats")) joyride_cfg.cheats = cheat_bits(val);   /* their names, by commas */
    }
    if (f) fclose(f);

    /* one-run overrides */
    const char *e;
    if ((e = getenv("JOYRIDE_RES")) && *e) {
        int w = 0, h = 0;
        if (!strcmp(e, "desktop")) hle_screen_desktop(&w, &h);
        else if (!strcmp(e, "game")) w = h = 0;
        else if (sscanf(e, "%dx%d", &w, &h) != 2 || !joyride_display_valid(w, h)) {
            fprintf(stderr, "[joyride] JOYRIDE_RES=%s: expected <width>x<height>, desktop or game\n", e);
            w = joyride_cfg.res_w, h = joyride_cfg.res_h;
        }
        joyride_cfg.res_w = w, joyride_cfg.res_h = h;
    }
    if ((e = getenv("JOYRIDE_FILTER")) && *e) joyride_cfg.filter = *e != '0';    /* "cpu": on, on the CPU */
    if ((e = getenv("JOYRIDE_SMOOTH")) && *e) joyride_cfg.smooth = *e != '0';
    if ((e = getenv("JOYRIDE_RENDERER")) && *e) joyride_cfg.hwrender = !strcmp(e, "gpu");
    if ((e = getenv("JOYRIDE_DRIVEBY")) && *e) joyride_cfg.driveby = !strcmp(e, "always");
    if ((e = getenv("JOYRIDE_RETRY")) && *e) joyride_cfg.retry = *e != '0';
    if ((e = getenv("JOYRIDE_VSYNC")) && *e) joyride_cfg.vsync = *e != '0';
    if ((e = getenv("JOYRIDE_GTA2_CHEATS"))) joyride_cfg.cheats = cheat_bits(e);
    if ((e = getenv("JOYRIDE_GTA2_FPS")) && *e) joyride_cfg.fps = fps_valid(atoi(e));
    if ((e = getenv("JOYRIDE_GTA2_LANGUAGE")) && *e >= 'a' && *e <= 'z') joyride_cfg.language = *e;
    if ((e = getenv("JOYRIDE_HUD")) && *e) joyride_cfg.hud = !strcmp(e, "auto") ? 0 : atoi(e) < 1 ? 1 : atoi(e) > 4 ? 4 : atoi(e);
    if ((e = getenv("JOYRIDE_CONTROLLER")) && *e) joyride_cfg.controls_modern = strcmp(e, "classic") != 0;
    if ((e = getenv("JOYRIDE_SCALE")) && *e)
        for (int i = 0; joyride_screen_scaling_name(i); i++)
            if (!strcmp(e, joyride_screen_scaling_name(i))) joyride_cfg.scaling = i;
}

void joyride_config_save(void) {
    if (!g_path[0]) return;
    char tmp[4200];
    snprintf(tmp, sizeof tmp, "%s.tmp", g_path);
    FILE *f = fopen(tmp, "w");
    if (!f) return;
    fprintf(f, "# joyride settings (the F1 overlay writes this)\n");
    int dw = 0, dh = 0;
    hle_screen_desktop(&dw, &dh);
    if (joyride_cfg.res_w && joyride_cfg.res_w == dw && joyride_cfg.res_h == dh) fprintf(f, "resolution=desktop\n");
    else if (joyride_cfg.res_w) fprintf(f, "resolution=%dx%d\n", joyride_cfg.res_w, joyride_cfg.res_h);
    else fprintf(f, "resolution=game\n");
    fprintf(f, "filter=%d\n", joyride_cfg.filter);
    fprintf(f, "scaling=%s\n", joyride_screen_scaling_name(joyride_cfg.scaling));
    fprintf(f, "fullscreen=%d\n", joyride_cfg.fullscreen);
    fprintf(f, "smooth=%d\n", joyride_cfg.smooth);
    fprintf(f, "renderer=%s\n", joyride_cfg.hwrender ? "gpu" : "software");
    fprintf(f, "controller=%s\n", joyride_cfg.controls_modern ? "modern" : "classic");
    if (joyride_cfg.hud) fprintf(f, "hud=%d\n", joyride_cfg.hud);
    else fprintf(f, "hud=auto\n");
    fprintf(f, "driveby=%s\n", joyride_cfg.driveby ? "always" : "game");
    fprintf(f, "retry=%d\n", joyride_cfg.retry);
    fprintf(f, "vsync=%d\n", joyride_cfg.vsync);
    fprintf(f, "gta2_language=%c\n", joyride_cfg.language);
    fprintf(f, "gta2_fps=%d\n", joyride_cfg.fps);
    fprintf(f, "gta2_cheats=");
    for (int i = 0, n = 0; joyride_gta2_cheat_key(i); i++)
        if (joyride_cfg.cheats & (1u << i)) fprintf(f, "%s%s", n++ ? "," : "", joyride_gta2_cheat_key(i));
    fprintf(f, "\n");
    fclose(f);
    rename(tmp, g_path);
}

/* ---- the menu ------------------------------------------------------------ */

/* in the order shown: the picture first, then the play */
enum { ITEM_RES, ITEM_FULLSCREEN, ITEM_SCALING, ITEM_VSYNC, ITEM_RENDERER, ITEM_FILTER, ITEM_SMOOTH, ITEM_FPS, ITEM_HUD,
       ITEM_CONTROLS, ITEM_LANGUAGE, ITEM_DRIVEBY, ITEM_RETRY,
       ITEM_CHEAT, ITEM_CHEAT_LAST = ITEM_CHEAT + 7,   /* GTA2's: as many as gta2.c has */
       ITEM_RESUME, ITEM_COUNT };
static const char *item_group(int i) {
    return i == ITEM_RES ? "Graphics" : i == ITEM_CONTROLS ? "Gameplay" : i == ITEM_CHEAT ? "Cheats" : NULL;
}

/* GTA2's languages: the letters of the gxt files it has, a name each */
char joyride_gta2_languages[8] = "e";
static const char *language_name(char c) {
    switch (c) {
    case 'e': return "English"; case 'f': return "French"; case 'g': return "German";
    case 'i': return "Italian"; case 's': return "Spanish"; case 'j': return "Japanese";
    default: return "?";
    }
}

static int g_open, g_sel;

/* GTA2 (joyride_game 2) has the items that mean something there: its
 * picture is Direct3D's (no texture filter, motion smoothing or HUD size of
 * joyride's), its drive-bys are its own and it keeps its own saves (no
 * retry); its screen size and renderer are taken as it starts. */
static int item_on(int i) {
    if (i >= ITEM_CHEAT && i <= ITEM_CHEAT_LAST) return joyride_game == 2 && i - ITEM_CHEAT < joyride_gta2_cheat_count();
    if (joyride_game != 2) return i != ITEM_LANGUAGE && i != ITEM_FPS;
    return !(i == ITEM_SMOOTH || i == ITEM_HUD || i == ITEM_DRIVEBY || i == ITEM_RETRY);
}
static int restart_only(int i) { return joyride_game == 2 && (i == ITEM_RES || i == ITEM_RENDERER || i == ITEM_LANGUAGE); }
static int g_start_res_w = -1, g_start_res_h, g_start_hw;   /* GTA2: as it started */
static char g_start_lang;
static int g_sizes[HLE_DD_MAX_MODES + 1][2], g_nsizes;   /* [0] = the game's own */
static int g_size_i;                                    /* shown in the menu */

static void list_sizes(void) {
    int modes[HLE_DD_MAX_MODES][2], dw = 0, dh = 0;
    hle_screen_desktop(&dw, &dh);
    int n = hle_dd_modes(dw, dh, modes);
    g_nsizes = 0;
    g_sizes[g_nsizes][0] = 0, g_sizes[g_nsizes++][1] = 0;
    for (int i = 0; i < n; i++)
        if (joyride_display_valid(modes[i][0], modes[i][1]) && !(modes[i][0] == 1024 && modes[i][1] == 768))
            g_sizes[g_nsizes][0] = modes[i][0], g_sizes[g_nsizes++][1] = modes[i][1];
}

static int size_index(int w, int h) {
    for (int i = 0; i < g_nsizes; i++) if (g_sizes[i][0] == w && g_sizes[i][1] == h) return i;
    return 0;
}

int joyride_overlay_open(void) { return g_open; }

/* ---- the pause menu: Start or F6 in play ------------------------------------
 * The game held as for the settings (joyride_safe_point); Continue, Save
 * (savegame.c; not in a network game) and Quit, which gives the game its
 * own Esc once play resumes: it asks "Ya want out?", Enter (A) ends the
 * level, Esc (B) goes on playing. Esc itself in play opens this menu: the
 * game's question comes only from Quit. */
enum { P_CONTINUE, P_SAVE, P_QUIT, P_COUNT };
static int g_pause, g_psel, g_quit, g_pconfirm;
static int g_asking;                 /* the game's "Ya want out?" is up, from Quit */
int joyride_quit_asking(void) { return g_asking; }
static char g_pmsg[160];

void joyride_pause_toggle(void) {
    if (g_open && g_pause) { g_open = g_pause = 0; joyride_screen_refresh(); return; }
    if (g_open || !(joyride_game == 2 ? joyride_gta2_in_play() : joyride_pad_in_play())) return;
    g_open = g_pause = 1, g_psel = P_CONTINUE, g_pmsg[0] = 0, g_pconfirm = 0;
    joyride_screen_refresh();
}

/* the items the cursor stops on: Save only where saving is allowed (shown
 * greyed if not) */
static int pause_item_on(int i) {
    if (i == P_SAVE && joyride_game == 2) return 0;          /* GTA2 saves itself */
    return i == P_SAVE ? joyride_savegame_can_save() : 1;
}

static int pause_key(int sc) {
    switch (sc) {
    case SDL_SCANCODE_ESCAPE: case SDL_SCANCODE_F6: g_open = g_pause = 0; break;
    case SDL_SCANCODE_UP:
        g_pconfirm = 0, g_pmsg[0] = 0;
        do g_psel = (g_psel + P_COUNT - 1) % P_COUNT; while (!pause_item_on(g_psel));
        break;
    case SDL_SCANCODE_DOWN:
        g_pconfirm = 0, g_pmsg[0] = 0;
        do g_psel = (g_psel + 1) % P_COUNT; while (!pause_item_on(g_psel));
        break;
    case SDL_SCANCODE_RETURN: case SDL_SCANCODE_KP_ENTER: case SDL_SCANCODE_SPACE:
        if (g_psel == P_CONTINUE) g_open = g_pause = 0;
        else if (g_psel == P_SAVE) {
            int secs = joyride_savegame_mission_secs();
            if (secs >= 0 && !g_pconfirm) {                 /* a mission under way: say what is lost first */
                g_pconfirm = 1;
                snprintf(g_pmsg, sizeof g_pmsg, "The mission under way is not\nkept: it started %d min %02d s\nago. Enter again to save.",
                         secs / 60, secs % 60);
            } else {
                g_pconfirm = 0;
                joyride_savegame_save(g_pmsg, sizeof g_pmsg);
            }
        }
        else g_open = g_pause = 0, g_quit = 1;
        break;
    default: break;
    }
    joyride_screen_refresh();
    return 1;
}

static void set_open(int on) {
    g_open = on;
    if (on) {
        list_sizes();
        g_size_i = size_index(joyride_cfg.res_w, joyride_cfg.res_h);
        g_sel = 0;
        if (g_start_res_w < 0) g_start_res_w = joyride_cfg.res_w, g_start_res_h = joyride_cfg.res_h, g_start_hw = joyride_cfg.hwrender,
                               g_start_lang = joyride_cfg.language;
    }
    joyride_screen_refresh();
}

static void change(int dir) {
    if (g_sel >= ITEM_CHEAT && g_sel <= ITEM_CHEAT_LAST) {
        joyride_cfg.cheats ^= 1u << (g_sel - ITEM_CHEAT);
        joyride_config_save();
        return;
    }
    switch (g_sel) {
    case ITEM_VSYNC:
        joyride_cfg.vsync = !joyride_cfg.vsync;
        joyride_screen_vsync(joyride_cfg.vsync);
        joyride_config_save();
        break;
    case ITEM_FPS:
        joyride_cfg.fps = dir > 0 ? (joyride_cfg.fps == 30 ? 60 : joyride_cfg.fps == 60 ? 120 : 30)
                                  : (joyride_cfg.fps == 120 ? 60 : joyride_cfg.fps == 60 ? 30 : 120);
        joyride_config_save();
        break;
    case ITEM_LANGUAGE: {
        int n = (int)strlen(joyride_gta2_languages), k = 0;
        if (n < 2) break;
        for (int i = 0; i < n; i++) if (joyride_gta2_languages[i] == joyride_cfg.language) k = i;
        joyride_cfg.language = joyride_gta2_languages[(k + dir + n) % n];
        joyride_config_save();
        break;
    }
    case ITEM_RES:
        g_size_i = (g_size_i + dir + g_nsizes) % g_nsizes;
        break;
    case ITEM_FILTER:
        joyride_cfg.filter = !joyride_cfg.filter;
        if (joyride_game != 2) joyride_texfilter_set(joyride_cfg.filter);   /* GTA2: the GPU's samples (d3d_sdlgpu.c) */
        joyride_config_save();
        break;
    case ITEM_RENDERER:
        if (!joyride_cfg.hwrender && !joyride_screen_hwrender()) break;   /* no GPU path here */
        joyride_cfg.hwrender = !joyride_cfg.hwrender;
        if (joyride_game != 2) joyride_hwrender = joyride_cfg.hwrender;   /* GTA2: when it next starts */
        joyride_config_save();
        break;
    case ITEM_HUD:
        joyride_cfg.hud = (joyride_cfg.hud + dir + 5) % 5;
        joyride_config_save();
        break;
    case ITEM_DRIVEBY:
        joyride_cfg.driveby = !joyride_cfg.driveby;
        joyride_config_save();
        break;
    case ITEM_RETRY:
        joyride_cfg.retry = !joyride_cfg.retry;
        joyride_config_save();
        break;
    case ITEM_CONTROLS:
        joyride_cfg.controls_modern = !joyride_cfg.controls_modern;
        joyride_controls_modern = joyride_cfg.controls_modern;
        joyride_config_save();
        break;
    case ITEM_SMOOTH:
        joyride_cfg.smooth = !joyride_cfg.smooth;
        joyride_smooth = joyride_cfg.smooth;
        joyride_config_save();
        break;
    case ITEM_SCALING: {
        int n = 0;
        while (joyride_screen_scaling_name(n)) n++;
        joyride_cfg.scaling = (joyride_cfg.scaling + dir + n) % n;
        joyride_screen_scaling(joyride_cfg.scaling);
        joyride_config_save();
        break;
    }
    case ITEM_FULLSCREEN:
        joyride_cfg.fullscreen = !joyride_cfg.fullscreen;
        joyride_screen_fullscreen(joyride_cfg.fullscreen);
        joyride_config_save();
        break;
    }
}

static void apply_size(void) {
    int w = g_sizes[g_size_i][0], h = g_sizes[g_size_i][1];
    if (w == joyride_cfg.res_w && h == joyride_cfg.res_h) return;
    joyride_cfg.res_w = w, joyride_cfg.res_h = h;
    joyride_config_save();
    if (joyride_game != 2) joyride_display_request(w, h);          /* GTA2: when it next starts (main.c) */
}

static int in_play(void) { return joyride_game == 2 ? joyride_gta2_in_play() : joyride_pad_in_play(); }

int joyride_overlay_key(int sc, int down, int repeat) {
    if (g_asking && !g_open && (sc == SDL_SCANCODE_RETURN || sc == SDL_SCANCODE_KP_ENTER || sc == SDL_SCANCODE_ESCAPE)) {
        if (!down) g_asking = 0;                 /* the answer: to the game, then the question is over */
        return 0;
    }
    if (sc == SDL_SCANCODE_ESCAPE && !g_open && in_play()) {   /* Esc in play: our pause menu */
        if (down && !repeat) joyride_pause_toggle();
        return 1;
    }
    if (sc == SDL_SCANCODE_F1) {
        if (down && !repeat && !g_pause) set_open(!g_open);
        return 1;
    }
    if (sc == SDL_SCANCODE_F6 && !g_open && in_play()) {   /* the game's pause key: ours */
        if (down && !repeat) joyride_pause_toggle();
        return 1;
    }
    if (!g_open) return 0;
    if (!down) return 0;                         /* key-ups reach the game: nothing stays held */
    if (g_pause) return pause_key(sc);
    switch (sc) {
    case SDL_SCANCODE_ESCAPE: set_open(0); break;
    case SDL_SCANCODE_UP: do g_sel = (g_sel + ITEM_COUNT - 1) % ITEM_COUNT; while (!item_on(g_sel)); break;
    case SDL_SCANCODE_DOWN: do g_sel = (g_sel + 1) % ITEM_COUNT; while (!item_on(g_sel)); break;
    case SDL_SCANCODE_LEFT: change(-1); break;
    case SDL_SCANCODE_RIGHT: change(1); break;
    case SDL_SCANCODE_RETURN: case SDL_SCANCODE_KP_ENTER: case SDL_SCANCODE_SPACE:
        if (g_sel == ITEM_RES) apply_size();
        else if (g_sel == ITEM_RESUME) set_open(0);
        else change(1);
        break;
    default: break;
    }
    joyride_screen_refresh();
    return 1;
}

/* ---- drawing ------------------------------------------------------------- */

static void size_name(int i, char *out, size_t n) {
    int dw = 0, dh = 0;
    hle_screen_desktop(&dw, &dh);
    if (!g_sizes[i][0]) snprintf(out, n, joyride_game == 2 ? "640 x 480 (the game's)" : "1024 x 768 (the game's)");
    else snprintf(out, n, "%d x %d%s", g_sizes[i][0], g_sizes[i][1], g_sizes[i][0] == dw && g_sizes[i][1] == dh ? " (desktop)" : "");
}

static void draw_pause(SDL_Renderer *r, float vw, float vh) {
    int rows = P_COUNT - (joyride_game == 2);                  /* GTA2: no Save */
    const float pw = 32 * 8, ph = (rows + 8) * 12;
    SDL_FRect panel = { (vw - pw) / 2, (vh - ph) / 2, pw, ph };
    SDL_SetRenderDrawColor(r, 16, 16, 24, 235);
    SDL_RenderFillRect(r, &panel);
    SDL_SetRenderDrawColor(r, 230, 200, 40, 255);
    SDL_RenderRect(r, &panel);
    float x = panel.x + 12, y = panel.y + 10;
    SDL_RenderDebugText(r, x, y, "Paused");
    y += 20;
    static const char *const label[P_COUNT] = { "Continue", "Save game", "Quit" };
    int can = joyride_savegame_can_save();
    for (int i = 0; i < P_COUNT; i++, y += 12) {
        if (i == P_SAVE && joyride_game == 2) { y -= 12; continue; }
        if (i == g_psel) {
            SDL_FRect bar = { panel.x + 4, y - 2, pw - 8, 12 };
            SDL_SetRenderDrawColor(r, 70, 60, 10, 255);
            SDL_RenderFillRect(r, &bar);
        }
        int off = i == P_SAVE && !can;
        SDL_SetRenderDrawColor(r, off ? 110 : 255, off ? 110 : 255, off ? 110 : 255, 255);
        SDL_RenderDebugText(r, x, y, i == P_SAVE && off && joyride_net_driveby() >= 0 ? "Save game (not online)" :
                                     i == P_SAVE && g_pconfirm ? "Save anyway" : label[i]);
    }
    y += 8;
    SDL_SetRenderDrawColor(r, 230, 200, 40, 255);
    char lines[sizeof g_pmsg];                         /* the message, a line at a time */
    snprintf(lines, sizeof lines, "%s", g_pmsg);
    for (char *l = strtok(lines, "\n"); l; l = strtok(NULL, "\n"), y += 10) SDL_RenderDebugText(r, x, y, l);
}

void joyride_overlay_draw(uint32_t *bgra, int w, int h) {
    if (!g_open || w < 320 || h < 200) return;
    SDL_Surface *s = SDL_CreateSurfaceFrom(w, h, SDL_PIXELFORMAT_ARGB8888, bgra, w * 4);
    if (!s) return;
    SDL_Renderer *r = SDL_CreateSoftwareRenderer(s);
    if (!r) { SDL_DestroySurface(s); return; }

    int k = h / 320 < 1 ? 1 : h / 320;           /* 8x8 font: about 40 lines a screen */
    float vw = (float)w / k, vh = (float)h / k;   /* the canvas, in font pixels */
    SDL_SetRenderScale(r, (float)k, (float)k);
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(r, 0, 0, 0, 150);
    SDL_RenderFillRect(r, NULL);
    if (g_pause) {
        draw_pause(r, vw, vh);
        SDL_RenderPresent(r);
        SDL_DestroyRenderer(r);
        SDL_DestroySurface(s);
        return;
    }

    /* the lines first, to size the panel by the longest */
    enum { LABEL_COL = 17 };                          /* characters before the values */
    char labels[ITEM_COUNT][32], vals[ITEM_COUNT][64];
    int cw, ch;
    joyride_display_current(&cw, &ch);
    for (int i = 0; i < ITEM_COUNT; i++) {
        char *label = labels[i], *val = vals[i];
        label[0] = val[0] = 0;
        switch (i) {
        case ITEM_RES:
            snprintf(label, 32, "Screen size");
            size_name(g_size_i, val, 64);
            break;
        case ITEM_FULLSCREEN:
            snprintf(label, 32, "Fullscreen");
            snprintf(val, 64, "%s", joyride_cfg.fullscreen ? "yes" : "no");
            break;
        case ITEM_SCALING:
            snprintf(label, 32, "Scaling");
            snprintf(val, 64, "%s", joyride_screen_scaling_name(joyride_cfg.scaling));
            break;
        case ITEM_RENDERER:
            snprintf(label, 32, "Renderer");
            snprintf(val, 64, "%s", joyride_cfg.hwrender ? "GPU" : joyride_screen_hwrender() ? "software (as released)" : "software (no GPU here)");
            break;
        case ITEM_FILTER:
            snprintf(label, 32, "Textures");
            if (joyride_game == 2)
                snprintf(val, 64, "%s", joyride_cfg.filter ? "bilinear (the game's)" : g_start_hw ? "sharp" : "sharp (GPU only)");
            else snprintf(val, 64, "%s", !joyride_cfg.filter ? "sharp" : joyride_texfilter == 2 ? "bilinear" : "bilinear (on the CPU)");
            break;
        case ITEM_FPS:
            snprintf(label, 32, "Frame rate");
            if (joyride_cfg.fps == 30) snprintf(val, 64, "30 (the game's)");
            else {
                uint64_t ns = joyride_screen_frame_ns();
                int hz = ns ? (int)(1000000000ull / ns) : 0;
                if (hz && hz < joyride_cfg.fps) snprintf(val, 64, "%d (display: %d)", joyride_cfg.fps, hz >= 60 ? 60 : 30);
                else snprintf(val, 64, "%d, smoothed", joyride_cfg.fps);
            }
            break;
        case ITEM_VSYNC:
            snprintf(label, 32, "V-Sync");
            snprintf(val, 64, "%s", joyride_cfg.vsync ? "on" : "off (may tear)");
            break;
        case ITEM_LANGUAGE:
            snprintf(label, 32, "Language");
            snprintf(val, 64, "%s", language_name(joyride_cfg.language));
            break;
        case ITEM_SMOOTH:
            snprintf(label, 32, "Motion");
            snprintf(val, 64, "%s", joyride_cfg.smooth ? "smooth" : "as released (23 fps)");
            break;
        case ITEM_HUD:
            snprintf(label, 32, "HUD size");
            if (!joyride_cfg.hwrender) snprintf(val, 64, "as released (GPU only)");
            else if (!joyride_cfg.hud) snprintf(val, 64, "auto (x%d)", joyride_screen_hud_scale(ch));
            else snprintf(val, 64, "x%d", joyride_cfg.hud);
            break;
        case ITEM_CONTROLS:
            snprintf(label, 32, "Controller");
            snprintf(val, 64, "%s", joyride_cfg.controls_modern ? "modern (twin stick)" : "classic (tank)");
            break;
        case ITEM_DRIVEBY:
            snprintf(label, 32, "Drive-bys");
            if (joyride_net_driveby() >= 0)                  /* a network game: the host's */
                snprintf(val, 64, "%s (host's rule)", joyride_net_driveby() ? "always" : "like in the game");
            else snprintf(val, 64, "%s", joyride_cfg.driveby ? "always" : "like in the game");
            break;
        case ITEM_RETRY:
            snprintf(label, 32, "Retry missions");
            snprintf(val, 64, "%s", joyride_cfg.retry ? "yes" : "no (a failed one is lost)");
            break;
        case ITEM_RESUME:
            snprintf(label, 32, "Resume");
            break;
        default:
            if (i >= ITEM_CHEAT && i <= ITEM_CHEAT_LAST && joyride_gta2_cheat_label(i - ITEM_CHEAT)) {
                snprintf(label, 32, "%s", joyride_gta2_cheat_label(i - ITEM_CHEAT));
                snprintf(val, 64, "%s", joyride_cfg.cheats & (1u << (i - ITEM_CHEAT)) ? "on" : "off");
            }
            break;
        }
    }
    int cols = 24;
    for (int i = 0; i < ITEM_COUNT; i++) {                /* GTA2: what waits for its next start, said */
        if (!restart_only(i) || !vals[i][0]) continue;
        int changed = i == ITEM_RES ? (g_sizes[g_size_i][0] != g_start_res_w || g_sizes[g_size_i][1] != g_start_res_h)
                    : i == ITEM_LANGUAGE ? joyride_cfg.language != g_start_lang
                    : joyride_cfg.hwrender != g_start_hw;
        if (changed && (i != ITEM_RES || (joyride_cfg.res_w == g_sizes[g_size_i][0] && joyride_cfg.res_h == g_sizes[g_size_i][1])))
            strncat(vals[i], " (next start)", 63 - strlen(vals[i]));
    }
    int shown_n = 0;
    for (int i = 0; i < ITEM_COUNT; i++) shown_n += item_on(i);
    for (int i = 0; i < ITEM_COUNT; i++) {
        if (!item_on(i)) continue;
        int n = LABEL_COL + (int)strlen(vals[i]) + 4;
        if (n > cols) cols = n;
    }
    int groups = 0;
    for (int i = 0; i < ITEM_COUNT; i++) groups += item_on(i) && item_group(i) != NULL;
    const float pw = (float)(cols * 8 + 24), ph = (float)(shown_n * 12 + groups * 16 + 4 + 20 + 8 + 10 + 18);
    SDL_FRect panel = { (vw - pw) / 2, (vh - ph) / 2, pw, ph };
    SDL_SetRenderDrawColor(r, 16, 16, 24, 235);
    SDL_RenderFillRect(r, &panel);
    SDL_SetRenderDrawColor(r, 230, 200, 40, 255);
    SDL_RenderRect(r, &panel);

    float x = panel.x + 12, y = panel.y + 10;
    SDL_RenderDebugText(r, x, y, "joyride settings");
    y += 20;
    for (int i = 0; i < ITEM_COUNT; i++, y += 12) {
        if (!item_on(i)) { y -= 12; continue; }
        if (item_group(i)) {                              /* a group's name */
            y += 4;
            SDL_SetRenderDrawColor(r, 150, 150, 150, 255);
            SDL_RenderDebugText(r, x, y, item_group(i));
            y += 12;
        } else if (i == ITEM_RESUME) y += 4;
        if (i == g_sel) {
            SDL_FRect bar = { panel.x + 4, y - 2, pw - 8, 12 };
            SDL_SetRenderDrawColor(r, 70, 60, 10, 255);
            SDL_RenderFillRect(r, &bar);
        }
        SDL_SetRenderDrawColor(r, 255, 255, 255, 255);
        SDL_RenderDebugText(r, x + (i == ITEM_RESUME ? 0 : 8), y, labels[i]);
        if (vals[i][0]) {
            char shown[80];
            snprintf(shown, sizeof shown, i == g_sel ? "< %s >" : "  %s", vals[i]);
            SDL_SetRenderDrawColor(r, 230, 200, 40, 255);
            SDL_RenderDebugText(r, x + LABEL_COL * 8 - 16, y, shown);
        }
    }
    y += 8;
    SDL_SetRenderDrawColor(r, 150, 150, 150, 255);
    int pending = g_sizes[g_size_i][0] != joyride_cfg.res_w || g_sizes[g_size_i][1] != joyride_cfg.res_h;
    SDL_RenderDebugText(r, x, y, g_sel == ITEM_RES && pending ? "Enter/A: use this size" : "Arrows: change  Esc/B: close");

    SDL_RenderPresent(r);
    SDL_DestroyRenderer(r);
    SDL_DestroySurface(s);
}

/* ---- the frame's safe point ------------------------------------------------ */

/* GTA2's (gta2_hooks.c, as a frame starts): the game held while the
 * settings are open, as GTA's */
void joyride_overlay_hold_point(void) {
    if (!g_open) return;
    joyride_game_hold(1);
    while (g_open) {
        hle_screen_pump();
        joyride_screen_refresh();
        SDL_Delay(16);
    }
    joyride_game_hold(0);
    if (g_quit) {                                  /* the pause menu's Quit: the game's Esc, its question */
        g_quit = 0, g_asking = 1;
        joyride_screen_key(SDL_SCANCODE_ESCAPE, 1);
        joyride_screen_key(SDL_SCANCODE_ESCAPE, 0);
        g_asking = 1;
    }
}

/* Spliced into the frame limiter (0x47DC80): between two frames of play,
 * the machine held. Applies a new screen size, and holds the game while
 * the overlay is open (the window keeps being pumped and redrawn; timer
 * callbacks wait, so the game's clock stops too). */
void joyride_safe_point(void) {
    joyride_display_apply();
    if (g_open) {
        joyride_game_hold(1);                      /* its sound, timers and clock too (mss.c) */
        while (g_open) {
            hle_screen_pump();
            joyride_screen_refresh();
            SDL_Delay(16);
        }
        joyride_game_hold(0);
        joyride_display_apply();
    }
    if (g_quit) {                                  /* the pause menu's Quit: the game's Esc, its question */
        g_quit = 0, g_asking = 1;
        joyride_screen_key(SDL_SCANCODE_ESCAPE, 1);
        g_asking = 1;                              /* (the key-up of our own Esc is not the answer) */
        joyride_screen_key(SDL_SCANCODE_ESCAPE, 0);
        g_asking = 1;
    }
    joyride_smooth_wait();                         /* frames between steps (smooth.c) */
}
