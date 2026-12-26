// Native surfaces and font handles stay in the shell. The renderer and scene live in linux_host.
#define _GNU_SOURCE
#include <math.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <sys/mman.h>
#include <unistd.h>
#include "measure_linux.h"
#if UI_LINUX_HAS_SHELL
#include <xcb/xcb.h>
#include <wayland-client.h>
#endif

// A library using only kit layout or measurement can link without linux_host.
// The callbacks are one unit: never create a window with a partial host.
#pragma weak nako_linux_open
#pragma weak nako_linux_png
extern uint32_t nako_linux_png(const char *path, const uint32_t *pixels, uint64_t count, uint32_t w, uint32_t h);
#pragma weak nako_linux_close
#pragma weak nako_linux_image
#pragma weak nako_linux_show
#pragma weak nako_linux_vulkan
#pragma weak nako_linux_prefer_cpu
extern uint64_t nako_linux_open(uint32_t kind, uint64_t display, uint64_t window);
extern void nako_linux_close(uint64_t handle);
extern uint32_t nako_linux_vulkan(void);
extern void nako_linux_prefer_cpu(uint64_t handle, uint32_t on);
extern uint32_t nako_linux_image(uint64_t handle, uint64_t id, const uint8_t *, uint64_t, uint64_t w, uint64_t h);
extern uint32_t nako_linux_show(uint64_t handle, uint64_t font, uint32_t w, uint32_t h,
    float scale, float effective, uint32_t light, float side, const QuadInst *, uint64_t,
    const TriInst *, uint64_t, const IconRun *, uint64_t, const TextRun *, uint64_t,
    const uint8_t *, uint64_t, const StrokeInst *, uint64_t, const ImageInst *, uint64_t,
    const ClipRect *, uint64_t, uint32_t *, uint64_t);

static _Atomic bool prefer_cpu;

struct UiGpu {
    uint64_t handle;
    UiSurface surface;
    UiText *text;
    uint32_t w, h, pw, ph;
    float scale;
    bool software, ready;
    uint32_t *pixels;
};

UiGpu *ui_gpu_create(const UiSurface *surface, uint32_t w, uint32_t h, float scale) {
    if (!nako_linux_open || !nako_linux_close || !nako_linux_image || !nako_linux_show || !nako_linux_prefer_cpu) return NULL;
    UiGpu *g = calloc(1, sizeof(*g));
    if (!g) return NULL;
    if (surface) g->surface = *surface;
    uint64_t window = g->surface.kind == UI_SURFACE_XCB ? g->surface.xcb_window : (uintptr_t)g->surface.wl_surface;
    g->handle = nako_linux_open(g->surface.kind, (uintptr_t)g->surface.display, window);
    g->text = ui_text_create(scale);
    if (!g->handle || !g->text) { ui_gpu_destroy(g); return NULL; }
    ui_gpu_resize(g, w, h, scale);
    return g;
}

void ui_gpu_destroy(UiGpu *g) {
    if (!g) return;
    if (g->handle) nako_linux_close(g->handle);
#if UI_LINUX_MEASURE_DIRECT_HB
    ui_measure_forget_text(g->text);
#endif
    if (g->text) ui_text_destroy(g->text);
    free(g->pixels);
    free(g);
}

void ui_gpu_resize(UiGpu *g, uint32_t w, uint32_t h, float scale) {
    if (!g) return;
    g->w = w; g->h = h; g->scale = scale;
    g->ready = false;
    ui_text_set_scale(g->text, scale);
}

UiText *ui_gpu_text(UiGpu *g) { return g ? g->text : NULL; }
bool ui_gpu_register_face(UiGpu *g, uint32_t face, const uint8_t *spec, uint64_t len, uint32_t weight) {
    if (!g) return false;
    bool ok = ui_text_register_face(g->text, face, spec, len, weight);
#if UI_LINUX_MEASURE_DIRECT_HB
    ui_measure_note_face(g->text, face, spec, len, weight, ok);
#endif
    return ok;
}

uint32_t ui_gpu_upload_image(UiGpu *g, uint32_t id, const uint8_t *rgba, uint64_t len, uint32_t w, uint32_t h) {
    return g && rgba && w && h ? nako_linux_image(g->handle, id, rgba, len, w, h) : 0;
}
void ui_gpu_release_image(UiGpu *g, uint32_t id) {
    if (g && id) nako_linux_image(g->handle, id, NULL, 0, 0, 0);
}

// Copy CPU pixels only if the renderer could not present with Vulkan.
static bool blit(UiGpu *g) {
    if (g->surface.kind == UI_SURFACE_HEADLESS) return true;
#if UI_LINUX_HAS_SHELL
    if (g->surface.kind == UI_SURFACE_XCB) {
        xcb_connection_t *c = g->surface.display;
        xcb_window_t win = g->surface.xcb_window;
        xcb_gcontext_t gc = xcb_generate_id(c);
        xcb_create_gc(c, gc, win, 0, NULL);
        uint32_t rows = (xcb_get_maximum_request_length(c) - 16) / g->pw;
        for (uint32_t y = 0; rows && y < g->ph; y += rows) {
            uint32_t n = g->ph-y < rows ? g->ph-y : rows;
            xcb_put_image(c, XCB_IMAGE_FORMAT_Z_PIXMAP, win, gc, g->pw, n, 0, y, 0, g->surface.xcb_depth,
                          4*g->pw*n, (uint8_t *)(g->pixels + g->pw*y));
        }
        xcb_free_gc(c, gc);
        return rows && xcb_flush(c) > 0;
    }
    if (g->surface.kind == UI_SURFACE_WAYLAND && g->surface.shm) {
        size_t n = 4ull*g->pw*g->ph;
        int fd = memfd_create("ui-frame", MFD_CLOEXEC);
        if (fd < 0) return false;
        if (write(fd, g->pixels, n) != (ssize_t)n) { close(fd); return false; }
        struct wl_shm_pool *pool = wl_shm_create_pool(g->surface.shm, fd, (int)n);
        close(fd);
        if (!pool) return false;
        struct wl_buffer *buffer = wl_shm_pool_create_buffer(pool, 0, g->pw, g->ph, 4*g->pw, WL_SHM_FORMAT_ARGB8888);
        wl_shm_pool_destroy(pool);
        if (!buffer) return false;
        struct wl_surface *surface = g->surface.wl_surface;
        wl_surface_attach(surface, buffer, 0, 0);
        wl_surface_damage(surface, 0, 0, INT32_MAX, INT32_MAX);
        wl_surface_commit(surface);
        wl_buffer_destroy(buffer);
        return true;
    }
#endif
    return false;
}

uint64_t ui_gpu_render_scene(UiGpu *g, const TriInst *tris, uint32_t tn, const QuadInst *quads, uint32_t qn,
    const IconRun *icons, uint32_t ic, const TextRun *runs, uint32_t rn, const uint8_t *bytes, uint64_t len,
    const StrokeInst *strokes, uint32_t sn, const ImageInst *images, uint32_t in, const ClipRect *clips, uint32_t cn,
    float side, float effective, bool light) {
    if (!g || (!quads && qn) || (!tris && tn) || (!icons && ic) || (!runs && rn) || (!bytes && len) ||
        (!strokes && sn) || (!images && in) || (!clips && cn)) return 0;
    struct timespec start, end;
    clock_gettime(CLOCK_MONOTONIC, &start);
    float pw = roundf(g->w*g->scale), ph = roundf(g->h*g->scale);
    if (!(pw >= 1 && pw <= 16384 && ph >= 1 && ph <= 16384)) return 0;
    if (pw != g->pw || ph != g->ph) {
        free(g->pixels);
        g->pixels = NULL;
        g->pw = pw; g->ph = ph;
    }
    if (!g->pixels) g->pixels = calloc((size_t)g->pw*g->ph, 4);
    if (!g->pixels) return 0;
    nako_linux_prefer_cpu(g->handle, prefer_cpu);
    uint32_t result = nako_linux_show(g->handle, (uintptr_t)g->text, g->w, g->h, g->scale, effective, light, side,
        quads, qn, tris, tn, icons, ic, runs, rn, bytes, len, strokes, sn, images, in, clips, cn, g->pixels, g->pw*g->ph);
    g->software = result == 2;
    g->ready = result == 1 || (g->software && blit(g));
    if (!g->ready) return 0;
    clock_gettime(CLOCK_MONOTONIC, &end);
    return 1 + ((end.tv_sec-start.tv_sec)*1000000000ll + end.tv_nsec-start.tv_nsec)/1000;
}

void ui_gpu_show_again(UiGpu *g) { (void)g; }
bool ui_gpu_skipped(const UiGpu *g) { return !g || !g->ready; }
uint64_t ui_gpu_renderer(const UiGpu *g) { return !g || !g->ready ? 0 : g->software || g->surface.kind == UI_SURFACE_HEADLESS ? UI_RENDER_CPU : UI_RENDER_VULKAN; }
uint64_t blood_ui_renderers(void) { return UI_RENDER_CPU | (nako_linux_vulkan && nako_linux_vulkan() ? UI_RENDER_VULKAN : 0u); }
uint64_t blood_ui_set_renderer(uint64_t kind) { prefer_cpu = kind == UI_RENDER_CPU; return 1; }
bool ui_gpu_on_cpu(const UiGpu *g) { return g && g->software; }
bool ui_gpu_post_next(UiGpu *g, UiLinuxPostPass fn, void *ctx) { (void)g; (void)fn; (void)ctx; return false; }

uint64_t ui_gpu_read_pixels(UiGpu *g, uint8_t *dst, uint64_t cap) {
    if (!g || !g->ready || g->surface.kind != UI_SURFACE_HEADLESS) return 0;
    if (!cap) return ((uint64_t)g->pw << 32) | g->ph;
    size_t n = 4ull*g->pw*g->ph;
    if (!dst || cap < n) return 0;
    memcpy(dst, g->pixels, n);
    return n;
}

bool ui_gpu_save_png(UiGpu *g, const char *path) {
    return path && nako_linux_png && ui_gpu_read_pixels(g, NULL, 0) &&
        nako_linux_png(path, g->pixels, (uint64_t)g->pw*g->ph, g->pw, g->ph);
}
