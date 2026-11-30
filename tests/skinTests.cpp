// Host-side tests for the overlay skin's pixel code (src/core/skinRaster.cpp):
// decoding, scaled compositing, nine-slicing and clipping. Built natively with
// AddressSanitizer and UBSan by `make test`, so a blit that writes one pixel past
// its bitmap fails the run even when it would not crash.
//
// When the game is installed (SH2_DIR, or the default Steam path) it also
// decodes every file the skin cuts its art from and checks each is the size the
// crops were measured on.

#include "core/skinRaster.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

static int s_failures = 0;
static int s_checks = 0;

#define CHECK(cond)                                                                                \
    do {                                                                                           \
        ++s_checks;                                                                                \
                                                                                                   \
        if (!(cond)) {                                                                             \
            ++s_failures;                                                                          \
            std::printf("%s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #cond);                   \
        }                                                                                          \
    } while (0)

static uint32_t argb(uint32_t a, uint32_t r, uint32_t g, uint32_t b) {
    return (a << 24) | (r << 16) | (g << 8) | b;
}

// An uncompressed (type 2) or run-length (type 10) 32-bit TGA, top-down.
static std::vector<uint8_t> makeTga(int w, int h, const std::vector<uint32_t> &rgba, bool rle) {
    std::vector<uint8_t> f(18, 0);

    f[2] = rle ? 10 : 2;
    f[12] = (uint8_t)w;
    f[13] = (uint8_t)(w >> 8);
    f[14] = (uint8_t)h;
    f[15] = (uint8_t)(h >> 8);
    f[16] = 32;
    f[17] = 0x28; // 8 alpha bits, top-left origin

    for (int i = 0; i < w * h; ++i) {
        uint32_t p = rgba[i];

        if (rle) {
            f.push_back(0); // a raw packet of one pixel
        }

        f.push_back((uint8_t)(p >> 8)); // B
        f.push_back((uint8_t)(p >> 16)); // G
        f.push_back((uint8_t)(p >> 24)); // R
        f.push_back((uint8_t)p); // A
    }

    return f;
}

static SkinImage solid(int w, int h, uint32_t px) {
    SkinImage img;
    skinAlloc(img, w, h);

    for (int i = 0; i < w * h; ++i) {
        img.px[i] = px;
    }

    return img;
}

// ── decoding ────────────────────────────────────────────────────────────────

static void testDecode() {
    // RGBA in, premultiplied ARGB out.
    std::vector<uint32_t> rgba = {0xFF000080u, 0x00FF00FFu, 0x0000FF00u, 0xFFFFFFFFu};

    for (int rle = 0; rle < 2; ++rle) {
        std::vector<uint8_t> file = makeTga(2, 2, rgba, rle != 0);
        SkinImage img;

        CHECK(skinDecode(file.data(), (int)file.size(), img));
        CHECK(img.w == 2 && img.h == 2);

        if (img.px) {
            CHECK(img.px[0] == argb(0x80, 0x80, 0, 0)); // red at half alpha
            CHECK(img.px[1] == argb(0xFF, 0, 0xFF, 0));
            CHECK(img.px[2] == 0); // fully transparent: colour premultiplied away
            CHECK(img.px[3] == argb(0xFF, 0xFF, 0xFF, 0xFF));
        }

        skinFree(img);
    }

    // Garbage, truncated and empty inputs fail cleanly.
    std::vector<uint8_t> file = makeTga(2, 2, rgba, false);
    SkinImage img;
    uint8_t junk[64];

    memset(junk, 0x5a, sizeof(junk));
    CHECK(!skinDecode(junk, (int)sizeof(junk), img));
    CHECK(img.px == nullptr);
    CHECK(!skinDecode(file.data(), 20, img));
    CHECK(!skinDecode(nullptr, 0, img));
    CHECK(!skinDecode(file.data(), 0, img));
}

// ── blitting ────────────────────────────────────────────────────────────────

static void testBlitExact() {
    SkinImage src;
    skinAlloc(src, 3, 2);

    for (int i = 0; i < 6; ++i) {
        src.px[i] = argb(0xFF, (uint32_t)i * 40, 0, 0);
    }

    std::vector<uint32_t> buf(3 * 2, 0xFF000000u);
    SkinSurface s = skinSurface(buf.data(), 3, 2, 3);

    skinBlit(s, 0, 0, 3, 2, src, 0, 0, 3, 2, 0, 256);

    bool same = true;

    for (int i = 0; i < 6; ++i) {
        same = same && buf[i] == src.px[i];
    }

    CHECK(same); // 1:1 is an exact copy

    skinBlit(s, 0, 0, 3, 2, src, 0, 0, 3, 2, SKIN_FLIP_X | SKIN_FLIP_Y, 256);
    CHECK(buf[0] == src.px[5]);
    CHECK(buf[2] == src.px[3]);
    CHECK(buf[5] == src.px[0]);

    skinFree(src);
}

static void testComposite() {
    std::vector<uint32_t> buf(1, argb(0xFF, 200, 100, 50));
    SkinSurface s = skinSurface(buf.data(), 1, 1, 1);

    SkinImage clear = solid(1, 1, 0);
    skinBlit(s, 0, 0, 1, 1, clear, 0, 0, 1, 1, 0, 256);
    CHECK(buf[0] == argb(0xFF, 200, 100, 50)); // transparent leaves it alone

    SkinImage opaque = solid(1, 1, argb(0xFF, 10, 20, 30));
    skinBlit(s, 0, 0, 1, 1, opaque, 0, 0, 1, 1, 0, 256);
    CHECK(buf[0] == argb(0xFF, 10, 20, 30)); // opaque replaces exactly

    // Half-alpha white (premultiplied 128) over black: ~mid grey.
    buf[0] = argb(0xFF, 0, 0, 0);
    SkinImage half = solid(1, 1, argb(0x80, 0x80, 0x80, 0x80));
    skinBlit(s, 0, 0, 1, 1, half, 0, 0, 1, 1, 0, 256);
    uint32_t r = (buf[0] >> 16) & 0xFF;
    CHECK(r >= 126 && r <= 130);

    // Opacity 0 draws nothing; half opacity of opaque white over black ~ grey.
    buf[0] = argb(0xFF, 0, 0, 0);
    SkinImage white = solid(1, 1, 0xFFFFFFFFu);
    skinBlit(s, 0, 0, 1, 1, white, 0, 0, 1, 1, 0, 0);
    CHECK(buf[0] == argb(0xFF, 0, 0, 0));
    skinBlit(s, 0, 0, 1, 1, white, 0, 0, 1, 1, 0, 128);
    r = (buf[0] >> 16) & 0xFF;
    CHECK(r >= 125 && r <= 130);

    skinFree(clear);
    skinFree(opaque);
    skinFree(half);
    skinFree(white);
}

// Every draw must stay inside the bitmap and the clip. The surface is the
// middle of a larger buffer whose border must survive untouched; ASan catches
// anything past the buffer itself.
static void testClipping() {
    const int W = 20;
    const int H = 12;
    const uint32_t SENTINEL = 0x12345678u;
    std::vector<uint32_t> buf((W + 4) * (H + 4), SENTINEL);
    SkinSurface s = skinSurface(buf.data() + 2 * (W + 4) + 2, W, H, W + 4);

    SkinImage img = solid(7, 5, 0xFFFFFFFFu);

    skinBlit(s, -50, -50, 200, 200, img, 0, 0, 7, 5, 0, 256);
    skinBlit(s, W - 3, H - 3, 40, 40, img, 0, 0, 7, 5, 0, 256);
    skinBlit(s, -3, 4, 1, 1, img, 0, 0, 7, 5, 0, 256); // wholly outside
    skinNineSlice(s, -5, -5, W + 10, H + 10, img, 3, 2, 3, 2, 400, true, 256);
    skinTileMirror(s, -9, -9, W + 30, H + 30, img, 37, 256);
    skinFill(s, -100, -100, 100, 100, 0x00FF00u);

    bool borderIntact = true;

    for (int y = 0; y < H + 4; ++y) {
        for (int x = 0; x < W + 4; ++x) {
            bool inside = x >= 2 && x < W + 2 && y >= 2 && y < H + 2;

            if (!inside && buf[y * (W + 4) + x] != SENTINEL) {
                borderIntact = false;
            }
        }
    }

    CHECK(borderIntact);

    // A clip rectangle narrows drawing further.
    std::fill(buf.begin(), buf.end(), 0u);
    SkinSurface c = skinClip(s, 5, 3, 8, 6);
    skinFill(c, 0, 0, W, H, 0xFFFFFFu);
    int painted = 0;

    for (uint32_t p : buf) {
        painted += p != 0;
    }

    CHECK(painted == 3 * 3);

    // A blend tints without replacing, and stays clipped too.
    std::fill(buf.begin(), buf.end(), 0u);
    skinFill(s, 0, 0, W, H, 0x000000u);
    skinBlend(c, -10, -10, 100, 100, 0xFFFFFFu, 64);
    uint32_t tinted = buf[(2 + 4) * (W + 4) + 2 + 6];
    uint32_t outside = buf[(2 + 0) * (W + 4) + 2 + 0];
    CHECK(((tinted >> 16) & 0xFF) >= 60 && ((tinted >> 16) & 0xFF) <= 68);
    CHECK(outside == 0xFF000000u);

    // Source rectangles outside the image are refused, not read.
    skinBlit(s, 0, 0, 4, 4, img, 5, 0, 7, 5, 0, 256);
    skinBlit(s, 0, 0, 4, 4, img, -1, 0, 2, 2, 0, 256);

    skinFree(img);
}

// A bottom-up DIB: negative stride, `px` at the top row (the buffer's end).
static void testBottomUp() {
    std::vector<uint32_t> buf(4 * 3, 0);
    SkinSurface s = skinSurface(buf.data() + 2 * 4, 4, 3, -4);

    skinFill(s, 0, 0, 4, 1, 0xABCDEFu); // top row
    CHECK(buf[2 * 4] == 0xFFABCDEFu);
    CHECK(buf[0] == 0);
}

static void testScaling() {
    // Extreme ratios and one-pixel targets must neither crash nor read outside.
    SkinImage img = solid(300, 2, 0xFF808080u);
    std::vector<uint32_t> buf(64 * 64, 0);
    SkinSurface s = skinSurface(buf.data(), 64, 64, 64);

    skinBlit(s, 0, 0, 1, 1, img, 0, 0, 300, 2, 0, 256);
    skinBlit(s, 0, 0, 64, 64, img, 299, 1, 1, 1, 0, 256);
    skinBlit(s, 0, 0, 64, 64, img, 0, 0, 300, 2, SKIN_FLIP_X, 256);
    CHECK(buf[63 * 64 + 63] == 0xFF808080u); // a uniform image stays uniform

    // Bilinear upscaling of a two-pixel gradient interpolates between them.
    SkinImage ramp;
    skinAlloc(ramp, 2, 1);
    ramp.px[0] = argb(0xFF, 0, 0, 0);
    ramp.px[1] = argb(0xFF, 200, 0, 0);
    skinBlit(s, 0, 0, 8, 1, ramp, 0, 0, 2, 1, 0, 256);
    uint32_t first = (buf[0] >> 16) & 0xFF;
    uint32_t middle = (buf[4] >> 16) & 0xFF;
    uint32_t last = (buf[7] >> 16) & 0xFF;
    CHECK(first == 0); // edges hold their texel
    CHECK(last >= 198);
    CHECK(middle > 60 && middle < 140);

    skinFree(img);
    skinFree(ramp);
}

// ── nine-slice and friends ─────────────────────────────────────────────────

static void testNineSlice() {
    // 6x6 source: 2-pixel corners each a distinct colour, edges and centre grey.
    SkinImage src = solid(6, 6, 0xFF404040u);
    const uint32_t TL = 0xFFFF0000u, TR = 0xFF00FF00u, BL = 0xFF0000FFu, BR = 0xFFFFFF00u;

    for (int y = 0; y < 2; ++y) {
        for (int x = 0; x < 2; ++x) {
            src.px[y * 6 + x] = TL;
            src.px[y * 6 + x + 4] = TR;
            src.px[(y + 4) * 6 + x] = BL;
            src.px[(y + 4) * 6 + x + 4] = BR;
        }
    }

    std::vector<uint32_t> buf(40 * 30, 0);
    SkinSurface s = skinSurface(buf.data(), 40, 30, 40);

    skinNineSlice(s, 0, 0, 40, 30, src, 2, 2, 2, 2, 100, true, 256);
    CHECK(buf[0] == TL && buf[1 * 40 + 1] == TL); // corners stay 1:1 at 100%
    CHECK(buf[39] == TR && buf[29 * 40] == BL && buf[29 * 40 + 39] == BR);
    CHECK(buf[2 * 40 + 2] == 0xFF404040u); // just inside the corner
    CHECK(buf[15 * 40 + 20] == 0xFF404040u); // centre

    // Without the centre, the middle is left alone.
    std::fill(buf.begin(), buf.end(), 0u);
    skinNineSlice(s, 0, 0, 40, 30, src, 2, 2, 2, 2, 100, false, 256);
    CHECK(buf[15 * 40 + 20] == 0);
    CHECK(buf[0] == TL);

    // Too small for both margins: they shrink and still cover the rectangle.
    std::fill(buf.begin(), buf.end(), 0u);
    skinNineSlice(s, 0, 0, 3, 3, src, 2, 2, 2, 2, 300, true, 256);
    CHECK(buf[0] != 0 && buf[2] != 0 && buf[2 * 40 + 2] != 0);
    CHECK(buf[3] == 0 && buf[3 * 40] == 0);

    skinFree(src);
}

static void testTileMirror() {
    SkinImage src;
    skinAlloc(src, 4, 1);

    for (int i = 0; i < 4; ++i) {
        src.px[i] = argb(0xFF, (uint32_t)i * 60, 0, 0);
    }

    std::vector<uint32_t> buf(12, 0);
    SkinSurface s = skinSurface(buf.data(), 12, 1, 12);

    skinTileMirror(s, 0, 0, 12, 1, src, 100, 256);
    CHECK(buf[3] == src.px[3]);
    CHECK(buf[4] == src.px[3]); // the second tile is mirrored, so they meet
    CHECK(buf[7] == src.px[0]);
    CHECK(buf[8] == src.px[0]);
    CHECK(buf[11] == src.px[3]);

    skinFree(src);
}

static void testFeather() {
    SkinImage img = solid(10, 10, 0xFFFFFFFFu);

    skinFeatherInner(img, 3, 3, 3, 3, 3);
    CHECK(img.px[0] == 0xFFFFFFFFu); // outer corner untouched
    CHECK(img.px[5 * 10 + 0] == 0xFFFFFFFFu); // outer edge of the left band
    CHECK((img.px[5 * 10 + 2] >> 24) < 0x60); // innermost pixel of the band
    CHECK(img.px[5 * 10 + 5] == 0); // centre is in no band
    CHECK((img.px[2 * 10 + 5] >> 24) < 0x60); // top band, inner edge

    skinFree(img);
}

static void testCompact9() {
    SkinImage src = solid(50, 40, 0xFF101010u);
    src.px[0] = 0xFFFF0000u;
    src.px[49] = 0xFF00FF00u;
    src.px[39 * 50 + 49] = 0xFF0000FFu;

    SkinImage out;
    CHECK(skinCompact9(out, src, 5, 4, 6, 7, 10));
    CHECK(out.w == 5 + 10 + 6 && out.h == 4 + 10 + 7);

    if (out.px) {
        CHECK(out.px[0] == 0xFFFF0000u);
        CHECK(out.px[out.w - 1] == 0xFF00FF00u);
        CHECK(out.px[out.w * out.h - 1] == 0xFF0000FFu);
    }

    skinFree(out);
    CHECK(!skinCompact9(out, src, 20, 4, 20, 4, 20)); // wider than the source
    CHECK(out.px == nullptr);
    skinFree(src);
}

// ── the game's own files ────────────────────────────────────────────────────

struct GameFile {
    const char *path;
    int w, h;
};

static const GameFile GAME_FILES[] = {
    {"ui/settings/background_game.jpg", 1024, 768},
    {"ui/ingame_menus/menu_loadsave_middle.tga", 585, 372},
    {"ui/ingame_menus/loadsave.jpg", 768, 512},
    {"ui/ingame_menus/header.bmp", 577, 51},
    {"ui/ingame_menus/column_title.bmp", 319, 28},
    {"ui/settings/slider_bar_horizontal.tga", 387, 23},
    {"ui/ingame_menus/menu_loadsave_button_off.tga", 253, 55},
    {"ui/ingame_menus/menu_loadsave_button_on.tga", 253, 55},
    {"ui/ingame_menus/menu_loadsave_button_disabled.tga", 253, 55},
    {"ui/settings/toggle_on.bmp", 34, 35},
    {"ui/settings/toggle_off.bmp", 34, 35},
    {"ui/settings/toggle_blank.bmp", 34, 35},
    {"ui/settings/toggle_blank_highlight.bmp", 34, 35},
    {"ui/settings/scroller_leftarrow.bmp", 35, 35},
    {"ui/settings/scroller_rightarrow.bmp", 34, 35},
    {"ui/settings/slider_horizontal.bmp", 51, 16},
    {"ui/general/help_spacer.png", 562, 55},
};

static bool readAll(const std::string &path, std::vector<uint8_t> &out) {
    FILE *f = std::fopen(path.c_str(), "rb");

    if (!f) {
        return false;
    }

    uint8_t chunk[65536];
    size_t n = 0;

    while ((n = std::fread(chunk, 1, sizeof(chunk), f)) > 0) {
        out.insert(out.end(), chunk, chunk + n);
    }

    std::fclose(f);
    return true;
}

static void testGameFiles() {
    const char *dir = std::getenv("SH2_DIR");
    std::string base = dir ? dir : "/mnt/c/Games/Steam/steamapps/common/Stronghold 2";
    std::vector<uint8_t> probe;

    if (!readAll(base + "/ui/settings/toggle_on.bmp", probe)) {
        std::printf("skin: game files not found under %s, skipped\n", base.c_str());
        return;
    }

    for (const GameFile &g : GAME_FILES) {
        std::vector<uint8_t> data;
        SkinImage img;

        bool read = readAll(base + "/" + g.path, data);
        bool decoded = read && skinDecode(data.data(), (int)data.size(), img);
        bool sized = decoded && img.w == g.w && img.h == g.h;

        if (!sized) {
            std::printf("skin: %s read=%d decoded=%d %dx%d\n", g.path, read, decoded, img.w, img.h);
        }

        CHECK(sized);
        skinFree(img);
    }
}

int main() {
    testDecode();
    testBlitExact();
    testComposite();
    testClipping();
    testBottomUp();
    testScaling();
    testNineSlice();
    testTileMirror();
    testFeather();
    testCompact9();
    testGameFiles();

    std::printf("skin: %d checks, %d failures\n", s_checks, s_failures);
    return s_failures ? 1 : 0;
}
