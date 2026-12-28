#include "recoveryLobby.h"

#include "../core/cleanFpu.h"
#include "../core/d3dHook.h"
#include "../core/exeBase.h"
#include "../core/frameTick.h"
#include "../core/gameWString.h"
#include "../core/overlayPanel.h"
#include "../core/overlaySkin.h"
#include "../core/overlayTheme.h"
#include "../core/screens.h"
#include "../core/steamLobby.h"
#include "../patches/handshake.h"
#include "../patches/matchRules.h"
#include "../version.h"
#include "recoverySave.h"
#include "recoveryStart.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include <windows.h>

// The lobby already decides who gets which castle, shows it on its minimap and
// sends it to every player, so the castle a lobby slot holds is the whole
// assignment, and the host changes it on that minimap as in any match. This panel
// only shows it against the saved players. The start (recoveryStart.cpp) reads the
// same castles.
//
// Everything that touches the lobby runs on the frame tick, inside cleanFpu. The
// render callback only paints.
static const uintptr_t SCREEN_PTR_RVA = 0xec5f28; // the lobby screen, see core/screens.cpp
static const uintptr_t SCREEN_VTABLE_RVA = 0x5e2c54;
static const uintptr_t MESSAGE_SLOT_RVA = 0x5e2c54; // slot 0
static const uintptr_t MESSAGE_RVA = 0x2a25c0; // bool handler(const int16_t *message)
static const int16_t MESSAGE_CLICKED = 0x66;
static const int16_t MESSAGE_START = 0x1065;
static const uintptr_t OFFER_SLOT_RVA = 0x5e2c48; // the lobby's network listener
static const uintptr_t OFFER_RVA = 0x29f040; // void onOffer(peer, transfer), a file from the host
static const uint32_t TRANSFER_NAME_OFF = 0x18; // std::wstring, relative to the Maps folder
static const uint32_t TRANSFER_KEY_OFF = 0x34;

static const uintptr_t SETUP_RVA = 0x69d920; // the lobby's GameDescription
static const uint32_t SETUP_KEY_OFF = 0x1c; // identifies the map file's contents
static const uint32_t SETUP_CASTLE_OFF = 0x4bf; // s8[11], the castle each slot holds
static const uint32_t SETUP_KIND_OFF = 0x4ca; // s8[11]
static const uint32_t SETUP_PEER_OFF = 0x4d8; // u32[11]
static const uint32_t SETUP_NAME_OFF = 0x504; // std::wstring[11]
static const uint32_t SETUP_NAME_STRIDE = 0x1c;
static const int8_t KIND_HUMAN = -1;
static const int8_t KIND_EMPTY = -3;

static const uintptr_t GIVE_CASTLE_RVA = 0x59c30; // setup.give(slot, castle), swaps holders
static const uintptr_t REFRESH_RVA = 0x2a1a90; // screen.refresh(true): redraw, and tell everyone
static const uintptr_t MINIMAP_CASTLES_RVA = 0xdc2928; // 16 bytes a castle: +0xc s16 x, y (0..255)
// The picked map's picture and the castle each spot belongs to (low 7 bits), both
// 256 x 256 with the bottom row first. A save stores them, so they show the match.
static const uintptr_t MAP_PICTURE_RVA = 0xdc2b44; // D3DCOLOR
static const uintptr_t TERRITORY_RVA = 0x19712c4; // u8
static const int MAP_CELLS = 256;
static const uintptr_t COLOURS_RVA = 0x68dd90; // D3DCOLOR[11]
static const uintptr_t MAP_LIST_RVA = 0xec3940;
static const uintptr_t LISTED_MAP_RVA = 0x262770; // list.at(index, nullptr), null past the end
static const uint32_t LISTED_NAME_OFF = 8; // std::wstring, the file name
static const uint32_t LISTED_KEY_OFF = 0x40;
static const uintptr_t REREAD_MAPS_RVA = 0x266840; // list.reread()
static const uintptr_t LOCAL_PEER_RVA = 0x26cd8b4;
static const uintptr_t PRIMARY_PEER_RVA = 0x26cd828; // the host
static const uint32_t NO_PEER = 0xffffffff;

static const DWORD RETRY_MS = 1000; // a map still on its way from the host
static const BYTE PANEL_ALPHA = 245;
static const int TITLE_POINTS = 11;
static const int BODY_POINTS = 10;
static const int NAME_CAP = 40;

// Design pixels at 1080p; scaled through overlayScaleBy.
static const int D_GAP = 12;
static const int D_ROW_PAD = 8;
static const int D_COLOUR_BOX = 14;
static const int D_CASTLE = 13;
static const int ONE_COLUMN_ROWS = 4;

// The panel covers the lobby's starting-gold and rank controls, which a match in
// progress has no use for, and nothing else: the player list and its buttons end
// above it, the chat starts below. In thousandths of the screen height, across
// from the middle of the screen: the lobby is a 4:3 picture centred in the window.
static const int PANEL_LEFT = -568;
static const int PANEL_RIGHT = 187;
static const int PANEL_TOP = 442;
static const int PANEL_BOTTOM = 623;

static const char *TITLE = "Recovered match";
static const wchar_t *ABOUT =
    L"This is how the match was set up and where the players were when it was saved.";
static const wchar_t *DIFFERS =
    L"Warning: not exactly the real match. The replay it was made from went wrong at ";
static const char *THEN_HEAD = "Played by";
static const char *NOW_HEAD = "Plays now";
static const wchar_t *NOBODY = L"nobody (stays idle)";

struct Row {
    int castle;
    int slot; // the lobby slot that holds the castle, 0 for nobody
    int mapX, mapY;
    COLORREF colour;
    wchar_t name[NAME_CAP];
    wchar_t holder[NAME_CAP];
};

// Compared as bytes to decide on a repaint, so always built from zero.
struct Content {
    int rowCount;
    Row rows[RECOVERY_PLAYERS];
    bool ready;
    wchar_t status[128];
    uint32_t differsAt;
    uint32_t picture; // changes with the map's picture
    int scale, renderW, renderH;
};

struct Layout {
    int margin, lineH, mapSize;
    int statusX, statusY, aboutY, headY, rowsTop;
    int listX, columnW, columnStep, rowH, columnRows, columns;
};

static RecoveryInfo s_info;
static bool s_selected = false; // the lobby's map is a recovery map, described by s_info
static std::wstring s_path; // the map s_selected and s_info were read from
static uint32_t s_key = 0;
static DWORD s_readMs = 0;
static bool s_read = false;
static uint32_t s_greeted[RECOVERY_PLAYERS]; // peers already offered their old castle

static Content s_content;
static Layout s_layout;
static OverlayPanel s_panel;
static bool s_visible = false; // lowered while the content is rebuilt
static bool s_built = false;

static WNDPROC s_origWndProc = nullptr;
typedef uint32_t(__attribute__((thiscall)) * MessageFn)(void *, const int16_t *);
static MessageFn s_stockMessage = nullptr;
typedef void(__attribute__((thiscall)) * OfferFn)(void *, void *, uintptr_t);
static OfferFn s_stockOffer = nullptr;

// ── The lobby's setup ───────────────────────────────────────────────────────

static uintptr_t setup() { return exeBase() + SETUP_RVA; }

static uint32_t read32(uintptr_t address) { return *(const volatile uint32_t *)address; }

static uintptr_t lobbyScreen() {
    const uintptr_t screen = read32(exeBase() + SCREEN_PTR_RVA);
    return screen && read32(screen) == exeBase() + SCREEN_VTABLE_RVA ? screen : 0;
}

static bool onNetwork() { return read32(exeBase() + LOCAL_PEER_RVA) != NO_PEER; }

static bool localIsHost() {
    return read32(exeBase() + LOCAL_PEER_RVA) == read32(exeBase() + PRIMARY_PEER_RVA);
}

static int8_t slotKind(int slot) { return *(const int8_t *)(setup() + SETUP_KIND_OFF + slot); }

static int slotCastle(int slot) { return *(const int8_t *)(setup() + SETUP_CASTLE_OFF + slot); }

static uint32_t slotPeer(int slot) { return read32(setup() + SETUP_PEER_OFF + (uint32_t)slot * 4); }

static std::u16string slotName(int slot) {
    const GameWString *name =
        (const GameWString *)(setup() + SETUP_NAME_OFF + (uint32_t)slot * SETUP_NAME_STRIDE);
    const wchar_t *text = gameWStringText(name);
    return text ? std::u16string((const char16_t *)text, name->size) : std::u16string();
}

// The saved player whose castle this is, or 0. Only castles still held count.
static int playerOfCastle(int castle) {
    for (int player = 1; player < RECOVERY_PLAYERS; ++player) {
        const RecoveryPlayer &saved = s_info.players[player];

        if (saved.used && saved.alive && saved.castle == castle) {
            return player;
        }
    }

    return 0;
}

static int holderOfCastle(int castle) {
    for (int slot = 1; slot < RECOVERY_PLAYERS; ++slot) {
        if (slotKind(slot) != KIND_EMPTY && slotCastle(slot) == castle) {
            return slot;
        }
    }

    return 0;
}

static int freePlayer() {
    for (int player = 1; player < RECOVERY_PLAYERS; ++player) {
        const RecoveryPlayer &saved = s_info.players[player];

        if (saved.used && saved.alive && !holderOfCastle(saved.castle)) {
            return player;
        }
    }

    return 0;
}

static void giveCastle(int slot, int castle) {
    typedef void(__attribute__((thiscall)) * GiveFn)(uintptr_t, uint32_t, int);
    ((GiveFn)(exeBase() + GIVE_CASTLE_RVA))(setup(), (uint32_t)slot, castle);
}

static void refreshLobby(uintptr_t screen) {
    typedef void(__attribute__((thiscall)) * RefreshFn)(uintptr_t, int);
    ((RefreshFn)(exeBase() + REFRESH_RVA))(screen, 1);
}

// Why the match cannot start yet, or an empty string.
static std::wstring startBlocker() {
    LobbyPlayer members[LOBBY_MAX_MEMBERS];
    wchar_t version[16];
    swprintf(version, 16, L"%hs", PATCH_VERSION);

    if (!onNetwork()) {
        return L"A recovered match can only be continued in a multiplayer lobby";
    }

    const int count = handshakePlayers(members, LOBBY_MAX_MEMBERS);

    if (count == 0) {
        return L"Waiting for the Steam lobby...";
    }

    for (int i = 0; i < count; ++i) {
        const LobbyPlayer &member = members[i];
        const std::wstring name = member.name[0] ? member.name : L"Someone";

        if (member.state == PATCH_NOT_IN_LOBBY) {
            return name + L" is connected but not in the Steam lobby";
        }

        if (member.state != PATCH_FOUND || member.protocol != HANDSHAKE_PROTOCOL ||
            !(member.rules & CAP_RECOVERY)) {
            return name + L" needs Unofficial Patch " + version;
        }
    }

    if (s_info.rules & ~handshakeCommonRules()) {
        return L"This match needs rules that not everyone's patch has";
    }

    for (int slot = 1; slot < RECOVERY_PLAYERS; ++slot) {
        if (slotKind(slot) != KIND_EMPTY && slotKind(slot) != KIND_HUMAN) {
            return L"Remove the computer players: they cannot join a recovered match";
        }

        if (slotKind(slot) == KIND_HUMAN && !playerOfCastle(slotCastle(slot))) {
            return (const wchar_t *)slotName(slot).c_str() + std::wstring(L" has no castle");
        }
    }

    return std::wstring();
}

// ── The map ─────────────────────────────────────────────────────────────────

// Reads the picked map's header when the map changes. A guest can be shown a map
// that is still being sent, so a file that will not open is tried again.
static void readSelectedMap() {
    const GameWString *path = (const GameWString *)setup();
    const wchar_t *text = gameWStringText(path);
    const uint32_t key = read32(setup() + SETUP_KEY_OFF);
    const std::wstring now = text ? std::wstring(text, path->size) : std::wstring();
    const bool changed = now != s_path || key != s_key;

    if (!changed && (s_read || GetTickCount() - s_readMs < RETRY_MS)) {
        return;
    }

    if (changed) {
        memset(s_greeted, 0, sizeof(s_greeted));
    }

    s_path = now;
    s_key = key;
    s_readMs = GetTickCount();
    s_selected = !now.empty() && recoveryReadMap(now.c_str(), &s_info);
    s_read = now.empty() || GetFileAttributesW(now.c_str()) != INVALID_FILE_ATTRIBUTES;
}

// ── The host's side ─────────────────────────────────────────────────────────

// A player under the name they had in the saved match gets their own castle back,
// once: after that the host's choice stands.
static bool offerOldCastles() {
    bool changed = false;

    for (int slot = 1; slot < RECOVERY_PLAYERS; ++slot) {
        const uint32_t peer = slotPeer(slot);
        const std::u16string name = slotName(slot);

        if (slotKind(slot) != KIND_HUMAN || peer == s_greeted[slot] || name.empty()) {
            continue;
        }

        s_greeted[slot] = peer;

        for (int player = 1; player < RECOVERY_PLAYERS; ++player) {
            const RecoveryPlayer &saved = s_info.players[player];

            if (!saved.used || !saved.alive || saved.name != name ||
                slotCastle(slot) == saved.castle) {
                continue;
            }

            const int holder = holderOfCastle(saved.castle);

            if (!holder || slotName(holder) != name) {
                giveCastle(slot, saved.castle);
                changed = true;
                break;
            }
        }
    }

    return changed;
}

// The lobby hands out every castle on the map, ruins included.
static bool leaveFallenCastles() {
    bool changed = false;

    for (int slot = 1; slot < RECOVERY_PLAYERS; ++slot) {
        const int player = freePlayer();

        if (player && slotKind(slot) == KIND_HUMAN && !playerOfCastle(slotCastle(slot))) {
            giveCastle(slot, s_info.players[player].castle);
            changed = true;
        }
    }

    return changed;
}

// ── The panel ───────────────────────────────────────────────────────────────

static void copyName(wchar_t *out, const std::u16string &name) {
    wcsncpy(out, (const wchar_t *)name.c_str(), NAME_CAP - 1);
}

static void readContent(Content &c) {
    memset(&c, 0, sizeof(c));
    c.differsAt = s_info.differsAt;

    for (int player = 1; player < RECOVERY_PLAYERS; ++player) {
        const RecoveryPlayer &saved = s_info.players[player];

        if (!saved.used || !saved.alive) {
            continue;
        }

        Row &row = c.rows[c.rowCount++];
        row.castle = saved.castle;
        row.slot = holderOfCastle(saved.castle);
        copyName(row.name, saved.name);
        const uint32_t colour = read32(exeBase() + COLOURS_RVA + (uint32_t)player * 4);
        row.colour = RGB((colour >> 16) & 0xff, (colour >> 8) & 0xff, colour & 0xff);

        if (saved.castle >= 0 && saved.castle < 31) {
            const uint32_t place =
                read32(exeBase() + MINIMAP_CASTLES_RVA + (uint32_t)saved.castle * 16 + 0xc);
            row.mapX = (int16_t)place;
            row.mapY = (int16_t)(place >> 16);
        }

        if (row.slot) {
            copyName(row.holder, slotName(row.slot));
        }
    }

    // A sample is enough to notice another map, or the same one still being read.
    const uint32_t *picture = (const uint32_t *)(exeBase() + MAP_PICTURE_RVA);

    for (int i = 0; i < MAP_CELLS * MAP_CELLS; i += 61) {
        c.picture = c.picture * 31 + picture[i];
    }

    const std::wstring blocker = startBlocker();
    c.ready = blocker.empty();
    wcsncpy(c.status, c.ready ? L"Ready to continue" : blocker.c_str(), 127);
    c.renderW = 1920;
    c.renderH = 1080;
    d3dBackbufferSize(c.renderW, c.renderH);
    c.scale = overlayScalePercent();

    // The space grows with the screen but not with the player's own UI scale.
    if (c.scale > c.renderH * 100 / 1080) {
        c.scale = c.renderH * 100 / 1080;
    }
}

// The space is fixed, so a list that does not fit takes a second column and then
// closer rows.
static void buildLayout() {
    const Content &c = s_content;
    const HFONT titleFont = overlayPanelFont(TITLE_POINTS, true, c.scale);
    const int titleH = overlayPanelLineHeight(titleFont);
    const int gap = overlayScaleBy(D_GAP, c.scale);
    const int top = PANEL_TOP * c.renderH / 1000;
    const int height = PANEL_BOTTOM * c.renderH / 1000 - top;
    const int right = c.renderW / 2 + PANEL_RIGHT * c.renderH / 1000;
    int left = c.renderW / 2 + PANEL_LEFT * c.renderH / 1000;
    Layout &l = s_layout;

    if (left < 0) {
        left = 0;
    }

    l.margin = overlaySkinFrameInset(SKIN_FRAME_HUD, c.scale);
    l.lineH = overlayPanelLineHeight(overlayPanelFont(BODY_POINTS, false, c.scale));
    l.mapSize = height - 2 * l.margin;
    l.listX = l.margin + l.mapSize + gap;
    l.statusX = l.listX + overlayPanelTextWidth(titleFont, TITLE) + gap;
    l.statusY = l.margin + titleH - l.lineH;
    l.aboutY = l.margin + titleH;
    l.headY = l.aboutY + l.lineH + gap / 2;
    l.rowsTop = l.headY + l.lineH;
    const int rowsH = height - l.margin - l.rowsTop;

    l.columns = c.rowCount > ONE_COLUMN_ROWS ? 2 : 1;
    l.columnRows = std::max((c.rowCount + l.columns - 1) / l.columns, 1);
    l.rowH = l.lineH + overlayScaleBy(D_ROW_PAD, c.scale);

    if (l.rowH * l.columnRows > rowsH) {
        l.rowH = rowsH / l.columnRows;
    }

    l.columnStep = (right - left - l.margin - l.listX + gap) / l.columns;
    l.columnW = l.columnStep - gap;
    overlayPanelSetBounds(s_panel, left, top, right - left, height);
}

static void drawName(HDC dc, int l, int r, int y, const wchar_t *text, COLORREF colour) {
    const RECT box = {l, y, r, y + s_layout.lineH};
    // Another player's name: never interpreted, and cut to its column.
    overlayPanelDrawTextW(
        dc, text, (int)wcslen(text), box, DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS, colour
    );
}

// The saved match's map, each player's land in their colour.
static void paintMap(HDC dc) {
    const uint32_t *picture = (const uint32_t *)(exeBase() + MAP_PICTURE_RVA);
    const uint8_t *territory = (const uint8_t *)(exeBase() + TERRITORY_RVA);
    const int size = s_layout.mapSize;
    std::vector<uint32_t> pixels((size_t)size * size);
    bool owned[128] = {};
    uint32_t tint[128] = {};

    for (int i = 0; i < s_content.rowCount; ++i) {
        const Row &row = s_content.rows[i];
        owned[row.castle & 0x7f] = true;
        tint[row.castle & 0x7f] = (uint32_t)GetRValue(row.colour) << 16 |
                                  (uint32_t)GetGValue(row.colour) << 8 | GetBValue(row.colour);
    }

    for (int y = 0; y < size; ++y) {
        const int y0 = y * MAP_CELLS / size;
        const int y1 = std::max((y + 1) * MAP_CELLS / size, y0 + 1);

        for (int x = 0; x < size; ++x) {
            const int x0 = x * MAP_CELLS / size;
            const int x1 = std::max((x + 1) * MAP_CELLS / size, x0 + 1);
            uint32_t red = 0, green = 0, blue = 0, count = 0;

            for (int cy = y0; cy < y1; ++cy) {
                for (int cx = x0; cx < x1; ++cx) {
                    const int cell = (MAP_CELLS - 1 - cy) * MAP_CELLS + cx;
                    const uint32_t castle = territory[cell] & 0x7f;
                    uint32_t colour = picture[cell];

                    if (owned[castle]) {
                        colour = ((colour >> 1) & 0x7f7f7f) + ((tint[castle] >> 1) & 0x7f7f7f);
                    }

                    red += (colour >> 16) & 0xff;
                    green += (colour >> 8) & 0xff;
                    blue += colour & 0xff;
                    ++count;
                }
            }

            pixels[(size_t)y * size + x] = red / count << 16 | green / count << 8 | blue / count;
        }
    }

    BITMAPINFO info = {};
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = size;
    info.bmiHeader.biHeight = -size; // top row first
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    SetDIBitsToDevice(
        dc, s_layout.margin, s_layout.margin, size, size, 0, 0, 0, size, pixels.data(), &info,
        DIB_RGB_COLORS
    );
    overlayPanelFrame(
        dc, s_layout.margin, s_layout.margin, s_layout.margin + size, s_layout.margin + size,
        THEME_SHADOW
    );
}

// A small tower, `size` pixels square, centred on a point.
static void paintCastle(HDC dc, int x, int y, int size, COLORREF colour) {
    const int part = std::max(size / 5, 1);
    const int left = x - part * 5 / 2;
    const int top = y - part * 5 / 2;

    // The outline first, one pixel larger all round.
    for (int edge = 1; edge >= 0; --edge) {
        const COLORREF fill = edge ? THEME_SHADOW : colour;

        for (int i = 0; i < 5; i += 2) {
            overlayPanelFill(
                dc, left + i * part - edge, top - edge, left + (i + 1) * part + edge,
                top + 2 * part + edge, fill
            );
        }

        overlayPanelFill(
            dc, left - edge, top + part - edge, left + 5 * part + edge, top + 2 * part + edge, fill
        );
        overlayPanelFill(
            dc, left + part - edge, top + 2 * part - edge, left + 4 * part + edge,
            top + 5 * part + edge, fill
        );
    }

    overlayPanelFill(dc, left + part, top + part, left + 4 * part, top + 3 * part, colour);
}

static void paintPanel(HDC dc) {
    const Content &c = s_content;
    const Layout &l = s_layout;
    const int box = overlayScaleBy(D_COLOUR_BOX, c.scale);
    const int gap = overlayScaleBy(D_GAP, c.scale);

    overlaySkinPanel(dc, s_panel.w, s_panel.h, SKIN_FRAME_HUD, c.scale);
    paintMap(dc);
    SelectObject(dc, overlayPanelFont(TITLE_POINTS, true, c.scale));
    overlayPanelText(dc, l.listX, l.margin, TITLE, THEME_TITLE);
    SelectObject(dc, overlayPanelFont(BODY_POINTS, false, c.scale));
    drawName(
        dc, l.statusX, s_panel.w - l.margin, l.statusY, c.status, c.ready ? THEME_GOOD : THEME_BAD
    );

    if (c.differsAt == RECOVERY_MATCHES) {
        drawName(dc, l.listX, s_panel.w - l.margin, l.aboutY, ABOUT, THEME_TEXT);
    } else {
        const std::wstring warning = DIFFERS + recoveryTimeText(c.differsAt) + L".";
        drawName(dc, l.listX, s_panel.w - l.margin, l.aboutY, warning.c_str(), THEME_BAD);
    }

    for (int column = 0; column < l.columns; ++column) {
        const int x = l.listX + column * l.columnStep;
        overlayPanelText(dc, x + box + gap / 2, l.headY, THEN_HEAD, THEME_HEAD);
        overlayPanelText(dc, x + l.columnW / 2, l.headY, NOW_HEAD, THEME_HEAD);
    }

    for (int i = 0; i < c.rowCount; ++i) {
        const Row &row = c.rows[i];
        const int x = l.listX + i / l.columnRows * l.columnStep;
        const int nowX = x + l.columnW / 2;
        const int y = l.rowsTop + i % l.columnRows * l.rowH;
        const int textY = y + (l.rowH - l.lineH) / 2;
        const int boxY = y + (l.rowH - box) / 2;

        paintCastle(
            dc, l.margin + row.mapX * l.mapSize / MAP_CELLS,
            l.margin + (MAP_CELLS - row.mapY) * l.mapSize / MAP_CELLS,
            overlayScaleBy(D_CASTLE, c.scale), row.colour
        );
        overlayPanelFill(dc, x, boxY, x + box, boxY + box, row.colour);
        overlayPanelFrame(dc, x, boxY, x + box, boxY + box, THEME_SHADOW);
        drawName(dc, x + box + gap / 2, nowX - gap / 2, textY, row.name, THEME_TEXT);

        drawName(
            dc, nowX, x + l.columnW, textY, row.slot ? row.holder : NOBODY,
            row.slot ? THEME_GOOD : THEME_DIM
        );
    }
}

static bool panelOnScreen() { return s_visible && lobbyScreenUp(); }

static LRESULT CALLBACK recoveryLobbyWndProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    const bool button = msg == WM_LBUTTONDOWN || msg == WM_LBUTTONUP || msg == WM_LBUTTONDBLCLK ||
                        msg == WM_RBUTTONDOWN || msg == WM_RBUTTONUP;
    int x = 0, y = 0;

    // Clicks on the panel never reach the controls it covers.
    if (button && panelOnScreen() &&
        overlayPanelMapPoint(s_panel, hwnd, (short)LOWORD(lparam), (short)HIWORD(lparam), x, y)) {
        return 0;
    }

    return CallWindowProcW(s_origWndProc, hwnd, msg, wparam, lparam);
}

static void recoveryLobbyRender(IDirect3DDevice9 *device) {
    const HWND hwnd = (HWND)d3dDeviceWindow();

    if (!s_origWndProc && hwnd) {
        s_origWndProc =
            (WNDPROC)SetWindowLongPtrW(hwnd, GWLP_WNDPROC, (LONG_PTR)recoveryLobbyWndProc);
    }

    if (!panelOnScreen()) {
        return;
    }

    overlayPanelEnsureDevice(s_panel, device);

    if (s_panel.dirty) {
        const HDC dc = overlayPanelBeginPaint(s_panel);

        if (dc) {
            paintPanel(dc);
            overlayPanelEndPaint(s_panel);
        }
    }

    overlayPanelDraw(s_panel, device);
}

// ── The frame tick ──────────────────────────────────────────────────────────

static void hidePanel() {
    s_visible = false;
    matchRulesUnlock();
}

static void updateLobby() {
    const uintptr_t screen = lobbyScreen();

    if (!screen) {
        hidePanel();
        return;
    }

    readSelectedMap();

    if (localIsHost() && s_selected) {
        bool changed = offerOldCastles();
        changed = leaveFallenCastles() || changed;

        if (changed) {
            refreshLobby(screen);
        }
    }

    if (!s_selected) {
        hidePanel();
        return;
    }

    matchRulesLock(s_info.rules, s_info.rankCap, s_info.koth.target);
    Content now;
    readContent(now);

    if (!s_built || memcmp(&now, &s_content, sizeof(now)) != 0) {
        s_visible = false;
        s_content = now;
        buildLayout();
        s_built = true;
        overlayPanelMarkDirty(s_panel);
    }

    s_visible = true;
}

static void recoveryLobbyTick() {
    if (lobbyScreenUp()) {
        cleanFpu(updateLobby);
    } else if (s_read) {
        // Left the lobby: the next one starts by reading its map again.
        hidePanel();
        s_selected = false;
        s_read = false;
        s_path.clear();
    }
}

// The lobby's message handler, a function boundary. Start is refused while the
// recovered match could not run the same for everyone; the panel says why.
static uint32_t __attribute__((thiscall)) lobbyMessageHook(void *screen, const int16_t *message) {
    if (message[0] == MESSAGE_CLICKED && message[1] == MESSAGE_START && s_selected &&
        !startBlocker().empty()) {
        return 1;
    }

    return s_stockMessage(screen, message);
}

static bool mapListed(const std::wstring &file, uint32_t key) {
    typedef uintptr_t(__attribute__((thiscall)) * ListedFn)(uintptr_t, uint32_t, void *);
    const ListedFn listed = (ListedFn)(exeBase() + LISTED_MAP_RVA);
    const uintptr_t list = exeBase() + MAP_LIST_RVA;

    for (uint32_t i = 0; const uintptr_t map = listed(list, i, nullptr); ++i) {
        const wchar_t *text = gameWStringText((const GameWString *)(map + LISTED_NAME_OFF));

        if (text && _wcsicmp(text, file.c_str()) == 0 && read32(map + LISTED_KEY_OFF) == key) {
            return true;
        }
    }

    return false;
}

// Stock turns a map down when a file with its name is already here, even one with
// other contents, and the guest could then never start. A match saved twice makes
// exactly that, so an outdated recovery map makes way for the one offered.
static void dropOutdatedMap(uintptr_t transfer) {
    const GameWString *name = (const GameWString *)(transfer + TRANSFER_NAME_OFF);
    const wchar_t *text = gameWStringText(name);
    wchar_t folder[MAX_PATH];

    if (!text || !recoveryMapsFolder(folder, MAX_PATH)) {
        return;
    }

    const std::wstring file(text, name->size);
    const std::wstring path = std::wstring(folder) + L"\\" + file;

    if (file.find_first_of(L"\\/:") != std::wstring::npos ||
        mapListed(file, read32(transfer + TRANSFER_KEY_OFF)) || !recoverySetAside(path)) {
        return;
    }

    typedef void(__attribute__((thiscall)) * RereadFn)(uintptr_t);
    ((RereadFn)(exeBase() + REREAD_MAPS_RVA))(exeBase() + MAP_LIST_RVA);
    s_read = false; // the new one can arrive under the very same path
}

static void __attribute__((thiscall)) offerHook(void *listener, void *peer, uintptr_t transfer) {
    dropOutdatedMap(transfer);
    s_stockOffer(listener, peer, transfer);
}

static bool swapSlot(uintptr_t slotRva, uintptr_t stockRva, uintptr_t hook) {
    uintptr_t *slot = (uintptr_t *)(exeBase() + slotRva);
    DWORD protection = 0;

    if (*slot != exeBase() + stockRva ||
        !VirtualProtect(slot, sizeof(*slot), PAGE_READWRITE, &protection)) {
        return false;
    }

    *slot = hook;
    VirtualProtect(slot, sizeof(*slot), protection, &protection);
    return true;
}

void installRecoveryLobby() {
    overlayPanelInit(s_panel, 0, 0, 1, 1);
    overlayPanelSetAlpha(s_panel, PANEL_ALPHA);

    s_stockMessage = (MessageFn)(exeBase() + MESSAGE_RVA);
    s_stockOffer = (OfferFn)(exeBase() + OFFER_RVA);

    // Without the guard on Start nothing may offer to continue a match.
    if (!swapSlot(MESSAGE_SLOT_RVA, MESSAGE_RVA, (uintptr_t)&lobbyMessageHook)) {
        return;
    }

    swapSlot(OFFER_SLOT_RVA, OFFER_RVA, (uintptr_t)&offerHook);

    registerFrameTick(recoveryLobbyTick);
    registerD3DRender(recoveryLobbyRender);
}
