#include "overlaySkin.h"
#include "overlayPanel.h"
#include "overlayTheme.h"
#include "skinRaster.h"
#include <cstdlib>
#include <cstring>

// ── art ─────────────────────────────────────────────────────────────────────────
// Each piece is cut out of the game's own files once and kept for the process,
// about 1 MB in all. Only small crops are kept of the large screens. The source
// rectangles were measured from the shipped images (see docs/features/ui-skin.md)
// and every load checks the file's size first, so a replaced or modded file
// falls back to the flat stand-in instead of being cut at the wrong place.
enum ImageId {
    IMG_FRAME, // settings screen border, nine-slice, feathered inwards
    IMG_LEATHER, // olive leather from the load/save screen, mirror-tiled
    IMG_INSET, // the load/save list's gilt box, nine-slice with centre
    IMG_HUD_FRAME, // the same box, feathered, drawn without its centre
    IMG_PLATE, // the in-game menu header plate
    IMG_HEADER_BAR, // the load/save column heading strip
    IMG_BUTTON,
    IMG_BUTTON_LIT,
    IMG_BUTTON_DISABLED,
    IMG_CHECK_ON,
    IMG_CHECK_OFF,
    IMG_BOX,
    IMG_BOX_LIT,
    IMG_ARROW_LEFT,
    IMG_ARROW_RIGHT,
    IMG_TRACK,
    IMG_THUMB,
    IMG_SPACER,
    IMG_COUNT,
};

static SkinImage s_img[IMG_COUNT] = {};
static bool s_loaded = false;

// Source geometry. FRAME_*: the settings screen's border band and the samples
// of it the compact frame is built from. INSET_*: the load/save box's corner.
static const int FRAME_SRC_W = 1024;
static const int FRAME_SRC_H = 768;
static const int FRAME_BAND = 60; // stops short of the inner gold frame at x 64
static const int FRAME_MID = 64;
static const int FRAME_FEATHER = 26;
static const int INSET_SRC_W = 585;
static const int INSET_SRC_H = 372;
static const int INSET_CORNER = 40; // outer fade, gold bevel and inner shadow
static const int INSET_FEATHER = 16;
static const int PLATE_MARGIN = 14;
static const int BUTTON_MARGIN = 8;
static const int BOX_MARGIN = 5;
static const int TRACK_END = 10;

// On-screen size of each frame, as a percent of its source at 100% scale.
static const int FRAME_PCT = 70;
static const int HUD_PCT = 50;
static const int SECTION_PCT = 50;
static const int PLATE_PCT = 60;
static const int SPACER_PCT = 40;

// Content insets, in design pixels.
static const int D_ORNATE_INSET = 30;
static const int D_HUD_INSET = 14;
static const int D_SECTION_INSET = 12;

static wchar_t s_uiDir[MAX_PATH] = {};
static bool s_dirResolved = false;

// `<game dir>\ui\`, from the exe's own path. Wide throughout: a Steam library
// can sit under a user name that is not ASCII.
static bool uiDir() {
    if (s_dirResolved) {
        return s_uiDir[0] != 0;
    }

    s_dirResolved = true;

    wchar_t exe[MAX_PATH];
    DWORD n = GetModuleFileNameW(nullptr, exe, MAX_PATH);

    if (n == 0 || n >= MAX_PATH) {
        return false;
    }

    wchar_t *slash = wcsrchr(exe, L'\\');

    if (!slash) {
        return false;
    }

    slash[1] = 0;

    if (wcslen(exe) + 4 >= MAX_PATH) {
        return false;
    }

    wcscpy(s_uiDir, exe);
    wcscat(s_uiDir, L"ui\\");
    return true;
}

void overlaySkinSetGameDir(const wchar_t *dir) {
    s_dirResolved = true;
    s_uiDir[0] = 0;

    if (!dir || wcslen(dir) + 5 >= MAX_PATH) {
        return;
    }

    wcscpy(s_uiDir, dir);

    size_t n = wcslen(s_uiDir);

    if (n > 0 && s_uiDir[n - 1] != L'\\') {
        wcscat(s_uiDir, L"\\");
    }

    wcscat(s_uiDir, L"ui\\");
}

static bool uiPath(const wchar_t *name, wchar_t *out) {
    if (!uiDir() || wcslen(s_uiDir) + wcslen(name) >= MAX_PATH) {
        return false;
    }

    wcscpy(out, s_uiDir);
    wcscat(out, name);
    return true;
}

// Reads and decodes one file. The largest the skin uses is ~210 KB; anything
// far beyond that is not the file the crops were measured on.
static bool loadFile(const wchar_t *name, SkinImage &out) {
    wchar_t path[MAX_PATH];

    if (!uiPath(name, path)) {
        return false;
    }

    HANDLE file = CreateFileW(
        path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr
    );

    if (file == INVALID_HANDLE_VALUE) {
        return false;
    }

    DWORD size = GetFileSize(file, nullptr);
    bool ok = false;

    if (size != INVALID_FILE_SIZE && size > 0 && size <= 4 * 1024 * 1024) {
        uint8_t *data = (uint8_t *)malloc(size);
        DWORD got = 0;

        if (data && ReadFile(file, data, size, &got, nullptr) && got == size) {
            ok = skinDecode(data, (int)size, out);
        }

        free(data);
    }

    CloseHandle(file);
    return ok;
}

static bool loadSized(const wchar_t *name, int w, int h, SkinImage &out) {
    if (!loadFile(name, out)) {
        return false;
    }

    if (out.w != w || out.h != h) {
        skinFree(out);
        return false;
    }

    return true;
}

// The settings screen's border, cut into a compact nine-slice: its four corners
// and a sample of each edge. The edge samples avoid the screen's tab icons
// (top left) and the box along its bottom right.
static void buildFrame() {
    SkinImage src;

    if (!loadSized(L"settings\\background_game.jpg", FRAME_SRC_W, FRAME_SRC_H, src)) {
        return;
    }

    const int b = FRAME_BAND;
    const int m = FRAME_MID;
    const int right = FRAME_SRC_W - b;
    const int bottom = FRAME_SRC_H - b;
    SkinImage &out = s_img[IMG_FRAME];

    if (skinAlloc(out, b + m + b, b + m + b)) {
        skinCopy(out, 0, 0, src, 0, 0, b, b, 0);
        skinCopy(out, b + m, 0, src, right, 0, b, b, 0);
        skinCopy(out, 0, b + m, src, 0, bottom, b, b, 0);
        skinCopy(out, b + m, b + m, src, right, bottom, b, b, 0);

        skinCopy(out, b, 0, src, 480, 0, m, b, 0);
        skinCopy(out, b, b + m, src, 100, bottom, m, b, 0);
        skinCopy(out, 0, b, src, 0, 352, b, m, 0);
        skinCopy(out, b + m, b, src, right, 352, b, m, 0);

        skinFeatherInner(out, b, b, b, b, FRAME_FEATHER);
    }

    skinFree(src);
}

// The load/save list's box. Its right edge carries the list's scrollbar, so
// the right column is the left one mirrored.
static void buildInset() {
    SkinImage src;

    if (!loadSized(L"ingame_menus\\menu_loadsave_middle.tga", INSET_SRC_W, INSET_SRC_H, src)) {
        return;
    }

    const int c = INSET_CORNER;
    const int mid = 150; // a plain stretch of every edge
    const int bottom = INSET_SRC_H - c;
    SkinImage &out = s_img[IMG_INSET];

    if (skinAlloc(out, 3 * c, 3 * c)) {
        skinCopy(out, 0, 0, src, 0, 0, c, c, 0);
        skinCopy(out, c, 0, src, mid, 0, c, c, 0);
        skinCopy(out, 2 * c, 0, src, 0, 0, c, c, SKIN_FLIP_X);

        skinCopy(out, 0, c, src, 0, mid, c, c, 0);
        skinCopy(out, c, c, src, mid, mid, c, c, 0);
        skinCopy(out, 2 * c, c, src, 0, mid, c, c, SKIN_FLIP_X);

        skinCopy(out, 0, 2 * c, src, 0, bottom, c, c, 0);
        skinCopy(out, c, 2 * c, src, mid, bottom, c, c, 0);
        skinCopy(out, 2 * c, 2 * c, src, 0, bottom, c, c, SKIN_FLIP_X);

        SkinImage &hud = s_img[IMG_HUD_FRAME];

        if (skinAlloc(hud, out.w, out.h)) {
            skinCopy(hud, 0, 0, out, 0, 0, out.w, out.h, 0);
            skinFeatherInner(hud, c, c, c, c, INSET_FEATHER);
        }
    }

    skinFree(src);
}

static void buildLeather() {
    SkinImage src;

    if (!loadSized(L"ingame_menus\\loadsave.jpg", 768, 512, src)) {
        return;
    }

    if (skinAlloc(s_img[IMG_LEATHER], 384, 256)) {
        skinCopy(s_img[IMG_LEATHER], 0, 0, src, 180, 140, 384, 256, 0);
    }

    skinFree(src);
}

static void buildCompact(
    ImageId id, const wchar_t *name, int w, int h, int ml, int mt, int mr, int mb, int mid
) {
    SkinImage src;

    if (!loadSized(name, w, h, src)) {
        return;
    }

    skinCompact9(s_img[id], src, ml, mt, mr, mb, mid);
    skinFree(src);
}

static void loadAll() {
    if (s_loaded) {
        return;
    }

    s_loaded = true;

    buildFrame();
    buildInset();
    buildLeather();
    buildCompact(
        IMG_PLATE, L"ingame_menus\\header.bmp", 577, 51, PLATE_MARGIN, PLATE_MARGIN, PLATE_MARGIN,
        PLATE_MARGIN, 23
    );
    buildCompact(IMG_HEADER_BAR, L"ingame_menus\\column_title.bmp", 319, 28, 3, 3, 3, 3, 22);
    buildCompact(
        IMG_TRACK, L"settings\\slider_bar_horizontal.tga", 387, 23, TRACK_END, 0, TRACK_END, 0, 23
    );

    loadSized(L"ingame_menus\\menu_loadsave_button_off.tga", 253, 55, s_img[IMG_BUTTON]);
    loadSized(L"ingame_menus\\menu_loadsave_button_on.tga", 253, 55, s_img[IMG_BUTTON_LIT]);
    loadSized(
        L"ingame_menus\\menu_loadsave_button_disabled.tga", 253, 55, s_img[IMG_BUTTON_DISABLED]
    );
    loadSized(L"settings\\toggle_on.bmp", 34, 35, s_img[IMG_CHECK_ON]);
    loadSized(L"settings\\toggle_off.bmp", 34, 35, s_img[IMG_CHECK_OFF]);
    loadSized(L"settings\\toggle_blank.bmp", 34, 35, s_img[IMG_BOX]);
    loadSized(L"settings\\toggle_blank_highlight.bmp", 34, 35, s_img[IMG_BOX_LIT]);
    loadSized(L"settings\\scroller_leftarrow.bmp", 35, 35, s_img[IMG_ARROW_LEFT]);
    loadSized(L"settings\\scroller_rightarrow.bmp", 34, 35, s_img[IMG_ARROW_RIGHT]);
    loadSized(L"settings\\slider_horizontal.bmp", 51, 16, s_img[IMG_THUMB]);
    loadSized(L"general\\help_spacer.png", 562, 55, s_img[IMG_SPACER]);
}

static const SkinImage *image(ImageId id) {
    loadAll();

    if (!s_img[id].px) {
        return nullptr;
    }

    return &s_img[id];
}

// The pixels of the DIB selected into `dc`, which must be top-down, as every
// panel bitmap is (overlayPanelBeginPaint passes a negative height). The
// orientation cannot be read back: GetObject reports a positive biHeight for a
// top-down DIB section too, and trusting it drew every image upside down.
// GDI batches drawing calls, so it is flushed first: what the panel drew
// before this point must be in memory before the skin composites over it.
static bool surfaceOf(HDC dc, SkinSurface &out) {
    HBITMAP bitmap = (HBITMAP)GetCurrentObject(dc, OBJ_BITMAP);
    DIBSECTION ds;

    if (!bitmap || GetObjectW(bitmap, sizeof(ds), &ds) != (int)sizeof(ds)) {
        return false;
    }

    if (ds.dsBm.bmBitsPixel != 32 || !ds.dsBm.bmBits || ds.dsBm.bmWidth <= 0) {
        return false;
    }

    GdiFlush();

    int h = ds.dsBm.bmHeight;

    if (h < 0) {
        h = -h;
    }

    out = skinSurface(
        (uint32_t *)ds.dsBm.bmBits, ds.dsBm.bmWidth, h, (int)(ds.dsBm.bmWidthBytes / 4)
    );
    return true;
}

// The surface and the image together, or false to take the flat fallback.
static bool prepare(HDC dc, ImageId id, SkinSurface &s, const SkinImage *&img) {
    img = image(id);

    if (!img) {
        return false;
    }

    return surfaceOf(dc, s);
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

static void flatFrame(HDC dc, int l, int t, int r, int b, COLORREF fill, COLORREF edge) {
    overlayPanelFill(dc, l, t, r, b, fill);
    overlayPanelFrame(dc, l, t, r, b, edge);
}

// ── frames ──────────────────────────────────────────────────────────────────────
int overlaySkinFrameInset(OverlaySkinFrame kind, int scale) {
    if (kind == SKIN_FRAME_ORNATE) {
        return overlayScaleBy(D_ORNATE_INSET, scale);
    }

    return overlayScaleBy(D_HUD_INSET, scale);
}

void overlaySkinPanel(HDC dc, int w, int h, OverlaySkinFrame kind, int scale) {
    SkinSurface s;
    const SkinImage *leather = nullptr;

    if (prepare(dc, IMG_LEATHER, s, leather)) {
        skinTileMirror(s, 0, 0, w, h, *leather, scale, 256);
    } else {
        overlayPanelFill(dc, 0, 0, w, h, THEME_FLAT_LEATHER);
    }

    ImageId frameId = IMG_HUD_FRAME;
    int margin = INSET_CORNER;
    int pct = HUD_PCT * scale / 100;

    if (kind == SKIN_FRAME_ORNATE) {
        frameId = IMG_FRAME;
        margin = FRAME_BAND;
        pct = FRAME_PCT * scale / 100;
    }

    const SkinImage *frame = nullptr;

    if (prepare(dc, frameId, s, frame)) {
        skinNineSlice(s, 0, 0, w, h, *frame, margin, margin, margin, margin, pct, false, 256);
        return;
    }

    int edge = overlayScaleBy(3, scale);
    overlayPanelFrame(dc, 0, 0, w, h, THEME_FLAT_GOLD);

    if (kind == SKIN_FRAME_ORNATE) {
        overlayPanelFrame(dc, edge, edge, w - edge, h - edge, THEME_FLAT_GOLD);
    }
}

int overlaySkinSectionInset(int scale) { return overlayScaleBy(D_SECTION_INSET, scale); }

void overlaySkinSection(HDC dc, int l, int t, int r, int b, int scale) {
    SkinSurface s;
    const SkinImage *img = nullptr;

    if (!prepare(dc, IMG_INSET, s, img)) {
        flatFrame(dc, l, t, r, b, THEME_FLAT_INSET, THEME_FLAT_GOLD);
        return;
    }

    const int c = INSET_CORNER;
    skinNineSlice(s, l, t, r - l, b - t, *img, c, c, c, c, SECTION_PCT * scale / 100, true, 256);
}

void overlaySkinTitlePlate(HDC dc, int l, int t, int r, int b, int scale) {
    SkinSurface s;
    const SkinImage *img = nullptr;

    if (!prepare(dc, IMG_PLATE, s, img)) {
        flatFrame(dc, l, t, r, b, THEME_FLAT_INSET, THEME_FLAT_GOLD);
        return;
    }

    const int m = PLATE_MARGIN;
    skinNineSlice(s, l, t, r - l, b - t, *img, m, m, m, m, PLATE_PCT * scale / 100, true, 256);
}

void overlaySkinHeaderBar(HDC dc, int l, int t, int r, int b) {
    SkinSurface s;
    const SkinImage *img = nullptr;

    if (!prepare(dc, IMG_HEADER_BAR, s, img)) {
        flatFrame(dc, l, t, r, b, THEME_FLAT_HEADER, THEME_FLAT_GOLD);
        return;
    }

    skinNineSlice(s, l, t, r - l, b - t, *img, 3, 3, 3, 3, 100, true, 256);
}

// ── controls ────────────────────────────────────────────────────────────────────
// Small controls size their bevels from their own height rather than the panel
// scale: a control is always laid out from the font, so its height already
// carries the scale, and a bevel sized from it keeps its proportions.
void overlaySkinButton(HDC dc, int l, int t, int r, int b, OverlaySkinButton state) {
    ImageId id = IMG_BUTTON;
    COLORREF flat = THEME_FLAT_BUTTON;

    if (state == SKIN_BUTTON_LIT) {
        id = IMG_BUTTON_LIT;
        flat = THEME_FLAT_BUTTON_LIT;
    } else if (state == SKIN_BUTTON_DISABLED) {
        id = IMG_BUTTON_DISABLED;
        flat = THEME_FLAT_DISABLED;
    }

    SkinSurface s;
    const SkinImage *img = nullptr;

    if (!prepare(dc, id, s, img)) {
        flatFrame(dc, l, t, r, b, flat, THEME_FLAT_GOLD);
        return;
    }

    int pct = clampInt((b - t) * 100 / 35, 40, 100);
    const int m = BUTTON_MARGIN;
    skinNineSlice(s, l, t, r - l, b - t, *img, m, m, m, m, pct, true, 256);
}

void overlaySkinCheck(HDC dc, int l, int t, int r, int b, bool on) {
    SkinSurface s;
    const SkinImage *img = nullptr;

    if (!prepare(dc, on ? IMG_CHECK_ON : IMG_CHECK_OFF, s, img)) {
        flatFrame(dc, l, t, r, b, THEME_FLAT_INSET, THEME_FLAT_GOLD);
        overlayPanelTextCentered(
            dc, l, r, t + (b - t) / 6, on ? "+" : "-", on ? THEME_GOOD : THEME_BAD
        );
        return;
    }

    skinBlit(s, l, t, r - l, b - t, *img, 0, 0, img->w, img->h, 0, 256);
}

void overlaySkinBox(HDC dc, int l, int t, int r, int b, bool lit) {
    SkinSurface s;
    const SkinImage *img = nullptr;

    if (!prepare(dc, lit ? IMG_BOX_LIT : IMG_BOX, s, img)) {
        flatFrame(dc, l, t, r, b, THEME_FLAT_INSET, lit ? THEME_HIGHLIGHT : THEME_FLAT_GOLD);
        return;
    }

    int pct = clampInt((b - t) * 100 / 30, 50, 100);
    const int m = BOX_MARGIN;
    skinNineSlice(s, l, t, r - l, b - t, *img, m, m, m, m, pct, true, 256);
}

void overlaySkinHighlight(HDC dc, int l, int t, int r, int b) {
    SkinSurface s;

    if (!surfaceOf(dc, s)) {
        overlayPanelFill(dc, l, t, r, b, THEME_FLAT_HEADER);
        return;
    }

    skinBlend(s, l, t, r, b, 0xD8A850u, 48);
}

void overlaySkinArrow(HDC dc, int l, int t, int r, int b, bool right) {
    SkinSurface s;
    const SkinImage *img = nullptr;

    if (!prepare(dc, right ? IMG_ARROW_RIGHT : IMG_ARROW_LEFT, s, img)) {
        flatFrame(dc, l, t, r, b, THEME_FLAT_BUTTON, THEME_FLAT_GOLD);
        overlayPanelTextCentered(dc, l, r, t + (b - t) / 6, right ? ">" : "<", THEME_TEXT);
        return;
    }

    skinBlit(s, l, t, r - l, b - t, *img, 0, 0, img->w, img->h, 0, 256);
}

// The groove's height and top within a control rectangle.
static void grooveBand(int t, int b, int &top, int &trackH) {
    int h = b - t;
    trackH = h * 45 / 100;

    if (trackH < 6) {
        trackH = 6;
    }

    top = t + (h - trackH) / 2;
}

void overlaySkinSliderTrack(HDC dc, int l, int t, int r, int b) {
    int top = 0;
    int trackH = 0;

    grooveBand(t, b, top, trackH);
    SkinSurface s;
    const SkinImage *img = nullptr;

    if (!prepare(dc, IMG_TRACK, s, img)) {
        flatFrame(dc, l, top, r, top + trackH, THEME_FLAT_TRACK, THEME_FLAT_GOLD);
        return;
    }

    int pct = trackH * 100 / img->h;
    skinNineSlice(s, l, top, r - l, trackH, *img, TRACK_END, 0, TRACK_END, 0, pct, true, 256);
}

void overlaySkinSliderProgress(HDC dc, int l, int t, int r, int b, int fillRight) {
    overlaySkinSliderTrack(dc, l, t, r, b);

    if (fillRight <= l) {
        return;
    }

    if (fillRight > r) {
        fillRight = r;
    }

    int top = 0;
    int trackH = 0;
    SkinSurface s;

    grooveBand(t, b, top, trackH);

    if (!surfaceOf(dc, s)) {
        overlayPanelFill(dc, l, top, fillRight, top + trackH, THEME_FLAT_GOLD);
        return;
    }

    skinBlend(s, l, top, fillRight, top + trackH, 0xE0B050u, 150);
}

void overlaySkinSliderThumb(HDC dc, int l, int t, int r, int b) {
    int h = b - t;
    int thumbH = h * 70 / 100;
    int top = t + (h - thumbH) / 2;
    SkinSurface s;
    const SkinImage *img = nullptr;

    if (!prepare(dc, IMG_THUMB, s, img)) {
        flatFrame(dc, l, top, r, top + thumbH, THEME_FLAT_GOLD, THEME_SHADOW);
        return;
    }

    skinBlit(s, l, top, r - l, thumbH, *img, 0, 0, img->w, img->h, 0, 256);
}

// ── divider ─────────────────────────────────────────────────────────────────────
// help_spacer.png is a rule across its full width with an ornament in the
// middle (x 214..347). Drawn in three parts so the ornament keeps its shape at
// any width: plain rule, ornament at its own aspect, plain rule.
static const int SPACER_H = 55;
static const int SPACER_ORN_L = 210;
static const int SPACER_ORN_R = 352;

int overlaySkinDividerHeight(int scale) { return SPACER_H * SPACER_PCT * scale / 10000; }

void overlaySkinDivider(HDC dc, int l, int r, int top, int scale) {
    int h = overlaySkinDividerHeight(scale);
    SkinSurface s;
    const SkinImage *img = nullptr;

    if (!prepare(dc, IMG_SPACER, s, img)) {
        int mid = top + h / 2;
        overlayPanelFill(dc, l, mid, r, mid + overlayScaleBy(1, scale), THEME_FLAT_GOLD);
        return;
    }

    int ornW = (SPACER_ORN_R - SPACER_ORN_L) * SPACER_PCT * scale / 10000;

    if (ornW > r - l) {
        ornW = r - l;
    }

    int ornL = l + (r - l - ornW) / 2;
    int ornR = ornL + ornW;

    skinBlit(s, l, top, ornL - l, h, *img, 20, 0, 180, SPACER_H, 0, 256);
    skinBlit(
        s, ornL, top, ornW, h, *img, SPACER_ORN_L, 0, SPACER_ORN_R - SPACER_ORN_L, SPACER_H, 0, 256
    );
    skinBlit(s, ornR, top, r - ornR, h, *img, 362, 0, 180, SPACER_H, 0, 256);
}

// ── font ────────────────────────────────────────────────────────────────────────
// JUNISRG_.TTF is the menus' JuniusStandard. FR_PRIVATE makes it visible to this
// process only, and it goes away with the process: nothing is installed.
const wchar_t *overlaySkinFontFace() {
    static int state = 0; // 0 = not tried, 1 = registered, 2 = unavailable

    if (state == 0) {
        wchar_t path[MAX_PATH];
        state = 2;

        if (uiPath(L"JUNISRG_.TTF", path) && AddFontResourceExW(path, FR_PRIVATE, nullptr) > 0) {
            state = 1;
        }
    }

    if (state == 1) {
        return L"JuniusStandard";
    }

    return nullptr;
}
