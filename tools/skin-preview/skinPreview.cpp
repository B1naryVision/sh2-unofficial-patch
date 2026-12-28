// Renders the overlay skin to image files, without the game, so a change to the
// panels' look can be judged before a playtest. It links the shipped skin,
// panel text and widget code unchanged and paints sample panels with them into
// the same kind of 32-bit DIB the overlays use; only the ini and the D3D device
// are stubbed. Not shipped. See docs/features/ui-skin.md.
//
//   make skin-preview
//   tools/skin-preview/skin-preview.exe "<game dir>" "<output dir>"
//
// Writes settings-<page>-<scale>.bmp for every page of the settings menu,
// hud-100.bmp, notice-100.bmp and lobby-100.bmp. The HUD panels are drawn translucent in game;
// composite the HUD sample over a screenshot to judge that.

#include "core/config.h"
#include "core/d3dHook.h"
#include "core/overlayPanel.h"
#include "core/overlaySkin.h"
#include "core/overlayTheme.h"
#include "patches/settingsMenu.h"
#include "patches/settingsRows.h"
#include <cstdio>
#include <cstdlib>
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

// ── settings menu ───────────────────────────────────────────────────────────────
// The shipped menu itself (settingsRows.cpp, settingsMenu.cpp) over stand-in
// features (featureStubs.cpp), one image per page.
static int findKeyRow(const char *label) {
    for (int i = 0; i < settingsKeyRowCount(); ++i) {
        if (strcmp(settingsKeyRow(i).label, label) == 0) {
            return i;
        }
    }

    printf("no shortcut row called %s\n", label);
    exit(1);
}

static void paintSettings(const char *outDir, int scale) {
    static const char *const FILE_NAMES[PAGE_COUNT] = {
        "camera", "troops", "castle", "interface", "multiplayer", "replays",
    };

    char message[SETTINGS_MESSAGE_MAX] = {0};
    SettingsLayout layout;
    settingsMenuBuild(layout, scale);

    // What a player sees after taking a key two of the game's shortcuts share.
    KeyRow &column = settingsKeyRow(findKeyRow("Column formation"));
    settingsAssignKey(column, column.def, message);
    settingsAssignKey(column, {'R', 0}, message);
    printf("status: %s\n", message);

    for (int page = 0; page < PAGE_COUNT; ++page) {
        SettingsView view = {page, page == PAGE_CASTLE, nullptr, THEME_HIGHLIGHT};
        settingsMenuPlaceWidgets(layout, page);

        if (page == PAGE_TROOPS) {
            view.status = message;
            settingsKeyRow(findKeyRow("Dismount siege tower")).widget.capturing = true;
        }

        Canvas c;

        if (!canvasOpen(c, layout.panelW, layout.panelH)) {
            return;
        }

        settingsMenuPaint(c.dc, layout, view);

        char name[64];
        snprintf(name, sizeof(name), "settings-%s-%d.bmp", FILE_NAMES[page], scale);
        canvasSave(c, outDir, name);
    }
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

    paintSettings(argv[2], 100);
    paintSettings(argv[2], 60);
    paintHud(argv[2], 100);
    paintNotice(argv[2], 100);
    paintLobby(argv[2], 100);
    return 0;
}
