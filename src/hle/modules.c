/*
 * modules.c - DLLs whose code is lifted with the game.
 *
 * GTA2 draws through two DLLs it loads itself, by the names in its registry
 * (Screen: videoname, rendername): Dmavideo.dll and d3ddll.dll. tools/lift.py
 * lifts them with the exe, each at its own preferred base (0x01000000 and
 * 0x00E00000: clear of the exe and of each other), so their code is in the
 * dispatch table like the exe's. win32hle's LoadLibraryA maps a DLL file but
 * never runs it (a resource DLL); here a DLL the host named
 * (joyride_lifted_dll) is mapped at its base instead, its imports bound to
 * the shims, its DllMain run, and GetProcAddress answers from its export
 * table. Every other module goes to win32hle's own LoadLibraryA,
 * GetProcAddress and FreeLibrary, as if this file were not here.
 *
 * And modules that only have to be there (joyride_empty_dll): GTA2 loads
 * DMUSIC.DLL to learn DirectX's version and uses nothing in it (gta2.c).
 *
 * Also: joyride_false_function, what tools/falsefuncs.py puts where
 * pcrecomp decoded a jump table as a function.
 */
#define _GNU_SOURCE
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "win32hle.h"
#include "pe_loader.h"
#include "joyride_hle.h"

void joyride_false_function(uint32_t va) {
    fprintf(stderr, "[joyride] 0x%08X ran: pcrecomp decoded a jump table there as a function "
            "(tools/falsefuncs.py); something jumped into data\n", va);
    abort();
}

#define MAX_LIFTED 4
static struct {
    char     name[64];          /* as the host named it: "d3ddll.dll" */
    pe_image img;
    int      mapped;
    int      refs;
} g_dll[MAX_LIFTED];
static int g_ndll;

void joyride_lifted_dll(const char *name) {
    if (g_ndll < MAX_LIFTED) snprintf(g_dll[g_ndll++].name, sizeof g_dll[0].name, "%s", name);
}

#define MAX_EMPTY 4
static struct { char name[64]; uint32_t base; } g_empty[MAX_EMPTY];
static int g_nempty;

void joyride_empty_dll(const char *name) {
    if (g_nempty < MAX_EMPTY) snprintf(g_empty[g_nempty++].name, sizeof g_empty[0].name, "%s", name);
}

/* the file name of a path, either slash */
static const char *base_name(const char *p) {
    const char *b = p;
    for (const char *q = p; *q; q++) if (*q == '\\' || *q == '/') b = q + 1;
    return b;
}

static int by_name(const char *path) {
    const char *b = base_name(path);
    for (int i = 0; i < g_ndll; i++) {
        size_t n = strlen(g_dll[i].name);
        /* "d3ddll.dll", or "d3ddll" (LoadLibrary adds .dll) */
        if (!strcasecmp(b, g_dll[i].name) || (!strncasecmp(b, g_dll[i].name, n - 4) && !b[n - 4])) return i;
    }
    return -1;
}

static int by_handle(uint32_t h) {
    for (int i = 0; i < g_ndll; i++) if (g_dll[i].mapped && g_dll[i].img.base == h) return i;
    return -1;
}

/* win32hle's own entry for a name, for everything that is not ours */
static recomp_func_t win32hle_fn(const char *name) {
    for (const win32hle_shim *s = win32hle_module; s->name; s++) if (!strcmp(s->name, name)) return s->fn;
    return NULL;
}

/* map it at its base, bind it, run DllMain(DLL_PROCESS_ATTACH); 0 on failure */
static uint32_t load(int i) {
    if (g_dll[i].mapped) { g_dll[i].refs++; return g_dll[i].img.base; }
    char host[1024];
    if (!hle_host_path(g_dll[i].name, host, sizeof host)) {       /* the current folder: the game's */
        fprintf(stderr, "[joyride] %s: not in the game's folder\n", g_dll[i].name);
        return 0;
    }
    if (recomp_pe_map(host, &g_dll[i].img) != 0 || g_dll[i].img.base != g_dll[i].img.image_base) {
        fprintf(stderr, "[joyride] %s: not mapped at its base, where its code was lifted\n", g_dll[i].name);
        return 0;
    }
    int unresolved = recomp_pe_bind(&g_dll[i].img, hle_resolve_or_stub);
    char guest[1024];
    hle_guest_path(host, guest, sizeof guest);
    hle_module_add(guest, g_dll[i].img.base, g_dll[i].img.resource_rva, g_dll[i].img.resource_size, 0);
    g_dll[i].mapped = 1, g_dll[i].refs = 1;
    fprintf(stderr, "[joyride] %s at 0x%08X (lifted), %d imports unanswered\n", g_dll[i].name, g_dll[i].img.base, unresolved);
    uint32_t args[3] = { g_dll[i].img.base, 1 /* DLL_PROCESS_ATTACH */, 0 };
    if (g_dll[i].img.entry != g_dll[i].img.base && !hle_call_guest(g_dll[i].img.entry, 3, args))
        fprintf(stderr, "[joyride] %s: DllMain said no\n", g_dll[i].name);
    return g_dll[i].img.base;
}

/* an empty module's handle: one of its own, under win32hle's system modules (0x7E000000) */
static uint32_t empty_module(const char *name) {
    const char *b = base_name(name);
    for (int k = 0; k < g_nempty; k++) {
        size_t n = strlen(g_empty[k].name);
        if (strcasecmp(b, g_empty[k].name) && (strncasecmp(b, g_empty[k].name, n - 4) || b[n - 4])) continue;
        if (!g_empty[k].base) {
            g_empty[k].base = 0x7D000000u + 0x10000u * (uint32_t)k;
            char g[300];
            snprintf(g, sizeof g, "C:\\WINDOWS\\SYSTEM32\\%s", g_empty[k].name);
            hle_module_add(g, g_empty[k].base, 0, 0, 0);
        }
        return g_empty[k].base;
    }
    return 0;
}

static int is_empty(uint32_t h) {
    for (int k = 0; k < g_nempty; k++) if (h && g_empty[k].base == h) return 1;
    return 0;
}

static void j_LoadLibraryA(void) {
    const char *name = ASTR(0);
    uint32_t e = name ? empty_module(name) : 0;
    if (e) RET(e, 1);
    int i = name ? by_name(name) : -1;
    if (i < 0) { win32hle_fn("LoadLibraryA")(); return; }
    uint32_t h = load(i);
    if (!h) hle_set_last_error(126);                              /* ERROR_MOD_NOT_FOUND */
    RET(h, 1);
}

/* the export directory: by name, or by ordinal (a number below 0x10000) */
static uint32_t export_va(int i, uint32_t want) {
    uint32_t base = g_dll[i].img.base;
    uint32_t pe = base + MEM32(base + 0x3C);
    uint32_t dir = MEM32(pe + 0x78), size = MEM32(pe + 0x7C);
    if (!dir) return 0;
    uint32_t e = base + dir;
    uint32_t ord_base = MEM32(e + 0x10), nfuncs = MEM32(e + 0x14), nnames = MEM32(e + 0x18);
    uint32_t funcs = base + MEM32(e + 0x1C), names = base + MEM32(e + 0x20), ords = base + MEM32(e + 0x24);
    uint32_t idx = UINT32_MAX;
    if (want < 0x10000u) idx = want - ord_base;
    else {
        const char *w = (const char *)hle_ptr(want);
        for (uint32_t k = 0; k < nnames; k++)
            if (!strcmp((const char *)hle_ptr(base + MEM32(names + 4 * k)), w)) { idx = MEM16(ords + 2 * k); break; }
    }
    if (idx >= nfuncs) return 0;
    uint32_t rva = MEM32(funcs + 4 * idx);
    if (rva >= dir && rva < dir + size) return 0;                 /* a forwarder: none in these */
    return rva ? base + rva : 0;
}

static void j_GetProcAddress(void) {
    if (is_empty(A32(0))) { hle_set_last_error(127); RET(0, 2); }
    int i = by_handle(A32(0));
    if (i < 0) { win32hle_fn("GetProcAddress")(); return; }
    uint32_t va = export_va(i, A32(1));
    if (va && A32(1) >= 0x10000u && !strcasecmp(g_dll[i].name, "d3ddll.dll"))
        va = joyride_gbh_export((const char *)hle_ptr(A32(1)), va);   /* the renderer: gbh.c's */
    if (!va) {
        fprintf(stderr, "[joyride] GetProcAddress(%s, %s): no such export\n", g_dll[i].name,
                A32(1) < 0x10000u ? "#" : (const char *)hle_ptr(A32(1)));
        hle_set_last_error(127);                                  /* ERROR_PROC_NOT_FOUND */
    }
    RET(va, 2);
}

static void j_FreeLibrary(void) {
    if (is_empty(A32(0))) RET(1, 1);
    int i = by_handle(A32(0));
    if (i < 0) { win32hle_fn("FreeLibrary")(); return; }
    if (g_dll[i].refs > 1) g_dll[i].refs--;                       /* mapped for good: GTA2 reloads them */
    RET(1, 1);
}

const win32hle_shim joyride_modules[] = {
    { "LoadLibraryA",   j_LoadLibraryA },
    { "GetProcAddress", j_GetProcAddress },
    { "FreeLibrary",    j_FreeLibrary },
    { NULL, NULL }
};
