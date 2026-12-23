// Renders the overlay skin to image files, without the game, so a change to the
// panels' look can be judged before a playtest. It links the shipped skin,
// panel text and widget code unchanged and paints sample panels with them into
// the same kind of 32-bit DIB the overlays use; only the ini and the D3D device
// are stubbed. Not shipped. See docs/features/ui-skin.md.
//
//   make skin-preview
//   tools/skin-preview/skin-preview.exe "<game dir>" "<output dir>"
//
// Writes settings-100.bmp, settings-70.bmp, hud-100.bmp, notice-100.bmp and
// lobby-100.bmp. The HUD panels are drawn translucent in game; composite the HUD
// sample over a screenshot to judge that.

#include "core/config.h"
#include "core/d3dHook.h"
#include "core/hotkey.h"
#include "core/keybindWidget.h"
#include "core/optionWidget.h"
#include "core/overlayPanel.h"
#include "core/overlaySkin.h"
#include "core/overlayTheme.h"
#include <cstdio>
#include <cstring>
#include <windows.h>

// ── stubs for what the panel code reads from the patch ─────────────────────────
const char *configIniPath() { return ""; }

bool configString(const char *, const char *, char *buf, int bufLen) {
    if (bufLen > 0) {
        buf[0] = 0;
    }

    return false;
}

int configInt(const char *, const char *, int defaultValue) { return defaultValue; }

bool configSetString(const char *, const char *, const char *) { return false; }

static int s_backbufferH = 1080;

bool d3dBackbufferSize(int &width, int &height) {
    width = s_backbufferH * 16 / 9;
    height = s_backbufferH;
    return true;
}

void *d3dDeviceWindow() { return nullptr; }

// ── canvas ──────────────────────────────────────────────────────────────────────
struct Canvas {
    HDC dc;
    HBITMAP dib;
    void *bits;
    int w, h;
};

static bool canvasOpen(Canvas &c, int w, int h) {
    BITMAPINFO bmi = {};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = w;
    bmi.bmiHeader.biHeight = -h; // top-down, as overlayPanelBeginPaint makes it
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    HDC screen = GetDC(nullptr);
    c.dc = CreateCompatibleDC(screen);
    c.dib = CreateDIBSection(screen, &bmi, DIB_RGB_COLORS, &c.bits, nullptr, 0);
    ReleaseDC(nullptr, screen);

    if (!c.dc || !c.dib) {
        return false;
    }

    SelectObject(c.dc, c.dib);
    SetBkMode(c.dc, TRANSPARENT);
    c.w = w;
    c.h = h;
    memset(c.bits, 0, (size_t)w * h * 4);
    return true;
}

static void canvasSave(Canvas &c, const char *dir, const char *name) {
    GdiFlush();

    char path[MAX_PATH];
    snprintf(path, sizeof(path), "%s\\%s", dir, name);

    BITMAPFILEHEADER fh = {};
    BITMAPINFOHEADER ih = {};
    DWORD size = (DWORD)c.w * c.h * 4;

    fh.bfType = 0x4d42;
    fh.bfOffBits = sizeof(fh) + sizeof(ih);
    fh.bfSize = fh.bfOffBits + size;
    ih.biSize = sizeof(ih);
    ih.biWidth = c.w;
    ih.biHeight = -c.h;
    ih.biPlanes = 1;
    ih.biBitCount = 32;
    ih.biCompression = BI_RGB;

    FILE *f = fopen(path, "wb");

    if (!f) {
        printf("cannot write %s\n", path);
        return;
    }

    fwrite(&fh, sizeof(fh), 1, f);
    fwrite(&ih, sizeof(ih), 1, f);
    fwrite(c.bits, 1, size, f);
    fclose(f);
    printf("wrote %s (%dx%d)\n", path, c.w, c.h);

    DeleteDC(c.dc);
    DeleteObject(c.dib);
}

// ── settings sample ─────────────────────────────────────────────────────────────
// The settings panel's structure (settingsOverlay.cpp) with sample rows: an
// ornate frame, the title plate, a gilt section per list, keybind buttons,
// sliders, choices, switches and the divider over the footers.
struct KeyRow {
    const char *label;
    Hotkey key;
};

struct OptRow {
    const char *label;
    bool slider;
    int value, min, max;
    const char *trail;
};

static const char *const CHOICE_LIMIT[] = {"Vanilla", "Auto"};
static const char *const CHOICE_SIEGE[] = {"Jump at once", "Open first"};
static const char *const CHOICE_SWITCH[] = {"Off", "On"};

static void paintSettings(const char *outDir, int scale, const char *name) {
    const KeyRow keys[] = {
        {"Stop selected troops", {'H', 0}},
        {"Attack-move toggle", {'A', 0}},
        {"Dismount siege tower", {'D', HK_SHIFT}},
        {"Auto-market panel", {VK_F6, 0}},
        {"Replay skip ahead", {VK_RIGHT, 0}},
        {"Replay free view", {0, 0}},
        {"This settings panel", {'O', HK_CTRL | HK_SHIFT}},
    };
    const int keyCount = sizeof(keys) / sizeof(keys[0]);

    HFONT body = overlayPanelFont(12, false, scale);
    HFONT title = overlayPanelFont(16, true, scale);
    int line = overlayPanelLineHeight(body);
    int titleLine = overlayPanelLineHeight(title);
    int inset = overlaySkinFrameInset(SKIN_FRAME_ORNATE, scale);
    int secPad = overlaySkinSectionInset(scale);
    int pad = overlayScaleBy(10, scale);
    int boxH = line + pad;
    int rowH = boxH + overlayScaleBy(6, scale);
    int margin = inset + secPad + overlayScaleBy(4, scale);
    int ctrlL = margin + overlayScaleBy(220, scale);
    int ctrlR = ctrlL + overlayScaleBy(170, scale);
    int trailL = ctrlR + overlayScaleBy(8, scale);
    int frameR = trailL + overlayScaleBy(60, scale) + secPad;
    int w = frameR + inset;

    int plateTop = inset;
    int plateBottom = plateTop + titleLine + 2 * overlayScaleBy(6, scale);
    int hintY = plateBottom + overlayScaleBy(6, scale);
    int keysBoxTop = hintY + line + overlayScaleBy(8, scale);
    int keysHeadY = keysBoxTop + secPad;
    int keysTop = keysHeadY + line + overlayScaleBy(4, scale);
    int keysBoxBottom = keysTop + keyCount * rowH + secPad;
    int optsBoxTop = keysBoxBottom + overlayScaleBy(10, scale);
    int optsHeadY = optsBoxTop + secPad;
    int optsTop = optsHeadY + line + overlayScaleBy(4, scale);
    int optCount = 7;
    int optsBoxBottom = optsTop + optCount * rowH + secPad;
    int sepY = optsBoxBottom + overlayScaleBy(6, scale);
    int footerY = sepY + overlaySkinDividerHeight(scale) + overlayScaleBy(2, scale);
    int statusY = footerY + line + overlayScaleBy(2, scale);
    int h = statusY + line + inset;

    Canvas c;

    if (!canvasOpen(c, w, h)) {
        return;
    }

    HDC dc = c.dc;
    overlaySkinPanel(dc, w, h, SKIN_FRAME_ORNATE, scale);
    overlaySkinTitlePlate(dc, inset, plateTop, frameR, plateBottom, scale);
    overlaySkinSection(dc, inset, keysBoxTop, frameR, keysBoxBottom, scale);
    overlaySkinSection(dc, inset, optsBoxTop, frameR, optsBoxBottom, scale);

    SelectObject(dc, title);
    overlayPanelTextCentered(
        dc, inset, frameR, plateTop + overlayScaleBy(6, scale), "Patch Settings", THEME_TITLE
    );
    SelectObject(dc, body);
    overlayPanelTextCentered(
        dc, inset, frameR, hintY,
        "Click a shortcut then press a key; drag a slider or click a switch.", THEME_DIM
    );

    int boxTop = overlayScaleBy(3, scale);
    int labelY = boxTop + (boxH - line) / 2;

    overlayPanelText(dc, margin, keysHeadY, "Shortcuts", THEME_HEAD);

    for (int i = 0; i < keyCount; ++i) {
        int top = keysTop + i * rowH;
        KeybindWidget kw;
        keybindWidgetInit(kw, keys[i].key, ctrlL, top + boxTop, ctrlR, top + boxTop + boxH);

        if (i == 2) {
            kw.capturing = true;
        }

        overlayPanelText(dc, margin, top + labelY, keys[i].label, i == 4 ? THEME_BAD : THEME_TEXT);
        keybindWidgetDraw(kw, dc, nullptr);
        overlaySkinBox(dc, trailL, top + boxTop, trailL + boxH, top + boxTop + boxH, false);
        overlayPanelTextCentered(dc, trailL, trailL + boxH, top + labelY, "x", THEME_DIM);
    }

    overlayPanelText(dc, margin, optsHeadY, "Options", THEME_HEAD);

    const OptRow opts[] = {
        {"Camera zoom speed", true, 15, 5, 30, "1.5x"},
        {"Camera pan speed", true, 12, 5, 30, "1.2x"},
        {"Zoom out limit", false, 1, 0, 1, nullptr},
        {"Siege camp shortcut", false, 1, 0, 1, nullptr},
        {"Attack voices", false, 1, 0, 1, nullptr},
        {"Multiplayer replays", false, 0, 0, 1, nullptr},
        {"Panel size", true, 0, 0, 20, "Auto"},
    };
    const char *const *choices[] = {nullptr,       nullptr,       CHOICE_LIMIT, CHOICE_SIEGE,
                                    CHOICE_SWITCH, CHOICE_SWITCH, nullptr};

    for (int i = 0; i < optCount; ++i) {
        int top = optsTop + i * rowH;
        OptionWidget ow;

        overlayPanelText(dc, margin, top + labelY, opts[i].label, THEME_TEXT);

        if (opts[i].slider) {
            optionWidgetInitSlider(
                ow, opts[i].value, opts[i].min, opts[i].max, 1, ctrlL, top + boxTop, ctrlR,
                top + boxTop + boxH
            );
        } else {
            optionWidgetInitChoice(
                ow, opts[i].value, choices[i], 2, ctrlL, top + boxTop, ctrlR, top + boxTop + boxH
            );
        }

        optionWidgetDraw(ow, dc);

        if (opts[i].trail) {
            overlayPanelText(dc, trailL, top + labelY, opts[i].trail, THEME_TEXT);
        }
    }

    overlaySkinDivider(dc, inset, frameR, sepY, scale);
    overlayPanelTextCentered(
        dc, inset, frameR, footerY,
        "Esc closes  -  [x] clears a shortcut  -  changes apply as you make them", THEME_DIM
    );
    overlayPanelTextCentered(
        dc, inset, frameR, statusY, "Saved to sh2-unofficial-patch.ini", THEME_GOOD
    );

    canvasSave(c, outDir, name);
}

// ── HUD sample ──────────────────────────────────────────────────────────────────
// A battlefield panel: thin gilt frame, a heading strip and a coloured table,
// the shape of the endgame statistics and the replay viewer.
static void paintHud(const char *outDir, int scale) {
    HFONT body = overlayPanelFont(11, false, scale);
    HFONT bold = overlayPanelFont(13, true, scale);
    int line = overlayPanelLineHeight(body);
    int inset = overlaySkinFrameInset(SKIN_FRAME_HUD, scale);
    int colW = overlayScaleBy(90, scale);
    int nameW = overlayScaleBy(150, scale);
    int w = 2 * inset + nameW + 4 * colW;
    int headH = line + overlayScaleBy(8, scale);
    int rowH = line + overlayScaleBy(4, scale);
    int ctrlH = line + overlayScaleBy(8, scale);
    int h = 2 * inset + line + overlayScaleBy(10, scale) + headH + 4 * rowH + line + 3 * ctrlH +
            overlayScaleBy(12, scale);

    Canvas c;

    if (!canvasOpen(c, w, h)) {
        return;
    }

    HDC dc = c.dc;
    overlaySkinPanel(dc, w, h, SKIN_FRAME_HUD, scale);

    SelectObject(dc, bold);
    overlayPanelText(dc, inset, inset, "Match statistics", THEME_TITLE);
    SelectObject(dc, body);

    int y = inset + line + overlayScaleBy(10, scale);
    overlaySkinHeaderBar(dc, inset, y, w - inset, y + headH);

    const char *heads[] = {"Gold", "Honour", "Units", "Kills"};
    const COLORREF headInk[] = {
        THEME_GOLD_HEAD, THEME_HONOUR_HEAD, THEME_UNITS_HEAD, THEME_KILLS_HEAD
    };
    const COLORREF rowInk[] = {THEME_GOLD_ROW, THEME_HONOUR_ROW, THEME_UNITS_ROW, THEME_KILLS_ROW};

    for (int k = 0; k < 4; ++k) {
        int x = inset + nameW + k * colW;
        overlayPanelTextRight(
            dc, x + colW - overlayScaleBy(6, scale), y + overlayScaleBy(4, scale), heads[k],
            headInk[k]
        );
    }

    y += headH + overlayScaleBy(2, scale);

    const wchar_t *names[] = {L"Lord Ashby", L"The Wolf", L"Lady Seren", L"Sir Edwin"};

    for (int p = 0; p < 4; ++p) {
        overlayPanelTextW(
            dc, inset + overlayScaleBy(6, scale), y, names[p], (int)wcslen(names[p]), THEME_TEXT
        );

        for (int k = 0; k < 4; ++k) {
            char value[16];
            snprintf(value, sizeof(value), "%d", (p + 1) * (k + 3) * 137 % 5000);
            int x = inset + nameW + k * colW;
            overlayPanelTextRight(dc, x + colW - overlayScaleBy(6, scale), y, value, rowInk[k]);
        }

        y += rowH;
    }

    overlayPanelText(dc, inset, y, "F8 hides this panel", THEME_DIM);
    y += line + overlayScaleBy(6, scale);

    // The replay viewer's controls: a progress groove, seek buttons (one
    // disabled), and the auto-market's preset bar with a lit value cell.
    int left = inset + nameW;
    int right = w - inset;
    overlayPanelText(dc, inset, y + overlayScaleBy(4, scale), "0:12:40 / 0:31:05", THEME_HIGHLIGHT);
    overlaySkinSliderProgress(dc, left, y, right, y + ctrlH, left + (right - left) * 2 / 5);
    y += ctrlH + overlayScaleBy(2, scale);

    const char *labels[] = {"+30 s", "+1 min", "+5 min", "Stop"};
    int bw = (right - left - 3 * overlayScaleBy(6, scale)) / 4;

    for (int i = 0; i < 4; ++i) {
        int bl = left + i * (bw + overlayScaleBy(6, scale));
        OverlaySkinButton state = SKIN_BUTTON_NORMAL;

        if (i == 3) {
            state = SKIN_BUTTON_DISABLED;
        }

        overlaySkinButton(dc, bl, y, bl + bw, y + ctrlH, state);
        overlayPanelTextCentered(
            dc, bl, bl + bw, y + overlayScaleBy(4, scale), labels[i],
            i == 3 ? THEME_MUTED : THEME_TEXT
        );
    }

    y += ctrlH + overlayScaleBy(4, scale);
    overlaySkinHighlight(dc, inset / 2, y, w - inset / 2, y + ctrlH);
    overlayPanelText(dc, inset, y + overlayScaleBy(4, scale), "Bread", THEME_TEXT);
    overlaySkinArrow(dc, left, y, left + ctrlH, y + ctrlH, false);
    overlaySkinBox(dc, left + ctrlH + 4, y, left + 3 * ctrlH, y + ctrlH, true);
    overlayPanelTextRight(
        dc, left + 3 * ctrlH - 6, y + overlayScaleBy(4, scale), "250", THEME_HIGHLIGHT
    );
    overlaySkinArrow(dc, left + 3 * ctrlH + 4, y, left + 4 * ctrlH + 4, y + ctrlH, true);
    canvasSave(c, outDir, "hud-100.bmp");
}

// The waiting notice at its widest: one line, sized as waitNotice.cpp sizes it.
static void paintNotice(const char *outDir, int scale) {
    static const wchar_t TEXT[] = L"Waiting for \u00c6||\u2022Igni\u2020e, 12s (dropped at 25s)";
    const int len = (int)(sizeof(TEXT) / sizeof(TEXT[0])) - 1;
    const int inset = overlaySkinFrameInset(SKIN_FRAME_HUD, scale);
    const int pad = overlayScaleBy(10, scale);
    const HFONT font = overlayPanelFont(12, true, scale);
    const int w = overlayPanelTextWidthW(font, TEXT, len) + 2 * (inset + pad);
    const int h = overlayPanelLineHeight(font) + 2 * inset + pad;
    Canvas c;

    if (!canvasOpen(c, w, h)) {
        return;
    }

    const RECT rc = {0, 0, w, h};

    overlaySkinPanel(c.dc, w, h, SKIN_FRAME_HUD, scale);
    SelectObject(c.dc, font);
    overlayPanelDrawTextW(
        c.dc, TEXT, len, rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX, THEME_HIGHLIGHT
    );
    canvasSave(c, outDir, "notice-100.bmp");
}

// ── lobby sample ────────────────────────────────────────────────────────────────
static void paintLobby(const char *outDir, int scale) {
    HFONT body = overlayPanelFont(11, false, scale);
    HFONT title = overlayPanelFont(13, true, scale);
    int line = overlayPanelLineHeight(body);
    int inset = overlaySkinFrameInset(SKIN_FRAME_ORNATE, scale);
    int w = overlayScaleBy(380, scale);
    int h = 2 * inset + 8 * line;

    Canvas c;

    if (!canvasOpen(c, w, h)) {
        return;
    }

    HDC dc = c.dc;
    overlaySkinPanel(dc, w, h, SKIN_FRAME_ORNATE, scale);
    SelectObject(dc, title);
    overlayPanelText(dc, inset, inset, "Unofficial Patch", THEME_TITLE);
    SelectObject(dc, body);

    int y = inset + line + overlayScaleBy(8, scale);
    overlayPanelText(dc, inset, y, "Lord Ashby", THEME_TEXT);
    overlayPanelTextRight(dc, w - inset, y, "0.9.0  host", THEME_GOOD);
    y += line;
    overlayPanelText(dc, inset, y, "The Wolf", THEME_TEXT);
    overlayPanelTextRight(dc, w - inset, y, "no patch", THEME_BAD);
    y += line + overlayScaleBy(6, scale);
    overlaySkinDivider(dc, inset, w - inset, y, scale);
    y += overlaySkinDividerHeight(scale);
    overlayPanelText(dc, inset, y, "Match rules", THEME_HEAD);
    y += line;

    int box = line;
    overlaySkinCheck(dc, inset, y, inset + box, y + box, true);
    overlayPanelText(
        dc, inset + box + overlayScaleBy(6, scale), y, "Field ballistae fire", THEME_TEXT
    );
    y += line + overlayScaleBy(2, scale);
    overlaySkinCheck(dc, inset, y, inset + box, y + box, false);
    overlayPanelText(
        dc, inset + box + overlayScaleBy(6, scale), y, "Troops ride siege towers", THEME_TEXT
    );

    canvasSave(c, outDir, "lobby-100.bmp");
}

int main(int argc, char **argv) {
    if (argc < 3) {
        printf("usage: skin-preview <game dir> <output dir>\n");
        return 2;
    }

    wchar_t gameDir[MAX_PATH];
    MultiByteToWideChar(CP_ACP, 0, argv[1], -1, gameDir, MAX_PATH);
    overlaySkinSetGameDir(gameDir);

    if (!overlaySkinFontFace()) {
        printf("game font not found; text falls back to Segoe UI\n");
    }

    paintSettings(argv[2], 100, "settings-100.bmp");
    paintSettings(argv[2], 70, "settings-70.bmp");
    paintHud(argv[2], 100);
    paintNotice(argv[2], 100);
    paintLobby(argv[2], 100);
    return 0;
}
