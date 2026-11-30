#pragma once
#include <windows.h>

// The game's own menu art, drawn into the patch's overlay panels so they look
// like part of Stronghold 2: leather backgrounds, gilt frames, the maroon
// load/save buttons, the settings screen's check and cross switches, and the
// Junius serif the menus are set in.
//
// Nothing is shipped: every image is read from the player's own install (the
// loose files under `ui\`) the first time a panel paints. A piece that cannot be
// loaded is drawn as a flat stand-in in the same colours (overlayTheme.h), so a
// missing or modded file changes the look, never the layout.
//
// Every call paints into the GDI bitmap selected into `dc` (a panel's
// overlayPanelBeginPaint DC). Coordinates are panel pixels. All of it is
// integer-only and safe on the render path. See docs/features/ui-skin.md.

enum OverlaySkinFrame {
    // The settings screen's frame: copper Celtic corners on a dark leather
    // border. For panels that take over the screen (settings, lobby).
    SKIN_FRAME_ORNATE,
    // A thin gilt edge on leather, for panels drawn over the battlefield.
    SKIN_FRAME_HUD,
};

enum OverlaySkinButton {
    SKIN_BUTTON_NORMAL,
    SKIN_BUTTON_LIT, // listening, selected or ready to press
    SKIN_BUTTON_DISABLED,
};

// How far content must stay inside the panel edge for `kind`, in panel pixels.
// Independent of whether the art loaded, so a fallback never moves anything.
int overlaySkinFrameInset(OverlaySkinFrame kind, int scale);

// Fills the whole panel (w x h) with leather and draws its frame.
void overlaySkinPanel(HDC dc, int w, int h, OverlaySkinFrame kind, int scale);

// A recessed gilt box for grouping rows, and the padding its content needs.
int overlaySkinSectionInset(int scale);
void overlaySkinSection(HDC dc, int l, int t, int r, int b, int scale);

// The engraved plate a panel's title sits on.
void overlaySkinTitlePlate(HDC dc, int l, int t, int r, int b, int scale);

// The brown, gold-ruled strip the load/save list uses as its column heading.
void overlaySkinHeaderBar(HDC dc, int l, int t, int r, int b);

void overlaySkinButton(HDC dc, int l, int t, int r, int b, OverlaySkinButton state);

// The settings screen's switch: a green tick when on, a red cross when off.
void overlaySkinCheck(HDC dc, int l, int t, int r, int b, bool on);

// An empty framed square or cell, for small buttons and editable numbers.
void overlaySkinBox(HDC dc, int l, int t, int r, int b, bool lit);

// A warm gold wash over the rectangle, leaving the leather visible through it:
// the selected row of a list.
void overlaySkinHighlight(HDC dc, int l, int t, int r, int b);

// The settings screen's arrow buttons (left or right).
void overlaySkinArrow(HDC dc, int l, int t, int r, int b, bool right);

// The settings screen's slider: a groove centred in the rectangle, and the
// gold handle drawn into its own rectangle.
void overlaySkinSliderTrack(HDC dc, int l, int t, int r, int b);
void overlaySkinSliderThumb(HDC dc, int l, int t, int r, int b);

// The same groove with its part up to `fillRight` washed gold: a progress bar.
void overlaySkinSliderProgress(HDC dc, int l, int t, int r, int b, int fillRight);

// The scrolled rule with a gold ornament in the middle, spanning l..r with its
// top at `top`; overlaySkinDividerHeight is the height it takes.
int overlaySkinDividerHeight(int scale);
void overlaySkinDivider(HDC dc, int l, int r, int top, int scale);

// The face name of the game's menu font once it is registered for this process
// (privately, nothing is installed), or null when it could not be.
const wchar_t *overlaySkinFontFace();

// Points the skin at a game directory other than the running exe's. Only the
// standalone preview (tools/skin-preview) calls it; the patch reads the art from
// the directory of the game it is loaded into. Call before anything is drawn.
void overlaySkinSetGameDir(const wchar_t *dir);
