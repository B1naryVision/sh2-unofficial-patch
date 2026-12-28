#pragma once
#include <windows.h>

// The settings menu's geometry and painting: a column of pages on the left and
// the open page on the right. Integer arithmetic and GDI only, so painting is
// safe inside the EndScene hook. See docs/features/settings-overlay.md.

struct SettingsLayout {
    int scale;
    int panelW, panelH;
    int frameL, frameR; // everything inside the ornate frame
    int plateTop, plateBottom, titleY, hintY;
    int bodyTop, bodyBottom; // the page list and the page
    int listR, navL, navR, navTop, navStep, navH;
    int resetTop;
    int pageL, margin; // the page's section boxes, and its label column
    int secPad, sectionGap, headH, rowH;
    int boxTop, boxBottom, labelY; // row-local
    int markX, ctrlL, ctrlR, trailL, clearR;
    int sepY, footer1Y, footer2Y, footer3Y, statusY;
};

struct SettingsView {
    int page;
    bool resetArmed; // one click in; the next one resets
    const char *status;
    COLORREF statusInk;
};

// Sized for the largest page, so changing page never moves the panel.
void settingsMenuBuild(SettingsLayout &l, int scale);

// Puts the open page's controls in place, showing the live values.
void settingsMenuPlaceWidgets(const SettingsLayout &l, int page);

RECT settingsMenuPageButton(const SettingsLayout &l, int page);
RECT settingsMenuResetButton(const SettingsLayout &l);
RECT settingsMenuClearButton(const SettingsLayout &l, const RECT &control);

void settingsMenuPaint(HDC dc, const SettingsLayout &l, const SettingsView &view);
