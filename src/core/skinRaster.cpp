#include "skinRaster.h"
#include <cstdlib>
#include <cstring>

// stb_image, cut down to the four formats the game's ui folder uses. The HDR
// and linear-light paths are the only ones that use floating point, and both
// are compiled out; the JPEG decoder's colour constants fold at compile time.
// No stdio (the caller reads the file), no SIMD (the DLL targets plain i686),
// no thread-locals (MinGW would pull in emutls), and no asserts in the shipped
// build: a malformed file must fail the decode, never abort the game.
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#define STBI_ONLY_TGA
#define STBI_ONLY_BMP
#define STBI_NO_STDIO
#define STBI_NO_HDR
#define STBI_NO_LINEAR
#define STBI_NO_SIMD
#define STBI_NO_THREAD_LOCALS
#define STBI_NO_FAILURE_STRINGS
#define STBI_MAX_DIMENSIONS 4096
#define STBI_ASSERT(x) ((void)0)

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wunused-but-set-variable"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#pragma GCC diagnostic ignored "-Wimplicit-fallthrough"
#pragma GCC diagnostic ignored "-Wtype-limits"
#pragma GCC diagnostic ignored "-Wshift-negative-value"
#pragma GCC diagnostic ignored "-Wunused-value"
#include "../third_party/stb_image.h"
#pragma GCC diagnostic pop

// ── pixel arithmetic ────────────────────────────────────────────────────────────
// Two channels per 32-bit multiply: each 16-bit lane holds a byte times at most
// 256, so no lane carries into its neighbour.
static inline uint32_t lerpPx(uint32_t a, uint32_t b, uint32_t f) {
    uint32_t inv = 256 - f;
    uint32_t rb = ((a & 0x00FF00FFu) * inv + (b & 0x00FF00FFu) * f) >> 8;
    uint32_t ag = (((a >> 8) & 0x00FF00FFu) * inv + ((b >> 8) & 0x00FF00FFu) * f) >> 8;

    return (rb & 0x00FF00FFu) | ((ag & 0x00FF00FFu) << 8);
}

static inline uint32_t scalePx(uint32_t p, uint32_t f) { return lerpPx(0, p, f); }

// Premultiplied source over destination. The `sa >> 7` makes an opaque source
// replace the destination exactly rather than leave 1/256 of it behind.
static inline uint32_t overPx(uint32_t d, uint32_t s) {
    uint32_t sa = s >> 24;

    if (sa == 0) {
        return d;
    }

    if (sa == 255) {
        return s;
    }

    return s + scalePx(d, 256 - sa - (sa >> 7));
}

static int clampInt(int v, int lo, int hi) {
    if (v < lo) {
        return lo;
    }

    if (v > hi) {
        return hi;
    }

    return v;
}

static int minInt(int a, int b) { return a < b ? a : b; }

static int maxInt(int a, int b) { return a > b ? a : b; }

// ── surfaces ────────────────────────────────────────────────────────────────────
SkinSurface skinSurface(uint32_t *px, int w, int h, int stride) {
    SkinSurface s;

    s.px = px;
    s.w = w;
    s.h = h;
    s.stride = stride;
    s.clipL = 0;
    s.clipT = 0;
    s.clipR = w;
    s.clipB = h;
    return s;
}

SkinSurface skinClip(const SkinSurface &s, int l, int t, int r, int b) {
    SkinSurface c = s;

    c.clipL = maxInt(s.clipL, l);
    c.clipT = maxInt(s.clipT, t);
    c.clipR = minInt(s.clipR, r);
    c.clipB = minInt(s.clipB, b);
    return c;
}

static uint32_t *rowOf(const SkinSurface &s, int y) { return s.px + (intptr_t)y * s.stride; }

// ── images ──────────────────────────────────────────────────────────────────────
bool skinAlloc(SkinImage &img, int w, int h) {
    img.w = 0;
    img.h = 0;
    img.px = nullptr;

    if (w <= 0 || h <= 0 || w > 4096 || h > 4096) {
        return false;
    }

    img.px = (uint32_t *)calloc((size_t)w * (size_t)h, sizeof(uint32_t));

    if (!img.px) {
        return false;
    }

    img.w = w;
    img.h = h;
    return true;
}

void skinFree(SkinImage &img) {
    free(img.px);
    img.px = nullptr;
    img.w = 0;
    img.h = 0;
}

bool skinDecode(const uint8_t *data, int len, SkinImage &out) {
    out.w = 0;
    out.h = 0;
    out.px = nullptr;

    if (!data || len <= 0) {
        return false;
    }

    int w = 0;
    int h = 0;
    int channels = 0;
    unsigned char *rgba = stbi_load_from_memory(data, len, &w, &h, &channels, 4);

    if (!rgba) {
        return false;
    }

    if (!skinAlloc(out, w, h)) {
        stbi_image_free(rgba);
        return false;
    }

    for (int i = 0; i < w * h; ++i) {
        uint32_t r = rgba[i * 4 + 0];
        uint32_t g = rgba[i * 4 + 1];
        uint32_t b = rgba[i * 4 + 2];
        uint32_t a = rgba[i * 4 + 3];

        r = (r * a + 127) / 255;
        g = (g * a + 127) / 255;
        b = (b * a + 127) / 255;
        out.px[i] = (a << 24) | (r << 16) | (g << 8) | b;
    }

    stbi_image_free(rgba);
    return true;
}

void skinCopy(
    SkinImage &dst, int dx, int dy, const SkinImage &src, int sx, int sy, int w, int h, int flags
) {
    if (!dst.px || !src.px) {
        return;
    }

    for (int j = 0; j < h; ++j) {
        int ty = dy + j;
        int fy = sy + j;

        if (flags & SKIN_FLIP_Y) {
            fy = sy + h - 1 - j;
        }

        if (ty < 0 || ty >= dst.h || fy < 0 || fy >= src.h) {
            continue;
        }

        for (int i = 0; i < w; ++i) {
            int tx = dx + i;
            int fx = sx + i;

            if (flags & SKIN_FLIP_X) {
                fx = sx + w - 1 - i;
            }

            if (tx < 0 || tx >= dst.w || fx < 0 || fx >= src.w) {
                continue;
            }

            dst.px[ty * dst.w + tx] = src.px[fy * src.w + fx];
        }
    }
}

bool skinCompact9(SkinImage &out, const SkinImage &src, int ml, int mt, int mr, int mb, int mid) {
    out.w = 0;
    out.h = 0;
    out.px = nullptr;

    if (!src.px || ml < 0 || mt < 0 || mr < 0 || mb < 0 || mid <= 0) {
        return false;
    }

    if (ml + mid + mr > src.w || mt + mid + mb > src.h) {
        return false;
    }

    if (!skinAlloc(out, ml + mid + mr, mt + mid + mb)) {
        return false;
    }

    int cx = ml + (src.w - ml - mr - mid) / 2;
    int cy = mt + (src.h - mt - mb - mid) / 2;
    int ox = ml + mid; // where the right column starts in `out`
    int oy = mt + mid;

    skinCopy(out, 0, 0, src, 0, 0, ml, mt, 0);
    skinCopy(out, ml, 0, src, cx, 0, mid, mt, 0);
    skinCopy(out, ox, 0, src, src.w - mr, 0, mr, mt, 0);

    skinCopy(out, 0, mt, src, 0, cy, ml, mid, 0);
    skinCopy(out, ml, mt, src, cx, cy, mid, mid, 0);
    skinCopy(out, ox, mt, src, src.w - mr, cy, mr, mid, 0);

    skinCopy(out, 0, oy, src, 0, src.h - mb, ml, mb, 0);
    skinCopy(out, ml, oy, src, cx, src.h - mb, mid, mb, 0);
    skinCopy(out, ox, oy, src, src.w - mr, src.h - mb, mr, mb, 0);
    return true;
}

// How far into a border band a coordinate lies, measured from the band's inner
// edge (1 = the innermost pixel), or 0 outside both bands.
static int bandDepth(int v, int lo, int hi, int size) {
    if (v < lo) {
        return lo - v;
    }

    if (v >= size - hi) {
        return v - (size - hi) + 1;
    }

    return 0;
}

static int ramp(int depth, int feather) {
    if (depth <= 0) {
        return 0;
    }

    if (depth >= feather) {
        return 256;
    }

    return depth * 256 / feather;
}

void skinFeatherInner(SkinImage &img, int ml, int mt, int mr, int mb, int feather) {
    if (!img.px || feather <= 0) {
        return;
    }

    for (int y = 0; y < img.h; ++y) {
        int fy = ramp(bandDepth(y, mt, mb, img.h), feather);

        for (int x = 0; x < img.w; ++x) {
            int fx = ramp(bandDepth(x, ml, mr, img.w), feather);
            int f = maxInt(fx, fy);

            img.px[y * img.w + x] = scalePx(img.px[y * img.w + x], (uint32_t)f);
        }
    }
}

// ── drawing ─────────────────────────────────────────────────────────────────────
// 16.16 position of a destination pixel's centre in source space, clamped to
// the source so upscaled edges hold their outermost texel.
static int sourcePos(int i, int64_t step, int size) {
    int64_t pos = (int64_t)i * step + step / 2 - 32768;
    int64_t last = (int64_t)(size - 1) << 16;

    if (pos < 0) {
        pos = 0;
    }

    if (pos > last) {
        pos = last;
    }

    return (int)pos;
}

void skinBlit(
    const SkinSurface &dst, int dx, int dy, int dw, int dh, const SkinImage &src, int sx, int sy,
    int sw, int sh, int flags, int opacity
) {
    if (!dst.px || !src.px || dw <= 0 || dh <= 0 || sw <= 0 || sh <= 0 || opacity <= 0) {
        return;
    }

    if (sx < 0 || sy < 0 || sx + sw > src.w || sy + sh > src.h) {
        return;
    }

    opacity = minInt(opacity, 256);

    int x0 = maxInt(maxInt(dx, dst.clipL), 0);
    int y0 = maxInt(maxInt(dy, dst.clipT), 0);
    int x1 = minInt(minInt(dx + dw, dst.clipR), dst.w);
    int y1 = minInt(minInt(dy + dh, dst.clipB), dst.h);

    if (x0 >= x1 || y0 >= y1) {
        return;
    }

    int64_t stepX = ((int64_t)sw << 16) / dw;
    int64_t stepY = ((int64_t)sh << 16) / dh;

    for (int y = y0; y < y1; ++y) {
        int v = sourcePos(y - dy, stepY, sh);
        int r0 = v >> 16;
        int r1 = minInt(r0 + 1, sh - 1);
        uint32_t fy = (uint32_t)((v >> 8) & 255);

        if (flags & SKIN_FLIP_Y) {
            r0 = sh - 1 - r0;
            r1 = sh - 1 - r1;
        }

        const uint32_t *row0 = src.px + (sy + r0) * src.w + sx;
        const uint32_t *row1 = src.px + (sy + r1) * src.w + sx;
        uint32_t *out = rowOf(dst, y);

        for (int x = x0; x < x1; ++x) {
            int u = sourcePos(x - dx, stepX, sw);
            int c0 = u >> 16;
            int c1 = minInt(c0 + 1, sw - 1);
            uint32_t fx = (uint32_t)((u >> 8) & 255);

            if (flags & SKIN_FLIP_X) {
                c0 = sw - 1 - c0;
                c1 = sw - 1 - c1;
            }

            uint32_t top = lerpPx(row0[c0], row0[c1], fx);
            uint32_t bottom = lerpPx(row1[c0], row1[c1], fx);
            uint32_t s = lerpPx(top, bottom, fy);

            if (opacity < 256) {
                s = scalePx(s, (uint32_t)opacity);
            }

            out[x] = overPx(out[x], s);
        }
    }
}

// Splits `size` destination pixels into the two margins and the middle.
static void splitAxis(int size, int lo, int hi, int pct, int &dLo, int &dHi) {
    dLo = lo * pct / 100;
    dHi = hi * pct / 100;

    if (dLo + dHi > size) {
        if (lo + hi <= 0) {
            dLo = 0;
            dHi = 0;
            return;
        }

        dLo = size * lo / (lo + hi);
        dHi = size - dLo;
    }
}

void skinNineSlice(
    const SkinSurface &dst, int dx, int dy, int dw, int dh, const SkinImage &src, int ml, int mt,
    int mr, int mb, int marginPct, bool centre, int opacity
) {
    if (!src.px || dw <= 0 || dh <= 0) {
        return;
    }

    ml = clampInt(ml, 0, src.w);
    mr = clampInt(mr, 0, src.w - ml);
    mt = clampInt(mt, 0, src.h);
    mb = clampInt(mb, 0, src.h - mt);

    int dl = 0;
    int dr = 0;
    int dt = 0;
    int db = 0;

    splitAxis(dw, ml, mr, marginPct, dl, dr);
    splitAxis(dh, mt, mb, marginPct, dt, db);

    const int srcX[3] = {0, ml, src.w - mr};
    const int srcW[3] = {ml, src.w - ml - mr, mr};
    const int srcY[3] = {0, mt, src.h - mb};
    const int srcH[3] = {mt, src.h - mt - mb, mb};
    const int dstX[3] = {dx, dx + dl, dx + dw - dr};
    const int dstW[3] = {dl, dw - dl - dr, dr};
    const int dstY[3] = {dy, dy + dt, dy + dh - db};
    const int dstH[3] = {dt, dh - dt - db, db};

    for (int row = 0; row < 3; ++row) {
        for (int col = 0; col < 3; ++col) {
            if (!centre && row == 1 && col == 1) {
                continue;
            }

            skinBlit(
                dst, dstX[col], dstY[row], dstW[col], dstH[row], src, srcX[col], srcY[row],
                srcW[col], srcH[row], 0, opacity
            );
        }
    }
}

void skinTileMirror(
    const SkinSurface &dst, int dx, int dy, int dw, int dh, const SkinImage &src, int scalePct,
    int opacity
) {
    if (!src.px || dw <= 0 || dh <= 0 || scalePct <= 0) {
        return;
    }

    int tw = maxInt(1, src.w * scalePct / 100);
    int th = maxInt(1, src.h * scalePct / 100);
    SkinSurface clipped = skinClip(dst, dx, dy, dx + dw, dy + dh);
    int iy = 0;

    for (int ty = dy; ty < dy + dh; ty += th) {
        int ix = 0;

        for (int tx = dx; tx < dx + dw; tx += tw) {
            int flags = 0;

            if (ix & 1) {
                flags |= SKIN_FLIP_X;
            }

            if (iy & 1) {
                flags |= SKIN_FLIP_Y;
            }

            skinBlit(clipped, tx, ty, tw, th, src, 0, 0, src.w, src.h, flags, opacity);
            ++ix;
        }

        ++iy;
    }
}

void skinFill(const SkinSurface &dst, int l, int t, int r, int b, uint32_t rgb) {
    if (!dst.px) {
        return;
    }

    int x0 = maxInt(maxInt(l, dst.clipL), 0);
    int y0 = maxInt(maxInt(t, dst.clipT), 0);
    int x1 = minInt(minInt(r, dst.clipR), dst.w);
    int y1 = minInt(minInt(b, dst.clipB), dst.h);
    uint32_t px = 0xFF000000u | (rgb & 0x00FFFFFFu);

    for (int y = y0; y < y1; ++y) {
        uint32_t *out = rowOf(dst, y);

        for (int x = x0; x < x1; ++x) {
            out[x] = px;
        }
    }
}

void skinBlend(const SkinSurface &dst, int l, int t, int r, int b, uint32_t rgb, int opacity) {
    if (!dst.px || opacity <= 0) {
        return;
    }

    opacity = minInt(opacity, 256);

    int x0 = maxInt(maxInt(l, dst.clipL), 0);
    int y0 = maxInt(maxInt(t, dst.clipT), 0);
    int x1 = minInt(minInt(r, dst.clipR), dst.w);
    int y1 = minInt(minInt(b, dst.clipB), dst.h);
    uint32_t px = scalePx(0xFF000000u | (rgb & 0x00FFFFFFu), (uint32_t)opacity);

    for (int y = y0; y < y1; ++y) {
        uint32_t *out = rowOf(dst, y);

        for (int x = x0; x < x1; ++x) {
            out[x] = overPx(out[x], px);
        }
    }
}
