// Emoji on Android, drawn by the phone's own text code. Its fonts come in formats FreeType can't draw here, and
// flags are in a font of their own. Each emoji is one glyph, whose id is its place in a table of the ones seen.
#pragma once
#include <jni.h>
#include <math.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>

#define EMOJI_UPEM 1000
#define EMOJI_MOST 8192u
#define EMOJI_SIDE 256

typedef struct { char *text; uint32_t len; int32_t advance; } EmojiSeen;

// Every thread and both files that include this share one table, so it is kept in text_linux.c.
bool ui_text_emoji_ready(void);
uint32_t ui_text_emoji_id(const uint8_t *s, uint32_t n, int32_t *advance);
bool ui_text_emoji_draw(uint32_t gid, float px, UiEmojiPicture *out);

#ifdef UI_EMOJI_OWNER
static JavaVM *emoji_vm;
static pthread_mutex_t emoji_mu = PTHREAD_MUTEX_INITIALIZER;
static EmojiSeen emoji_seen[EMOJI_MOST];
static uint32_t emoji_count;
static uint8_t emoji_pixels[EMOJI_SIDE * EMOJI_SIDE * 4];

// The host calls this from JNI_OnLoad.
__attribute__((visibility("default"))) void ui_text_android_vm(uint64_t vm) { emoji_vm = (JavaVM *)(uintptr_t)vm; }
bool ui_text_emoji_ready(void) { return emoji_vm != NULL; }

static JNIEnv *emoji_enter(bool *attached) {
    JNIEnv *env = NULL;
    *attached = false;
    if (!emoji_vm) return NULL;
    if ((*emoji_vm)->GetEnv(emoji_vm, (void **)&env, JNI_VERSION_1_6) != JNI_OK) {
        if ((*emoji_vm)->AttachCurrentThread(emoji_vm, &env, NULL) != JNI_OK) return NULL;
        *attached = true;
    }
    if ((*env)->PushLocalFrame(env, 16) == 0) return env;
    (*env)->ExceptionClear(env);
    if (*attached) (*emoji_vm)->DetachCurrentThread(emoji_vm);
    return NULL;
}
static bool emoji_leave(JNIEnv *env, bool attached) {
    bool ok = !(*env)->ExceptionCheck(env);
    if (!ok) (*env)->ExceptionClear(env);
    (*env)->PopLocalFrame(env, NULL);
    if (attached) (*emoji_vm)->DetachCurrentThread(emoji_vm);
    return ok;
}
// NewStringUTF wants Java's own encoding, which has no four-byte characters.
static jstring emoji_string(JNIEnv *env, const uint8_t *s, uint32_t n) {
    jchar out[128];
    jsize count = 0;
    for (uint32_t i = 0, c = 0; i < n && count < 126;) {
        i += ui_emoji_step(s, n, i, &c);
        if (c >= 0x10000u) { out[count++] = (jchar)(0xD7C0u + (c >> 10)); out[count++] = (jchar)(0xDC00u + (c & 0x3FFu)); }
        else out[count++] = (jchar)c;
    }
    return (*env)->NewString(env, out, count);
}
static jobject emoji_paint(JNIEnv *env, jclass *class, float px) {
    *class = (*env)->FindClass(env, "android/graphics/Paint");
    if (!*class) return NULL;
    // Antialiased and filtered.
    jobject paint = (*env)->NewObject(env, *class, (*env)->GetMethodID(env, *class, "<init>", "(I)V"), 3);
    if (paint) (*env)->CallVoidMethod(env, paint, (*env)->GetMethodID(env, *class, "setTextSize", "(F)V"), (double)px);
    return paint;
}

// The id of an emoji, from 1, or 0 when the phone has no picture for it.
uint32_t ui_text_emoji_id(const uint8_t *s, uint32_t n, int32_t *advance) {
    if (n == 0u || n > 120u) return 0u;
    pthread_mutex_lock(&emoji_mu);
    uint32_t h = 2166136261u;
    for (uint32_t i = 0; i < n; i++) h = (h ^ s[i]) * 16777619u;
    uint32_t at = h & (EMOJI_MOST - 1u);
    while (emoji_seen[at].text && !(emoji_seen[at].len == n && memcmp(emoji_seen[at].text, s, n) == 0)) at = (at + 1u) & (EMOJI_MOST - 1u);
    EmojiSeen *e = &emoji_seen[at];
    bool attached = false;
    JNIEnv *env = !e->text && emoji_count < EMOJI_MOST / 2u ? emoji_enter(&attached) : NULL;
    if (env) {
        jclass class;
        jobject paint = emoji_paint(env, &class, (float)EMOJI_UPEM);
        jstring text = paint ? emoji_string(env, s, n) : NULL;
        float wide = 0.0f;
        if (text && (*env)->CallBooleanMethod(env, paint, (*env)->GetMethodID(env, class, "hasGlyph", "(Ljava/lang/String;)Z"), text))
            wide = (*env)->CallFloatMethod(env, paint, (*env)->GetMethodID(env, class, "measureText", "(Ljava/lang/String;)F"), text);
        char *own = emoji_leave(env, attached) ? malloc(n) : NULL;
        if (own) {
            memcpy(own, s, n);
            *e = (EmojiSeen){ .text = own, .len = n, .advance = isfinite(wide) ? (int32_t)lrintf(wide) : 0 };
            emoji_count++;
        }
    }
    uint32_t id = e->text && e->advance > 0 ? at + 1u : 0u;
    *advance = e->advance;
    pthread_mutex_unlock(&emoji_mu);
    return id;
}

// The picture is good until the next call. Only the thread that draws text calls this.
bool ui_text_emoji_draw(uint32_t gid, float px, UiEmojiPicture *out) {
    if (gid == 0u || gid > EMOJI_MOST) return false;
    pthread_mutex_lock(&emoji_mu);
    EmojiSeen e = emoji_seen[gid - 1u];
    pthread_mutex_unlock(&emoji_mu);
    bool attached = false;
    JNIEnv *env = e.text ? emoji_enter(&attached) : NULL;
    if (!env) return false;
    // Room around the letter box, since a picture may reach past its advance.
    int left = -(int)ceilf(px * 0.15f) - 1, top = (int)ceilf(px * 1.15f) + 1;
    int w = (int)ceilf(px * ((float)e.advance / EMOJI_UPEM + 0.3f)) + 2, h = top + (int)ceilf(px * 0.4f) + 1;
    bool ok = false;
    jclass class, pictures = NULL, canvases = NULL, configs = NULL;
    jobject paint = w <= EMOJI_SIDE && h <= EMOJI_SIDE ? emoji_paint(env, &class, px) : NULL;
    jstring text = paint ? emoji_string(env, (const uint8_t *)e.text, e.len) : NULL;
    if (text) pictures = (*env)->FindClass(env, "android/graphics/Bitmap");
    if (pictures) canvases = (*env)->FindClass(env, "android/graphics/Canvas");
    if (canvases) configs = (*env)->FindClass(env, "android/graphics/Bitmap$Config");
    if (configs) {
        jobject config = (*env)->GetStaticObjectField(env, configs, (*env)->GetStaticFieldID(env, configs, "ARGB_8888", "Landroid/graphics/Bitmap$Config;"));
        jobject picture = (*env)->CallStaticObjectMethod(env, pictures,
            (*env)->GetStaticMethodID(env, pictures, "createBitmap", "(IILandroid/graphics/Bitmap$Config;)Landroid/graphics/Bitmap;"), w, h, config);
        jobject canvas = picture && !(*env)->ExceptionCheck(env)
            ? (*env)->NewObject(env, canvases, (*env)->GetMethodID(env, canvases, "<init>", "(Landroid/graphics/Bitmap;)V"), picture) : NULL;
        jintArray pixels = canvas ? (*env)->NewIntArray(env, w * h) : NULL;
        if (pixels) {
            (*env)->CallVoidMethod(env, canvas, (*env)->GetMethodID(env, canvases, "drawText", "(Ljava/lang/String;FFLandroid/graphics/Paint;)V"),
                text, (double)-left, (double)top, paint);
            if (!(*env)->ExceptionCheck(env)) (*env)->CallVoidMethod(env, picture, (*env)->GetMethodID(env, pictures, "getPixels", "([IIIIIII)V"), pixels, 0, w, 0, 0, w, h);
            if (!(*env)->ExceptionCheck(env)) {
                (*env)->GetIntArrayRegion(env, pixels, 0, w * h, (jint *)emoji_pixels);
                ok = true;
            }
        }
    }
    if (!emoji_leave(env, attached) || !ok) return false;
    // Android answers colors without their alpha applied. FreeType's come with it.
    for (int i = 0; i < w * h; i++) {
        uint8_t *p = emoji_pixels + i * 4;
        for (int c = 0; c < 3; c++) p[c] = (uint8_t)((p[c] * p[3] + 127) / 255);
    }
    *out = (UiEmojiPicture){ .pixels = emoji_pixels, .pitch = w * 4, .w = w, .h = h, .left = left, .top = top, .scale = 1.0f };
    return true;
}
#endif

static bool ui_emoji_shape(const UiEmoji *e, hb_buffer_t *buf, const uint8_t *s, uint32_t len, uint32_t at, uint32_t n) {
    (void)e; (void)len;
    int32_t advance = 0;
    uint32_t id = ui_text_emoji_id(s + at, n, &advance);
    if (id == 0u) return false;
    hb_buffer_clear_contents(buf);
    hb_buffer_add(buf, id, at);
    hb_buffer_set_content_type(buf, HB_BUFFER_CONTENT_TYPE_GLYPHS);
    unsigned int count = 0;
    hb_glyph_position_t *pos = hb_buffer_get_glyph_positions(buf, &count);
    if (count != 1u) return false;
    pos[0] = (hb_glyph_position_t){ .x_advance = advance };
    return true;
}
static bool ui_emoji_load(const UiEmoji *e, uint32_t gid, float px, UiEmojiPicture *out) { (void)e; return ui_text_emoji_draw(gid, px, out); }
static void ui_emoji_close(UiEmoji *e) { *e = (UiEmoji){ 0 }; }
static void ui_emoji_open(FT_Library lib, UiEmoji *e) {
    (void)lib;
    *e = (UiEmoji){ .hb = ui_text_emoji_ready() ? hb_font_get_empty() : NULL, .upem = EMOJI_UPEM };
}
