/* Wraith Spoofer for Windows — tiny immediate-mode UI toolkit on GDI+. */
#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <string>
#include <vector>

namespace wraith {
namespace ui {

/* ARGB colour helper (0xAARRGGBB). */
inline unsigned int argb(unsigned int a, unsigned int r, unsigned int g, unsigned int b)
{
    return (a << 24) | (r << 16) | (g << 8) | b;
}
inline unsigned int alpha(unsigned int color, unsigned int a) { return (color & 0x00FFFFFFu) | (a << 24); }

namespace color {
const unsigned int brand = 0xFF7D6EFF;        /* 0.49, 0.43, 1.0 */
const unsigned int brand2 = 0xFFBA75FF;       /* 0.73, 0.46, 1.0 */
const unsigned int success = 0xFF40DBA0;      /* 0.25, 0.86, 0.56 */
const unsigned int warning = 0xFFFFC75C;      /* 1.0, 0.78, 0.36 */
const unsigned int danger = 0xFFFF6970;       /* 1.0, 0.41, 0.44 */
const unsigned int actionRed = 0xFFDB363D;    /* 0.86, 0.21, 0.24 */
const unsigned int actionRedDeep = 0xFFA11C26;/* 0.63, 0.11, 0.15 */
const unsigned int white = 0xFFFFFFFF;
}  // namespace color

inline unsigned int withAlpha(unsigned int rgb, unsigned int a) { return (rgb & 0x00FFFFFFu) | (a << 24); }
inline unsigned int whiteA(unsigned int a) { return (0x00FFFFFFu) | (a << 24); }
inline unsigned int blackA(unsigned int a) { return (0x00000000u) | (a << 24); }

struct Rect {
    float x = 0, y = 0, w = 0, h = 0;
    bool contains(float px, float py) const { return px >= x && py >= y && px < x + w && py < y + h; }
    Rect inset(float d) const { return {x + d, y + d, w - 2 * d, h - 2 * d}; }
    float right() const { return x + w; }
    float bottom() const { return y + h; }
    float cx() const { return x + w / 2; }
    float cy() const { return y + h / 2; }
};

enum Glyph {
    G_Wifi,
    G_Hash,
    G_Barcode,
    G_Desktop,
    G_Laptop,
    G_Cpu,
    G_Display,
    G_Ram,
    G_Building,
    G_Disk,
    G_Chip,
    G_Shield,
    G_Wand,
    G_Person,
    G_People,
    G_Gear,
    G_Trash,
    G_Play,
    G_Check,
    G_X,
    G_Warning,
    G_ChevronRight,
    G_Slider,
    G_Refresh,
    G_Info,
    G_Lock,
    G_Battery
};

/* Draws into an off-screen 32bpp bitmap, scaled for the window DPI. */
class Canvas {
public:
    Canvas(int pixelWidth, int pixelHeight, float scale);
    ~Canvas();

    float scale() const { return scale_; }
    int logicalWidth() const { return lw_; }
    int logicalHeight() const { return lh_; }

    void clear(unsigned int color);
    void fillRect(Rect r, unsigned int color);
    void fillRound(Rect r, float radius, unsigned int color);
    void fillRoundGradient(Rect r, float radius, unsigned int c1, unsigned int c2, bool vertical = false);
    void strokeRound(Rect r, float radius, unsigned int color, float width = 1.0f);
    void shadow(Rect r, float radius, float spread, unsigned int color);
    void line(float x1, float y1, float x2, float y2, unsigned int color, float width);
    void circle(float cx, float cy, float radius, unsigned int color);
    void ring(float cx, float cy, float radius, float width, unsigned int color);
    void arc(float cx, float cy, float radius, float width, float startDeg, float sweepDeg, unsigned int color);
    void glyph(Rect r, int glyph, unsigned int color, float stroke = 1.5f);

    float measure(const std::wstring &text, float sizePx, int weight, bool mono = false, float tracking = 0);
    /* Draws text top-left aligned inside `r` (single line, clipped to r). Returns the drawn width. */
    float text(Rect r, const std::wstring &text, float sizePx, int weight, unsigned int color, int align = 0,
               bool mono = false, float tracking = 0);
    void textWrapped(Rect r, const std::wstring &text, float sizePx, int weight, unsigned int color, float lineHeight);
    void pushClip(Rect r);
    void popClip();
    void drawBitmap(Rect r, void *gdiplusBitmap, float cornerRadius);

    void present(HDC target, int width, int height);
    void *bitmapHandle() const { return bitmap_; }

private:
    float scale_ = 1.0f;
    int lw_ = 0, lh_ = 0;
    void *bitmap_ = nullptr;
    void *graphics_ = nullptr;
    std::vector<int> clipStack_;
};

std::wstring widen(const std::string &utf8);
std::string narrow(const std::wstring &wide);

}  // namespace ui
}  // namespace wraith
