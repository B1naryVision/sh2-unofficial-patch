#include "optionWidget.h"
#include "overlayPanel.h"
#include "overlaySkin.h"
#include "overlayTheme.h"
#include <cstring>

// Drawn with the game's settings-screen art (overlaySkin.h), like keybindWidget,
// so the two control types read as one set. Integer arithmetic only; the host
// draws from inside the EndScene detour.

// Handle width as a fraction of the control height (6/5): the game's slider
// handle is a wide gold bar. In panel pixels, so it follows the host's scaling.
static const int HANDLE_NUM = 6;
static const int HANDLE_DEN = 5;

// Only one widget may be dragged at a time; this also backs
// optionWidgetDragActive(), which the host consults before swallowing motion.
static OptionWidget *s_dragging = nullptr;

// ── helpers ─────────────────────────────────────────────────────────────────────
static int clampInt(int v, int lo, int hi) {
    if (v < lo) {
        return lo;
    }

    if (v > hi) {
        return hi;
    }

    return v;
}

// Snaps to the nearest step above min, then clamps. Rounding is done on
// positive quantities only, so it does not depend on the sign of the division.
static int snap(const OptionWidget &w, int value) {
    int step = w.step > 0 ? w.step : 1;
    int rel = clampInt(value, w.min, w.max) - w.min;
    int snapped = w.min + ((rel + step / 2) / step) * step;

    return clampInt(snapped, w.min, w.max);
}

static int trackWidth(const OptionWidget &w) {
    int width = (int)(w.bounds.right - w.bounds.left);

    return width > 1 ? width : 1;
}

// Handle is inset by half its own width at both ends so its centre can reach
// the extremes of the track without the box leaving it.
static int handleWidth(const OptionWidget &w) {
    int height = (int)(w.bounds.bottom - w.bounds.top);
    int width = height * HANDLE_NUM / HANDLE_DEN;

    if (width < 4) {
        width = 4;
    }

    return width;
}

static int valueFromX(const OptionWidget &w, int x) {
    int half = handleWidth(w) / 2;
    int usable = trackWidth(w) - 2 * half;

    if (usable < 1) {
        usable = 1;
    }

    int rel = clampInt(x - ((int)w.bounds.left + half), 0, usable);
    int span = w.max - w.min;

    return snap(w, w.min + (rel * span + usable / 2) / usable);
}

static int xFromValue(const OptionWidget &w) {
    int half = handleWidth(w) / 2;
    int usable = trackWidth(w) - 2 * half;

    if (usable < 1) {
        usable = 1;
    }

    int span = w.max - w.min;

    if (span <= 0) {
        return (int)w.bounds.left + half;
    }

    return (int)w.bounds.left + half + ((w.value - w.min) * usable + span / 2) / span;
}

// ── state ───────────────────────────────────────────────────────────────────────
static void setBounds(OptionWidget &w, int left, int top, int right, int bottom) {
    w.bounds.left = left;
    w.bounds.top = top;
    w.bounds.right = right;
    w.bounds.bottom = bottom;
}

void optionWidgetInitSlider(
    OptionWidget &w, int value, int min, int max, int step, int left, int top, int right, int bottom
) {
    if (s_dragging == &w) {
        s_dragging = nullptr;
    }

    w.kind = OPTION_SLIDER;
    w.min = min;
    w.max = max > min ? max : min;
    w.step = step > 0 ? step : 1;
    w.choices = nullptr;
    w.choiceCount = 0;
    w.dragging = false;
    w.changed = false;
    w.value = snap(w, value);

    setBounds(w, left, top, right, bottom);
}

void optionWidgetInitChoice(
    OptionWidget &w, int value, const char *const *choices, int choiceCount, int left, int top,
    int right, int bottom
) {
    if (s_dragging == &w) {
        s_dragging = nullptr;
    }

    w.kind = OPTION_CHOICE;
    w.choices = choices;
    w.choiceCount = choiceCount > 0 ? choiceCount : 1;
    w.min = 0;
    w.max = w.choiceCount - 1;
    w.step = 1;
    w.dragging = false;
    w.changed = false;
    w.value = clampInt(value, 0, w.max);

    setBounds(w, left, top, right, bottom);
}

bool optionWidgetHit(const OptionWidget &w, int x, int y) {
    return x >= (int)w.bounds.left && x < (int)w.bounds.right && y >= (int)w.bounds.top &&
           y < (int)w.bounds.bottom;
}

void optionWidgetSetValue(OptionWidget &w, int value) {
    if (w.kind == OPTION_CHOICE) {
        w.value = clampInt(value, 0, w.max);
        return;
    }

    w.value = snap(w, value);
}

bool optionWidgetOnMouseDown(OptionWidget &w, int x, int y) {
    if (!optionWidgetHit(w, x, y)) {
        return false;
    }

    if (w.kind == OPTION_CHOICE) {
        w.value = (w.value + 1) % w.choiceCount;
        w.changed = true;
        return true;
    }

    int next = valueFromX(w, x);

    w.dragging = true;
    s_dragging = &w;

    if (next == w.value) {
        return false;
    }

    w.value = next;
    w.changed = true;
    return true;
}

bool optionWidgetOnMouseMove(OptionWidget &w, int x) {
    if (!w.dragging) {
        return false;
    }

    int next = valueFromX(w, x);

    if (next == w.value) {
        return false;
    }

    w.value = next;
    w.changed = true;
    return true;
}

bool optionWidgetOnMouseUp(OptionWidget &w) {
    if (!w.dragging) {
        return false;
    }

    w.dragging = false;

    if (s_dragging == &w) {
        s_dragging = nullptr;
    }

    return true;
}

bool optionWidgetDragActive() { return s_dragging != nullptr; }

bool optionWidgetTakeChanged(OptionWidget &w) {
    bool changed = w.changed;

    w.changed = false;
    return changed;
}

// ── drawing ─────────────────────────────────────────────────────────────────────
// Vertical position of one line of the selected font, centred in the box.
static int textTop(const OptionWidget &w, HDC dc) {
    TEXTMETRICW tm = {};
    GetTextMetricsW(dc, &tm);

    return (int)w.bounds.top + ((int)(w.bounds.bottom - w.bounds.top) - tm.tmHeight) / 2;
}

// A two-way choice named "Off"/"On" is a switch, drawn as the settings screen
// draws one: the tick or cross, then the state beside it. The click target is
// still the whole box.
static bool isSwitch(const OptionWidget &w) {
    if (w.choiceCount != 2 || !w.choices || !w.choices[0] || !w.choices[1]) {
        return false;
    }

    return strcmp(w.choices[0], "Off") == 0 && strcmp(w.choices[1], "On") == 0;
}

static void drawSwitch(const OptionWidget &w, HDC dc) {
    int side = (int)(w.bounds.bottom - w.bounds.top);
    int l = (int)w.bounds.left;
    int t = (int)w.bounds.top;
    bool on = w.value == 1;

    overlaySkinCheck(dc, l, t, l + side, t + side, on);
    overlayPanelText(dc, l + side + side / 3, textTop(w, dc), w.choices[w.value], THEME_TEXT);
}

static void drawChoice(const OptionWidget &w, HDC dc) {
    if (isSwitch(w)) {
        drawSwitch(w, dc);
        return;
    }

    const char *name = "";

    if (w.choices && w.value >= 0 && w.value < w.choiceCount && w.choices[w.value]) {
        name = w.choices[w.value];
    }

    overlaySkinButton(
        dc, w.bounds.left, w.bounds.top, w.bounds.right, w.bounds.bottom, SKIN_BUTTON_NORMAL
    );
    overlayPanelTextCentered(dc, w.bounds.left, w.bounds.right, textTop(w, dc), name, THEME_TEXT);
}

static void drawSlider(const OptionWidget &w, HDC dc) {
    overlaySkinSliderTrack(dc, w.bounds.left, w.bounds.top, w.bounds.right, w.bounds.bottom);

    int handleX = xFromValue(w);
    int half = handleWidth(w) / 2;

    overlaySkinSliderThumb(dc, handleX - half, w.bounds.top, handleX + half, w.bounds.bottom);
}

void optionWidgetDraw(const OptionWidget &w, HDC dc) {
    if (w.kind == OPTION_CHOICE) {
        drawChoice(w, dc);
        return;
    }

    drawSlider(w, dc);
}
