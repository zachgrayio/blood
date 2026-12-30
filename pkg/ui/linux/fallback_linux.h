// Shared by the render thread and the independent, locked width oracle. Each owns
// its own FT/HB objects. A cached shape stores a stable slot, never an FT pointer.
#ifndef BLOOD_UI_FALLBACK_LINUX_H
#define BLOOD_UI_FALLBACK_LINUX_H

#include "fc_linux.h"
#include "../ui_ime.h"
#include <hb-ft.h>

#include FT_TRUETYPE_TABLES_H

#define UI_ALT_LIMIT 16u
#define UI_TEXT_CASCADES 4u

typedef struct {
    FT_Face face;
    hb_font_t *hb;
    FcPattern *pattern;
    uint32_t size_q4;
} UiAltFace;

typedef struct {
    FcFontSet *fonts;
    FcCharSet *coverage;
    FcChar8 *family;
    int weight, slant;
    bool mono;
} UiCascade;

typedef struct {
    UiAltFace faces[UI_ALT_LIMIT];
    hb_buffer_t *buf;
    UiCascade emoji, text[UI_TEXT_CASCADES];
    unsigned used, next_text;
} UiFallback;

static inline void ui_cascade_drop(UiCascade *c) {
    if (c->fonts) FcFontSetDestroy(c->fonts);
    if (c->coverage) FcCharSetDestroy(c->coverage);
    if (c->family) FcStrFree(c->family);
    *c = (UiCascade){0};
}

static inline void ui_fallback_drop(UiFallback *a) {
    for (unsigned i = 0; i < a->used; i++) {
        hb_font_destroy(a->faces[i].hb);
        FT_Done_Face(a->faces[i].face);
        FcPatternDestroy(a->faces[i].pattern);
    }
    if (a->buf) hb_buffer_destroy(a->buf);
    ui_cascade_drop(&a->emoji);
    for (unsigned i = 0; i < UI_TEXT_CASCADES; i++) ui_cascade_drop(&a->text[i]);
    *a = (UiFallback){0};
}

// Sort once per primary style, independently of pixel size. A NULL primary
// requests the user's emoji family. Filter before merging coverage so a glyph
// found only in a color font doesn't cause a scan of every monochrome face.
static inline UiCascade *ui_cascade(UiFallback *a, FT_Face primary) {
    UiCascade *c = &a->emoji;
    const char *family = "emoji";
    bool mono = false;
    int weight = FC_WEIGHT_REGULAR, slant = FC_SLANT_ROMAN;
    if (primary) {
        mono = FT_IS_FIXED_WIDTH(primary) != 0;
        family = primary->family_name ? primary->family_name : (mono ? "monospace" : "sans-serif");
        if (primary->style_flags & FT_STYLE_FLAG_ITALIC) slant = FC_SLANT_ITALIC;
        const TT_OS2 *os = FT_Get_Sfnt_Table(primary, FT_SFNT_OS2);
        if (os && os->usWeightClass >= 1 && os->usWeightClass <= 1000) weight = FcWeightFromOpenType(os->usWeightClass);
        else if (primary->style_flags & FT_STYLE_FLAG_BOLD) weight = FC_WEIGHT_BOLD;
        for (unsigned i = 0; i < UI_TEXT_CASCADES; i++) {
            c = &a->text[i];
            if (c->fonts && c->mono == mono && c->weight == weight && c->slant == slant &&
                !strcmp((const char *)c->family, family)) return c;
        }
        c = &a->text[a->next_text++ % UI_TEXT_CASCADES];
        ui_cascade_drop(c);
    } else if (c->fonts) return c;

    FcPattern *p = FcPatternBuild(NULL, FC_FAMILY, FcTypeString, family,
        FC_WEIGHT, FcTypeInteger, weight, FC_SLANT, FcTypeInteger, slant, NULL);
    if (!p) return NULL;
    if (mono) {
        FcPatternAddString(p, FC_FAMILY, (const FcChar8 *)"monospace");
        FcPatternAddInteger(p, FC_SPACING, FC_MONO);
    }
    FcConfigSubstitute(NULL, p, FcMatchPattern);
    FcDefaultSubstitute(p);
    FcResult result;
    FcFontSet *sorted = FcFontSort(NULL, p, FcFalse, NULL, &result);
    FcPatternDestroy(p);
    if (!sorted) return NULL;
    c->family = FcStrCopy((const FcChar8 *)family);
    c->mono = mono; c->weight = weight; c->slant = slant;
    c->fonts = FcFontSetCreate();
    c->coverage = FcCharSetCreate();
    bool ok = c->fonts && c->coverage && c->family;
    for (int i = 0; ok && i < sorted->nfont; i++) {
        FcPattern *item = sorted->fonts[i];
        FcCharSet *cs = NULL;
        FcBool color = FcFalse;
        FcPatternGetBool(item, FC_COLOR, 0, &color);
        if ((color != FcFalse) != (primary == NULL) || FcPatternGetCharSet(item, FC_CHARSET, 0, &cs) != FcResultMatch) continue;
        FcBool changed;
        ok = FcCharSetMerge(c->coverage, cs, &changed) && FcFontSetAdd(c->fonts, item);
        if (ok) FcPatternReference(item);
    }
    FcFontSetDestroy(sorted);
    if (!ok) { ui_cascade_drop(c); return NULL; }
    return c;
}

// Always follow the requested cascade's priority, not the order in which
// unrelated styles happened to load their faces. Slots outlive sort results.
static inline unsigned ui_alt_find(UiFallback *a, FT_Library ft, uint32_t cp, FT_Face primary) {
    UiCascade *c = ui_cascade(a, primary);
    if (!c || !FcCharSetHasChar(c->coverage, cp)) return 0;
    for (int i = 0; i < c->fonts->nfont; i++) {
        FcPattern *p = c->fonts->fonts[i];
        FcCharSet *cs = NULL;
        if (FcPatternGetCharSet(p, FC_CHARSET, 0, &cs) != FcResultMatch || !FcCharSetHasChar(cs, cp)) continue;
        for (unsigned j = 0; j < a->used; j++) {
            if (a->faces[j].pattern == p || FcPatternEqual(a->faces[j].pattern, p)) return j + 1;
        }
        // Reserve a slot for color even after a long multilingual document.
        if (a->used >= UI_ALT_LIMIT - (primary ? 1u : 0u)) continue;
        char path[1024];
        int ix;
        FT_Face f;
        if (!ui_fc_copy_file(p, path, sizeof(path), &ix, NULL) || FT_New_Face(ft, path, ix, &f)) continue;
        if ((FT_HAS_COLOR(f) != 0) != (primary == NULL) || !FT_Get_Char_Index(f, cp) ||
            (!FT_IS_SCALABLE(f) && (primary || !FT_HAS_FIXED_SIZES(f)))) {
            FT_Done_Face(f);
            continue;
        }
        FcPatternReference(p);
        a->faces[a->used] = (UiAltFace){ .face = f, .hb = hb_ft_font_create_referenced(f), .pattern = p };
        return ++a->used;
    }
    return 0;
}

// Strike order is not guaranteed. Prefer downsampling from the smallest
// adequate y_ppem (26.6 units); upscale the largest only when unavoidable.
static inline int ui_bitmap_strike(FT_Face face, uint32_t q4) {
    FT_Pos requested = (FT_Pos)q4 * 16;
    int best = -1;
    FT_Pos height = 0;
    for (int i = 0; i < face->num_fixed_sizes; i++) {
        const FT_Bitmap_Size *strike = &face->available_sizes[i];
        FT_Pos px = strike->y_ppem > 0 ? strike->y_ppem : (FT_Pos)strike->height * 64;
        bool closer = height < requested ? px > height : (px >= requested && px < height);
        if (closer) {
            best = i;
            height = px;
        }
    }
    return best;
}

static inline UiAltFace *ui_alt_size(UiFallback *a, unsigned slot, uint32_t q4) {
    UiAltFace *f = &a->faces[slot - 1];
    if (f->size_q4 != q4) {
        if (FT_HAS_COLOR(f->face) && FT_HAS_FIXED_SIZES(f->face)) {
            int strike = ui_bitmap_strike(f->face, q4);
            if (strike < 0 || FT_Select_Size(f->face, strike)) return NULL;
        } else if (FT_Set_Char_Size(f->face, 0, (FT_F26Dot6)(q4 * 16u), 72, 72)) return NULL;
        hb_ft_font_changed(f->hb);
        f->size_q4 = q4;
    }
    return f;
}

static inline bool ui_in_ranges(uint32_t cp, const uint32_t ranges[][2], size_t hi) {
    size_t lo = 0;
    while (lo < hi) {
        size_t mid = (lo+hi)/2;
        if (cp < ranges[mid][0]) hi = mid;
        else if (cp > ranges[mid][1]) lo = mid+1;
        else return true;
    }
    return false;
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
    return ui_in_ranges(cp, ranges, sizeof(ranges)/sizeof(*ranges));
}

// Additional Unicode 18.0 Emoji scalars that default to text. Only check
// these on an actual sequence; ASCII keycaps are handled separately.
static inline bool ui_text_emoji(uint32_t cp) {
    static const uint32_t ranges[][2] = {
        {0xa9,0xa9}, {0xae,0xae}, {0x203c,0x203c}, {0x2049,0x2049}, {0x2122,0x2122},
        {0x2139,0x2139}, {0x2194,0x2199}, {0x21a9,0x21aa}, {0x2328,0x2328}, {0x23cf,0x23cf},
        {0x23ed,0x23ef}, {0x23f1,0x23f2}, {0x23f8,0x23fa}, {0x24c2,0x24c2}, {0x25aa,0x25ab},
        {0x25b6,0x25b6}, {0x25c0,0x25c0}, {0x25fb,0x25fc}, {0x2600,0x2604}, {0x260e,0x260e},
        {0x2611,0x2611}, {0x2618,0x2618}, {0x261d,0x261d}, {0x2620,0x2620}, {0x2622,0x2623},
        {0x2626,0x2626}, {0x262a,0x262a}, {0x262e,0x262f}, {0x2638,0x263a}, {0x2640,0x2640},
        {0x2642,0x2642}, {0x265f,0x2660}, {0x2663,0x2663}, {0x2665,0x2666}, {0x2668,0x2668},
        {0x267b,0x267b}, {0x267e,0x267e}, {0x2692,0x2692}, {0x2694,0x2697}, {0x2699,0x2699},
        {0x269b,0x269c}, {0x26a0,0x26a0}, {0x26a7,0x26a7}, {0x26b0,0x26b1}, {0x26c8,0x26c8},
        {0x26cf,0x26cf}, {0x26d1,0x26d1}, {0x26d3,0x26d3}, {0x26e9,0x26e9}, {0x26f0,0x26f1},
        {0x26f4,0x26f4}, {0x26f7,0x26f9}, {0x2702,0x2702}, {0x2708,0x2709}, {0x270c,0x270d},
        {0x270f,0x270f}, {0x2712,0x2712}, {0x2714,0x2714}, {0x2716,0x2716}, {0x271d,0x271d},
        {0x2721,0x2721}, {0x2733,0x2734}, {0x2744,0x2744}, {0x2747,0x2747}, {0x2763,0x2764},
        {0x27a1,0x27a1}, {0x2934,0x2935}, {0x2b05,0x2b07}, {0x3030,0x3030}, {0x303d,0x303d},
        {0x3297,0x3297}, {0x3299,0x3299}, {0x1f170,0x1f171}, {0x1f17e,0x1f17f}, {0x1f202,0x1f202},
        {0x1f237,0x1f237}, {0x1f321,0x1f321}, {0x1f324,0x1f32c}, {0x1f336,0x1f336}, {0x1f37d,0x1f37d},
        {0x1f396,0x1f397}, {0x1f399,0x1f39b}, {0x1f39e,0x1f39f}, {0x1f3cb,0x1f3ce}, {0x1f3d4,0x1f3df},
        {0x1f3f3,0x1f3f3}, {0x1f3f5,0x1f3f5}, {0x1f3f7,0x1f3f7}, {0x1f43f,0x1f43f}, {0x1f441,0x1f441},
        {0x1f4fd,0x1f4fd}, {0x1f549,0x1f54a}, {0x1f56f,0x1f570}, {0x1f573,0x1f579}, {0x1f587,0x1f587},
        {0x1f58a,0x1f58d}, {0x1f590,0x1f590}, {0x1f5a5,0x1f5a5}, {0x1f5a8,0x1f5a8}, {0x1f5b1,0x1f5b2},
        {0x1f5bc,0x1f5bc}, {0x1f5c2,0x1f5c4}, {0x1f5d1,0x1f5d3}, {0x1f5dc,0x1f5de}, {0x1f5e1,0x1f5e1},
        {0x1f5e3,0x1f5e3}, {0x1f5e8,0x1f5e8}, {0x1f5ef,0x1f5ef}, {0x1f5f3,0x1f5f3}, {0x1f5fa,0x1f5fa},
        {0x1f6cb,0x1f6cb}, {0x1f6cd,0x1f6cf}, {0x1f6e0,0x1f6e5}, {0x1f6e9,0x1f6e9}, {0x1f6f0,0x1f6f0},
        {0x1f6f3,0x1f6f3},
    };
    return ui_in_ranges(cp, ranges, sizeof(ranges)/sizeof(*ranges));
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
        if (c == 0x200d && len - end > 3) {
            uint32_t joined = ui_utf8_scalar_at(s, len, end + 3);
            if (!ui_default_emoji(joined) && !ui_text_emoji(joined)) break;
            end += 3;
            continue;
        }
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
    const uint8_t *s, uint32_t len, uint32_t start, bool missing, FT_Face primary, FT_Face fallback) {
    UiSubstitute none = {0};
    if (start >= len) return none;
    uint32_t cp = s[start], end = start;
    if (cp < 0x80) {
        // Do not replace a standalone digit (even with VS16) with a color
        // font's GSUB input glyph. Both keycap spellings require U+20E3.
        if (len - start < 4 || s[start+1] < 0xe0 ||
            (cp != '#' && cp != '*' && (cp < '0' || cp > '9'))) return none;
        uint32_t mark = start + 1;
        if (ui_utf8_scalar_at(s, len, mark) == 0xfe0f) mark += 3;
        if (ui_utf8_scalar_at(s, len, mark) != 0x20e3) return none;
        end = mark + 3;
    } else {
        cp = ui_utf8_scalar_at(s, len, start);
        if (cp == 0x200d || cp == 0xfe0e || cp == 0xfe0f) return none;
        uint32_t bytes = cp < 2048 ? 2u : cp < 65536 ? 3u : 4u;
        if (ui_default_emoji(cp)) end = ui_emoji_end(s, len, start);
        else if (len - start > bytes && ui_text_emoji(cp)) {
            uint32_t candidate = ui_emoji_end(s, len, start);
            if (candidate - start > bytes) end = candidate;
        }
    }
    if (end > start) {
        unsigned slot = ui_alt_find(a, ft, cp, NULL);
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
    unsigned slot = ui_alt_find(a, ft, cp, primary);
    UiAltFace *f = slot ? ui_alt_size(a, slot, q4) : NULL;
    if (!f) return none;
    FT_UInt gid = FT_Get_Char_Index(f->face, cp);
    if (FT_Load_Glyph(f->face, gid, FT_LOAD_DEFAULT | FT_LOAD_TARGET_LIGHT)) return none;
    return (UiSubstitute){slot, gid, start + 1, (float)f->face->glyph->advance.x / 64.0f};
}
#endif
