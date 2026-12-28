#include "kothRing.h"
#include "../core/exeBase.h"
#include "../core/overlayTheme.h"
#include "koth.h"
#include <cmath>
#include <cstring>
#include <d3d9.h>
#include <windows.h>

// See docs/features/king-of-the-hill.md.
static const uintptr_t SITE_RVA = 0x20050c; // the world draw, right after the siege target's circle
static const uintptr_t CLEAR_TEXTURE_RVA = 0x32e830; // renderer, thiscall()
static const uintptr_t DRAW_MARKER_RVA = 0x364560; // GlowWorm::GroundMarkers, see DrawMarkerFn
static const uintptr_t MARKERS_RVA = 0xd52200; // the GroundMarkers object
static const uintptr_t STOCK_DRAW_RVA = 0xbb08; // mov ecx, <markers>, in the stock siege circle
static const uintptr_t STOCK_DRAW_CALL_RVA = 0xbb30; // its call to DRAW_MARKER_RVA

static const int MARKERS_DEVICE = 0xc;

static const uint8_t PROLOGUE_CLEAR[6] = {0x8b, 0x81, 0x08, 0x02, 0x00, 0x00};
static const uint8_t PROLOGUE_DRAW[10] = {0x55, 0x8b, 0xec, 0x83, 0xec,
                                          0x60, 0x53, 0x56, 0x57, 0x8b};

// All in tiles.
static const float RADIUS = (float)KOTH_RADIUS / KOTH_TILE;
static const float LINE_HALF = 0.14f;
static const float GLOW = 1.1f; // fades out this far inside the line
static const float HALF_SIZE = RADIUS + 0.5f; // the empty rim keeps the line off the texture's edge

static const float LINE_ALPHA = 0.9f;
static const float GLOW_ALPHA = 0.3f;
static const UINT TEXTURE_SIZE = 512;

typedef int(__attribute__((thiscall)) * ClearTextureFn)(void *renderer);

// Lays the texture on the ground around (x, z); u and v say which point of it goes there.
typedef void(__attribute__((thiscall)) * DrawMarkerFn)(
    void *markers, IDirect3DTexture9 *texture, float x, float z, float halfSize, float degrees,
    float u, float v
);

static uintptr_t s_base = 0;
static IDirect3DTexture9 *s_texture = nullptr;
static IDirect3DDevice9 *s_device = nullptr; // the one s_texture was made on
static bool s_failed = false; // on s_device: do not try again every frame

// `texel` softens the line by one pixel, and keeps it visible in the small mip levels.
static float opacityAt(float distance, float texel) {
    const float line = (LINE_HALF + texel / 2 - fabsf(distance - RADIUS)) / texel;
    float opacity = 0;

    if (distance < RADIUS && distance > RADIUS - GLOW) {
        const float fade = 1 - (RADIUS - distance) / GLOW;
        opacity = GLOW_ALPHA * fade * fade;
    }

    if (line >= 1) {
        return LINE_ALPHA;
    }

    if (line > 0) {
        opacity += (LINE_ALPHA - opacity) * line;
    }

    return opacity;
}

static void paintRing(uint8_t *bits, int pitch, int size) {
    const COLORREF green = THEME_HILL_RING;
    const uint32_t colour = (uint32_t)GetRValue(green) << 16 | (uint32_t)GetGValue(green) << 8 |
                            (uint32_t)GetBValue(green);
    const float texel = 2 * HALF_SIZE / size;

    for (int y = 0; y < size; ++y) {
        uint32_t *row = (uint32_t *)(bits + y * pitch);
        const float dy = (y + 0.5f) * texel - HALF_SIZE;

        for (int x = 0; x < size; ++x) {
            const float dx = (x + 0.5f) * texel - HALF_SIZE;
            const float opacity = opacityAt(sqrtf(dx * dx + dy * dy), texel);

            row[x] = (uint32_t)(opacity * 255 + 0.5f) << 24 | colour;
        }
    }
}

static void dropTexture() {
    if (s_texture) {
        s_texture->Release();
        s_texture = nullptr;
    }

    s_device = nullptr;
    s_failed = false;
}

static bool makeTexture(IDirect3DDevice9 *device) {
    // Managed: survives a device reset.
    if (FAILED(device->CreateTexture(
            TEXTURE_SIZE, TEXTURE_SIZE, 0, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &s_texture, nullptr
        ))) {
        s_texture = nullptr;
        return false;
    }

    const DWORD levels = s_texture->GetLevelCount();

    for (DWORD level = 0; level < levels; ++level) {
        D3DLOCKED_RECT area = {};

        if (FAILED(s_texture->LockRect(level, &area, nullptr, 0))) {
            return false;
        }

        paintRing((uint8_t *)area.pBits, area.Pitch, (int)(TEXTURE_SIZE >> level));
        s_texture->UnlockRect(level);
    }

    return true;
}

static void drawRing() {
    int x = 0;
    int y = 0;

    if (!kothHillTile(&x, &y)) {
        dropTexture();
        return;
    }

    uint8_t *markers = (uint8_t *)(s_base + MARKERS_RVA);
    IDirect3DDevice9 *device = *(IDirect3DDevice9 **)(markers + MARKERS_DEVICE);

    if (device != s_device) {
        dropTexture();
        s_device = device;
        s_failed = device && !makeTexture(device);
    }

    if (!s_texture || s_failed) {
        return;
    }

    ((DrawMarkerFn)(s_base + DRAW_MARKER_RVA))(
        markers, s_texture, (x + 0.5f) * KOTH_TILE, (y + 0.5f) * KOTH_TILE, HALF_SIZE * KOTH_TILE,
        0, 0.5f, 0.5f
    );
}

// Stands in for the stock call that unbinds the last marker's texture.
static int __attribute__((thiscall)) clearTexture(void *renderer) {
    drawRing();
    return ((ClearTextureFn)(s_base + CLEAR_TEXTURE_RVA))(renderer);
}

static bool callsTo(uintptr_t site, uintptr_t target) {
    const uint8_t *code = (const uint8_t *)(s_base + site);
    int32_t rel = 0;
    memcpy(&rel, code + 1, sizeof(rel));

    return code[0] == 0xe8 && (uintptr_t)code + 5 + rel == s_base + target;
}

static bool loadsMarkers() {
    const uint8_t *code = (const uint8_t *)(s_base + STOCK_DRAW_RVA);
    uint32_t operand = 0;
    memcpy(&operand, code + 1, sizeof(operand));

    return code[0] == 0xb9 && operand == (uint32_t)(s_base + MARKERS_RVA);
}

void installKothRing() {
    s_base = exeBase();

    if (!callsTo(SITE_RVA, CLEAR_TEXTURE_RVA) || !callsTo(STOCK_DRAW_CALL_RVA, DRAW_MARKER_RVA) ||
        !loadsMarkers() ||
        memcmp(
            (const void *)(s_base + CLEAR_TEXTURE_RVA), PROLOGUE_CLEAR, sizeof(PROLOGUE_CLEAR)
        ) != 0 ||
        memcmp((const void *)(s_base + DRAW_MARKER_RVA), PROLOGUE_DRAW, sizeof(PROLOGUE_DRAW)) !=
            0) {
        return;
    }

    uint8_t *site = (uint8_t *)(s_base + SITE_RVA);
    const int32_t ours = (int32_t)((uintptr_t)&clearTexture - ((uintptr_t)site + 5));
    DWORD oldProtect = 0;

    if (!VirtualProtect(site, 5, PAGE_EXECUTE_READWRITE, &oldProtect)) {
        return;
    }

    memcpy(site + 1, &ours, sizeof(ours));
    VirtualProtect(site, 5, oldProtect, &oldProtect);
    FlushInstructionCache(GetCurrentProcess(), site, 5);
}
