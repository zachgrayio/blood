// Shared by the render thread and the independent, locked width oracle. Each owns
// its own FT/HB objects. A cached shape stores a stable slot, never an FT pointer.
#ifndef BLOOD_UI_FALLBACK_LINUX_H
#define BLOOD_UI_FALLBACK_LINUX_H

#include "fc_linux.h"
#include "../ui_ime.h"
#include <hb-ft.h>

#define UI_ALT_LIMIT 16u

typedef struct {
    FT_Face face;
    hb_font_t *hb;
    uint32_t size_q4;
} UiAltFace;

typedef struct {
    UiAltFace faces[UI_ALT_LIMIT];
    hb_buffer_t *buf;
    FcFontSet *ordered;
    unsigned used;
    uint32_t absent[128]; // direct-mapped negative coverage cache
} UiFallback;

static inline void ui_fallback_drop(UiFallback *a) {
    for (unsigned i = 0; i < a->used; i++) {
        hb_font_destroy(a->faces[i].hb);
        FT_Done_Face(a->faces[i].face);
    }
    if (a->buf) hb_buffer_destroy(a->buf);
    if (a->ordered) FcFontSetDestroy(a->ordered);
    *a = (UiFallback){0};
}

// Match the user's emoji preference, then the rest of their font cascade.
// Fontconfig is not queried for every character or every paint.
static inline unsigned ui_alt_find(UiFallback *a, FT_Library ft, uint32_t cp, bool color) {
    uint32_t key = (cp + 1u) * 2u + (color ? 1u : 0u);
    uint32_t *miss = &a->absent[key % 128u];
    if (*miss == key) return 0;
    for (unsigned i = 0; i < a->used; i++) {
        FT_Face f = a->faces[i].face;
        if (!!FT_HAS_COLOR(f) == color && FT_Get_Char_Index(f, cp)) return i + 1;
    }
    // Reserve one face for color even after a long multilingual document.
    if (a->used >= UI_ALT_LIMIT - (color ? 0u : 1u)) return 0;
    if (!a->ordered) {
        FcPattern *p = FcNameParse((const FcChar8 *)"emoji");
        if (!p) return 0;
        FcConfigSubstitute(NULL, p, FcMatchPattern);
        FcDefaultSubstitute(p);
        FcResult result;
        a->ordered = FcFontSort(NULL, p, FcFalse, NULL, &result);
        FcPatternDestroy(p);
        if (!a->ordered) return 0;
    }
    for (int i = 0; i < a->ordered->nfont; i++) {
        FcPattern *p = a->ordered->fonts[i];
        FcCharSet *cs = NULL;
        FcBool colored = FcFalse;
        if (FcPatternGetCharSet(p, FC_CHARSET, 0, &cs) != FcResultMatch || !FcCharSetHasChar(cs, cp)) continue;
        FcPatternGetBool(p, FC_COLOR, 0, &colored);
        if (!!colored != color) continue;
        char path[1024];
        int ix;
        FT_Face f;
        if (!ui_fc_copy_file(p, path, sizeof(path), &ix, NULL) || FT_New_Face(ft, path, ix, &f)) continue;
        if (!!FT_HAS_COLOR(f) != color || !FT_Get_Char_Index(f, cp) ||
            (!FT_IS_SCALABLE(f) && (!color || !f->num_fixed_sizes || FT_Select_Size(f, 0)))) {
            FT_Done_Face(f);
            continue;
        }
        a->faces[a->used] = (UiAltFace){ .face = f, .hb = hb_ft_font_create_referenced(f) };
        return ++a->used;
    }
    *miss = key;
    return 0;
}

static inline UiAltFace *ui_alt_size(UiFallback *a, unsigned slot, uint32_t q4) {
    UiAltFace *f = &a->faces[slot - 1];
    if (f->size_q4 != q4) {
        if (FT_IS_SCALABLE(f->face) && FT_Set_Char_Size(f->face, 0, (FT_F26Dot6)(q4 * 16u), 72, 72)) return NULL;
        hb_ft_font_changed(f->hb);
        f->size_q4 = q4;
    }
    return f;
}

// Unicode 18.0 Emoji_Presentation ranges. Do not promote a text-default
// symbol (e.g. a heart or an arrow) just because the mono face lacks it.
static inline bool ui_default_emoji(uint32_t cp) {
    if (cp < 0x231a || cp > 0x1faff) return false;
    static const uint32_t ranges[][2] = {
        {0x231a,0x231b}, {0x23e9,0x23ec}, {0x23f0,0x23f0}, {0x23f3,0x23f3}, {0x25fd,0x25fe},
        {0x2614,0x2615}, {0x2648,0x2653}, {0x267f,0x267f}, {0x2693,0x2693}, {0x26a1,0x26a1},
        {0x26aa,0x26ab}, {0x26bd,0x26be}, {0x26c4,0x26c5}, {0x26ce,0x26ce}, {0x26d4,0x26d4},
        {0x26ea,0x26ea}, {0x26f2,0x26f3}, {0x26f5,0x26f5}, {0x26fa,0x26fa}, {0x26fd,0x26fd},
        {0x2705,0x2705}, {0x270a,0x270b}, {0x2728,0x2728}, {0x274c,0x274c}, {0x274e,0x274e},
        {0x2753,0x2755}, {0x2757,0x2757}, {0x2795,0x2797}, {0x27b0,0x27b0}, {0x27bf,0x27bf},
        {0x2b1b,0x2b1c}, {0x2b50,0x2b50}, {0x2b55,0x2b55}, {0x1f004,0x1f004}, {0x1f0cf,0x1f0cf},
        {0x1f18e,0x1f18e}, {0x1f191,0x1f19a}, {0x1f1e6,0x1f1ff}, {0x1f201,0x1f201}, {0x1f21a,0x1f21a},
        {0x1f22f,0x1f22f}, {0x1f232,0x1f236}, {0x1f238,0x1f23a}, {0x1f250,0x1f251}, {0x1f300,0x1f320},
        {0x1f32d,0x1f335}, {0x1f337,0x1f37c}, {0x1f37e,0x1f393}, {0x1f3a0,0x1f3ca}, {0x1f3cf,0x1f3d3},
        {0x1f3e0,0x1f3f0}, {0x1f3f4,0x1f3f4}, {0x1f3f8,0x1f43e}, {0x1f440,0x1f440}, {0x1f442,0x1f4fc},
        {0x1f4ff,0x1f53d}, {0x1f54b,0x1f54e}, {0x1f550,0x1f567}, {0x1f57a,0x1f57a}, {0x1f595,0x1f596},
        {0x1f5a4,0x1f5a4}, {0x1f5fb,0x1f64f}, {0x1f680,0x1f6c5}, {0x1f6cc,0x1f6cc}, {0x1f6d0,0x1f6d2},
        {0x1f6d5,0x1f6d9}, {0x1f6dc,0x1f6df}, {0x1f6eb,0x1f6ec}, {0x1f6f4,0x1f6fc}, {0x1f7e0,0x1f7eb},
        {0x1f7f0,0x1f7f0}, {0x1f90c,0x1f93a}, {0x1f93c,0x1f945}, {0x1f947,0x1f9ff}, {0x1fa70,0x1fa7c},
        {0x1fa80,0x1fac6}, {0x1fac8,0x1fac8}, {0x1facc,0x1fadd}, {0x1fadf,0x1faeb}, {0x1faef,0x1fafa},
    };
    size_t lo = 0, hi = sizeof(ranges)/sizeof(*ranges);
    while (lo < hi) {
        size_t mid = (lo+hi)/2;
        if (cp < ranges[mid][0]) hi = mid;
        else if (cp > ranges[mid][1]) lo = mid+1;
        else return true;
    }
    return false;
}

static inline bool ui_regional(uint32_t c) { return c >= 0x1f1e6 && c <= 0x1f1ff; }

// Give HarfBuzz the whole candidate, including default-ignorable selectors,
// before accepting a substitution. Bound lookahead on malformed ZWJ chains.
static inline uint32_t ui_emoji_end(const uint8_t *s, uint32_t len, uint32_t start) {
    uint32_t cp = ui_utf8_scalar_at(s, len, start);
    uint32_t end = start;
    for (;;) {
        do { end++; } while (end < len && (s[end] & 0xc0) == 0x80);
        if (end >= len || end - start > 128) break;
        uint32_t c = ui_utf8_scalar_at(s, len, end);
        if (c == 0xfe0e) return start; // explicit text presentation
        if (ui_regional(cp) && ui_regional(c)) return end + 4;
        if (c == 0x200d && len - end > 3) { end += 3; continue; }
        if (c != 0xfe0f && c != 0x20e3 && !(c >= 0x1f3fb && c <= 0x1f3ff) &&
            !(c >= 0xe0020 && c <= 0xe007f)) break;
    }
    return end;
}

typedef struct {
    unsigned slot;
    uint32_t gid, end;
    float advance;
} UiSubstitute;

// An em-wide advance fits two mono columns even when the strike's native
// advance is 136 px. Never split an unsupported sequence into unrelated icons.
static inline UiSubstitute ui_substitute(UiFallback *a, FT_Library ft, uint32_t q4,
    const uint8_t *s, uint32_t len, uint32_t start, bool missing, FT_Face fallback) {
    UiSubstitute none = {0};
    if (start >= len) return none;
    if (s[start] < 0x80) {
        // ASCII participates only in keycaps. Keep normal text off the slow path.
        if (len - start < 4 || s[start+1] < 0xe0 ||
            (s[start] != '#' && s[start] != '*' && (s[start] < '0' || s[start] > '9'))) return none;
    }
    uint32_t cp = ui_utf8_scalar_at(s, len, start);
    if (cp == 0x200d || cp == 0xfe0e || cp == 0xfe0f) return none;
    uint32_t end = ui_emoji_end(s, len, start);
    bool sequence = end - start > (cp < 128 ? 1u : cp < 2048 ? 2u : cp < 65536 ? 3u : 4u);
    if (end > start && (sequence || ui_default_emoji(cp))) {
        unsigned slot = ui_alt_find(a, ft, cp, true);
        UiAltFace *f = slot ? ui_alt_size(a, slot, q4) : NULL;
        if (f) {
            if (!a->buf) a->buf = hb_buffer_create();
            hb_buffer_clear_contents(a->buf);
            hb_buffer_add_utf8(a->buf, (const char *)(s+start), (int)(end-start), 0, (int)(end-start));
            hb_buffer_guess_segment_properties(a->buf);
            hb_shape(f->hb, a->buf, NULL, 0);
            unsigned count;
            const hb_glyph_info_t *info = hb_buffer_get_glyph_infos(a->buf, &count);
            if (count == 1 && info[0].codepoint) {
                return (UiSubstitute){slot, info[0].codepoint, end, (float)q4 * 0.25f};
            }
        }
    }
    if (!missing || (fallback && FT_Get_Char_Index(fallback, cp))) return none;
    unsigned slot = ui_alt_find(a, ft, cp, false);
    UiAltFace *f = slot ? ui_alt_size(a, slot, q4) : NULL;
    if (!f) return none;
    FT_UInt gid = FT_Get_Char_Index(f->face, cp);
    if (FT_Load_Glyph(f->face, gid, FT_LOAD_DEFAULT | FT_LOAD_TARGET_LIGHT)) return none;
    return (UiSubstitute){slot, gid, start + 1, (float)f->face->glyph->advance.x / 64.0f};
}
#endif
