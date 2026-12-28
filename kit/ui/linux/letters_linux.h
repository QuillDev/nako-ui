// Blood places and draws ordinary text (the nako-text package). HarfBuzz and FreeType keep what it hands back: other
// scripts, marks and emoji. Desktop apps link the two calls; Android passes them to ui_text_letters.
#pragma once
#include <fcntl.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#include <ft2build.h>
#include FT_FREETYPE_H

typedef struct { uint32_t glyph, from; float step, x, y; } UiPlaced;
typedef int32_t (*UiPlace)(const uint8_t *font, size_t font_len, uint32_t index, const uint8_t *s, size_t len, float px, UiPlaced *out, size_t cap);
typedef int32_t (*UiDraw)(const uint8_t *font, size_t font_len, uint32_t index, uint32_t gid, float px, float shift, uint8_t *out, size_t cap, int32_t *box, size_t box_len);

#ifdef __ANDROID__
extern UiPlace ui_letters_place;
extern UiDraw  ui_letters_draw;
#else
#pragma weak nako_text_place
#pragma weak nako_text_draw
extern int32_t nako_text_place(const uint8_t *, size_t, uint32_t, const uint8_t *, size_t, float, UiPlaced *, size_t);
extern int32_t nako_text_draw(const uint8_t *, size_t, uint32_t, uint32_t, float, float, uint8_t *, size_t, int32_t *, size_t);
#define ui_letters_place nako_text_place
#define ui_letters_draw  nako_text_draw
#endif

// A font file in memory, shared by FreeType and Blood. Close the face before the file.
typedef struct { const uint8_t *bytes; size_t len; uint32_t index; } UiFontFile;

static void ui_font_close(UiFontFile *f) {
    if (f->bytes) munmap((void *)(uintptr_t)f->bytes, f->len);
    *f = (UiFontFile){ 0 };
}

static bool ui_font_open(FT_Library lib, const char *path, int index, UiFontFile *f, FT_Face *face) {
    *f = (UiFontFile){ .index = (uint32_t)index };
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return false;
    struct stat st;
    void *at = fstat(fd, &st) == 0 && st.st_size > 0 ? mmap(NULL, (size_t)st.st_size, PROT_READ, MAP_PRIVATE, fd, 0) : MAP_FAILED;
    close(fd);
    if (at == MAP_FAILED) return false;
    f->bytes = at;
    f->len = (size_t)st.st_size;
    if (FT_New_Memory_Face(lib, f->bytes, (FT_Long)f->len, index, face) == 0) return true;
    ui_font_close(f);
    return false;
}
