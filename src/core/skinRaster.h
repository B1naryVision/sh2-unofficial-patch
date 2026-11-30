#pragma once
#include <cstdint>

// Pixel work behind the overlay skin: decoding the game's own UI images and
// compositing them, scaled, into a panel's 32-bit GDI bitmap. Pure C++ with no
// Windows dependency, so tests/skinTests.cpp runs it natively under ASan.
//
// Integer arithmetic only. The panels paint from inside the EndScene detour, a
// mid-function hook that may hold live x87 state, so nothing here may touch the
// FPU (the build checks the object for x87 instructions). The same holds for
// the decoder, which is stb_image with its float paths compiled out.
//
// See docs/features/ui-skin.md.

// A decoded image: premultiplied 0xAARRGGBB, rows top-down, stride == w.
// Premultiplied so bilinear filtering never bleeds the colour of a transparent
// pixel into its neighbours.
struct SkinImage {
    int w, h;
    uint32_t *px;
};

// A destination: the panel bitmap. `stride` is in pixels and negative for a
// bottom-up DIB (then `px` points at the top row). Drawing is clipped to the
// bitmap and to the clip rectangle.
struct SkinSurface {
    uint32_t *px;
    int w, h;
    int stride;
    int clipL, clipT, clipR, clipB;
};

enum {
    SKIN_FLIP_X = 1,
    SKIN_FLIP_Y = 2,
};

// A surface over `px` with the clip set to the whole bitmap.
SkinSurface skinSurface(uint32_t *px, int w, int h, int stride);

// Narrows the surface's clip to the rectangle (never widens it).
SkinSurface skinClip(const SkinSurface &s, int l, int t, int r, int b);

// Decodes a JPEG, PNG, TGA or BMP held in memory. False (and `out` empty) on
// anything malformed or larger than 4096 pixels a side.
bool skinDecode(const uint8_t *data, int len, SkinImage &out);

// A fully transparent image. False when the size is not positive or the
// allocation fails.
bool skinAlloc(SkinImage &img, int w, int h);

void skinFree(SkinImage &img);

// 1:1 copy of a source rectangle into an image, replacing what is there, with
// optional mirroring. Clipped to both images.
void skinCopy(
    SkinImage &dst, int dx, int dy, const SkinImage &src, int sx, int sy, int w, int h, int flags
);

// Builds a compact nine-slice source from a large one: the four corners as they
// are (`ml`/`mt`/`mr`/`mb` wide), and a `mid`-pixel sample from the middle of
// each edge and of the centre. Stretching a slice of a uniform edge looks the
// same as stretching the whole edge, at a fraction of the memory.
bool skinCompact9(SkinImage &out, const SkinImage &src, int ml, int mt, int mr, int mb, int mid);

// Fades a nine-slice source's border to transparent towards the inside, over
// `feather` pixels, so a frame drawn over a different fill blends into it
// instead of ending at a hard seam. Pixels in no border band become transparent.
void skinFeatherInner(SkinImage &img, int ml, int mt, int mr, int mb, int feather);

// Draws the source rectangle scaled to the destination rectangle, bilinear,
// composited over what is there. `opacity` is 0..256 (256 = as drawn).
void skinBlit(
    const SkinSurface &dst, int dx, int dy, int dw, int dh, const SkinImage &src, int sx, int sy,
    int sw, int sh, int flags, int opacity
);

// Nine-slice draw. Source margins `ml`..`mb`; on screen each margin is
// `marginPct` percent of its source size, shrunk proportionally when the
// rectangle is too small for both. `centre` false leaves the middle untouched.
void skinNineSlice(
    const SkinSurface &dst, int dx, int dy, int dw, int dh, const SkinImage &src, int ml, int mt,
    int mr, int mb, int marginPct, bool centre, int opacity
);

// Fills the rectangle with the image at `scalePct` percent of its size,
// mirroring alternate tiles so the repeats meet without a seam.
void skinTileMirror(
    const SkinSurface &dst, int dx, int dy, int dw, int dh, const SkinImage &src, int scalePct,
    int opacity
);

// Opaque fill, clipped. `rgb` is 0x00RRGGBB.
void skinFill(const SkinSurface &dst, int l, int t, int r, int b, uint32_t rgb);

// A colour laid over what is there at `opacity` (0..256), clipped: a tint that
// keeps the texture underneath visible.
void skinBlend(const SkinSurface &dst, int l, int t, int r, int b, uint32_t rgb, int opacity);
