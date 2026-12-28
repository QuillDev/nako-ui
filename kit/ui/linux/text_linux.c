// HarfBuzz + FreeType + Fontconfig text for ui on Linux (pkg/ui/linux/text_linux.c): TextRuns
// shaped into 32-byte GlyphInst against one R8 2048x2048 atlas in 4 subpixel bins, the same
// instances, clip rects and layout rules metal_mac.m makes with CoreText (single lines centred on
// their rect with an ellipsis when they overflow it, and runs taller than 2.2 lines wrapped at
// 1.0 times the face's line height with no paragraph spacing).
#define _POSIX_C_SOURCE 200809L
#include "ui_linux.h"
#include "ui_ime.h"
#include "ui_clips.h"
#if UI_LINUX_HAS_TEXT
UI_LINUX_DEP_LIB("harfbuzz");
UI_LINUX_DEP_LIB("fontconfig");
UI_LINUX_DEP_LIB("freetype");
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <fontconfig/fontconfig.h>
#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_TRUETYPE_TABLES_H
#include <hb.h>
#include <hb-ft.h>
#define UI_EMOJI_OWNER
#include "emoji_linux.h"
#include "letters_linux.h"

#ifdef __ANDROID__
UiPlace ui_letters_place;
UiDraw  ui_letters_draw;
void ui_text_letters(uint64_t place, uint64_t draw) {
    ui_letters_place = (UiPlace)(uintptr_t)place;
    ui_letters_draw = (UiDraw)(uintptr_t)draw;
}
#endif

#define FONT_CACHE   96u
// The glyph map is open-addressed; GLYPH_BITS sizes it, a power of two.
#define GLYPH_BITS   14u
#define GLYPH_CAP    (1u << GLYPH_BITS)
#define SHAPE_CAP    4096u
#define MAX_LINES    64u
#define PATH_CAP     1024u
#define GLYPH_MAX_PX 256u
// The fallback face takes the slot after the last registrable one.
#define FALLBACK_SLOT UI_FACE_SLOTS
#define EMOJI_SLOT    (UI_FACE_SLOTS + 1u)
// For what the fallback lacks too: Japanese and Chinese, then Korean, which often has a font of its own.
#define CJK_SLOT      (UI_FACE_SLOTS + 2u)
#define KOREAN_SLOT   (UI_FACE_SLOTS + 3u)

// Where a face slot's glyphs come from: a font file and the face inside it.
typedef struct {
    char path[PATH_CAP];
    int  index;
    bool set;
} FaceFile;

// One face at one pixel size. key is (slot << 16) | (pixel size in quarter pixels).
typedef struct {
    uint32_t   key;
    UiFontFile file;
    FT_Face    ft;
    hb_font_t *hb;
    float      ascent_px;
    float      descent_px;
    float      line_px;
    float      cap_px;
    uint64_t   last_use;
    bool       used;
} SizedFont;

typedef struct {
    uint64_t key;
    uint16_t x, y, w, h;
    int16_t  bx, by;
    bool     used;
} GlyphEntry;

// One shaped glyph: its id in its face (a fallback face when fb: 1 the first, 2 the CJK one, 3 the Korean one), its advance and offsets in pixels.
typedef struct {
    uint32_t gid;
    uint32_t cluster;
    float    adv, dx, dy;
    uint8_t  fb;
    bool     emoji;
} Shaped;

// A run as it was last shaped: 'n' glyphs, then the 'len' bytes they came from. 'font' is the face's key.
#define SHAPE_BITS 12u
#define SHAPE_WAYS 4u
#define SHAPE_MAX_BYTES (4u << 20)
typedef struct {
    uint64_t hash, last_use;
    uint32_t font, len, n;
    float    width_px;
    bool     fb;
    Shaped  *glyphs;
} ShapedRun;

struct UiText {
    FT_Library   ft;
    float        scale;
    FaceFile     faces[UI_FACE_SLOTS];
    FaceFile     fallback, cjk, korean;
    SizedFont    fonts[FONT_CACHE];
    uint64_t     clock;
    GlyphEntry   glyphs[GLYPH_CAP];
    uint8_t     *atlas;
    uint32_t     shelf_x, shelf_y, shelf_h;
    uint32_t     dirty_y0, dirty_y1;
    // Emoji keep their colors, in an RGBA sheet of their own.
    UiEmoji      emoji;
    uint8_t     *colors;
    uint32_t     color_x, color_y, color_h;
    uint32_t     color_y0, color_y1;
    // Set when a glyph did not fit: the next frame starts the atlas over before it shapes.
    bool         atlas_full;
    hb_buffer_t *buf;
    Shaped       shaped[SHAPE_CAP];
    UiPlaced     placed[SHAPE_CAP];
    uint8_t      picture[GLYPH_MAX_PX * GLYPH_MAX_PX];
    ShapedRun    runs[1u << SHAPE_BITS];
    uint64_t     run_clock;
    size_t       run_bytes;
};

static float srgb_to_lin(uint8_t c) {
    float s = (float)c / 255.0f;
    return s <= 0.04045f ? s / 12.92f : powf((s + 0.055f) / 1.055f, 2.4f);
}

// The Fontconfig weight of system weight w (0 regular, 1 medium, 2 semibold, 3 bold).
static int fc_weight(uint32_t w) {
    return w == 0 ? FC_WEIGHT_REGULAR : (w == 1 ? FC_WEIGHT_MEDIUM : (w == 2 ? FC_WEIGHT_SEMIBOLD : FC_WEIGHT_BOLD));
}

static bool name_matches(FcPattern *m, const char *object, const char *want) {
    FcChar8 *got = NULL;
    for (int i = 0; FcPatternGetString(m, object, i, &got) == FcResultMatch; i++) {
        if (got && strcasecmp((const char *)got, want) == 0) return true;
    }
    return false;
}

// The file Fontconfig answers for 'name' (a family, or a PostScript name when 'object' is
// FC_POSTSCRIPT_NAME) at 'weight'. With 'exact', only a face whose own name is 'name' counts:
// Fontconfig always answers something, so a substitute would otherwise pass for the family asked.
static bool fc_find(const char *object, const char *name, int weight, bool exact, FaceFile *out) {
    FcPattern *pat = FcPatternCreate();
    if (!pat) return false;
    FcPatternAddString(pat, object, (const FcChar8 *)name);
    FcPatternAddInteger(pat, FC_WEIGHT, weight);
    FcConfigSubstitute(NULL, pat, FcMatchPattern);
    FcDefaultSubstitute(pat);
    FcResult res = FcResultNoMatch;
    FcPattern *m = FcFontMatch(NULL, pat, &res);
    bool ok = false;
    if (m) {
        FcChar8 *file = NULL;
        int index = 0;
        if (FcPatternGetString(m, FC_FILE, 0, &file) == FcResultMatch && file &&
            (!exact || name_matches(m, object, name))) {
            if (FcPatternGetInteger(m, FC_INDEX, 0, &index) != FcResultMatch) index = 0;
            snprintf(out->path, sizeof(out->path), "%s", (const char *)file);
            out->index = index;
            out->set = true;
            ok = true;
        }
        FcPatternDestroy(m);
    }
    FcPatternDestroy(pat);
    return ok;
}

static void forget_glyphs(UiText *t) {
    memset(t->glyphs, 0, sizeof(t->glyphs));
    memset(t->atlas, 0, (size_t)UI_ATLAS_DIM * UI_ATLAS_DIM);
    t->shelf_x = 1; t->shelf_y = 1; t->shelf_h = 0;
    t->dirty_y0 = 0; t->dirty_y1 = UI_ATLAS_DIM;
    memset(t->colors, 0, (size_t)UI_COLORS_DIM * UI_COLORS_DIM * 4u);
    t->color_x = 1; t->color_y = 1; t->color_h = 0;
    t->color_y0 = 0; t->color_y1 = UI_COLORS_DIM;
    t->atlas_full = false;
}

static size_t run_size(uint32_t n, uint32_t len) { return (size_t)n * sizeof(Shaped) + len; }

static void forget_run(UiText *t, ShapedRun *r) {
    if (r->glyphs) t->run_bytes -= run_size(r->n, r->len);
    free(r->glyphs);
    memset(r, 0, sizeof(*r));
}

static void forget_runs(UiText *t) {
    for (uint32_t i = 0; i < 1u << SHAPE_BITS; i++) forget_run(t, &t->runs[i]);
}

static void drop_font(SizedFont *f) {
    if (f->hb) hb_font_destroy(f->hb);
    if (f->ft) FT_Done_Face(f->ft);
    ui_font_close(&f->file);
    memset(f, 0, sizeof(*f));
}

UiText *ui_text_create(float scale) {
    UiText *t = calloc(1, sizeof(UiText));
    if (!t) return NULL;
    t->atlas = calloc((size_t)UI_ATLAS_DIM * UI_ATLAS_DIM, 1);
    t->colors = calloc((size_t)UI_COLORS_DIM * UI_COLORS_DIM, 4);
    t->buf = hb_buffer_create();
    if (!t->atlas || !t->colors || !hb_buffer_allocation_successful(t->buf) || FT_Init_FreeType(&t->ft) != 0 || !FcInit()) {
        ui_text_destroy(t);
        return NULL;
    }
    t->scale = (isfinite(scale) && scale >= 0.25f) ? scale : 1.0f;
    for (uint32_t w = 0; w < 4; w++) fc_find(FC_FAMILY, "sans-serif", fc_weight(w), false, &t->faces[w]);
    fc_find(FC_FAMILY, "monospace", FC_WEIGHT_REGULAR, false, &t->faces[UI_FACE_MONO]);
    fc_find(FC_FAMILY, "sans-serif", FC_WEIGHT_LIGHT, false, &t->faces[UI_FACE_LIGHT]);
    fc_find(FC_FAMILY, "monospace", FC_WEIGHT_REGULAR, false, &t->faces[UI_FACE_TABULAR_MONO]);
    if (!fc_find(FC_FAMILY, "DejaVu Sans", FC_WEIGHT_REGULAR, true, &t->fallback) &&
        !fc_find(FC_FAMILY, "Noto Sans", FC_WEIGHT_REGULAR, true, &t->fallback)) {
        t->fallback = t->faces[0];
    }
    fc_find(FC_LANG, "ja", FC_WEIGHT_REGULAR, false, &t->cjk);
    fc_find(FC_LANG, "ko", FC_WEIGHT_REGULAR, false, &t->korean);
    if (!t->faces[0].set) {
        fprintf(stderr, "ui text: Fontconfig found no sans-serif face\n");
        ui_text_destroy(t);
        return NULL;
    }
    ui_emoji_open(t->ft, &t->emoji);
    forget_glyphs(t);
    return t;
}

void ui_text_destroy(UiText *t) {
    if (!t) return;
    for (uint32_t i = 0; i < FONT_CACHE; i++) {
        if (t->fonts[i].used) drop_font(&t->fonts[i]);
    }
    forget_runs(t);
    ui_emoji_close(&t->emoji);
    if (t->buf) hb_buffer_destroy(t->buf);
    if (t->ft) FT_Done_FreeType(t->ft);
    free(t->atlas);
    free(t->colors);
    free(t);
}

void ui_text_set_scale(UiText *t, float scale) {
    if (!t || !isfinite(scale) || scale < 0.25f || scale == t->scale) return;
    // Faces are sized in pixels, and glyphs rasterized at the old scale would draw at the wrong size.
    t->scale = scale;
    for (uint32_t i = 0; i < FONT_CACHE; i++) {
        if (t->fonts[i].used) drop_font(&t->fonts[i]);
    }
    t->atlas_full = true;
}

void ui_text_begin_frame(UiText *t) {
    if (t && t->atlas_full) forget_glyphs(t);
}

bool ui_text_register_face(UiText *t, uint32_t face, const uint8_t *spec, uint64_t spec_len, uint32_t weight) {
    if (!t || face < UI_FACE_USER || face >= UI_FACE_SLOTS || !spec || spec_len == 0 || spec_len >= PATH_CAP) return false;
    if (memchr(spec, 0, (size_t)spec_len) != NULL) return false;
    char name[PATH_CAP];
    memcpy(name, spec, (size_t)spec_len);
    name[spec_len] = 0;
    FaceFile found = { .set = false };
    if (memchr(name, '/', (size_t)spec_len)) {
        // A spec with a slash is a font file; it counts only when FreeType opens a face in it.
        FT_Face probe = NULL;
        if (FT_New_Face(t->ft, name, 0, &probe) == 0) {
            FT_Done_Face(probe);
            snprintf(found.path, sizeof(found.path), "%s", name);
            found.set = true;
        }
    } else {
        int w = fc_weight(weight > 3 ? 3 : weight);
        if (!fc_find(FC_FAMILY, name, w, true, &found)) fc_find(FC_POSTSCRIPT_NAME, name, w, true, &found);
    }
    // Whatever the slot held before, no glyph or sized face made from it is used again.
    for (uint32_t i = 0; i < FONT_CACHE; i++) {
        if (t->fonts[i].used && (t->fonts[i].key >> 16) == face) drop_font(&t->fonts[i]);
    }
    t->atlas_full = true;
    forget_runs(t);
    t->faces[face] = found;
    return found.set;
}

// Slot 'slot' at 'size_milli', made on first use and kept in a small LRU; a slot nobody filled
// is the regular sans.
static SizedFont *get_font_px(UiText *t, uint32_t slot, uint32_t px_q4) {
    const FaceFile *ff;
    if (slot == FALLBACK_SLOT) {
        ff = &t->fallback;
    } else if (slot == CJK_SLOT || slot == KOREAN_SLOT) {
        ff = slot == CJK_SLOT ? &t->cjk : &t->korean;
        if (!ff->set) return NULL;
    } else {
        if (slot >= UI_FACE_SLOTS || !t->faces[slot].set) slot = 0;
        ff = &t->faces[slot];
    }
    uint32_t key = (slot << 16) | px_q4;
    uint32_t free_ix = FONT_CACHE, cold = FONT_CACHE;
    for (uint32_t i = 0; i < FONT_CACHE; i++) {
        SizedFont *f = &t->fonts[i];
        if (f->used && f->key == key) {
            f->last_use = ++t->clock;
            return f;
        }
        if (!f->used) {
            if (free_ix == FONT_CACHE) free_ix = i;
        } else if (cold == FONT_CACHE || f->last_use < t->fonts[cold].last_use) {
            cold = i;
        }
    }
    // Evicting a sized face leaves the atlas alone: a raster stays keyed by slot, size and glyph,
    // and the face made again for that key is the same face.
    SizedFont *f = &t->fonts[free_ix < FONT_CACHE ? free_ix : cold];
    if (f->used) drop_font(f);
    FT_Face face = NULL;
    UiFontFile file;
    if (!ui_font_open(t->ft, ff->path, ff->index, &file, &face)) return NULL;
    hb_font_t *hb = FT_Set_Char_Size(face, 0, (FT_F26Dot6)(px_q4 * 16u), 72, 72) == 0 ? hb_ft_font_create_referenced(face) : NULL;
    if (!hb) {
        FT_Done_Face(face);
        ui_font_close(&file);
        return NULL;
    }
    f->key = key;
    f->file = file;
    f->ft = face;
    f->hb = hb;
    f->ascent_px = (float)face->size->metrics.ascender / 64.0f;
    f->descent_px = -(float)face->size->metrics.descender / 64.0f;
    f->line_px = fmaxf((float)face->size->metrics.height / 64.0f, f->ascent_px + f->descent_px);
    float cap_px = 0.0f;
    const TT_OS2 *os2 = (const TT_OS2 *)FT_Get_Sfnt_Table(face, FT_SFNT_OS2);
    if (os2 && os2->version >= 2u && os2->version != 0xFFFFu && os2->sCapHeight > 0 && face->units_per_EM > 0u) {
        cap_px = (float)FT_MulFix(os2->sCapHeight, face->size->metrics.y_scale) / 64.0f;
    }
    if (!(cap_px > 0.0f)) {
        FT_UInt h_gid = FT_Get_Char_Index(face, 'H');
        if (h_gid != 0u && FT_Load_Glyph(face, h_gid, FT_LOAD_DEFAULT | FT_LOAD_TARGET_LIGHT) == 0) {
            if (face->glyph->metrics.horiBearingY > 0) {
                cap_px = (float)face->glyph->metrics.horiBearingY / 64.0f;
            } else if (face->glyph->metrics.height > 0) {
                cap_px = (float)face->glyph->metrics.height / 64.0f;
            }
        }
    }
    f->cap_px = cap_px > 0.0f ? cap_px : 0.0f;
    f->last_use = ++t->clock;
    f->used = true;
    return f;
}

static SizedFont *get_font(UiText *t, uint32_t slot, uint16_t size_milli) {
    // A zero size is the invalid/non-positive sentinel: draw nothing, never clamp up to 6 pt.
    if (!t || size_milli == 0u) return NULL;
    float pt = (float)size_milli / 16.0f;
    if (pt < 6.0f) pt = 6.0f;
    float q4 = roundf(pt * t->scale * 4.0f);
    return get_font_px(t, slot, q4 < 24.0f ? 24u : (q4 > 65535.0f ? 65535u : (uint32_t)q4));
}

// The entry for 'key', new when it isn't used yet. NULL when the map is full.
static GlyphEntry *find_glyph(UiText *t, uint64_t key) {
    uint32_t home = (uint32_t)((key * 0x9E3779B97F4A7C15uLL) >> (64u - GLYPH_BITS));
    for (uint32_t probe = 0; probe < 64u; probe++) {
        GlyphEntry *e = &t->glyphs[(home + probe) & (GLYPH_CAP - 1u)];
        if (!e->used || e->key == key) return e;
    }
    // 64 occupied probes is a saturated map, not a missing glyph: start over on the next frame.
    t->atlas_full = true;
    return NULL;
}

// Emoji 'gid' at px_q4 quarter pixels, scaled from the font's own picture into the color sheet.
static const GlyphEntry *raster_emoji(UiText *t, uint32_t px_q4, uint32_t gid, uint32_t subbin) {
    uint64_t key = ((uint64_t)((EMOJI_SLOT << 16) | px_q4) << 26) | ((uint64_t)(gid & 0xFFFFFFu) << 2) | (uint64_t)(subbin & 3u);
    GlyphEntry *e = find_glyph(t, key);
    if (!e || e->used) return e;
    UiEmojiPicture bm = { .scale = 1.0f };
    bool ok = ui_emoji_load(&t->emoji, gid, (float)px_q4 * 0.25f, &bm);
    float k = bm.scale, left = (float)bm.left * k + 0.25f * (float)subbin, top = -(float)bm.top * k;
    int x0 = (int)floorf(left), y0 = (int)floorf(top);
    int gw = ok ? (int)ceilf(left + (float)bm.w * k) - x0 : 0, gh = ok ? (int)ceilf(top + (float)bm.h * k) - y0 : 0;
    if (gw <= 0 || gh <= 0 || gw > (int)GLYPH_MAX_PX || gh > (int)GLYPH_MAX_PX) {
        *e = (GlyphEntry){ .key = key, .used = true };
        return e;
    }
    if (t->color_x + (uint32_t)gw + 1u >= UI_COLORS_DIM) {
        t->color_x = 1u;
        t->color_y += t->color_h + 1u;
        t->color_h = 0u;
    }
    if (t->color_y + (uint32_t)gh + 1u >= UI_COLORS_DIM) { t->atlas_full = true; return NULL; }
    float lin[256];
    for (uint32_t i = 0; i < 256u; i++) lin[i] = srgb_to_lin((uint8_t)i);
    for (int y = 0; y < gh; y++) {
        float sy0 = fmaxf(((float)(y0 + y) - top) / k, 0.0f), sy1 = fminf(((float)(y0 + y + 1) - top) / k, (float)bm.h);
        for (int x = 0; x < gw; x++) {
            float sx0 = fmaxf(((float)(x0 + x) - left) / k, 0.0f), sx1 = fminf(((float)(x0 + x + 1) - left) / k, (float)bm.w);
            // The average of what this pixel covers, in linear light.
            float sum[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
            for (int v = (int)sy0; (float)v < sy1; v++) {
                float hv = fminf(sy1, (float)v + 1.0f) - fmaxf(sy0, (float)v);
                const uint8_t *row = bm.pixels + (ptrdiff_t)(bm.pitch >= 0 ? v : bm.h - 1 - v) * abs(bm.pitch);
                for (int u = (int)sx0; (float)u < sx1; u++) {
                    const uint8_t *p = row + u * 4;
                    if (!p[3]) continue;
                    float a = (fminf(sx1, (float)u + 1.0f) - fmaxf(sx0, (float)u)) * hv * (float)p[3] / 255.0f;
                    for (int c = 0; c < 3; c++) {
                        uint32_t whole = ((uint32_t)p[2 - c] * 255u + p[3] / 2u) / p[3];
                        sum[c] += a * lin[whole > 255u ? 255u : whole];
                    }
                    sum[3] += a;
                }
            }
            uint8_t *out = t->colors + ((size_t)(t->color_y + (uint32_t)y) * UI_COLORS_DIM + t->color_x + (uint32_t)x) * 4u;
            for (int c = 0; c < 3; c++) {
                float l = sum[3] > 0.0f ? sum[c] / sum[3] : 0.0f;
                out[c] = (uint8_t)lrintf(fminf(l <= 0.0031308f ? l * 12.92f : 1.055f * powf(l, 1.0f / 2.4f) - 0.055f, 1.0f) * 255.0f);
            }
            out[3] = (uint8_t)lrintf(fminf(sum[3] * k * k, 1.0f) * 255.0f);
        }
    }
    *e = (GlyphEntry){
        .key = key, .x = (uint16_t)t->color_x, .y = (uint16_t)t->color_y, .w = (uint16_t)gw, .h = (uint16_t)gh,
        .bx = (int16_t)x0, .by = (int16_t)-y0, .used = true,
    };
    if (t->color_y < t->color_y0) t->color_y0 = t->color_y;
    if (t->color_y + (uint32_t)gh > t->color_y1) t->color_y1 = t->color_y + (uint32_t)gh;
    t->color_x += (uint32_t)gw + 1u;
    if ((uint32_t)gh > t->color_h) t->color_h = (uint32_t)gh;
    return e;
}

static const GlyphEntry *raster(UiText *t, SizedFont *f, uint32_t gid, uint32_t subbin) {
    // slot and size 25 bits | glyph 24 | subpixel bin 2.
    uint64_t key = ((uint64_t)f->key << 26) | ((uint64_t)(gid & 0xFFFFFFu) << 2) | (uint64_t)(subbin & 3u);
    GlyphEntry *e = find_glyph(t, key);
    if (!e || e->used) return e;

    int32_t box[4] = { 0 };
    const uint8_t *pixels = t->picture;
    int pitch = 0;
    bool ok = ui_letters_draw && ui_letters_draw(f->file.bytes, f->file.len, f->file.index, gid, (float)(f->key & 0xFFFFu) * 0.25f,
        (float)subbin * 0.25f, t->picture, sizeof(t->picture), box, 4u) == 0;
    if (ok) {
        pitch = box[2];
    } else {
        FT_Vector delta = { (FT_Pos)(subbin * 16u), 0 };
        FT_Set_Transform(f->ft, NULL, &delta);
        FT_Error err = FT_Load_Glyph(f->ft, gid, FT_LOAD_DEFAULT | FT_LOAD_TARGET_LIGHT);
        if (!err) err = FT_Render_Glyph(f->ft->glyph, FT_RENDER_MODE_NORMAL);
        FT_Set_Transform(f->ft, NULL, NULL);
        const FT_GlyphSlot slot = f->ft->glyph;
        const FT_Bitmap *bm = &slot->bitmap;
        ok = !err && bm->buffer && bm->pixel_mode == FT_PIXEL_MODE_GRAY && bm->width <= GLYPH_MAX_PX && bm->rows <= GLYPH_MAX_PX;
        if (ok) {
            pixels = bm->buffer;
            pitch = bm->pitch;
            box[0] = slot->bitmap_left; box[1] = -slot->bitmap_top;
            box[2] = (int32_t)bm->width; box[3] = (int32_t)bm->rows;
        }
    }
    uint32_t gw = (uint32_t)box[2], gh = (uint32_t)box[3];
    size_t stride = (size_t)(pitch >= 0 ? pitch : -(ptrdiff_t)pitch);
    if (!ok || gw == 0 || gh == 0 || gw > GLYPH_MAX_PX || gh > GLYPH_MAX_PX || stride < gw) {
        // Nothing to draw (a space, a colour bitmap): remember that, so it is not loaded again.
        *e = (GlyphEntry){ .key = key, .used = true };
        return e;
    }
    if (t->shelf_x + gw + 1u >= UI_ATLAS_DIM) {
        t->shelf_x = 1u;
        t->shelf_y += t->shelf_h + 1u;
        t->shelf_h = 0u;
    }
    if (t->shelf_y + gh + 1u >= UI_ATLAS_DIM) {
        // Never wipe mid-frame: glyphs this frame already placed name these texels.
        t->atlas_full = true;
        return NULL;
    }
    uint32_t ax = t->shelf_x, ay = t->shelf_y;
    for (uint32_t r = 0; r < gh; r++) {
        // A negative pitch is FreeType's bottom-up flow: the buffer holds the last row first, so
        // top row r sits (gh - 1 - r) rows of |pitch| bytes past the buffer, never before it.
        size_t row = (size_t)(pitch >= 0 ? r : gh - 1u - r) * stride;
        memcpy(t->atlas + (size_t)(ay + r) * UI_ATLAS_DIM + ax, pixels + row, gw);
    }
    t->shelf_x += gw + 1u;
    if (gh > t->shelf_h) t->shelf_h = gh;
    if (ay < t->dirty_y0) t->dirty_y0 = ay;
    if (ay + gh > t->dirty_y1) t->dirty_y1 = ay + gh;
    *e = (GlyphEntry){
        .key = key,
        .x = (uint16_t)ax, .y = (uint16_t)ay, .w = (uint16_t)gw, .h = (uint16_t)gh,
        .bx = (int16_t)box[0], .by = (int16_t)-box[1],
        .used = true,
    };
    return e;
}

// Shapes s[at, end) into t->shaped from 'from' on; a glyph 'f' lacks comes from a fallback face.
// Answers where they end and adds their whole advance to width_px.
static uint32_t shape_plain(UiText *t, SizedFont *f, SizedFont *fb, const uint8_t *s, uint32_t len, uint32_t at, uint32_t end, uint32_t from, float *width_px) {
    if (at >= end || from >= SHAPE_CAP) return from;
    int32_t got = ui_letters_place ? ui_letters_place(f->file.bytes, f->file.len, f->file.index, s + at, end - at,
        (float)(f->key & 0xFFFFu) * 0.25f, t->placed, SHAPE_CAP - from) : -1;
    unsigned int count = got < 0 ? 0u : (unsigned int)got;
    const hb_glyph_info_t *info = NULL;
    const hb_glyph_position_t *pos = NULL;
    if (got < 0) {
        hb_buffer_clear_contents(t->buf);
        // HarfBuzz's UTF-8 entry points take int lengths; a run longer than int can hold is cut there.
        int hb_len = len > 0x7FFFFFFFu ? 0x7FFFFFFF : (int)len;
        hb_buffer_add_utf8(t->buf, (const char *)s, hb_len, at, (int)(end > 0x7FFFFFFFu ? 0x7FFFFFFFu : end) - (int)at);
        hb_buffer_guess_segment_properties(t->buf);
        hb_shape(f->hb, t->buf, NULL, 0);
        info = hb_buffer_get_glyph_infos(t->buf, &count);
        pos = hb_buffer_get_glyph_positions(t->buf, &count);
    }
    uint32_t n = count < SHAPE_CAP - from ? (uint32_t)count : SHAPE_CAP - from;
    float w = 0.0f;
    for (uint32_t i = 0; i < n; i++) {
        Shaped g = got >= 0
            ? (Shaped){ .gid = t->placed[i].glyph, .cluster = at + t->placed[i].from, .adv = t->placed[i].step, .dx = t->placed[i].x, .dy = t->placed[i].y }
            : (Shaped){
                .gid = info[i].codepoint, .cluster = info[i].cluster,
                .adv = (float)pos[i].x_advance / 64.0f,
                .dx = (float)pos[i].x_offset / 64.0f, .dy = (float)pos[i].y_offset / 64.0f,
            };
        for (uint8_t k = 1; g.gid == 0 && k <= 3; k++) {
            const SizedFont *other = k == 1 ? fb : get_font_px(t, CJK_SLOT + k - 2u, f->key & 0xFFFFu);
            FT_UInt fg = other ? FT_Get_Char_Index(other->ft, ui_utf8_scalar_at(s, len, g.cluster)) : 0u;
            if (fg && FT_Load_Glyph(other->ft, fg, FT_LOAD_DEFAULT | FT_LOAD_TARGET_LIGHT) == 0) {
                g = (Shaped){ .gid = fg, .cluster = g.cluster, .adv = (float)other->ft->glyph->advance.x / 64.0f, .fb = k };
            }
        }
        t->shaped[from + i] = g;
        w += g.adv;
    }
    *width_px += w;
    return from + n;
}

// Shapes 'len' bytes into t->shaped, emoji with their own font. Answers the glyph count and, through
// width_px, their whole advance.
static uint32_t shape_new(UiText *t, SizedFont *f, SizedFont *fb, const uint8_t *s, uint32_t len, float *width_px) {
    *width_px = 0.0f;
    uint32_t n = 0, done = 0, at = 0, size = 0;
    float k = (float)(f->key & 0xFFFFu) * 0.25f / (t->emoji.hb ? t->emoji.upem : 1.0f);
    while (ui_emoji_next(&t->emoji, t->buf, s, len, &at, &size)) {
        n = shape_plain(t, f, fb, s, len, done, at, n, width_px);
        ui_emoji_shape(&t->emoji, t->buf, s, len, at, size);
        unsigned int count = 0;
        const hb_glyph_info_t *info = hb_buffer_get_glyph_infos(t->buf, &count);
        const hb_glyph_position_t *pos = hb_buffer_get_glyph_positions(t->buf, &count);
        for (unsigned int i = 0; i < count && n < SHAPE_CAP; i++) {
            t->shaped[n] = (Shaped){
                .gid = info[i].codepoint, .cluster = info[i].cluster, .adv = (float)pos[i].x_advance * k,
                .dx = (float)pos[i].x_offset * k, .dy = (float)pos[i].y_offset * k, .emoji = true,
            };
            *width_px += t->shaped[n++].adv;
        }
        done = at += size;
    }
    return shape_plain(t, f, fb, s, len, done, len, n, width_px);
}

// shape_new, or what it answered for these bytes before. A face's key names its slot and pixel size.
static uint32_t shape(UiText *t, SizedFont *f, SizedFont *fb, const uint8_t *s, uint32_t len, float *width_px) {
    uint64_t h = 0xcbf29ce484222325uLL ^ f->key;
    for (uint32_t i = 0; i < len; i++) h = (h ^ s[i]) * 0x100000001b3uLL;
    ShapedRun *set = &t->runs[(uint32_t)(h ^ (h >> 32)) & ((1u << SHAPE_BITS) - SHAPE_WAYS)], *r = set;
    for (uint32_t i = 0; i < SHAPE_WAYS; i++) {
        ShapedRun *e = &set[i];
        if (e->glyphs && e->hash == h && e->font == f->key && e->len == len && e->fb == (fb != NULL) && memcmp(e->glyphs + e->n, s, len) == 0) {
            e->last_use = ++t->run_clock;
            memcpy(t->shaped, e->glyphs, (size_t)e->n * sizeof(Shaped));
            *width_px = e->width_px;
            return e->n;
        }
        if (e->last_use < r->last_use) r = e;
    }
    uint32_t n = shape_new(t, f, fb, s, len, width_px);
    size_t size = run_size(n, len);
    if (size == 0u || size > SHAPE_MAX_BYTES / 16u) return n;
    if (t->run_bytes + size > SHAPE_MAX_BYTES) forget_runs(t);
    forget_run(t, r);
    Shaped *keep = malloc(size);
    if (!keep) return n;
    memcpy(keep, t->shaped, (size_t)n * sizeof(Shaped));
    memcpy(keep + n, s, len);
    *r = (ShapedRun){ .hash = h, .last_use = ++t->run_clock, .font = f->key, .len = len, .n = n, .width_px = *width_px, .fb = fb != NULL, .glyphs = keep };
    t->run_bytes += size;
    return n;
}

typedef struct {
    blood_f16x4 color;
    uint32_t    clip_ix;
    GlyphInst  *out;
    uint32_t    n;
    uint32_t    cap;
    // The run's TextRun.shift in pixels and its TextRun.loose: zero for a run at rest.
    float       shift_x, shift_y, loose;
} Emit;

static void emit_glyph(UiText *t, Emit *em, SizedFont *f, uint32_t gid, bool emoji, float gx, float base_px, float dy) {
    if (em->n >= em->cap || !isfinite(gx) || !isfinite(base_px) || !isfinite(dy)) return;
    float fl = floorf(gx);
    uint32_t subbin = (uint32_t)floorf((gx - fl) * 4.0f) & 3u;
    const GlyphEntry *e = emoji ? raster_emoji(t, f->key & 0xFFFFu, gid, subbin) : raster(t, f, gid, subbin);
    if (!e || e->w == 0 || e->h == 0) return;
    float inv = 1.0f / (float)(emoji ? UI_COLORS_DIM : UI_ATLAS_DIM);
    GlyphInst *g = &em->out[em->n++];
    // At rest a glyph is the raster of its quarter-pixel bin on a whole pixel, and its baseline is
    // on a whole pixel. A run in motion is that same raster moved by its shift, between pixels
    // (glyph_fs), plus the share of the rest's rounding it has let go of.
    float snap_y = roundf(base_px - dy);
    g->pos = (blood_f32x2){ fl + (float)e->bx, snap_y - (float)e->by };
    if (em->shift_x != 0.0f || em->shift_y != 0.0f || em->loose != 0.0f) {
        g->pos = (blood_f32x2){
            g->pos[0] + em->shift_x + em->loose * (gx - fl - 0.25f * (float)subbin),
            g->pos[1] + em->shift_y + em->loose * (base_px - dy - snap_y),
        };
    }
    g->color = em->color;
    g->size = (blood_f16x2){ (_Float16)e->w, (_Float16)e->h };
    g->uv_pos = (blood_f16x2){ (_Float16)((float)e->x * inv), (_Float16)((float)e->y * inv) };
    g->uv_size = (blood_f16x2){ (_Float16)((float)e->w * inv), (_Float16)((float)e->h * inv) };
    g->clip_ix = emoji ? em->clip_ix | (UI_GLYPH_EMOJI << 30) : em->clip_ix;
}

// Shaped glyphs [i0, i1) from pen x_px on the baseline base_px.
static void emit_range(UiText *t, Emit *em, SizedFont *f, SizedFont *fb, uint32_t i0, uint32_t i1, float x_px, float base_px) {
    float pen = x_px;
    for (uint32_t i = i0; i < i1; i++) {
        const Shaped *g = &t->shaped[i];
        SizedFont *own = g->fb == 0 ? f : (g->fb == 1 ? fb : get_font_px(t, CJK_SLOT + g->fb - 2u, f->key & 0xFFFFu));
        if (own) emit_glyph(t, em, own, g->gid, g->emoji, pen + g->dx, base_px, g->dy);
        pen += g->adv;
    }
}

static void emit_line(UiText *t, Emit *em, SizedFont *f, SizedFont *fb, const uint8_t *s, uint32_t len, const TextRun *tr) {
    float sc = t->scale;
    float box_x = tr->rect[0] * sc, box_w = tr->rect[2] * sc;
    float tw = 0.0f;
    uint32_t n = shape(t, f, fb, s, len, &tw);
    uint32_t keep = n;
    uint32_t ell = 0;
    if (tw > (tr->rect[2] + 1.0f) * sc && tr->rect[2] > 20.0f) {
        // Too wide: as many glyphs as fit beside an ellipsis, then the ellipsis.
        float ell_adv = 0.0f;
        ell = FT_Get_Char_Index(f->ft, 0x2026u);
        if (ell && FT_Load_Glyph(f->ft, ell, FT_LOAD_DEFAULT | FT_LOAD_TARGET_LIGHT) == 0) ell_adv = (float)f->ft->glyph->advance.x / 64.0f;
        float w = 0.0f;
        keep = 0;
        while (keep < n && w + t->shaped[keep].adv <= box_w - ell_adv) w += t->shaped[keep++].adv;
        tw = w + ell_adv;
    }
    float ox = box_x;
    uint8_t al = tr->align & 0x03u;
    if (al == 1 && tw < box_w) ox += (box_w - tw) * 0.5f;
    else if (al == 2 && tw < box_w) ox += box_w - tw;
    float base = ((tr->align & UI_RUN_TRIM_CAP) != 0u && f->cap_px > 0.0f)
        ? (tr->rect[1] * sc + (tr->rect[3] * sc + f->cap_px) * 0.5f)
        : (tr->rect[1] * sc + (tr->rect[3] * sc + f->ascent_px - f->descent_px) * 0.5f);
    emit_range(t, em, f, fb, 0, keep, ox, base);
    if (keep < n && ell) {
        float pen = ox;
        for (uint32_t i = 0; i < keep; i++) pen += t->shaped[i].adv;
        emit_glyph(t, em, f, ell, false, pen, base, 0.0f);
    }
}

// A run taller than 2.2 lines: each paragraph wrapped greedily at its spaces.
static void emit_wrapped(UiText *t, Emit *em, SizedFont *f, SizedFont *fb, const uint8_t *s, uint32_t len, const TextRun *tr) {
    float sc = t->scale;
    float box_x = tr->rect[0] * sc, box_w = tr->rect[2] * sc;
    float bottom = (tr->rect[1] + tr->rect[3]) * sc;
    float pitch = f->line_px;
    float base = tr->rect[1] * sc + pitch - f->descent_px;
    uint32_t lines = 0;
    uint32_t p0 = 0;
    while (p0 <= len) {
        uint32_t p1 = p0;
        while (p1 < len && s[p1] != '\n') p1++;
        float pw = 0.0f;
        uint32_t n = p1 > p0 ? shape(t, f, fb, s + p0, p1 - p0, &pw) : 0;
        uint32_t start = 0;
        do {
            if (base + f->descent_px > bottom + 0.5f || lines >= MAX_LINES) return;
            float w = 0.0f;
            uint32_t i = start, brk = UINT32_MAX;
            while (i < n) {
                float a = t->shaped[i].adv;
                if (w + a > box_w && i > start) break;
                if (s[p0 + t->shaped[i].cluster] == ' ') brk = i;
                w += a;
                i++;
            }
            uint32_t end = i, next = i;
            if (i < n && brk != UINT32_MAX && brk > start) { end = brk; next = brk + 1; }
            emit_range(t, em, f, fb, start, end, box_x, base);
            lines++;
            base += pitch;
            start = next;
        } while (start < n);
        if (p1 >= len) break;
        p0 = p1 + 1;
    }
}

uint32_t ui_text_shape(
    UiText *t,
    const TextRun *runs, uint32_t run_count,
    const uint8_t *text_bytes, uint64_t text_len,
    bool overlay,
    GlyphInst *out, uint32_t start, uint32_t cap,
    ClipRect *clips, uint32_t *clip_count, uint32_t clip_cap, uint32_t frame_clips
) {
    return ui_text_shape_band(t, runs, run_count, text_bytes, text_len, overlay,
        out, start, cap, clips, clip_count, clip_cap, frame_clips, -1);
}

uint32_t ui_text_shape_band(
    UiText *t,
    const TextRun *runs, uint32_t run_count,
    const uint8_t *text_bytes, uint64_t text_len,
    bool overlay,
    GlyphInst *out, uint32_t start, uint32_t cap,
    ClipRect *clips, uint32_t *clip_count, uint32_t clip_cap, uint32_t frame_clips,
    int32_t want_band
) {
    if (!t || !runs || !text_bytes || !out || want_band > (int32_t)UI_MAX_DRAW_BAND) return 0;
    Emit em = { .out = out, .n = start, .cap = cap };
    for (uint32_t i = 0; i < run_count; i++) {
        const TextRun *tr = &runs[i];
        if (((tr->align & UI_RUN_OVERLAY) != 0) != overlay) continue;
        if (want_band >= 0 && ui_run_band(tr) != (uint32_t)want_band) continue;
        // size_milli == 0 encodes a non-positive/NaN/Inf point size: draw zero pixels.
        if (tr->size_milli == 0u) continue;
        if (tr->byte_len == 0 || (uint64_t)tr->byte_off + (uint64_t)tr->byte_len > text_len) continue;
        if (!isfinite(tr->rect[0]) || !isfinite(tr->rect[1]) || !isfinite(tr->rect[2]) || !isfinite(tr->rect[3])) continue;
        if (!(tr->rect[2] > 1.0f) || !(tr->rect[3] > 1.0f) || tr->rgba[3] == 0) continue;

        // A run in motion is drawn TextRun.shift points from its rect.
        float shift_x = isfinite(tr->shift[0]) ? tr->shift[0] : 0.0f;
        float shift_y = isfinite(tr->shift[1]) ? tr->shift[1] : 0.0f;
        em.shift_x = shift_x * t->scale;
        em.shift_y = shift_y * t->scale;
        em.loose = isfinite(tr->loose) ? fminf(fmaxf(tr->loose, 0.0f), 1.0f) : 0.0f;

        bool clip_indexed = (tr->align & UI_RUN_CLIP_INDEX) != 0u;
        bool banded = (tr->align & (UI_RUN_BANDED | UI_RUN_CLIP_INDEX)) == (UI_RUN_BANDED | UI_RUN_CLIP_INDEX);
        ClipRect ref_clip = { { 0.0f, 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f, 0.0f } };
        bool has_ref = false;
        // Glyphs are clipped to the run's rect, where it is drawn, cut by its clip when it has one.
        float cx = tr->rect[0] + shift_x, cy = tr->rect[1] + shift_y, cw = tr->rect[2], ch = tr->rect[3];
        if (clip_indexed) {
            uint32_t ref_ix = 0u;
            memcpy(&ref_ix, &tr->clip, sizeof(ref_ix));
            if (!(banded && ref_ix == UI_NO_CLIP)) {
                if (!clips || ref_ix >= frame_clips || ref_ix >= clip_cap) continue;
                ref_clip = clips[ref_ix];
                if (!isfinite(ref_clip.rect[0]) || !isfinite(ref_clip.rect[1]) ||
                    !isfinite(ref_clip.rect[2]) || !isfinite(ref_clip.rect[3])) continue;
                if (ref_clip.rect[0] != 0.0f || ref_clip.rect[1] != 0.0f || ref_clip.rect[2] != 0.0f || ref_clip.rect[3] != 0.0f) {
                    float x0 = fmaxf(cx, ref_clip.rect[0]), y0 = fmaxf(cy, ref_clip.rect[1]);
                    float x1 = fminf(cx + cw, ref_clip.rect[0] + ref_clip.rect[2]), y1 = fminf(cy + ch, ref_clip.rect[1] + ref_clip.rect[3]);
                    cx = x0; cy = y0; cw = fmaxf(0.0f, x1 - x0); ch = fmaxf(0.0f, y1 - y0);
                    has_ref = true;
                }
            }
        } else if (tr->clip[0] != 0.0f || tr->clip[1] != 0.0f || tr->clip[2] != 0.0f || tr->clip[3] != 0.0f) {
            if (!isfinite(tr->clip[0]) || !isfinite(tr->clip[1]) ||
                !isfinite(tr->clip[2]) || !isfinite(tr->clip[3])) continue;
            float x0 = fmaxf(cx, tr->clip[0]), y0 = fmaxf(cy, tr->clip[1]);
            float x1 = fminf(cx + cw, tr->clip[0] + tr->clip[2]), y1 = fminf(cy + ch, tr->clip[1] + tr->clip[3]);
            cx = x0; cy = y0; cw = fmaxf(0.0f, x1 - x0); ch = fmaxf(0.0f, y1 - y0);
        }
        if (!isfinite(cx) || !isfinite(cy) || !(cw > 0.5f) || !(ch > 0.5f)) continue;
        // Every text run requires a clip slot; fail closed (drop) when the clip table is full.
        if (!clips || !clip_count || *clip_count >= clip_cap) continue;
        SizedFont *fb = get_font(t, FALLBACK_SLOT, tr->size_milli);
        SizedFont *f = get_font(t, tr->face, tr->size_milli);
        if (!f) continue;
        uint32_t slot = (*clip_count)++;
        float clip_y = cy, clip_h = ch;
        uint32_t clip_ix = slot;
        bool has_fade_rect = clip_indexed
            ? (has_ref && ref_clip.rect[2] > 0.0f && ref_clip.rect[3] > 0.0f)
            : (tr->clip[2] > 0.0f && tr->clip[3] > 0.0f);
        if (isfinite(tr->fade_y) && tr->fade_y > 0.0f && has_fade_rect) {
            uint32_t feather = (uint32_t)lrintf(fminf(255.0f, tr->fade_y) * 64.0f) & 0x3FFFu;
            clip_ix |= feather << 16;
            clip_y = clip_indexed ? ref_clip.rect[1] : tr->clip[1];
            clip_h = clip_indexed ? ref_clip.rect[3] : tr->clip[3];
        }
        if (has_ref) {
            clips[slot] = ui_clip_intersect_aabb(ref_clip, cx, clip_y, cw, clip_h);
        } else {
            clips[slot] = (ClipRect){
                .rect = { cx, clip_y, cw, clip_h },
                .radii = { 0.0f, 0.0f, 0.0f, 0.0f },
            };
        }
        uint32_t pol = (tr->align & UI_RUN_ON_LIGHT) ? 1u : ((tr->align & UI_RUN_ON_DARK) ? 2u : 0u);
        em.clip_ix = clip_ix | (pol << 30);
        float a = (float)tr->rgba[3] / 255.0f;
        em.color = (blood_f16x4){
            (_Float16)(srgb_to_lin(tr->rgba[0]) * a), (_Float16)(srgb_to_lin(tr->rgba[1]) * a),
            (_Float16)(srgb_to_lin(tr->rgba[2]) * a), (_Float16)a,
        };
        // Making f may have evicted fb; the fallback is optional, so look it up once more.
        if (fb && !fb->used) fb = get_font(t, FALLBACK_SLOT, tr->size_milli);
        if (fb == f) fb = NULL;
        const uint8_t *s = text_bytes + tr->byte_off;
        float size_pt = (float)tr->size_milli / 16.0f;
        if ((tr->align & UI_RUN_TRIM_CAP) == 0u && tr->rect[3] > size_pt * 2.2f) emit_wrapped(t, &em, f, fb, s, tr->byte_len, tr);
        else emit_line(t, &em, f, fb, s, tr->byte_len, tr);
    }
    return em.n - start;
}

bool ui_text_take_dirty(UiText *t, uint32_t *y0, uint32_t *y1) {
    if (!t || t->dirty_y1 <= t->dirty_y0) return false;
    *y0 = t->dirty_y0;
    *y1 = t->dirty_y1 > UI_ATLAS_DIM ? UI_ATLAS_DIM : t->dirty_y1;
    t->dirty_y0 = UI_ATLAS_DIM;
    t->dirty_y1 = 0;
    return true;
}

const uint8_t *ui_text_atlas(const UiText *t) {
    return t ? t->atlas : NULL;
}

bool ui_text_take_colors(UiText *t, uint32_t *y0, uint32_t *y1) {
    if (!t || t->color_y1 <= t->color_y0) return false;
    *y0 = t->color_y0;
    *y1 = t->color_y1;
    t->color_y0 = UI_COLORS_DIM;
    t->color_y1 = 0;
    return true;
}

const uint8_t *ui_text_colors(const UiText *t) {
    return t ? t->colors : NULL;
}

// Matches ui.engine.size_pt_to_milli in pkg/ui/gpu/abi.blood for finite sizes; invalid/non-finite sizes return 0.
static uint16_t ft_size_milli(float size_pt) {
    if (!(size_pt > 0.0f) || !isfinite(size_pt)) return 0u;
    if (size_pt >= 4095.9375f) return 65535u;
    long long sm = llround((double)size_pt * 16.0);
    if (sm < 1) sm = 1;
    return (uint16_t)sm;
}

bool ui_text_font_metrics(UiText *t, float size_pt, uint32_t face, float out[4]) {
    if (!t || !out) return false;
    uint16_t sm = ft_size_milli(size_pt);
    if (sm == 0u) return false;
    // Clamp out-of-range face slots to 0 so face == UI_FACE_SLOTS never selects FALLBACK_SLOT.
    uint32_t slot = face < UI_FACE_SLOTS ? face : 0u;
    SizedFont *f = get_font(t, slot, sm);
    if (!f) return false;
    float sc = (isfinite(t->scale) && t->scale > 0.0f) ? t->scale : 1.0f;
    float asc = f->ascent_px / sc;
    float desc = fmaxf(f->descent_px / sc, 0.0f);
    float line = fmaxf(f->line_px / sc, asc + desc);
    float lead = fmaxf(line - asc - desc, 0.0f);
    float cap = fmaxf(f->cap_px / sc, 0.0f);
    if (!isfinite(asc) || !(asc > 0.0f) || !isfinite(desc) || !isfinite(lead) || !isfinite(cap)) {
        return false;
    }
    out[0] = asc;
    out[1] = desc;
    out[2] = lead;
    out[3] = cap;
    return true;
}

#else
#include <errno.h>

UiText *ui_text_create(float scale) {
    (void)scale;
    errno = ENOSYS;
    return NULL;
}

void ui_text_destroy(UiText *t) {
    (void)t;
}

void ui_text_set_scale(UiText *t, float scale) {
    (void)t; (void)scale;
}

void ui_text_begin_frame(UiText *t) {
    (void)t;
}

bool ui_text_register_face(UiText *t, uint32_t face, const uint8_t *spec, uint64_t spec_len, uint32_t weight) {
    (void)t; (void)face; (void)spec; (void)spec_len; (void)weight;
    errno = ENOSYS;
    return false;
}

uint32_t ui_text_shape(
    UiText *t,
    const TextRun *runs, uint32_t run_count,
    const uint8_t *text_bytes, uint64_t text_len,
    bool overlay,
    GlyphInst *out, uint32_t start, uint32_t cap,
    ClipRect *clips, uint32_t *clip_count, uint32_t clip_cap, uint32_t frame_clips
) {
    return ui_text_shape_band(t, runs, run_count, text_bytes, text_len, overlay,
        out, start, cap, clips, clip_count, clip_cap, frame_clips, -1);
}

uint32_t ui_text_shape_band(
    UiText *t,
    const TextRun *runs, uint32_t run_count,
    const uint8_t *text_bytes, uint64_t text_len,
    bool overlay,
    GlyphInst *out, uint32_t start, uint32_t cap,
    ClipRect *clips, uint32_t *clip_count, uint32_t clip_cap, uint32_t frame_clips,
    int32_t want_band
) {
    (void)t; (void)runs; (void)run_count; (void)text_bytes; (void)text_len;
    (void)overlay; (void)out; (void)start; (void)cap;
    (void)clips; (void)clip_count; (void)clip_cap; (void)frame_clips; (void)want_band;
    errno = ENOSYS;
    return 0;
}

bool ui_text_take_dirty(UiText *t, uint32_t *y0, uint32_t *y1) {
    (void)t; (void)y0; (void)y1;
    errno = ENOSYS;
    return false;
}

const uint8_t *ui_text_atlas(const UiText *t) {
    (void)t;
    errno = ENOSYS;
    return NULL;
}

bool ui_text_take_colors(UiText *t, uint32_t *y0, uint32_t *y1) {
    (void)t; (void)y0; (void)y1;
    return false;
}

const uint8_t *ui_text_colors(const UiText *t) {
    (void)t;
    return NULL;
}

bool ui_text_font_metrics(UiText *t, float size_pt, uint32_t face, float out[4]) {
    (void)t; (void)size_pt; (void)face; (void)out;
    errno = ENOSYS;
    return false;
}
#endif
