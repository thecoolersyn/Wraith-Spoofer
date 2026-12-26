/* Wraith Spoofer for Windows — all views drawn with GDI+ (the same layout and
 * flow as the macOS SwiftUI app: sidebar, Spoof tab with the values card,
 * warning checkbox, hold-to-start button, flow overlay, success panel,
 * accounts tab, Customize Value and Settings sheets). */
#include "app.h"
#include "ui.h"
#include "../Core/paths.h"
#include "../shared/wraith_logic.h"

#include <objidl.h>
#include <gdiplus.h>
#include <shellapi.h>

#include <cstdlib>
#include <ctime>
#include <map>
#include <memory>
#include <string>
#include <vector>

using namespace wraith;
using namespace wraith::ui;

namespace {

const float kWindowW = 880.0f;
const float kWindowH = 620.0f;

enum Control {
    C_NONE = 0,
    C_SIDEBAR_SPOOF = 10,
    C_SIDEBAR_ACCOUNTS,
    C_SETTINGS_BTN,
    C_ACK,
    C_CUSTOMIZE_OPEN,
    C_START_HOLD,
    C_START_PRESS,
    C_REVERT,
    C_LAUNCH_ROBLOX,
    C_CLEAN_TOGGLE,
    C_BANNER_CLOSE,
    C_CONFIRM_YES_HOLD,
    C_CONFIRM_CANCEL,
    C_FLOW_CLOSE,
    C_SUCCESS_LAUNCH,
    C_SUCCESS_FINISH,
    C_CUST_SAVE,
    C_CUST_CANCEL,
    C_CUST_RANDOMIZE,
    C_CUST_ADV_TOGGLE = 60,
    C_CUST_FIELD_BASE = 1000,
    C_CUST_REROLL_BASE = 1100,
    C_CUST_PRESET_BASE = 1200,
    C_SET_CLOSE = 1300,
    C_SET_PROBE,
    C_SET_BOOTCHECK,
    C_SET_REVERT,
    C_SET_FOLDER,
    C_SET_DEEP_TOGGLE,
    C_ACC_IMPORT_OPEN,
    C_ACC_COOKIE_FIELD,
    C_ACC_IMPORT_GO,
    C_ACC_CLOSE,
    C_ACC_LAUNCH_BASE = 2000,
    C_ACC_DELETE_BASE = 2100
};

struct Hit {
    int id;
    Rect r;
};

struct UiState {
    std::vector<Hit> hits;
    float mx = -1000, my = -1000;
    int hot = C_NONE;
    int pressed = C_NONE;
    bool holding = false;
    int holdId = C_NONE;
    unsigned long long holdStart = 0;
    float holdProgress = 0;
    int caret = 0;
    float scrollCustomize = 0;
    float customizeContentHeight = 0;
    float customizeViewHeight = 0;
    std::wstring cookieBuffer;
    bool cookieFocus = false;
};

UiState g;
AppModel *g_model = nullptr;
float g_scale = 1.0f;
std::unique_ptr<Canvas> g_canvas;
int g_canvasW = 0, g_canvasH = 0;
unsigned long long g_clock = 0;
std::map<std::wstring, Gdiplus::Bitmap *> g_avatarCache;

const int kHoldTimer = 1;
const int kTickTimer = 2;
const UINT_PTR kHoldDurationMs = 3000;

bool hover(Rect r) { return r.contains(g.mx, g.my); }

void addHit(int id, Rect r)
{
    g.hits.push_back({id, r});
    if (r.contains(g.mx, g.my)) g.hot = id;
}

int hitAt(float x, float y)
{
    for (size_t i = g.hits.size(); i > 0; i--) {
        if (g.hits[i - 1].r.contains(x, y)) return g.hits[i - 1].id;
    }
    return C_NONE;
}

/* ------------------------------------------------------------------ */
/* Shared widgets                                                      */
/* ------------------------------------------------------------------ */

void panel(Canvas &c, Rect r, float radius, bool strong = false)
{
    c.fillRound(r, radius, strong ? 0xF2131422u : 0xE8121320u);
    c.strokeRound(r, radius, 0x40FFFFFFu, 1.0f);
}

void pill(Canvas &c, Rect r, const std::wstring &text, int glyphId, unsigned int color)
{
    c.fillRound(r, r.h * 0.5f, withAlpha(color, 0x24));
    c.strokeRound(r, r.h * 0.5f, withAlpha(color, 0x46), 1.0f);
    float x = r.x + 10;
    if (glyphId >= 0) {
        c.glyph(Rect{x, r.cy() - 4.5f, 9, 9}, glyphId, color, 1.3f);
        x += 13;
    }
    c.text(Rect{x, r.cy() - 6.5f, r.w - 20, 14}, text, 10.5f, 600, color);
}

void drawLogo(Canvas &c, Rect r)
{
    c.fillRound(Rect{r.x, r.y + 3, r.w, r.h}, 9, blackA(0x66));
    c.fillRound(r, 9, 0xFF000000u);
    c.strokeRound(r, 9, 0xFF474747u, 1.0f);
    c.text(Rect{r.x, r.y + r.h * 0.5f - 13, r.w, 26}, L"W", 20, 800, 0xFFFFFFFFu, 1);
}

void holdButton(Canvas &c, Rect r, const std::wstring &title, const std::wstring &subtitle, int glyphId, bool enabled,
                bool holding, float progress, int hitId, int hot)
{
    (void)hot;
    unsigned int top = enabled ? color::actionRed : 0xFF752B30u;
    unsigned int bottom = enabled ? color::actionRedDeep : 0xFF591F23u;
    c.fillRoundGradient(r, 14, top, bottom);
    if (holding && progress > 0) {
        c.pushClip(Rect{r.x, r.y, r.w * progress, r.h});
        c.fillRound(r, 14, whiteA(0x22));
        c.popClip();
    }
    c.strokeRound(r, 14, whiteA(enabled ? 0x40 : 0x1E), 1.0f);
    float cx = r.x + 29, cy = r.cy();
    c.ring(cx, cy, 12, 3, whiteA(0x42));
    if (holding) {
        c.arc(cx, cy, 12, 3, -90, 360.0f * progress, 0xFFFFFFFFu);
    }
    c.glyph(Rect{cx - 6, cy - 6, 12, 12}, glyphId, 0xFFFFFFFFu, 1.6f);
    c.text(Rect{r.x + 50, cy - 16, r.w - 60, 18}, title, 14, 700, 0xFFFFFFFFu);
    std::wstring sub = subtitle;
    if (holding) {
        wchar_t buf[64];
        swprintf(buf, 64, L"Keep holding… %.1fs", (double)(1.0f - progress) * 3.0);
        sub = buf;
    }
    c.text(Rect{r.x + 50, cy + 2, r.w - 60, 14}, sub, 10.5f, 500, whiteA(0xBB));
    addHit(hitId, r);
}

void accentButton(Canvas &c, Rect r, const std::wstring &title, const std::wstring &subtitle, int glyphId, int hitId)
{
    c.fillRoundGradient(r, 14, color::actionRed, color::actionRedDeep);
    c.strokeRound(r, 14, whiteA(0x40), 1.0f);
    float cx = r.x + 26, cy = r.cy();
    c.circle(cx, cy, 12, whiteA(0x30));
    c.glyph(Rect{cx - 6, cy - 6, 12, 12}, glyphId, 0xFFFFFFFFu, 1.6f);
    c.text(Rect{r.x + 46, cy - 16, r.w - 70, 18}, title, 14, 700, 0xFFFFFFFFu);
    c.text(Rect{r.x + 46, cy + 2, r.w - 70, 14}, subtitle, 10.5f, 500, whiteA(0xBB));
    addHit(hitId, r);
}

void revertButton(Canvas &c, Rect r, bool enabled, int hitId)
{
    unsigned int top = enabled ? color::actionRed : 0xFF662629u;
    unsigned int bottom = enabled ? color::actionRedDeep : 0xFF4D1C20u;
    c.fillRoundGradient(r, 14, top, bottom);
    c.strokeRound(r, 14, whiteA(enabled ? 0x40 : 0x1C), 1.0f);
    c.glyph(Rect{r.cx() - 7, r.y + 11, 14, 14}, G_Trash, whiteA(enabled ? 0xF5 : 0xA0), 1.5f);
    c.text(Rect{r.x, r.y + 30, r.w, 14}, L"Revert", 11, 700, whiteA(enabled ? 0xF5 : 0xA0), 1);
    addHit(hitId, r);
}

void toggle(Canvas &c, Rect r, bool on, int hitId)
{
    (void)hitId;
    c.fillRound(r, r.h * 0.5f, on ? color::brand : 0x26FFFFFFu);
    float knob = r.h - 4;
    float x = on ? r.right() - knob - 2 : r.x + 2;
    c.circle(x + knob / 2, r.cy(), knob / 2, 0xFFFFFFFFu);
    addHit(hitId, r);
}

void checkbox(Canvas &c, Rect box, bool on)
{
    if (on) {
        c.fillRoundGradient(box, 5.5f, color::brand, color::brand2);
    } else {
        c.fillRound(box, 5.5f, whiteA(0x0F));
        c.strokeRound(box, 5.5f, whiteA(0x4D), 1.2f);
    }
    if (on) c.glyph(box.inset(3.0f), G_Check, 0xFFFFFFFFu, 1.8f);
}

void chip(Canvas &c, Rect r, const std::wstring &text, bool ok)
{
    unsigned int col = ok ? color::success : 0xFF9C9CB0u;
    c.fillRound(r, r.h * 0.5f, withAlpha(ok ? color::success : 0xFFFFFFFFu, ok ? 0x20 : 0x10));
    c.glyph(Rect{r.x + 6, r.cy() - 4.5f, 9, 9}, ok ? G_Check : G_Info, col, 1.3f);
    c.text(Rect{r.x + 18, r.cy() - 6, r.w - 22, 12}, text, 9.5f, 600, col);
}

/* ------------------------------------------------------------------ */
/* Sidebar                                                             */
/* ------------------------------------------------------------------ */

void drawSidebar(Canvas &c, AppModel &m)
{
    c.fillRect(Rect{0, 0, 196, kWindowH}, blackA(0x24));
    c.fillRect(Rect{196, 0, 1, kWindowH}, whiteA(0x14));

    drawLogo(c, Rect{16, 42, 40, 40});
    c.text(Rect{66, 46, 130, 20}, L"WRAITH", 15.5f, 800, 0xFFFFFFFFu, 0, false, 2.2f);
    c.text(Rect{66, 64, 130, 12}, L"SPOOFER", 8.5f, 600, whiteA(0x99), 0, false, 2.8f);

    c.text(Rect{18, 108, 160, 12}, L"WORKSPACE", 8.5f, 700, whiteA(0x73), 0, false, 1.2f);

    struct TabDef {
        int id;
        int glyph;
        const wchar_t *title;
    };
    TabDef tabs[2] = {{C_SIDEBAR_SPOOF, G_Wand, L"Spoof"}, {C_SIDEBAR_ACCOUNTS, G_People, L"Accounts"}};
    for (int i = 0; i < 2; i++) {
        Rect r{10, 124.0f + i * 42.0f, 176, 38};
        bool selected = m.tab == i;
        bool h = hover(r) && !selected;
        if (selected) {
            c.fillRound(r, 10, whiteA(0x1F));
            c.strokeRound(r, 10, whiteA(0x1F), 1.0f);
        } else if (h) {
            c.fillRound(r, 10, whiteA(0x0D));
        }
        c.glyph(Rect{r.x + 11, r.cy() - 6.5f, 13, 13}, tabs[i].glyph, selected ? color::brand2 : 0xFF9C9CB0u, 1.6f);
        c.text(Rect{r.x + 34, r.cy() - 8, 110, 16}, tabs[i].title, 13, 600, selected ? 0xFFFFFFFFu : 0xFFB0B0C2u);
        if (i == 1 && !m.accounts.empty()) {
            std::wstring badge = std::to_wstring(m.accounts.size());
            Rect br{r.right() - 34, r.cy() - 9, 24, 18};
            c.fillRound(br, 9, whiteA(0x1A));
            c.text(Rect{br.x, br.cy() - 6.5f, br.w, 14}, badge, 9.5f, 700, selected ? 0xFFFFFFFFu : 0xFFC8C8D8u, 1);
        }
        addHit(tabs[i].id, r);
    }

    /* status card */
    {
        Rect r{11, 500, 174, 54};
        c.fillRound(r, 11, whiteA(0x0E));
        c.strokeRound(r, 11, whiteA(0x14), 1.0f);
        bool active = m.hasActive();
        c.circle(r.x + 17, r.y + 20, 3.5f, active ? color::success : whiteA(0x4D));
        c.text(Rect{r.x + 28, r.y + 10, 140, 16}, active ? L"Spoof active" : L"Not spoofed", 11.5f, 600, 0xFFFFFFFFu);
        c.text(Rect{r.x + 28, r.y + 27, 140, 14}, active ? L"Ends on restart" : L"Ready when you are", 9.5f, 500,
               0xFF9C9CB0u);
    }

    {
        Rect r{7, 566, 182, 34};
        if (hover(r)) c.fillRound(r, 8, whiteA(0x0F));
        c.glyph(Rect{r.x + 10, r.cy() - 5.5f, 12, 12}, G_Gear, 0xFF9C9CB0u, 1.4f);
        c.text(Rect{r.x + 30, r.cy() - 7.5f, 120, 16}, L"Settings", 11.5f, 500, 0xFFB4B4C6u);
        addHit(C_SETTINGS_BTN, r);
    }
}

/* ------------------------------------------------------------------ */
/* Spoof tab                                                           */
/* ------------------------------------------------------------------ */

struct ValueRowDef {
    int glyph;
    std::wstring label;
    std::wstring value;
};

void drawValueRow(Canvas &c, Rect r, const ValueRowDef &row)
{
    c.pushClip(Rect{r.x, r.y, r.w, r.h});
    float top = r.y + (r.h - 27.0f) * 0.5f;
    c.circle(r.x + 10.5f, top + 12, 10.5f, whiteA(0x12));
    c.glyph(Rect{r.x + 4.5f, top + 6, 12, 12}, row.glyph, color::brand2, 1.3f);
    std::wstring label = row.label;
    for (wchar_t &ch : label) {
        if (ch >= L'a' && ch <= L'z') ch = (wchar_t)(ch - 32);
    }
    c.text(Rect{r.x + 28, top, r.w - 30, 11}, label, 8.0f, 700, 0xFF9C9CB0u, 0, false, 0.55f);
    c.text(Rect{r.x + 28, top + 11, r.w - 30, 14}, row.value, 10.5f, 600, 0xF0FFFFFFu, 0, true);
    c.popClip();
}

void drawSpoofTab(Canvas &c, AppModel &m)
{
    const Identity &id = m.editableIdentity();
    bool active = m.hasActive();
    bool running = m.busy;

    /* header */
    c.text(Rect{221, 20, 400, 30}, L"Spoof", 22, 800, 0xFFFFFFFFu);
    c.text(Rect{221, 50, 470, 16}, L"Change what Roblox sees on this PC. Your real hardware stays untouched.", 11, 500,
           0xFFA6A6B8u);
    if (active) {
        pill(c, Rect{726, 24, 130, 24}, L"Already Spoofed", G_Shield, color::success);
    } else {
        pill(c, Rect{750, 24, 106, 24}, L"Not Spoofed", G_Info, 0xFFA6A6B8u);
    }

    /* values card */
    Rect card{221, 76, 635, 332};
    panel(c, card, 16);
    bool advanced = m.state.advancedHardwareEnabled;
    bool hasBattery = m.realInfo.hasBattery;
    c.text(Rect{card.x + 13, card.y + 11, 300, 16}, L"Spoofable values", 13, 600, 0xFFFFFFFFu);
    std::wstring cardSubtitle;
    if (active) {
        cardSubtitle = advanced ? L"Values Windows and Roblox see while this spoof is active"
                                : L"Basic spoof active — MAC, GUID and serial numbers";
    } else {
        cardSubtitle = advanced ? L"Randomized Windows identity — applied when you Start Spoof"
                                : L"Default spoof — MAC, GUID, hostname, model and serial numbers";
    }
    c.text(Rect{card.x + 13, card.y + 28, 420, 13}, cardSubtitle, 10, 500, 0xFF9C9CB0u);
    if (active) {
        pill(c, Rect{card.right() - 100, card.y + 10, 88, 22}, L"Spoofed", G_Shield, color::success);
    } else {
        pill(c, Rect{card.right() - 84, card.y + 10, 72, 22}, L"Ready", G_Wand, color::brand2);
    }
    c.fillRect(Rect{card.x + 12, card.y + 46, card.w - 24, 1}, whiteA(0x16));

    std::vector<ValueRowDef> rows;
    rows.push_back({G_Wifi, L"MAC Address · " + toW(m.realInfo.primaryAdapter.empty() ? std::string("Ethernet") : m.realInfo.primaryAdapter),
                    toW(id.macAddress)});
    rows.push_back({G_Hash, L"Machine GUID", toW(id.machineGuid)});
    rows.push_back({G_Barcode, L"Serial Number", toW(id.serialNumber)});
    rows.push_back({G_Desktop, L"Hostname", toW(id.hostname)});
    rows.push_back({G_Laptop, L"System Model", toW(id.systemModel)});
    if (advanced) {
        rows.push_back({G_Cpu, L"CPU Model", toW(catalog::brandString(id.cpu.company, id.cpu.model))});
        rows.push_back({G_Display, L"GPU Model", toW(catalog::brandString(id.gpu.company, id.gpu.model))});
        rows.push_back({G_Ram, L"RAM Serial Number", toW(id.ram.serial)});
        rows.push_back({G_Building, L"RAM Company", toW(id.ram.company + " · " + id.ram.model)});
        rows.push_back({G_Disk, L"SSD Serial Number", toW(id.ssd.serial)});
        rows.push_back({G_Building, L"SSD Company", toW(id.ssd.company + " · " + id.ssd.model)});
        if (hasBattery) {
            rows.push_back({G_Battery, L"Battery Serial Number", toW(id.battery.serial)});
            rows.push_back({G_Building, L"Battery Company", toW(id.battery.company + " · " + id.battery.model)});
        }
    } else {
        rows.push_back({G_Cpu, L"CPU Serial Number", toW(id.cpu.serial)});
        rows.push_back({G_Display, L"GPU Serial Number", toW(id.gpu.serial)});
        rows.push_back({G_Ram, L"RAM Serial Number", toW(id.ram.serial)});
        rows.push_back({G_Disk, L"SSD Serial Number", toW(id.ssd.serial)});
        if (hasBattery) rows.push_back({G_Battery, L"Battery Serial Number", toW(id.battery.serial)});
    }
    rows.push_back({G_Chip, L"Board Serial Number", toW(id.boardSerial)});
    rows.push_back({G_Chip, L"BIOS Version", toW(id.biosVersion + " · " + id.biosDate)});

    const float colW = (card.w - 24 - 8) / 2.0f;
    int gridRows = ((int)rows.size() + 1) / 2;
    float rowStep = gridRows > 7 ? 28.0f : 33.0f;
    float rowH = rowStep - 2.0f;
    for (size_t i = 0; i < rows.size(); i++) {
        int col = (int)i % 2;
        int row = (int)i / 2;
        Rect r{card.x + 12 + col * (colW + 8), card.y + 52 + row * rowStep, colW, rowH};
        drawValueRow(c, r, rows[i]);
    }

    /* Customize Value button */
    {
        Rect r{card.x + 12, card.bottom() - 40, card.w - 24, 29};
        bool h = hover(r);
        c.fillRound(r, 9, whiteA(h ? 0x14 : 0x0F));
        c.strokeRound(r, 9, whiteA(0x1E), 1.0f);
        c.glyph(Rect{r.x + 10, r.cy() - 6, 12, 12}, G_Slider, color::brand2, 1.4f);
        c.text(Rect{r.x + 28, r.cy() - 7, 150, 14}, L"Customize Value", 11.5f, 600, 0xF2FFFFFFu);
        std::wstring trail = active ? L"Saved for the next spoof" : (advanced ? L"Company · Model · Serial" : L"Machine · Serial numbers");
        c.text(Rect{r.right() - 230, r.cy() - 6.5f, 200, 13}, trail, 10, 500, 0xFF9C9CB0u, 2);
        c.glyph(Rect{r.right() - 22, r.cy() - 5, 10, 10}, G_ChevronRight, 0xFF9C9CB0u, 1.4f);
        addHit(C_CUSTOMIZE_OPEN, r);
    }

    /* warning card / active card */
    if (!active) {
        Rect r{221, 416, 635, 84};
        c.fillRound(r, 14, 0xFF1B1A1E);
        c.fillRound(r, 14, withAlpha(color::warning, 0x16));
        c.strokeRound(r, 14, withAlpha(color::warning, 0x52), 1.0f);
        c.glyph(Rect{r.x + 12, r.y + 12, 14, 14}, G_Warning, color::warning, 1.5f);
        c.text(Rect{r.x + 32, r.y + 9, 400, 15}, L"Before you spoof", 12, 600, 0xFFFFFFFFu);
        c.textWrapped(Rect{r.x + 32, r.y + 25, r.w - 50, 28},
                      L"Windows will see the new values above. A hard restart reverts every change until you spoof again.",
                      10.5f, 500, 0xFFA6A6B8u, 13);
        Rect cb{r.x + 14, r.y + 56, 17, 17};
        checkbox(c, cb, m.acknowledged);
        c.text(Rect{r.x + 40, r.y + 57, r.w - 60, 15}, L"I know that a hard restart will revert every changes", 11.5f,
               500, 0xF2FFFFFFu);
        addHit(C_ACK, Rect{r.x + 8, r.y + 50, r.w - 16, 28});
    } else {
        Rect r{221, 416, 635, 92};
        panel(c, r, 16);
        c.circle(r.x + 30, r.y + 30, 16, withAlpha(color::success, 0x26));
        c.glyph(Rect{r.x + 22, r.y + 22, 16, 16}, G_Shield, color::success, 1.7f);
        c.text(Rect{r.x + 54, r.y + 14, 300, 16}, L"Already Spoofed", 13, 600, 0xFFFFFFFFu);
        c.text(Rect{r.x + 54, r.y + 31, 330, 13}, L"Windows and Roblox see this identity while the spoof is active.",
               10.5f, 500, 0xFFA6A6B8u);
        {
            Rect br{r.right() - 146, r.y + 14, 132, 30};
            bool h = hover(br);
            c.fillRoundGradient(br, 9, h ? 0xFF8B7DFFu : color::brand, h ? 0xFFC285FFu : color::brand2);
            c.glyph(Rect{br.x + 12, br.cy() - 5, 10, 10}, G_Play, 0xFFFFFFFFu, 1.5f);
            c.text(Rect{br.x + 26, br.cy() - 7, 100, 15}, m.isLaunching ? L"Launching…" : L"Launch Roblox", 12, 700,
                   0xFFFFFFFFu);
            addHit(C_LAUNCH_ROBLOX, br);
        }
        bool smbios = (m.state.kernelApplied & WRAITH_T_SMBIOS_ALL) != 0;
        bool disk = (m.state.kernelApplied & WRAITH_T_DISK_HOOK) != 0;
        bool nic = (m.state.kernelApplied & WRAITH_T_NIC_HOOK) != 0;
        c.circle(r.x + 58, r.y + 67, 3, color::success);
        c.text(Rect{r.x + 68, r.y + 60, 300, 14},
               m.state.kernel.valid ? L"Kernel payload resident in pool memory — values are live"
                                    : L"Kernel values applied (one-shot driver) — restart restores them",
               10.5f, 500, 0xFFA6A6B8u);
        float chipX = r.right() - 12 - 3 * 78;
        chip(c, Rect{chipX, r.y + 58, 74, 18}, L"SMBIOS", smbios);
        chip(c, Rect{chipX + 78, r.y + 58, 74, 18}, L"Disk", disk);
        chip(c, Rect{chipX + 156, r.y + 58, 74, 18}, L"MAC", nic);
    }

    /* options card */
    {
        Rect r{221, active ? 516.0f : 508.0f, 635, 48};
        panel(c, r, 16);
        c.circle(r.x + 24, r.cy(), 13, whiteA(0x12));
        c.glyph(Rect{r.x + 18, r.cy() - 6, 12, 12}, G_Wand, m.state.cleanTraces ? color::warning : 0xFF9C9CB0u, 1.4f);
        c.text(Rect{r.x + 46, r.y + 8, 300, 15}, L"Clean Roblox traces", 12, 600, 0xFFFFFFFFu);
        c.glyph(Rect{r.x + 46, r.y + 27, 8, 8}, G_Warning, color::warning, 1.2f);
        c.text(Rect{r.x + 58, r.y + 26, r.w - 120, 13},
               L"This will delete Roblox data — cookies, caches, logs and local storage. A backup is kept and restored when you Revert.",
               10, 500, 0xFF9C9CB0u);
        toggle(c, Rect{r.right() - 54, r.cy() - 10, 38, 20}, m.state.cleanTraces, C_CLEAN_TOGGLE);
    }

    /* actions */
    {
        float actionY = active ? 572.0f : 564.0f;
        Rect hold{221, actionY, 543, 46};
        if (active) {
            accentButton(c, hold, L"Start Spoof", L"Spoof again with a new identity", G_Refresh, C_START_PRESS);
        } else {
            bool enabled = m.acknowledged && !running;
            std::wstring sub = m.acknowledged ? L"Press and hold for 3 seconds" : L"Confirm the warning above first";
            holdButton(c, hold, L"Start Spoof", sub, G_Wand, enabled, g.holding && g.holdId == C_START_HOLD, g.holdProgress,
                       C_START_HOLD, g.hot);
        }
        revertButton(c, Rect{774, actionY, 82, 46}, active && !running, C_REVERT);
    }
}

/* ------------------------------------------------------------------ */
/* Accounts tab                                                        */
/* ------------------------------------------------------------------ */

Gdiplus::Bitmap *avatarBitmap(const std::string &file)
{
    if (file.empty()) return nullptr;
    std::wstring path = widen(paths::join(paths::avatarsDir(), file));
    auto it = g_avatarCache.find(path);
    if (it != g_avatarCache.end()) return it->second;
    Gdiplus::Bitmap *bmp = new Gdiplus::Bitmap(path.c_str());
    if (bmp->GetLastStatus() != Gdiplus::Ok) {
        delete bmp;
        bmp = nullptr;
    }
    g_avatarCache[path] = bmp;
    return bmp;
}

void drawAvatar(Canvas &c, Rect r, const RobloxAccount &acc)
{
    Gdiplus::Bitmap *bmp = avatarBitmap(acc.avatarFile);
    if (bmp) {
        c.drawBitmap(r, bmp, r.w * 0.5f);
        return;
    }
    c.circle(r.cx(), r.cy(), r.w * 0.5f, whiteA(0x1A));
    std::wstring initials;
    const std::string &src = acc.displayName.empty() ? acc.username : acc.displayName;
    bool newWord = true;
    for (char ch : src) {
        if (ch == ' ') {
            newWord = true;
            continue;
        }
        if (newWord && initials.size() < 2) {
            initials.push_back((wchar_t)toupper((unsigned char)ch));
            newWord = false;
        }
    }
    if (initials.empty()) initials = L"?";
    c.text(Rect{r.x, r.cy() - 8, r.w, 16}, initials, 12, 700, 0xFFFFFFFFu, 1);
}

void drawAccountsTab(Canvas &c, AppModel &m)
{
    c.text(Rect{221, 20, 300, 30}, L"Accounts", 22, 800, 0xFFFFFFFFu);
    c.text(Rect{221, 50, 470, 16}, L"Saved Roblox accounts, ready to open Roblox with.", 11, 500, 0xFFA6A6B8u);
    {
        Rect br{744, 26, 112, 28};
        bool h = hover(br);
        c.fillRoundGradient(br, 9, h ? 0xFF8B7DFFu : color::brand, h ? 0xFFC285FFu : color::brand2);
        c.text(Rect{br.x, br.cy() - 7.5f, br.w, 16}, L"Import Cookie", 12, 700, 0xFFFFFFFFu, 1);
        addHit(C_ACC_IMPORT_OPEN, br);
    }

    if (m.accounts.empty()) {
        Rect r{221, 88, 635, 300};
        panel(c, r, 16);
        c.circle(r.cx(), r.y + 110, 30, whiteA(0x12));
        c.glyph(Rect{r.cx() - 14, r.y + 96, 28, 28}, G_People, color::brand2, 1.6f);
        c.text(Rect{r.x, r.y + 158, r.w, 20}, L"No accounts yet", 15, 700, 0xFFFFFFFFu, 1);
        c.text(Rect{r.x + 80, r.y + 184, r.w - 160, 30}, L"Import a .ROBLOSECURITY cookie to save an account here.", 11, 500,
               0xFFA6A6B8u, 1);
        return;
    }

    float y = 88;
    for (size_t i = 0; i < m.accounts.size(); i++) {
        const RobloxAccount &acc = m.accounts[i];
        Rect r{221, y, 635, 62};
        panel(c, r, 14);
        drawAvatar(c, Rect{r.x + 13, r.y + 13, 36, 36}, acc);
        c.text(Rect{r.x + 60, r.y + 14, 300, 17}, toW(acc.displayName), 13, 600, 0xFFFFFFFFu);
        c.text(Rect{r.x + 60, r.y + 33, 300, 14}, L"@" + toW(acc.username), 11, 500, 0xFFA6A6B8u);
        {
            Rect br{r.right() - 124, r.y + 16, 112, 30};
            bool h = hover(br);
            c.fillRoundGradient(br, 9, h ? 0xFF8B7DFFu : color::brand, h ? 0xFFC285FFu : color::brand2);
            c.glyph(Rect{br.x + 11, br.cy() - 5, 10, 10}, G_Play, 0xFFFFFFFFu, 1.5f);
            c.text(Rect{br.x + 25, br.cy() - 7, 90, 15}, m.state.active ? L"Launch Roblox" : L"Launch Roblox", 11.5f, 700,
                   0xFFFFFFFFu);
            addHit(C_ACC_LAUNCH_BASE + (int)i, br);
        }
        {
            Rect xr{r.right() - 40, r.y + 19, 26, 24};
            if (hover(xr)) c.fillRound(xr, 7, whiteA(0x12));
            c.glyph(Rect{xr.x + 7, xr.y + 6, 12, 12}, G_X, 0xFFA6A6B8u, 1.4f);
            addHit(C_ACC_DELETE_BASE + (int)i, xr);
        }
        y += 70;
        if (y > 540) break;
    }
}

/* ------------------------------------------------------------------ */
/* Banner                                                              */
/* ------------------------------------------------------------------ */

void drawBanner(Canvas &c, AppModel &m)
{
    if (!m.banner.active) return;
    unsigned int col = m.banner.kind == 1 ? color::success : (m.banner.kind == 2 ? color::danger : color::brand2);
    int glyphId = m.banner.kind == 1 ? G_Check : (m.banner.kind == 2 ? G_Warning : G_Info);
    Rect r{221, 12, 600, 38};
    c.fillRound(r, 13, 0xF0181A28u);
    c.fillRound(r, 13, withAlpha(col, 0x1E));
    c.strokeRound(r, 13, withAlpha(col, 0x60), 1.0f);
    c.glyph(Rect{r.x + 12, r.cy() - 7, 14, 14}, glyphId, col, 1.5f);
    c.pushClip(Rect{r.x + 32, r.y, r.w - 60, r.h});
    c.text(Rect{r.x + 32, r.cy() - 7.5f, r.w - 64, 16}, m.banner.text, 11.5f, 600, 0xF5FFFFFFu);
    c.popClip();
    c.glyph(Rect{r.right() - 25, r.cy() - 5, 10, 10}, G_X, 0xFFA6A6B8u, 1.4f);
    addHit(C_BANNER_CLOSE, Rect{r.right() - 36, r.y, 36, r.h});
}

/* ------------------------------------------------------------------ */
/* Overlays                                                            */
/* ------------------------------------------------------------------ */

void drawDim(Canvas &c, unsigned int a) { c.fillRect(Rect{0, 0, kWindowW, kWindowH}, blackA(a)); }

void drawRunningFlow(Canvas &c, AppModel &m)
{
    const FlowState &f = m.flow;
    float panelW = 470, panelH = 392;
    Rect p{(kWindowW - panelW) / 2, (kWindowH - panelH) / 2, panelW, panelH};
    c.shadow(p, 22, 10, blackA(0x50));
    panel(c, p, 22, true);
    float cx = p.cx(), cy = p.y + 80;
    c.ring(cx, cy, 56, 9, whiteA(0x1A));
    if (f.progress > 0.001) {
        c.arc(cx, cy, 56, 9, -90, 360.0f * (float)f.progress, color::brand2);
    }
    wchar_t percent[16];
    swprintf(percent, 16, L"%d%%", (int)(f.progress * 100.0 + 0.5));
    c.text(Rect{p.x, cy - 14, p.w, 28}, percent, 24, 800, 0xFFFFFFFFu, 1);
    c.text(Rect{p.x, cy + 14, p.w, 12}, f.kind == 0 ? L"SPOOFING" : L"REVERTING", 8, 700, 0xFF9C9CB0u, 1, false, 1.1f);
    c.text(Rect{p.x, p.y + 152, p.w, 22}, f.title, 18, 800, 0xFFFFFFFFu, 1);
    c.text(Rect{p.x, p.y + 176, p.w, 14},
           f.kind == 0 ? L"Applying a new machine identity to Windows." : L"Putting your real machine values back.", 11.5f, 500,
           0xFF9C9CB0u, 1);

    Rect logBox{p.x + 22, p.y + 204, p.w - 44, 170};
    c.fillRound(logBox, 14, blackA(0x3A));
    c.strokeRound(logBox, 14, whiteA(0x14), 1.0f);
    c.pushClip(logBox);
    float y = logBox.bottom() - 8;
    for (int i = (int)f.logs.size() - 1; i >= 0 && y > logBox.y; i--) {
        const FlowLogItem &item = f.logs[i];
        float rowH = item.detail.empty() ? 19.0f : 33.0f;
        y -= rowH;
        float x = logBox.x + 12;
        if (item.state == 0) {
            c.arc(x + 6, y + 8, 5.5f, 1.8f, (float)fmod((double)(g_clock % 1000) * 0.36, 360.0), 100, color::brand2);
        } else if (item.state == 1) {
            c.glyph(Rect{x, y + 1, 13, 13}, G_Check, color::success, 1.8f);
        } else {
            c.glyph(Rect{x, y + 1, 13, 13}, G_X, color::danger, 1.8f);
        }
        c.text(Rect{x + 20, y, logBox.w - 40, 15}, item.text, 12, item.state == 0 ? 500 : 600,
               item.state == 0 ? whiteA(0xB8) : 0xF0FFFFFFu);
        if (!item.detail.empty()) {
            c.text(Rect{x + 20, y + 15, logBox.w - 40, 13}, item.detail, 10.5f, 400,
                   item.state == 2 ? withAlpha(color::danger, 0xF0) : 0xFF9C9CB0u, 0, true);
        }
    }
    c.popClip();
}

void drawSuccessPanel(Canvas &c, AppModel &m)
{
    float w = 420, h = 360;
    Rect p{(kWindowW - w) / 2, (kWindowH - h) / 2, w, h};
    c.shadow(p, 22, 10, blackA(0x55));
    panel(c, p, 22, true);
    float cx = p.cx(), cy = p.y + 76;
    c.circle(cx, cy, 53, withAlpha(color::success, 0x22));
    c.circle(cx, cy, 44, withAlpha(color::success, 0x33));
    c.circle(cx, cy, 34, color::success);
    c.glyph(Rect{cx - 14, cy - 14, 28, 28}, G_Check, 0xFFFFFFFFu, 3.0f);
    c.text(Rect{p.x, p.y + 138, w, 26}, L"Spoof successful", 22, 800, 0xFFFFFFFFu, 1);
    c.text(Rect{p.x, p.y + 166, w, 16}, L"Launch Roblox now?", 13, 500, 0xFFA6A6B8u, 1);

    const Identity &id = m.state.activeIdentity;
    struct Line {
        const wchar_t *label;
        std::wstring value;
    };
    std::vector<Line> lines;
    lines.push_back({L"MAC Address", toW(id.macAddress)});
    lines.push_back({L"Machine GUID", toW(id.machineGuid)});
    lines.push_back({L"Serial Number", toW(id.serialNumber)});
    if (m.state.advancedHardwareEnabled) {
        lines.push_back({L"CPU", toW(catalog::brandString(id.cpu.company, id.cpu.model))});
        lines.push_back({L"GPU", toW(catalog::brandString(id.gpu.company, id.gpu.model))});
    }
    float boxH = 18.0f + (float)lines.size() * 19.0f;
    Rect box{p.x + 24, p.y + 192, w - 48, boxH};
    c.fillRound(box, 12, whiteA(0x0E));
    c.strokeRound(box, 12, whiteA(0x14), 1.0f);
    for (size_t i = 0; i < lines.size(); i++) {
        float ly = box.y + 10 + (float)i * 19.0f;
        c.text(Rect{box.x + 11, ly, 110, 14}, lines[i].label, 10.5f, 500, 0xFF9C9CB0u);
        c.text(Rect{box.x + 120, ly, box.w - 132, 14}, lines[i].value, 10.5f, 600, 0xF0FFFFFFu, 2, true);
    }

    Rect launch{p.x + 24, p.bottom() - 52, w - 48 - 96, 36};
    Rect finish{p.right() - 24 - 86, p.bottom() - 52, 86, 36};
    c.fillRoundGradient(launch, 10, color::brand, color::brand2);
    c.glyph(Rect{launch.x + 16, launch.cy() - 5, 10, 10}, G_Play, 0xFFFFFFFFu, 1.5f);
    c.text(Rect{launch.x + 30, launch.cy() - 7.5f, launch.w - 40, 16}, L"Launch Roblox", 13, 700, 0xFFFFFFFFu);
    addHit(C_SUCCESS_LAUNCH, launch);
    c.fillRound(finish, 10, whiteA(0x12));
    c.strokeRound(finish, 10, whiteA(0x22), 1.0f);
    c.text(Rect{finish.x, finish.cy() - 7.5f, finish.w, 16}, L"Finish", 13, 700, 0xF2FFFFFFu, 1);
    addHit(C_SUCCESS_FINISH, finish);
}

void drawFailedPanel(Canvas &c, AppModel &m)
{
    float w = 420, h = 240;
    Rect p{(kWindowW - w) / 2, (kWindowH - h) / 2, w, h};
    c.shadow(p, 22, 10, blackA(0x55));
    panel(c, p, 22, true);
    float cx = p.cx(), cy = p.y + 62;
    c.circle(cx, cy, 40, withAlpha(color::danger, 0x26));
    c.glyph(Rect{cx - 14, cy - 14, 28, 28}, G_X, color::danger, 3.0f);
    c.text(Rect{p.x, p.y + 112, w, 24}, m.flow.kind == 0 ? L"Spoof failed" : L"Revert failed", 19, 800, 0xFFFFFFFFu, 1);
    c.textWrapped(Rect{p.x + 26, p.y + 140, w - 52, 44}, m.flow.error, 11.5f, 500, 0xFFA6A6B8u, 14);
    Rect close{p.cx() - 48, p.bottom() - 46, 96, 30};
    c.fillRoundGradient(close, 9, color::brand, color::brand2);
    c.text(Rect{close.x, close.cy() - 7.5f, close.w, 16}, L"Close", 13, 700, 0xFFFFFFFFu, 1);
    addHit(C_FLOW_CLOSE, close);
}

void drawFlowOverlay(Canvas &c, AppModel &m)
{
    if (!m.hasFlow) return;
    if (m.flow.phase == 2) {
        drawDim(c, 0x7A);
        drawFailedPanel(c, m);
    } else if (m.flow.phase == 1 && m.flow.kind == 0) {
        drawDim(c, 0x7A);
        drawSuccessPanel(c, m);
    } else {
        drawDim(c, 0x7A);
        drawRunningFlow(c, m);
    }
}

void drawConfirmOverlay(Canvas &c, AppModel &m)
{
    if (!m.showReSpoofConfirm) return;
    drawDim(c, 0x76);
    float w = 390, h = 290;
    Rect p{(kWindowW - w) / 2, (kWindowH - h) / 2, w, h};
    c.shadow(p, 22, 10, blackA(0x55));
    panel(c, p, 22, true);
    float cx = p.cx(), cy = p.y + 54;
    c.circle(cx, cy, 29, withAlpha(color::brand, 0x2A));
    c.glyph(Rect{cx - 13, cy - 13, 26, 26}, G_Refresh, color::brand2, 2.0f);
    c.text(Rect{p.x, p.y + 96, w, 24}, L"You already spoofed", 19, 800, 0xFFFFFFFFu, 1);
    c.textWrapped(Rect{p.x + 28, p.y + 124, w - 56, 32},
                  L"Do you want to spoof again? This replaces your current spoof with a brand-new identity.", 11.5f, 500,
                  0xFFA6A6B8u, 14);
    holdButton(c, Rect{p.x + 22, p.y + 166, w - 44, 46}, L"Yes, Spoof", L"Press and hold for 3 seconds", G_Check, true,
               g.holding && g.holdId == C_CONFIRM_YES_HOLD, g.holdProgress, C_CONFIRM_YES_HOLD, g.hot);
    c.text(Rect{p.x, p.y + 240, w, 16}, L"Cancel", 12, 500, 0xFFA6A6B8u, 1);
    addHit(C_CONFIRM_CANCEL, Rect{p.cx() - 50, p.y + 232, 100, 28});
}

/* ------------------------------------------------------------------ */
/* Text fields                                                         */
/* ------------------------------------------------------------------ */

bool isEditingField(int field) { return g_model && g_model->editingField == field; }

void editField(Canvas &c, Rect r, int field, const std::wstring &value, bool mono = true)
{
    bool focused = isEditingField(field);
    unsigned int border = focused ? color::brand : 0x26FFFFFFu;
    c.fillRound(r, 8, whiteA(focused ? 0x10 : 0x0D));
    c.strokeRound(r, 8, border, focused ? 1.4f : 1.0f);
    c.pushClip(r.inset(2));
    const std::wstring &shown = focused ? g_model->editBuffer : value;
    float tw = c.text(Rect{r.x + 9, r.cy() - 7, r.w - 18, 14}, shown, 11.5f, 500, 0xF2FFFFFFu, 0, mono);
    if (focused) {
        float caretX = r.x + 9 + tw + 1;
        c.fillRect(Rect{caretX, r.cy() - 8, 1.3f, 16}, color::brand2);
    }
    c.popClip();
    addHit(C_CUST_FIELD_BASE + field, r);
}

void labelValue(Canvas &c, float x, float y, const wchar_t *text)
{
    c.text(Rect{x, y, 420, 11}, text, 8.5f, 700, 0xFF9C9CB0u, 0, false, 0.6f);
}

/* ------------------------------------------------------------------ */
/* Customize Value sheet                                               */
/* ------------------------------------------------------------------ */

struct FieldSpec {
    int field;
    const wchar_t *label;
    const wchar_t *placeholder;
};

const FieldSpec kMachineFields[] = {
    {CF_MACHINE_GUID, L"MACHINE GUID", L"UUID"},
    {CF_SERIAL, L"SERIAL NUMBER", L""},
    {CF_MAC, L"MAC ADDRESS", L""},
    {CF_HOSTNAME, L"HOSTNAME", L""},
    {CF_SYS_MANUFACTURER, L"SYSTEM MANUFACTURER", L""},
    {CF_SYS_MODEL, L"SYSTEM MODEL", L""},
    {CF_BOARD_SERIAL, L"BOARD SERIAL NUMBER", L""},
    {CF_BIOS_VERSION, L"BIOS VERSION", L""},
    {CF_BIOS_DATE, L"BIOS DATE (MM/DD/YYYY)", L""},
};

HardwarePart &partForKind(Identity &id, int kind)
{
    switch (kind) {
    case 0: return id.cpu;
    case 1: return id.gpu;
    case 2: return id.ram;
    case 3: return id.ssd;
    default: return id.battery;
    }
}

const HardwarePart &partForKind(const Identity &id, int kind)
{
    switch (kind) {
    case 0: return id.cpu;
    case 1: return id.gpu;
    case 2: return id.ram;
    case 3: return id.ssd;
    default: return id.battery;
    }
}

void drawPresetChips(Canvas &c, float x, float y, int kind, HardwareKind hk, const Identity &id)
{
    const auto &presets = catalog::presets(hk);
    const std::string &current = partForKind(id, kind).company;
    float cx = x;
    for (size_t i = 0; i < presets.size(); i++) {
        const CompanyPreset &p = presets[i];
        float w = c.measure(toW(p.label), 10, 600) + 20;
        Rect r{cx, y, w, 22};
        bool sel = _stricmp(p.company.c_str(), current.c_str()) == 0;
        c.fillRound(r, 11, sel ? withAlpha(color::brand, 0x40) : whiteA(0x0D));
        c.strokeRound(r, 11, sel ? withAlpha(color::brand2, 0x90) : whiteA(0x1A), 1.0f);
        c.text(Rect{r.x, r.cy() - 6.5f, r.w, 13}, toW(p.label), 10, 600, sel ? 0xFFFFFFFFu : 0xFFB4B4C6u, 1);
        addHit(C_CUST_PRESET_BASE + kind * 16 + (int)i, r);
        cx += w + 6;
    }
}

void drawCustomizeDialog(Canvas &c, AppModel &m)
{
    drawDim(c, 0x70);
    Rect p{130, 28, 620, 564};
    c.shadow(p, 22, 10, blackA(0x55));
    panel(c, p, 22, true);
    c.text(Rect{p.x + 24, p.y + 18, 300, 22}, L"Customize Value", 18, 800, 0xFFFFFFFFu);
    c.text(Rect{p.x + 24, p.y + 42, 520, 14},
           L"Choose what Roblox sees. Defaults spoof the machine identity and serial numbers.", 11, 500, 0xFFA6A6B8u);
    c.glyph(Rect{p.right() - 40, p.y + 22, 14, 14}, G_X, 0xFFA6A6B8u, 1.6f);
    addHit(C_CUST_CANCEL, Rect{p.right() - 52, p.y + 10, 40, 34});

    const bool adv = m.editAdvancedEnabled;
    Rect toggleRect{p.x + 24, p.y + 68, 38, 20};
    toggle(c, toggleRect, adv, C_CUST_ADV_TOGGLE);
    const std::wstring advLabel = L"Enable Advanced Settings";
    float labelW = c.measure(advLabel, 12, 600);
    c.text(Rect{p.x + 70, p.y + 71, labelW + 4, 15}, advLabel, 12, 600, 0xF2FFFFFFu);
    addHit(C_CUST_ADV_TOGGLE, Rect{p.x + 18, p.y + 64, 60 + labelW, 28});
    Rect helpBtn{p.x + 70 + labelW + 8, p.y + 70, 18, 18};
    c.circle(helpBtn.cx(), helpBtn.cy(), 8.5f, whiteA(0x22));
    c.text(Rect{helpBtn.x, helpBtn.y + 2, helpBtn.w, 14}, L"?", 10.5f, 700, 0xFFC0C0D2u, 1);
    c.text(Rect{p.right() - 260, p.y + 72, 236, 13},
           adv ? L"CPU · GPU · RAM · SSD · Battery" : L"MAC · GUID · Serial numbers", 10, 500, 0xFF9C9CB0u, 2);
    c.fillRect(Rect{p.x, p.y + 96, p.w, 1}, whiteA(0x14));

    Rect view{p.x + 16, p.y + 100, p.w - 32, p.h - 100 - 58};
    g.customizeViewHeight = view.h;
    c.fillRound(view, 14, blackA(0x2A));
    c.strokeRound(view, 14, whiteA(0x14), 1.0f);
    c.pushClip(view);

    float x = view.x + 14;
    float w = view.w - 28;
    float y = view.y + 12 - g.scrollCustomize;
    const float rowH = 42;

    auto section = [&](const wchar_t *title) {
        c.text(Rect{x, y + 6, 300, 12}, title, 9.5f, 700, withAlpha(color::brand2, 0xE0), 0, false, 1.0f);
        y += 22;
    };
    auto fieldRow = [&](int field, const wchar_t *label) {
        labelValue(c, x, y, label);
        Rect box{x, y + 13, w - 42, 26};
        editField(c, box, field, fieldValue(m.editIdentity, field));
        if (fieldRerollable(field)) {
            Rect rr{box.right() + 6, box.y + 1, 30, 24};
            if (hover(rr)) c.fillRound(rr, 7, whiteA(0x18));
            else c.fillRound(rr, 7, whiteA(0x0C));
            c.glyph(Rect{rr.cx() - 6, rr.cy() - 6, 12, 12}, G_Refresh, color::brand2, 1.4f);
            addHit(C_CUST_REROLL_BASE + field, rr);
        }
        y += rowH + 4;
    };

    section(L"MACHINE");
    for (const FieldSpec &f : kMachineFields) fieldRow(f.field, f.label);

    if (adv) {
        section(L"CPU");
        drawPresetChips(c, x, y, 0, HardwareKind::Cpu, m.editIdentity);
        y += 30;
        fieldRow(CF_CPU_COMPANY, L"CPU COMPANY");
        fieldRow(CF_CPU_MODEL, L"CPU MODEL");
        fieldRow(CF_CPU_SERIAL, L"CPU SERIAL NUMBER (PROCESSOR ID, 16 HEX)");

        section(L"GPU");
        drawPresetChips(c, x, y, 1, HardwareKind::Gpu, m.editIdentity);
        y += 30;
        fieldRow(CF_GPU_COMPANY, L"GPU COMPANY");
        fieldRow(CF_GPU_MODEL, L"GPU MODEL");
        fieldRow(CF_GPU_SERIAL, L"GPU SERIAL NUMBER");

        section(L"RAM");
        drawPresetChips(c, x, y, 2, HardwareKind::Ram, m.editIdentity);
        y += 30;
        fieldRow(CF_RAM_COMPANY, L"RAM COMPANY");
        fieldRow(CF_RAM_MODEL, L"RAM MODEL");
        fieldRow(CF_RAM_SIZE, L"RAM SIZE (GB)");
        fieldRow(CF_RAM_SERIAL, L"RAM SERIAL NUMBER");

        section(L"SSD");
        drawPresetChips(c, x, y, 3, HardwareKind::Ssd, m.editIdentity);
        y += 30;
        fieldRow(CF_SSD_COMPANY, L"SSD COMPANY");
        fieldRow(CF_SSD_MODEL, L"SSD MODEL");
        fieldRow(CF_SSD_SERIAL, L"SSD SERIAL NUMBER");

        if (m.realInfo.hasBattery) {
            section(L"BATTERY");
            drawPresetChips(c, x, y, 4, HardwareKind::Battery, m.editIdentity);
            y += 30;
            fieldRow(CF_BATTERY_COMPANY, L"BATTERY COMPANY");
            fieldRow(CF_BATTERY_MODEL, L"BATTERY MODEL");
            fieldRow(CF_BATTERY_SERIAL, L"BATTERY SERIAL NUMBER");
        }
    } else {
        section(L"SERIAL NUMBERS");
        fieldRow(CF_CPU_SERIAL, L"CPU SERIAL NUMBER (PROCESSOR ID, 16 HEX)");
        fieldRow(CF_GPU_SERIAL, L"GPU SERIAL NUMBER");
        fieldRow(CF_RAM_SERIAL, L"RAM SERIAL NUMBER");
        fieldRow(CF_SSD_SERIAL, L"SSD SERIAL NUMBER");
        if (m.realInfo.hasBattery) fieldRow(CF_BATTERY_SERIAL, L"BATTERY SERIAL NUMBER");
    }

    c.popClip();
    g.customizeContentHeight = y + g.scrollCustomize - view.y + 10;
    float maxScroll = g.customizeContentHeight - view.h;
    if (maxScroll < 0) maxScroll = 0;
    if (g.scrollCustomize > maxScroll) g.scrollCustomize = maxScroll;

    /* footer */
    Rect randomize{p.x + 20, p.bottom() - 46, 128, 32};
    c.fillRound(randomize, 9, whiteA(0x12));
    c.strokeRound(randomize, 9, whiteA(0x22), 1.0f);
    c.glyph(Rect{randomize.x + 10, randomize.cy() - 6, 12, 12}, G_Wand, color::brand2, 1.4f);
    c.text(Rect{randomize.x + 28, randomize.cy() - 7.5f, 100, 15}, L"Randomize All", 11.5f, 600, 0xF2FFFFFFu);
    addHit(C_CUST_RANDOMIZE, randomize);

    Rect cancel{p.right() - 196, p.bottom() - 46, 80, 32};
    c.fillRound(cancel, 9, whiteA(0x0E));
    c.strokeRound(cancel, 9, whiteA(0x1E), 1.0f);
    c.text(Rect{cancel.x, cancel.cy() - 7.5f, cancel.w, 15}, L"Cancel", 12, 600, 0xFFC8C8D8u, 1);
    addHit(C_CUST_CANCEL, cancel);

    Rect save{p.right() - 108, p.bottom() - 46, 88, 32};
    c.fillRoundGradient(save, 9, color::brand, color::brand2);
    c.text(Rect{save.x, save.cy() - 7.5f, save.w, 15}, L"Save", 12, 700, 0xFFFFFFFFu, 1);
    addHit(C_CUST_SAVE, save);

    if (hover(helpBtn)) {
        const wchar_t *tip = L"Enabling these values may break your game rendering.";
        float tw = c.measure(tip, 9.5f, 500) + 18;
        float tx = helpBtn.x + helpBtn.w + 6;
        if (tx + tw > p.right() - 8) tx = p.right() - 8 - tw;
        Rect tipRect{tx, helpBtn.y + 20, tw, 22};
        c.fillRound(tipRect, 6, 0xF20B0B14u);
        c.strokeRound(tipRect, 6, whiteA(0x24), 1.0f);
        c.text(Rect{tipRect.x, tipRect.cy() - 6.5f, tipRect.w, 13}, tip, 9.5f, 500, 0xFFEDEDF6u, 1);
    }
}

/* ------------------------------------------------------------------ */
/* Settings sheet                                                      */
/* ------------------------------------------------------------------ */

void drawSettingsDialog(Canvas &c, AppModel &m)
{
    drawDim(c, 0x70);
    Rect p{220, 60, 440, 500};
    c.shadow(p, 22, 10, blackA(0x55));
    panel(c, p, 22, true);
    c.text(Rect{p.x + 24, p.y + 18, 300, 22}, L"Settings", 18, 800, 0xFFFFFFFFu);
    c.glyph(Rect{p.right() - 40, p.y + 22, 14, 14}, G_X, 0xFFA6A6B8u, 1.6f);
    addHit(C_SET_CLOSE, Rect{p.right() - 52, p.y + 10, 40, 34});

    const EnvironmentInfo &env = m.envInfo;
    float y = p.y + 58;
    float x = p.x + 24;
    float w = p.w - 48;

    struct Row {
        const wchar_t *label;
        std::wstring value;
        unsigned int col;
    };
    Row rows[5] = {{L"Vulnerable driver", env.vulnerableDriver ? L"present (iQVW64.SYS)" : L"missing",
                    env.vulnerableDriver ? 0xF2FFFFFFu : color::danger},
                   {L"Kernel payload",
                    env.payload ? L"WraithPayload.sys" : (env.realDriver ? L"Real's HyperionSpoofer driver" : L"missing"),
                    (env.payload || env.realDriver) ? 0xF2FFFFFFu : color::danger},
                   {L"Memory integrity (HVCI)", env.hvci ? L"on — may refuse iQVW64" : L"off",
                    env.hvci ? color::warning : 0xF2FFFFFFu},
                   {L"Secure Boot", env.secureBoot ? L"on" : L"off", 0xF2FFFFFFu},
                   {L"Kernel state",
                    m.state.active ? (m.state.kernel.valid ? L"active · payload resident" : L"active · one-shot") : L"not spoofed",
                    m.state.active ? color::success : 0xFFA6A6B8u}};
    for (int i = 0; i < 5; i++) {
        c.text(Rect{x, y + 6, 170, 14}, rows[i].label, 11, 500, 0xFFA6A6B8u);
        c.text(Rect{x + 160, y + 6, w - 160, 14}, rows[i].value, 11, 600, rows[i].col, 2);
        y += 22;
    }
    y += 6;

    auto button = [&](Rect r, const wchar_t *title, int id, bool primary = false) {
        if (primary) {
            c.fillRoundGradient(r, 9, color::brand, color::brand2);
        } else {
            c.fillRound(r, 9, whiteA(hover(r) ? 0x18 : 0x0F));
            c.strokeRound(r, 9, whiteA(0x22), 1.0f);
        }
        c.text(Rect{r.x, r.cy() - 7.5f, r.w, 15}, title, 11.5f, 600, 0xFFFFFFFFu, 1);
        addHit(id, r);
    };

    button(Rect{x, y, (w - 8) / 2, 30}, L"Probe kernel targets", C_SET_PROBE, true);
    button(Rect{x + (w - 8) / 2 + 8, y, (w - 8) / 2, 30}, L"Open data folder", C_SET_FOLDER);
    y += 38;
    button(Rect{x, y, (w - 8) / 2, 30}, L"Run boot check", C_SET_BOOTCHECK);
    button(Rect{x + (w - 8) / 2 + 8, y, (w - 8) / 2, 30}, L"Revert now", C_SET_REVERT);
    y += 40;

    /* deep mode toggle */
    {
        Rect tr{x, y + 4, 38, 20};
        toggle(c, tr, m.state.deepDisk, C_SET_DEEP_TOGGLE);
        c.text(Rect{x + 48, y + 6, 200, 15}, L"Deep disk mode", 11.5f, 600, 0xF2FFFFFFu);
        addHit(C_SET_DEEP_TOGGLE, Rect{x, y, w, 28});
        y += 28;
    }

    Rect box{x, y, w, p.bottom() - 60 - y};
    c.fillRound(box, 12, blackA(0x30));
    c.strokeRound(box, 12, whiteA(0x14), 1.0f);
    c.pushClip(box.inset(4));
    if (m.probeSummary.empty()) {
        c.textWrapped(Rect{box.x + 10, box.y + 8, box.w - 20, box.h - 12},
                      L"Probe loads iQVW64.SYS, resolves ntoskrnl and the SMBIOS globals through the vulnerable driver and validates the table — it writes nothing. Run it after a Windows update to see whether the kernel path still resolves.",
                      10.5f, 500, 0xFF9C9CB0u, 13);
    } else {
        float ly = box.y + 8;
        size_t start = 0;
        while (start <= m.probeSummary.size()) {
            size_t nl = m.probeSummary.find(L'\n', start);
            std::wstring line = m.probeSummary.substr(start, nl == std::wstring::npos ? std::wstring::npos : nl - start);
            c.text(Rect{box.x + 10, ly, box.w - 20, 13}, line, 10.5f, 500, 0xFFC8C8D8u, 0, true);
            ly += 16;
            if (nl == std::wstring::npos) break;
            start = nl + 1;
        }
    }
    c.popClip();

    c.text(Rect{p.x, p.bottom() - 40, p.w, 13}, L"Wraith Spoofer for Windows · data folder: " + toW(paths::programData()),
           9.5f, 500, 0xFF8E8EA0u, 1);
}

/* ------------------------------------------------------------------ */
/* Cookie import sheet                                                 */
/* ------------------------------------------------------------------ */

void drawCookieDialog(Canvas &c, AppModel &m)
{
    drawDim(c, 0x70);
    Rect p{200, 170, 480, 280};
    c.shadow(p, 22, 10, blackA(0x55));
    panel(c, p, 22, true);
    c.text(Rect{p.x + 24, p.y + 18, 300, 22}, L"Import Cookie", 18, 800, 0xFFFFFFFFu);
    c.glyph(Rect{p.right() - 40, p.y + 22, 14, 14}, G_X, 0xFFA6A6B8u, 1.6f);
    addHit(C_ACC_CLOSE, Rect{p.right() - 52, p.y + 10, 40, 34});
    c.textWrapped(Rect{p.x + 24, p.y + 50, p.w - 48, 34},
                  L"Paste a .ROBLOSECURITY cookie — the raw value, .ROBLOSECURITY=…, or a full Cookie: header.", 11, 500,
                  0xFFA6A6B8u, 14);
    {
        Rect box{p.x + 24, p.y + 96, p.w - 48, 34};
        c.fillRound(box, 8, whiteA(g.cookieFocus ? 0x12 : 0x0D));
        c.strokeRound(box, 8, g.cookieFocus ? color::brand : 0x26FFFFFFu, g.cookieFocus ? 1.4f : 1.0f);
        c.pushClip(box.inset(2));
        if (g.cookieBuffer.empty()) {
            c.text(Rect{box.x + 10, box.cy() - 7, box.w - 20, 14}, L"Paste the cookie value here…", 11.5f, 500,
                   0xFF6E6E82u, 0, true);
        } else {
            float tw = c.text(Rect{box.x + 10, box.cy() - 7, box.w - 20, 14}, g.cookieBuffer, 11.5f, 500, 0xF2FFFFFFu, 0,
                              true);
            if (g.cookieFocus) c.fillRect(Rect{box.x + 10 + tw + 1, box.cy() - 8, 1.3f, 16}, color::brand2);
        }
        c.popClip();
        addHit(C_ACC_COOKIE_FIELD, box);
    }
    if (!m.accountMessage.empty()) {
        c.text(Rect{p.x + 24, p.y + 140, p.w - 48, 14}, m.accountMessage, 10.5f, 500,
               m.accountBusy ? 0xFFA6A6B8u : color::warning);
    }
    Rect cancel{p.x + 24, p.bottom() - 48, 100, 32};
    c.fillRound(cancel, 9, whiteA(0x0E));
    c.strokeRound(cancel, 9, whiteA(0x1E), 1.0f);
    c.text(Rect{cancel.x, cancel.cy() - 7.5f, cancel.w, 15}, L"Cancel", 12, 600, 0xFFC8C8D8u, 1);
    addHit(C_ACC_CLOSE, cancel);
    Rect import{p.right() - 132, p.bottom() - 48, 108, 32};
    c.fillRoundGradient(import, 9, color::brand, color::brand2);
    c.text(Rect{import.x, import.cy() - 7.5f, import.w, 15}, m.accountBusy ? L"Checking…" : L"Import", 12, 700,
           0xFFFFFFFFu, 1);
    addHit(C_ACC_IMPORT_GO, import);
}

/* ------------------------------------------------------------------ */
/* Frame                                                               */
/* ------------------------------------------------------------------ */

void drawAll(Canvas &c, AppModel &m)
{
    c.fillRoundGradient(Rect{0, 0, kWindowW, kWindowH}, 0, 0xFF14142A, 0xFF090913, true);
    drawSidebar(c, m);
    if (m.tab == 0) drawSpoofTab(c, m);
    else drawAccountsTab(c, m);
    drawBanner(c, m);
    if (m.showReSpoofConfirm) drawConfirmOverlay(c, m);
    if (m.dialog == 1) drawCustomizeDialog(c, m);
    else if (m.dialog == 2) drawSettingsDialog(c, m);
    else if (m.dialog == 3) drawCookieDialog(c, m);
    drawFlowOverlay(c, m);
}

void applyReroll(AppModel &m, int field)
{
    char buf[80];
    std::string value;
    switch (field) {
    case CF_MACHINE_GUID:
        wraith_gen_uuid(buf);
        value = buf;
        break;
    case CF_MAC:
        wraith_gen_mac(buf);
        value = buf;
        break;
    case CF_HOSTNAME:
        wraith_gen_hostname("DESKTOP", buf, sizeof(buf));
        value = buf;
        break;
    case CF_CPU_SERIAL:
        wraith_gen_processor_id(buf);
        value = buf;
        break;
    case CF_BIOS_VERSION:
        value = catalog::biosVersionFor(m.editIdentity.systemManufacturer);
        break;
    case CF_BIOS_DATE:
        wraith_gen_bios_date(buf);
        value = buf;
        break;
    case CF_SERIAL:
    case CF_BOARD_SERIAL:
    case CF_GPU_SERIAL:
    case CF_RAM_SERIAL:
    case CF_SSD_SERIAL:
    case CF_BATTERY_SERIAL:
        wraith_gen_serial(buf, sizeof(buf));
        value = buf;
        break;
    default:
        return;
    }
    setFieldValue(m.editIdentity, field, toW(value));
    if (m.editingField == field) m.editBuffer = toW(value);
    m.dirty = true;
}

void applyPreset(AppModel &m, int kind, int index)
{
    HardwareKind hk = kind == 0 ? HardwareKind::Cpu
                    : kind == 1 ? HardwareKind::Gpu
                    : kind == 2 ? HardwareKind::Ram
                    : kind == 3 ? HardwareKind::Ssd
                                : HardwareKind::Battery;
    const auto &presets = catalog::presets(hk);
    if (index < 0 || index >= (int)presets.size()) return;
    const CompanyPreset &p = presets[index];
    HardwarePart &part = partForKind(m.editIdentity, kind);
    part.company = p.company;
    if (!p.models.empty()) part.model = p.models[rand() % p.models.size()];
    m.dirty = true;
}

void activate(int id, HWND hwnd)
{
    AppModel &m = *g_model;
    if (id >= C_CUST_FIELD_BASE && id < C_CUST_FIELD_BASE + CF_COUNT) {
        m.syncEditBufferToIdentity();
        int field = id - C_CUST_FIELD_BASE;
        m.editingField = field;
        m.editBuffer = fieldValue(m.editIdentity, field);
        g.caret = (int)m.editBuffer.size();
        m.dirty = true;
        return;
    }
    if (id >= C_CUST_REROLL_BASE && id < C_CUST_REROLL_BASE + CF_COUNT) {
        applyReroll(m, id - C_CUST_REROLL_BASE);
        return;
    }
    if (id >= C_CUST_PRESET_BASE && id < C_CUST_PRESET_BASE + 80) {
        int v = id - C_CUST_PRESET_BASE;
        applyPreset(m, v / 16, v % 16);
        return;
    }
    if (id >= C_ACC_LAUNCH_BASE && id < C_ACC_LAUNCH_BASE + 200) {
        int i = id - C_ACC_LAUNCH_BASE;
        if (i >= 0 && i < (int)m.accounts.size()) m.launchRoblox(&m.accounts[i]);
        return;
    }
    if (id >= C_ACC_DELETE_BASE && id < C_ACC_DELETE_BASE + 200) {
        int i = id - C_ACC_DELETE_BASE;
        if (i >= 0 && i < (int)m.accounts.size()) m.removeAccount(m.accounts[i].id);
        return;
    }
    switch (id) {
    case C_SIDEBAR_SPOOF:
        m.tab = 0;
        m.dirty = true;
        break;
    case C_SIDEBAR_ACCOUNTS:
        m.tab = 1;
        m.dirty = true;
        break;
    case C_SETTINGS_BTN:
        m.dialog = 2;
        m.refreshEnvironment();
        m.dirty = true;
        break;
    case C_ACK:
        m.acknowledged = !m.acknowledged;
        m.dirty = true;
        break;
    case C_CUSTOMIZE_OPEN:
        m.openCustomize();
        break;
    case C_START_PRESS:
        m.showReSpoofConfirm = true;
        m.dirty = true;
        break;
    case C_REVERT:
        m.beginRevert();
        break;
    case C_LAUNCH_ROBLOX:
    case C_SUCCESS_LAUNCH:
        m.launchRoblox(nullptr);
        break;
    case C_CLEAN_TOGGLE:
        m.state.cleanTraces = !m.state.cleanTraces;
        state::save(m.state);
        m.dirty = true;
        break;
    case C_BANNER_CLOSE:
        m.dismissBanner();
        break;
    case C_CONFIRM_CANCEL:
        m.showReSpoofConfirm = false;
        m.dirty = true;
        break;
    case C_FLOW_CLOSE:
    case C_SUCCESS_FINISH:
        m.dismissFlow();
        break;
    case C_CUST_SAVE:
        m.closeCustomize(true);
        break;
    case C_CUST_CANCEL:
        m.closeCustomize(false);
        break;
    case C_CUST_RANDOMIZE:
        m.randomizeEdit();
        break;
    case C_CUST_ADV_TOGGLE:
        if (m.editingField >= 0) {
            m.syncEditBufferToIdentity();
            m.editingField = -1;
            m.editBuffer.clear();
        }
        m.editAdvancedEnabled = !m.editAdvancedEnabled;
        m.dirty = true;
        break;
    case C_SET_CLOSE:
        m.dialog = 0;
        m.dirty = true;
        break;
    case C_SET_PROBE:
        m.startProbe();
        break;
    case C_SET_BOOTCHECK:
        m.startBootCheck();
        break;
    case C_SET_REVERT:
        m.dialog = 0;
        m.beginRevert();
        break;
    case C_SET_FOLDER:
        ShellExecuteW(hwnd, L"open", widen(paths::programData()).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        break;
    case C_SET_DEEP_TOGGLE:
        m.state.deepDisk = !m.state.deepDisk;
        state::save(m.state);
        m.dirty = true;
        break;
    case C_ACC_IMPORT_OPEN:
        m.dialog = 3;
        m.accountMessage.clear();
        g.cookieFocus = true;
        m.dirty = true;
        break;
    case C_ACC_COOKIE_FIELD:
        g.cookieFocus = true;
        m.dirty = true;
        break;
    case C_ACC_IMPORT_GO:
        m.startImportAccount(toA(g.cookieBuffer));
        m.dirty = true;
        break;
    case C_ACC_CLOSE:
        m.dialog = 0;
        m.dirty = true;
        break;
    default:
        break;
    }
}

bool isHoldControl(int id) { return id == C_START_HOLD || id == C_CONFIRM_YES_HOLD; }

void updateHold(HWND hwnd)
{
    if (!g.holding) return;
    unsigned long long elapsed = GetTickCount64() - g.holdStart;
    g.holdProgress = (float)((double)elapsed / (double)kHoldDurationMs);
    if (g.holdProgress >= 1.0f) {
        g.holdProgress = 1.0f;
        int id = g.holdId;
        g.holding = false;
        g.holdId = C_NONE;
        KillTimer(hwnd, kHoldTimer);
        AppModel &m = *g_model;
        if (id == C_START_HOLD) {
            if (m.acknowledged && !m.busy) m.beginSpoof();
        } else if (id == C_CONFIRM_YES_HOLD) {
            m.showReSpoofConfirm = false;
            if (!m.busy) m.beginSpoof();
        }
        g.holdProgress = 0;
    }
    g_model->dirty = true;
}

}  // namespace

namespace wraith {
namespace ui {

/* Event entry points called from the window procedure (ui_main.cpp). */
void uiInit(HWND hwnd, AppModel *model, float scale)
{
    g_model = model;
    g_scale = scale;
    (void)hwnd;
}

void uiPaint(HWND hwnd)
{
    if (!g_model) return;
    PAINTSTRUCT ps;
    HDC hdc = BeginPaint(hwnd, &ps);
    RECT rc;
    GetClientRect(hwnd, &rc);
    int pw = rc.right - rc.left, ph = rc.bottom - rc.top;
    if (pw <= 0 || ph <= 0) {
        EndPaint(hwnd, &ps);
        return;
    }
    if (!g_canvas || g_canvasW != pw || g_canvasH != ph) {
        g_canvas.reset(new Canvas(pw, ph, g_scale));
        g_canvasW = pw;
        g_canvasH = ph;
    }
    g.hits.clear();
    g.hot = C_NONE;
    g_clock = GetTickCount64();
    g_model->tick();
    drawAll(*g_canvas, *g_model);
    g_canvas->present(hdc, pw, ph);
    g_model->dirty = false;
    EndPaint(hwnd, &ps);
}

void uiMouseMove(HWND hwnd, int px, int py)
{
    (void)hwnd;
    g.mx = px / g_scale;
    g.my = py / g_scale;
    if (g_model) g_model->dirty = true;
}

void uiMouseLeave()
{
    g.mx = -1000;
    g.my = -1000;
}

void uiMouseDown(HWND hwnd, int px, int py)
{
    if (!g_model) return;
    g.mx = px / g_scale;
    g.my = py / g_scale;
    int id = hitAt(g.mx, g.my);
    g.pressed = id;
    if (isHoldControl(id)) {
        g.holding = true;
        g.holdId = id;
        g.holdStart = GetTickCount64();
        g.holdProgress = 0;
        SetTimer(hwnd, kHoldTimer, 16, nullptr);
    }
    g_model->dirty = true;
}

void uiMouseUp(HWND hwnd, int px, int py)
{
    if (!g_model) return;
    g.mx = px / g_scale;
    g.my = py / g_scale;
    if (g.holding) {
        g.holding = false;
        g.holdId = C_NONE;
        g.holdProgress = 0;
        KillTimer(hwnd, kHoldTimer);
        g_model->dirty = true;
        g.pressed = C_NONE;
        return;
    }
    int id = g.pressed;
    g.pressed = C_NONE;
    if (id == C_NONE) return;
    if (hitAt(g.mx, g.my) == id) activate(id, hwnd);
    g_model->dirty = true;
}

void uiMouseWheel(int delta)
{
    if (!g_model) return;
    if (g_model->dialog == 1) {
        float visible = g.customizeViewHeight > 0 ? g.customizeViewHeight : 408;
        float maximum = g.customizeContentHeight - visible;
        if (maximum < 0) maximum = 0;
        g.scrollCustomize -= (float)delta / 120.0f * 44.0f;
        if (g.scrollCustomize > maximum) g.scrollCustomize = maximum;
        if (g.scrollCustomize < 0) g.scrollCustomize = 0;
        g_model->dirty = true;
    }
}

void uiChar(wchar_t ch)
{
    if (!g_model) return;
    if (g_model->dialog == 1 && g_model->editingField >= 0) {
        if (ch >= 32) {
            g_model->editBuffer.push_back(ch);
            g_model->syncEditBufferToIdentity();
            g_model->dirty = true;
        }
        return;
    }
    if (g_model->dialog == 3 && g.cookieFocus) {
        if (ch >= 32) {
            g.cookieBuffer.push_back(ch);
            g_model->dirty = true;
        }
    }
}

void uiKeyDown(HWND hwnd, WPARAM vk)
{
    (void)hwnd;
    if (!g_model) return;
    if (g_model->dialog == 1 && g_model->editingField >= 0) {
        if (vk == VK_BACK && !g_model->editBuffer.empty()) {
            g_model->editBuffer.pop_back();
            g_model->syncEditBufferToIdentity();
            g_model->dirty = true;
        } else if (vk == VK_RETURN) {
            g_model->editingField = -1;
            g_model->dirty = true;
        } else if (vk == VK_ESCAPE) {
            g_model->closeCustomize(false);
        }
        return;
    }
    if (g_model->dialog == 3 && g.cookieFocus) {
        if (vk == VK_BACK && !g.cookieBuffer.empty()) {
            g.cookieBuffer.pop_back();
            g_model->dirty = true;
        } else if (vk == VK_RETURN) {
            g_model->startImportAccount(toA(g.cookieBuffer));
        }
        return;
    }
    if (vk == VK_ESCAPE) {
        if (g_model->dialog != 0) {
            g_model->dialog = 0;
            g_model->dirty = true;
        } else if (g_model->showReSpoofConfirm) {
            g_model->showReSpoofConfirm = false;
            g_model->dirty = true;
        } else if (g_model->hasFlow && (g_model->flow.phase == 1 || g_model->flow.phase == 2)) {
            g_model->dismissFlow();
        }
    }
}

void uiTimer(HWND hwnd, WPARAM timerId)
{
    if (!g_model) return;
    if (timerId == (WPARAM)kHoldTimer) {
        updateHold(hwnd);
    } else if (timerId == (WPARAM)kTickTimer) {
        g_model->tick();
        if (g_model->hasFlow && g_model->flow.phase == 0) g_model->dirty = true;
        if (g_model->dirty) InvalidateRect(hwnd, nullptr, FALSE);
    }
}

void uiPaste(const std::wstring &text)
{
    if (!g_model) return;
    if (g_model->dialog == 3 && g.cookieFocus) {
        g.cookieBuffer += text;
        g_model->dirty = true;
    } else if (g_model->dialog == 1 && g_model->editingField >= 0) {
        g_model->editBuffer += text;
        g_model->syncEditBufferToIdentity();
        g_model->dirty = true;
    }
}

void uiInvalidateIfDirty(HWND hwnd)
{
    if (g_model && g_model->dirty) InvalidateRect(hwnd, nullptr, FALSE);
}

}  // namespace ui
}  // namespace wraith
