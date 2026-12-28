#pragma once
#include <windows.h>

// The one palette every patch panel draws with, taken from the game's own menus:
// gold headings and cream text on dark leather. Panels name a role, never an
// RGB, so a change here restyles all of them. See docs/features/ui-skin.md.

// Text.
static const COLORREF THEME_TITLE = RGB(240, 206, 120); // panel titles
static const COLORREF THEME_HEAD = RGB(226, 190, 104); // section and column heads
static const COLORREF THEME_TEXT = RGB(238, 228, 204); // body text and values
static const COLORREF THEME_DIM = RGB(184, 164, 126); // hints, footers, units
static const COLORREF THEME_MUTED = RGB(140, 126, 100); // unset or unavailable
static const COLORREF THEME_HIGHLIGHT = RGB(255, 226, 140); // the thing being edited
static const COLORREF THEME_GOOD = RGB(156, 208, 112);
static const COLORREF THEME_BAD = RGB(236, 104, 80);
static const COLORREF THEME_SHADOW = RGB(12, 9, 5); // drop shadow under all text

// On the ground, not in a panel: the edge of the King of the Hill area.
static const COLORREF THEME_HILL_RING = RGB(64, 226, 72);

// Statistic categories, kept distinct from one another but warmed to sit on
// leather. Head = column heading, row = its values.
static const COLORREF THEME_GOLD_HEAD = RGB(240, 200, 100);
static const COLORREF THEME_GOLD_ROW = RGB(236, 222, 178);
static const COLORREF THEME_HONOUR_HEAD = RGB(150, 196, 232);
static const COLORREF THEME_HONOUR_ROW = RGB(208, 226, 236);
static const COLORREF THEME_UNITS_HEAD = RGB(164, 214, 120);
static const COLORREF THEME_UNITS_ROW = RGB(214, 232, 196);
static const COLORREF THEME_KILLS_HEAD = RGB(236, 136, 112);
static const COLORREF THEME_KILLS_ROW = RGB(240, 214, 202);

// Flat stand-ins, used only where a piece of the game's art could not be
// loaded, so a missing file degrades to the same colours rather than to grey.
static const COLORREF THEME_FLAT_LEATHER = RGB(52, 46, 30);
static const COLORREF THEME_FLAT_INSET = RGB(40, 36, 22);
static const COLORREF THEME_FLAT_GOLD = RGB(178, 144, 64);
static const COLORREF THEME_FLAT_BUTTON = RGB(64, 14, 12);
static const COLORREF THEME_FLAT_BUTTON_LIT = RGB(104, 34, 24);
static const COLORREF THEME_FLAT_DISABLED = RGB(70, 64, 58);
static const COLORREF THEME_FLAT_TRACK = RGB(30, 24, 14);
static const COLORREF THEME_FLAT_HEADER = RGB(88, 42, 18);
