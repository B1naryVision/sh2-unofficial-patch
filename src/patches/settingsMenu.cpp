#include "settingsMenu.h"
#include "../core/overlayPanel.h"
#include "../core/overlaySkin.h"
#include "../core/overlayTheme.h"
#include "settingsRows.h"

// Design-space constants: what the panel measures at 1080p. Everything is scaled
// through overlayScaleBy, and the columns are measured from the font, so a long
// label moves the box instead of running into it (docs/features/ui-scale.md).
static const int D_LABEL_INDENT = 4; // labels sit this far inside a section
static const int D_PLATE_PAD = 6; // above and below the title on its plate
static const int D_SECTION_GAP = 10;
static const int D_SLIDER_W = 170;
static const int D_NAV_MIN_W = 130;

static const int TITLE_POINTS = 16;
static const int BODY_POINTS = 12;

static const char *TITLE = "Settings and Keys";
static const char *HINT = "Click a shortcut then press a key; drag a slider or click a switch.";
static const char *FOOTER1 =
    "Esc closes  -  [x] clears a shortcut  -  changes apply as you make them";
static const char *FOOTER2 = "* saved, but applies the next time you start the game";
static const char *FOOTER3 = "! saved, but this copy of the game could not be patched";
static const char *PROMPT = "Press any key...";
static const char *LONG_KEY = "Ctrl + Shift + Backspace";
static const char *HEAD_KEYS = "Shortcuts";
static const char *HEAD_OPTS = "Options";
static const char *RESET = "Reset this page";
static const char *RESET_ARMED = "Click to confirm";

static int maxInt(int a, int b) { return a > b ? a : b; }

static int pageKeyCount(int page) {
    int count = 0;

    for (int i = 0; i < settingsKeyRowCount(); ++i) {
        if (settingsKeyRow(i).page == page) {
            ++count;
        }
    }

    return count;
}

static int pageOptionCount(int page) {
    int count = 0;

    for (int i = 0; i < settingsOptionRowCount(); ++i) {
        if (settingsOptionRow(i).page == page) {
            ++count;
        }
    }

    return count;
}

// ── layout ──────────────────────────────────────────────────────────────────────
static int sectionHeight(const SettingsLayout &l, int rows) {
    return 2 * l.secPad + l.headH + rows * l.rowH;
}

static int optionsTop(const SettingsLayout &l, int page) {
    return l.bodyTop + sectionHeight(l, pageKeyCount(page)) + l.sectionGap;
}

static int firstRowTop(const SettingsLayout &l, int sectionTop) {
    return sectionTop + l.secPad + l.headH;
}

static void measureColumns(HFONT body, int pad, int &labelW, int &ctrlW, int &trailW) {
    ctrlW = maxInt(ctrlW, overlayPanelTextWidth(body, PROMPT) + pad);
    ctrlW = maxInt(ctrlW, overlayPanelTextWidth(body, LONG_KEY) + pad);

    for (int i = 0; i < settingsKeyRowCount(); ++i) {
        labelW = maxInt(labelW, overlayPanelTextWidth(body, settingsKeyRow(i).label));
    }

    for (int i = 0; i < settingsOptionRowCount(); ++i) {
        const OptionRow &row = settingsOptionRow(i);
        labelW = maxInt(labelW, overlayPanelTextWidth(body, row.label));

        for (int c = 0; c < row.choiceCount; ++c) {
            ctrlW = maxInt(ctrlW, overlayPanelTextWidth(body, row.choices[c]) + pad);
        }

        // Measured at both ends of the range, so the column never resizes as
        // the value changes under the player's mouse.
        char text[32];
        settingsOptionText(row, row.min, text, sizeof(text));
        trailW = maxInt(trailW, overlayPanelTextWidth(body, text));
        settingsOptionText(row, row.max, text, sizeof(text));
        trailW = maxInt(trailW, overlayPanelTextWidth(body, text));
    }
}

void settingsMenuBuild(SettingsLayout &l, int scale) {
    HFONT body = overlayPanelFont(BODY_POINTS, false, scale);
    HFONT title = overlayPanelFont(TITLE_POINTS, true, scale);
    const int line = overlayPanelLineHeight(body);
    const int titleLine = overlayPanelLineHeight(title);
    const int gap = overlayScaleBy(8, scale);
    const int pad = overlayScaleBy(10, scale);
    const int inset = overlaySkinFrameInset(SKIN_FRAME_ORNATE, scale);
    const int indent = overlayScaleBy(D_LABEL_INDENT, scale);

    l.scale = scale;
    l.secPad = overlaySkinSectionInset(scale);
    l.sectionGap = overlayScaleBy(D_SECTION_GAP, scale);

    // ── rows ──
    const int boxH = line + pad;
    l.boxTop = overlayScaleBy(3, scale);
    l.boxBottom = l.boxTop + boxH;
    l.labelY = l.boxTop + (boxH - line) / 2;
    l.rowH = boxH + overlayScaleBy(6, scale);
    l.headH = line + overlayScaleBy(4, scale);

    // ── page list ──
    int navW = maxInt(overlayScaleBy(D_NAV_MIN_W, scale), overlayPanelTextWidth(body, RESET) + pad);
    navW = maxInt(navW, overlayPanelTextWidth(body, RESET_ARMED) + pad);

    for (int i = 0; i < PAGE_COUNT; ++i) {
        navW = maxInt(navW, overlayPanelTextWidth(body, settingsPageName(i)) + pad);
    }

    l.frameL = inset;
    l.navL = l.frameL + l.secPad;
    l.navR = l.navL + navW;
    l.listR = l.navR + l.secPad;
    l.navH = boxH + overlayScaleBy(6, scale);
    l.navStep = l.navH + overlayScaleBy(6, scale);

    // ── page columns ──
    // One control column and one trailing column across both sections, so the
    // key boxes, the switches and the sliders all line up. The clear button is
    // square, as tall as a control.
    int labelW = 0;
    int ctrlW = overlayScaleBy(D_SLIDER_W, scale);
    int trailW = boxH;
    measureColumns(body, pad, labelW, ctrlW, trailW);

    l.pageL = l.listR + l.sectionGap;
    l.margin = l.pageL + l.secPad + indent;
    l.markX = l.margin + labelW + gap;
    l.ctrlL = l.markX + overlayPanelTextWidth(body, "*") + gap * 2;
    l.ctrlR = l.ctrlL + ctrlW;
    l.trailL = l.ctrlR + gap;
    l.clearR = l.trailL + boxH;
    l.frameR = l.trailL + trailW + indent + l.secPad;
    l.panelW = l.frameR + inset;

    // ── top to bottom ──
    l.plateTop = inset;
    l.titleY = l.plateTop + overlayScaleBy(D_PLATE_PAD, scale);
    l.plateBottom = l.titleY + titleLine + overlayScaleBy(D_PLATE_PAD, scale);
    l.hintY = l.plateBottom + overlayScaleBy(6, scale);
    l.bodyTop = l.hintY + line + overlayScaleBy(8, scale);
    l.navTop = l.bodyTop + l.secPad;

    int bodyH = 2 * l.secPad + (PAGE_COUNT + 2) * l.navStep;

    for (int i = 0; i < PAGE_COUNT; ++i) {
        const int pageH =
            sectionHeight(l, pageKeyCount(i)) + l.sectionGap + sectionHeight(l, pageOptionCount(i));
        bodyH = maxInt(bodyH, pageH);
    }

    l.bodyBottom = l.bodyTop + bodyH;
    l.resetTop = l.bodyBottom - l.secPad - l.navH;

    l.sepY = l.bodyBottom + overlayScaleBy(6, scale);
    l.footer1Y = l.sepY + overlaySkinDividerHeight(scale) + overlayScaleBy(2, scale);
    l.footer2Y = l.footer1Y + line + overlayScaleBy(2, scale);
    l.footer3Y = l.footer2Y + line + overlayScaleBy(2, scale);
    l.statusY = l.footer3Y + line + overlayScaleBy(2, scale);
    l.panelH = l.statusY + line + inset;
}

void settingsMenuPlaceWidgets(const SettingsLayout &l, int page) {
    int top = firstRowTop(l, l.bodyTop);

    for (int i = 0; i < settingsKeyRowCount(); ++i) {
        KeyRow &row = settingsKeyRow(i);

        if (row.page == page) {
            keybindWidgetInit(
                row.widget, settingsRowKey(row), l.ctrlL, top + l.boxTop, l.ctrlR, top + l.boxBottom
            );
            top += l.rowH;
        }
    }

    top = firstRowTop(l, optionsTop(l, page));

    for (int i = 0; i < settingsOptionRowCount(); ++i) {
        OptionRow &row = settingsOptionRow(i);

        if (row.page != page) {
            continue;
        }

        if (row.kind == OPTION_CHOICE) {
            optionWidgetInitChoice(
                row.widget, row.get(), row.choices, row.choiceCount, l.ctrlL, top + l.boxTop,
                l.ctrlR, top + l.boxBottom
            );
        } else {
            optionWidgetInitSlider(
                row.widget, row.get(), row.min, row.max, row.step, l.ctrlL, top + l.boxTop, l.ctrlR,
                top + l.boxBottom
            );
        }

        top += l.rowH;
    }
}

RECT settingsMenuPageButton(const SettingsLayout &l, int page) {
    const int top = l.navTop + page * l.navStep;
    return {l.navL, top, l.navR, top + l.navH};
}

RECT settingsMenuResetButton(const SettingsLayout &l) {
    return {l.navL, l.resetTop, l.navR, l.resetTop + l.navH};
}

RECT settingsMenuClearButton(const SettingsLayout &l, const RECT &control) {
    return {l.trailL, control.top, l.clearR, control.bottom};
}

// ── painting ────────────────────────────────────────────────────────────────────
static void paintButton(
    HDC dc, const SettingsLayout &l, const RECT &rc, const char *text, bool lit, COLORREF ink
) {
    const int textY = rc.top + (l.navH - (l.boxBottom - l.boxTop)) / 2 + l.labelY - l.boxTop;
    const OverlaySkinButton state = lit ? SKIN_BUTTON_LIT : SKIN_BUTTON_NORMAL;

    overlaySkinButton(dc, rc.left, rc.top, rc.right, rc.bottom, state);
    overlayPanelTextCentered(dc, rc.left, rc.right, textY, text, ink);
}

static void paintPageList(HDC dc, const SettingsLayout &l, const SettingsView &view) {
    overlaySkinSection(dc, l.frameL, l.bodyTop, l.listR, l.bodyBottom, l.scale);

    for (int i = 0; i < PAGE_COUNT; ++i) {
        const bool open = i == view.page;
        const COLORREF ink = open ? THEME_HIGHLIGHT : THEME_TEXT;
        paintButton(dc, l, settingsMenuPageButton(l, i), settingsPageName(i), open, ink);
    }

    const char *reset = view.resetArmed ? RESET_ARMED : RESET;
    const COLORREF ink = view.resetArmed ? THEME_HIGHLIGHT : THEME_DIM;
    paintButton(dc, l, settingsMenuResetButton(l), reset, view.resetArmed, ink);
}

struct RowMarks {
    bool restart;
    bool failed;
};

static void paintMark(HDC dc, const SettingsLayout &l, int top, bool restart, bool failed) {
    if (failed) {
        overlayPanelText(dc, l.markX, top + l.labelY, "!", THEME_BAD);
    } else if (restart) {
        overlayPanelText(dc, l.markX, top + l.labelY, "*", THEME_DIM);
    }
}

static void paintKeyRow(HDC dc, const SettingsLayout &l, int index, int top, RowMarks &marks) {
    const KeyRow &row = settingsKeyRow(index);

    if (row.kind == KEY_FIXED) {
        overlayPanelText(dc, l.margin, top + l.labelY, row.label, THEME_MUTED);
        overlayPanelTextCentered(dc, l.ctrlL, l.ctrlR, top + l.labelY, row.fixedText, THEME_MUTED);
        return;
    }

    const COLORREF ink = settingsRowConflicts(index) ? THEME_BAD : THEME_TEXT;
    const bool restart = settingsRowNeedsRestart(row);
    const bool failed = settingsRowFailed(row);

    overlayPanelText(dc, l.margin, top + l.labelY, row.label, ink);
    paintMark(dc, l, top, restart, failed);
    marks.restart = marks.restart || restart;
    marks.failed = marks.failed || failed;
    keybindWidgetDraw(row.widget, dc, nullptr);

    if (settingsRowClearable(row)) {
        const RECT clear = settingsMenuClearButton(l, row.widget.bounds);
        overlaySkinBox(dc, clear.left, clear.top, clear.right, clear.bottom, false);
        overlayPanelTextCentered(dc, clear.left, clear.right, top + l.labelY, "x", THEME_DIM);
    }
}

static void
paintOptionRow(HDC dc, const SettingsLayout &l, const OptionRow &row, int top, RowMarks &marks) {
    const bool failed = row.failed();
    char text[32];

    overlayPanelText(dc, l.margin, top + l.labelY, row.label, THEME_TEXT);
    paintMark(dc, l, top, false, failed);
    marks.failed = marks.failed || failed;
    optionWidgetDraw(row.widget, dc);
    settingsOptionText(row, row.widget.value, text, sizeof(text));

    if (text[0]) {
        overlayPanelText(dc, l.trailL, top + l.labelY, text, THEME_TEXT);
    }
}

static void paintSection(HDC dc, const SettingsLayout &l, int top, int rows, const char *head) {
    overlaySkinSection(dc, l.pageL, top, l.frameR, top + sectionHeight(l, rows), l.scale);
    overlayPanelText(dc, l.margin, top + l.secPad, head, THEME_HEAD);
}

static void paintPage(HDC dc, const SettingsLayout &l, int page, RowMarks &marks) {
    paintSection(dc, l, l.bodyTop, pageKeyCount(page), HEAD_KEYS);
    int top = firstRowTop(l, l.bodyTop);

    for (int i = 0; i < settingsKeyRowCount(); ++i) {
        if (settingsKeyRow(i).page == page) {
            paintKeyRow(dc, l, i, top, marks);
            top += l.rowH;
        }
    }

    const int optsTop = optionsTop(l, page);
    paintSection(dc, l, optsTop, pageOptionCount(page), HEAD_OPTS);
    top = firstRowTop(l, optsTop);

    for (int i = 0; i < settingsOptionRowCount(); ++i) {
        const OptionRow &row = settingsOptionRow(i);

        if (row.page == page) {
            paintOptionRow(dc, l, row, top, marks);
            top += l.rowH;
        }
    }
}

// The one line whose length is not known in advance.
static void paintStatus(HDC dc, const SettingsLayout &l, const SettingsView &view) {
    wchar_t text[SETTINGS_MESSAGE_MAX];
    const int len = MultiByteToWideChar(CP_ACP, 0, view.status, -1, text, SETTINGS_MESSAGE_MAX) - 1;
    const RECT rc = {l.frameL, l.statusY, l.frameR, l.panelH};
    const UINT format = DT_CENTER | DT_TOP | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS;

    if (len > 0) {
        overlayPanelDrawTextW(dc, text, len, rc, format, view.statusInk);
    }
}

void settingsMenuPaint(HDC dc, const SettingsLayout &l, const SettingsView &view) {
    RowMarks marks = {false, false};

    overlaySkinPanel(dc, l.panelW, l.panelH, SKIN_FRAME_ORNATE, l.scale);
    overlaySkinTitlePlate(dc, l.frameL, l.plateTop, l.frameR, l.plateBottom, l.scale);
    SelectObject(dc, overlayPanelFont(TITLE_POINTS, true, l.scale));
    overlayPanelTextCentered(dc, l.frameL, l.frameR, l.titleY, TITLE, THEME_TITLE);

    SelectObject(dc, overlayPanelFont(BODY_POINTS, false, l.scale));
    overlayPanelTextCentered(dc, l.frameL, l.frameR, l.hintY, HINT, THEME_DIM);

    paintPageList(dc, l, view);
    paintPage(dc, l, view.page, marks);

    overlaySkinDivider(dc, l.frameL, l.frameR, l.sepY, l.scale);
    overlayPanelTextCentered(dc, l.frameL, l.frameR, l.footer1Y, FOOTER1, THEME_DIM);

    if (marks.restart) {
        overlayPanelTextCentered(dc, l.frameL, l.frameR, l.footer2Y, FOOTER2, THEME_DIM);
    }

    if (marks.failed) {
        overlayPanelTextCentered(dc, l.frameL, l.frameR, l.footer3Y, FOOTER3, THEME_DIM);
    }

    if (view.status && view.status[0]) {
        paintStatus(dc, l, view);
    }
}
