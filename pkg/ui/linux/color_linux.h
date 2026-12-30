// Color glyphs carry negative UV width and texel (not normalized) coordinates.
// That lets us grow the atlas without invalidating already emitted instances.
#ifndef BLOOD_UI_COLOR_LINUX_H
#define BLOOD_UI_COLOR_LINUX_H

typedef struct {
    uint8_t *pixels;
    uint32_t dim, x, y, h, dirty0, dirty1;
} ColorAtlas;

static bool color_grow(ColorAtlas *a) {
    if (a->dim >= UI_ATLAS_DIM) return false;
    uint32_t dim = a->dim ? 2 * a->dim : 512u;
    uint8_t *rgba = calloc((size_t)dim * dim, 4);
    if (!rgba) return false;
    uint32_t used = a->y + a->h;
    for (uint32_t y = 0; y < used; y++) {
        memcpy(rgba + y*dim*4, a->pixels + y*a->dim*4, a->dim*4);
    }
    if (!a->dim) a->x = a->y = 1;
    free(a->pixels);
    a->pixels = rgba;
    a->dim = dim;
    a->dirty0 = 0;
    a->dirty1 = used;
    return true;
}

// FreeType returns premultiplied sRGB BGRA. Average the fixed-size strike
// over each destination texel, then store premultiplied *linear* RGBA.
static void color_resample(uint8_t *dst, uint32_t pitch, uint32_t w, uint32_t h, const FT_Bitmap *bm) {
    size_t stride = (size_t)llabs(bm->pitch);
    for (uint32_t y = 0; y < h; y++, dst += pitch) {
        uint32_t top = y * bm->rows / h, bottom = (y+1) * bm->rows / h;
        for (uint32_t x = 0; x < w; x++) {
            uint32_t left = x * bm->width / w, right = (x+1) * bm->width / w;
            uint64_t sum[4] = {0};
            for (uint32_t j = top; j < bottom; j++) {
                const uint8_t *p = bm->buffer + (bm->pitch >= 0 ? j : bm->rows-1-j)*stride + left*4;
                for (uint32_t i = left; i < right; i++, p += 4) {
                    for (int c = 0; c < 4; c++) sum[c] += p[c];
                }
            }
            uint32_t count = (right-left)*(bottom-top);
            uint8_t alpha = (uint8_t)((sum[3] + count/2) / count);
            for (int c = 0; c < 3; c++) {
                uint64_t v = sum[3] ? (sum[2-c]*255 + sum[3]/2)/sum[3] : 0;
                dst[4*x+c] = (uint8_t)(srgb_to_lin((uint8_t)(v < 255 ? v : 255)) * alpha + 0.5f);
            }
            dst[4*x+3] = alpha;
        }
    }
}

static bool color_pack(ColorAtlas *a, const FT_Bitmap *bm, uint32_t px, GlyphEntry *e) {
    uint32_t side = bm->width > bm->rows ? bm->width : bm->rows;
    uint32_t max_px = px < side ? px : side;
    uint32_t w = (bm->width*max_px + side/2)/side;
    uint32_t h = (bm->rows*max_px + side/2)/side;
    if (!w || !h || w > GLYPH_MAX_PX || h > GLYPH_MAX_PX) return true;
    for (;;) {
        if (a->x + w + 1 < a->dim && a->y + h + 1 < a->dim) break;
        if (w + 2 < a->dim && a->y + a->h + h + 2 < a->dim) {
            a->y += a->h + 1;
            a->x = 1;
            a->h = 0;
            break;
        }
        if (!color_grow(a)) return false;
    }
    color_resample(a->pixels + (a->y*a->dim + a->x)*4, a->dim*4, w, h, bm);
    if (a->y - 1 < a->dirty0) a->dirty0 = a->y - 1;
    if (a->y + h + 1 > a->dirty1) a->dirty1 = a->y + h + 1;
    e->color = true;
    e->x = (uint16_t)a->x; e->y = (uint16_t)a->y;
    e->w = (uint16_t)w; e->h = (uint16_t)h;
    a->x += w + 1;
    if (h > a->h) a->h = h;
    return true;
}
#endif
