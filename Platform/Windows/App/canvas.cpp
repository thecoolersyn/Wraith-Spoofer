#include "ui.h"

#include <objidl.h>
#include <gdiplus.h>

#include <cmath>

using namespace Gdiplus;

namespace wraith {
namespace ui {

std::wstring widen(const std::string &utf8)
{
    if (utf8.empty()) return std::wstring();
    int need = MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), (int)utf8.size(), nullptr, 0);
    std::wstring out((size_t)need, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), (int)utf8.size(), &out[0], need);
    return out;
}

std::string narrow(const std::wstring &wide)
{
    if (wide.empty()) return std::string();
    int need = WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), (int)wide.size(), nullptr, 0, nullptr, nullptr);
    std::string out((size_t)need, '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), (int)wide.size(), &out[0], need, nullptr, nullptr);
    return out;
}

static FontFamily *familyFor(int weight, bool mono)
{
    static FontFamily ffRegular(L"Segoe UI");
    static FontFamily ffSemibold(L"Segoe UI Semibold");
    static FontFamily ffBold(L"Segoe UI");
    static FontFamily ffMono(L"Consolas");
    static FontFamily ffFallback(L"Arial");
    FontFamily *f = &ffRegular;
    if (mono) {
        f = &ffMono;
    } else if (weight >= 700) {
        f = &ffBold;
    } else if (weight >= 600) {
        f = &ffSemibold;
    }
    if (f->GetLastStatus() != Ok) {
        if (ffFallback.GetLastStatus() == Ok) return &ffFallback;
    }
    return f;
}

static Font *makeFont(float px, int weight, bool mono)
{
    FontFamily *family = familyFor(weight, mono);
    INT style = FontStyleRegular;
    if (weight >= 700) style = FontStyleBold;
    return new Font(family, px, style, UnitPixel);
}

static void roundPath(GraphicsPath &path, Rect r, float radius)
{
    path.Reset();
    float d = radius * 2.0f;
    if (d > r.w) d = r.w;
    if (d > r.h) d = r.h;
    if (d <= 0.5f) {
        path.AddRectangle(RectF(r.x, r.y, r.w, r.h));
        return;
    }
    path.AddArc(r.x, r.y, d, d, 180, 90);
    path.AddArc(r.x + r.w - d, r.y, d, d, 270, 90);
    path.AddArc(r.x + r.w - d, r.y + r.h - d, d, d, 0, 90);
    path.AddArc(r.x, r.y + r.h - d, d, d, 90, 90);
    path.CloseFigure();
}

Canvas::Canvas(int pixelWidth, int pixelHeight, float scale) : scale_(scale)
{
    if (pixelWidth < 4) pixelWidth = 4;
    if (pixelHeight < 4) pixelHeight = 4;
    lw_ = (int)(pixelWidth / scale + 0.5f);
    lh_ = (int)(pixelHeight / scale + 0.5f);
    Bitmap *bmp = new Bitmap(pixelWidth, pixelHeight, PixelFormat32bppPARGB);
    Graphics *g = new Graphics(bmp);
    g->SetSmoothingMode(SmoothingModeAntiAlias);
    g->SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
    g->SetInterpolationMode(InterpolationModeHighQualityBicubic);
    g->SetPixelOffsetMode(PixelOffsetModeHighQuality);
    g->ScaleTransform(scale, scale);
    bitmap_ = bmp;
    graphics_ = g;
}

Canvas::~Canvas()
{
    delete (Graphics *)graphics_;
    delete (Bitmap *)bitmap_;
}

void Canvas::clear(unsigned int color)
{
    ((Graphics *)graphics_)->Clear(Color(color));
}

void Canvas::fillRect(Rect r, unsigned int color)
{
    SolidBrush brush{Color(color)};
    ((Graphics *)graphics_)->FillRectangle(&brush, r.x, r.y, r.w, r.h);
}

void Canvas::fillRound(Rect r, float radius, unsigned int color)
{
    GraphicsPath path;
    SolidBrush brush{Color(color)};
    roundPath(path, r, radius);
    ((Graphics *)graphics_)->FillPath(&brush, &path);
}

void Canvas::fillRoundGradient(Rect r, float radius, unsigned int c1, unsigned int c2, bool vertical)
{
    GraphicsPath path;
    roundPath(path, r, radius);
    PointF p1(r.x, r.y);
    PointF p2 = vertical ? PointF(r.x, r.bottom()) : PointF(r.right(), r.bottom());
    if (vertical) {
        LinearGradientBrush brush(RectF(r.x, r.y, r.w, r.h), Color(c1), Color(c2), LinearGradientModeVertical);
        ((Graphics *)graphics_)->FillPath(&brush, &path);
    } else {
        LinearGradientBrush brush(RectF(r.x, r.y, r.w, r.h), Color(c1), Color(c2), LinearGradientModeForwardDiagonal);
        ((Graphics *)graphics_)->FillPath(&brush, &path);
    }
    (void)p1;
    (void)p2;
}

void Canvas::strokeRound(Rect r, float radius, unsigned int color, float width)
{
    GraphicsPath path;
    Pen pen(Color(color), width);
    roundPath(path, r, radius);
    ((Graphics *)graphics_)->DrawPath(&pen, &path);
}

void Canvas::shadow(Rect r, float radius, float spread, unsigned int color)
{
    fillRound(Rect{r.x - spread, r.y - spread * 0.4f + 3.0f, r.w + spread * 2, r.h + spread * 1.4f}, radius + spread, color);
}

void Canvas::line(float x1, float y1, float x2, float y2, unsigned int color, float width)
{
    Pen pen(Color(color), width);
    pen.SetStartCap(LineCapRound);
    pen.SetEndCap(LineCapRound);
    ((Graphics *)graphics_)->DrawLine(&pen, x1, y1, x2, y2);
}

void Canvas::circle(float cx, float cy, float radius, unsigned int color)
{
    SolidBrush brush{Color(color)};
    ((Graphics *)graphics_)->FillEllipse(&brush, cx - radius, cy - radius, radius * 2, radius * 2);
}

void Canvas::ring(float cx, float cy, float radius, float width, unsigned int color)
{
    Pen pen(Color(color), width);
    ((Graphics *)graphics_)->DrawEllipse(&pen, cx - radius, cy - radius, radius * 2, radius * 2);
}

void Canvas::arc(float cx, float cy, float radius, float width, float startDeg, float sweepDeg, unsigned int color)
{
    Pen pen(Color(color), width);
    pen.SetStartCap(LineCapRound);
    pen.SetEndCap(LineCapRound);
    ((Graphics *)graphics_)->DrawArc(&pen, cx - radius, cy - radius, radius * 2, radius * 2, startDeg, sweepDeg);
}

void Canvas::glyph(Rect r, int glyphId, unsigned int color, float stroke)
{
    Graphics *g = (Graphics *)graphics_;
    Pen pen(Color(color), stroke);
    pen.SetStartCap(LineCapRound);
    pen.SetEndCap(LineCapRound);
    pen.SetLineJoin(LineJoinRound);
    SolidBrush brush{Color(color)};
    auto X = [&](float u) { return r.x + u * r.w; };
    auto Y = [&](float v) { return r.y + v * r.h; };
    float w = r.w, h = r.h;

    switch (glyphId) {
    case G_Wifi: {
        g->DrawArc(&pen, X(0.08f), Y(0.25f), w * 0.84f, h * 0.84f, 225, 90);
        g->DrawArc(&pen, X(0.26f), Y(0.45f), w * 0.48f, h * 0.48f, 225, 90);
        g->FillEllipse(&brush, X(0.44f), Y(0.74f), w * 0.12f, h * 0.12f);
        break;
    }
    case G_Hash: {
        g->DrawLine(&pen, X(0.36f), Y(0.14f), X(0.28f), Y(0.86f));
        g->DrawLine(&pen, X(0.68f), Y(0.14f), X(0.60f), Y(0.86f));
        g->DrawLine(&pen, X(0.16f), Y(0.38f), X(0.86f), Y(0.38f));
        g->DrawLine(&pen, X(0.14f), Y(0.64f), X(0.84f), Y(0.64f));
        break;
    }
    case G_Barcode: {
        g->DrawLine(&pen, X(0.14f), Y(0.16f), X(0.14f), Y(0.84f));
        g->DrawLine(&pen, X(0.26f), Y(0.16f), X(0.26f), Y(0.84f));
        g->DrawLine(&pen, X(0.36f), Y(0.16f), X(0.36f), Y(0.60f));
        g->DrawLine(&pen, X(0.48f), Y(0.16f), X(0.48f), Y(0.84f));
        g->DrawLine(&pen, X(0.58f), Y(0.36f), X(0.58f), Y(0.84f));
        g->DrawLine(&pen, X(0.66f), Y(0.16f), X(0.66f), Y(0.84f));
        g->DrawLine(&pen, X(0.78f), Y(0.16f), X(0.78f), Y(0.66f));
        g->DrawLine(&pen, X(0.88f), Y(0.16f), X(0.88f), Y(0.84f));
        break;
    }
    case G_Desktop: {
        g->DrawRectangle(&pen, X(0.12f), Y(0.16f), w * 0.76f, h * 0.52f);
        g->DrawLine(&pen, X(0.5f), Y(0.68f), X(0.5f), Y(0.82f));
        g->DrawLine(&pen, X(0.3f), Y(0.84f), X(0.7f), Y(0.84f));
        break;
    }
    case G_Laptop: {
        g->DrawRectangle(&pen, X(0.16f), Y(0.2f), w * 0.68f, h * 0.46f);
        g->DrawLine(&pen, X(0.08f), Y(0.8f), X(0.92f), Y(0.8f));
        break;
    }
    case G_Cpu: {
        g->DrawRectangle(&pen, X(0.26f), Y(0.26f), w * 0.48f, h * 0.48f);
        g->DrawRectangle(&pen, X(0.38f), Y(0.38f), w * 0.24f, h * 0.24f);
        for (int i = 0; i < 3; i++) {
            float u = 0.36f + i * 0.14f;
            g->DrawLine(&pen, X(u), Y(0.1f), X(u), Y(0.26f));
            g->DrawLine(&pen, X(u), Y(0.74f), X(u), Y(0.9f));
            float v = 0.36f + i * 0.14f;
            g->DrawLine(&pen, X(0.1f), Y(v), X(0.26f), Y(v));
            g->DrawLine(&pen, X(0.74f), Y(v), X(0.9f), Y(v));
        }
        break;
    }
    case G_Display: {
        g->DrawRectangle(&pen, X(0.1f), Y(0.2f), w * 0.8f, h * 0.5f);
        g->DrawLine(&pen, X(0.42f), Y(0.84f), X(0.58f), Y(0.84f));
        g->DrawLine(&pen, X(0.5f), Y(0.7f), X(0.5f), Y(0.84f));
        break;
    }
    case G_Ram: {
        g->DrawRectangle(&pen, X(0.12f), Y(0.28f), w * 0.76f, h * 0.44f);
        for (int i = 0; i < 4; i++) {
            float u = 0.24f + i * 0.16f;
            g->DrawLine(&pen, X(u), Y(0.72f), X(u), Y(0.86f));
        }
        g->DrawLine(&pen, X(0.26f), Y(0.5f), X(0.74f), Y(0.5f));
        break;
    }
    case G_Building: {
        g->DrawRectangle(&pen, X(0.16f), Y(0.24f), w * 0.32f, h * 0.6f);
        g->DrawRectangle(&pen, X(0.48f), Y(0.4f), w * 0.34f, h * 0.44f);
        g->FillEllipse(&brush, X(0.26f), Y(0.36f), w * 0.08f, h * 0.08f);
        g->FillEllipse(&brush, X(0.58f), Y(0.52f), w * 0.08f, h * 0.08f);
        break;
    }
    case G_Disk: {
        g->DrawEllipse(&pen, X(0.16f), Y(0.16f), w * 0.68f, h * 0.26f);
        g->DrawLine(&pen, X(0.16f), Y(0.29f), X(0.16f), Y(0.74f));
        g->DrawLine(&pen, X(0.84f), Y(0.29f), X(0.84f), Y(0.74f));
        g->DrawArc(&pen, X(0.16f), Y(0.6f), w * 0.68f, h * 0.26f, 0, 180);
        g->FillEllipse(&brush, X(0.66f), Y(0.42f), w * 0.07f, h * 0.07f);
        break;
    }
    case G_Chip: {
        g->DrawRectangle(&pen, X(0.18f), Y(0.24f), w * 0.64f, h * 0.52f);
        g->DrawLine(&pen, X(0.32f), Y(0.44f), X(0.68f), Y(0.44f));
        g->DrawLine(&pen, X(0.32f), Y(0.58f), X(0.56f), Y(0.58f));
        g->DrawLine(&pen, X(0.3f), Y(0.1f), X(0.3f), Y(0.24f));
        g->DrawLine(&pen, X(0.5f), Y(0.1f), X(0.5f), Y(0.24f));
        g->DrawLine(&pen, X(0.7f), Y(0.1f), X(0.7f), Y(0.24f));
        g->DrawLine(&pen, X(0.3f), Y(0.76f), X(0.3f), Y(0.9f));
        g->DrawLine(&pen, X(0.5f), Y(0.76f), X(0.5f), Y(0.9f));
        g->DrawLine(&pen, X(0.7f), Y(0.76f), X(0.7f), Y(0.9f));
        break;
    }
    case G_Battery: {
        g->DrawRectangle(&pen, X(0.14f), Y(0.3f), w * 0.64f, h * 0.4f);
        g->DrawLine(&pen, X(0.78f), Y(0.42f), X(0.78f), Y(0.58f));
        g->FillRectangle(&brush, X(0.22f), Y(0.38f), w * 0.34f, h * 0.24f);
        break;
    }
    case G_Shield: {
        GraphicsPath p;
        p.AddLine(X(0.5f), Y(0.1f), X(0.86f), Y(0.24f));
        p.AddLine(X(0.86f), Y(0.24f), X(0.84f), Y(0.58f));
        p.AddLine(X(0.84f), Y(0.58f), X(0.5f), Y(0.9f));
        p.AddLine(X(0.5f), Y(0.9f), X(0.16f), Y(0.58f));
        p.AddLine(X(0.16f), Y(0.58f), X(0.14f), Y(0.24f));
        p.CloseFigure();
        g->DrawPath(&pen, &p);
        g->DrawLine(&pen, X(0.34f), Y(0.5f), X(0.46f), Y(0.62f));
        g->DrawLine(&pen, X(0.46f), Y(0.62f), X(0.68f), Y(0.38f));
        break;
    }
    case G_Wand: {
        g->DrawLine(&pen, X(0.2f), Y(0.82f), X(0.72f), Y(0.3f));
        g->DrawLine(&pen, X(0.78f), Y(0.18f), X(0.82f), Y(0.1f));
        g->DrawLine(&pen, X(0.86f), Y(0.34f), X(0.94f), Y(0.32f));
        g->DrawLine(&pen, X(0.58f), Y(0.14f), X(0.62f), Y(0.06f));
        break;
    }
    case G_Person: {
        g->DrawEllipse(&pen, X(0.34f), Y(0.12f), w * 0.32f, h * 0.32f);
        g->DrawArc(&pen, X(0.16f), Y(0.52f), w * 0.68f, h * 0.6f, 200, 140);
        break;
    }
    case G_People: {
        g->DrawEllipse(&pen, X(0.16f), Y(0.2f), w * 0.26f, h * 0.26f);
        g->DrawArc(&pen, X(0.04f), Y(0.54f), w * 0.5f, h * 0.52f, 200, 140);
        g->DrawEllipse(&pen, X(0.58f), Y(0.2f), w * 0.26f, h * 0.26f);
        g->DrawArc(&pen, X(0.46f), Y(0.54f), w * 0.5f, h * 0.52f, 200, 140);
        break;
    }
    case G_Gear: {
        g->DrawEllipse(&pen, X(0.3f), Y(0.3f), w * 0.4f, h * 0.4f);
        for (int i = 0; i < 8; i++) {
            double a = i * 3.14159265 / 4.0;
            float cx = X(0.5f), cy = Y(0.5f);
            g->DrawLine(&pen, cx + (float)cos(a) * w * 0.28f, cy + (float)sin(a) * h * 0.28f, cx + (float)cos(a) * w * 0.42f,
                        cy + (float)sin(a) * h * 0.42f);
        }
        break;
    }
    case G_Trash: {
        g->DrawLine(&pen, X(0.16f), Y(0.26f), X(0.84f), Y(0.26f));
        g->DrawLine(&pen, X(0.4f), Y(0.16f), X(0.6f), Y(0.16f));
        g->DrawLine(&pen, X(0.24f), Y(0.26f), X(0.28f), Y(0.86f));
        g->DrawLine(&pen, X(0.76f), Y(0.26f), X(0.72f), Y(0.86f));
        g->DrawLine(&pen, X(0.28f), Y(0.86f), X(0.72f), Y(0.86f));
        g->DrawLine(&pen, X(0.42f), Y(0.4f), X(0.42f), Y(0.72f));
        g->DrawLine(&pen, X(0.58f), Y(0.4f), X(0.58f), Y(0.72f));
        break;
    }
    case G_Play: {
        PointF pts[3] = {PointF(X(0.3f), Y(0.16f)), PointF(X(0.84f), Y(0.5f)), PointF(X(0.3f), Y(0.84f))};
        g->FillPolygon(&brush, pts, 3);
        break;
    }
    case G_Check: {
        g->DrawLine(&pen, X(0.16f), Y(0.54f), X(0.4f), Y(0.78f));
        g->DrawLine(&pen, X(0.4f), Y(0.78f), X(0.84f), Y(0.24f));
        break;
    }
    case G_X: {
        g->DrawLine(&pen, X(0.22f), Y(0.22f), X(0.78f), Y(0.78f));
        g->DrawLine(&pen, X(0.78f), Y(0.22f), X(0.22f), Y(0.78f));
        break;
    }
    case G_Warning: {
        PointF pts[3] = {PointF(X(0.5f), Y(0.12f)), PointF(X(0.92f), Y(0.86f)), PointF(X(0.08f), Y(0.86f))};
        g->DrawPolygon(&pen, pts, 3);
        g->DrawLine(&pen, X(0.5f), Y(0.38f), X(0.5f), Y(0.6f));
        g->FillEllipse(&brush, X(0.465f), Y(0.68f), w * 0.07f, h * 0.07f);
        break;
    }
    case G_ChevronRight: {
        g->DrawLine(&pen, X(0.34f), Y(0.2f), X(0.66f), Y(0.5f));
        g->DrawLine(&pen, X(0.66f), Y(0.5f), X(0.34f), Y(0.8f));
        break;
    }
    case G_Slider: {
        g->DrawLine(&pen, X(0.12f), Y(0.28f), X(0.88f), Y(0.28f));
        g->DrawLine(&pen, X(0.12f), Y(0.5f), X(0.88f), Y(0.5f));
        g->DrawLine(&pen, X(0.12f), Y(0.72f), X(0.88f), Y(0.72f));
        g->FillEllipse(&brush, X(0.3f), Y(0.16f), w * 0.24f, h * 0.24f);
        g->FillEllipse(&brush, X(0.5f), Y(0.38f), w * 0.24f, h * 0.24f);
        g->FillEllipse(&brush, X(0.18f), Y(0.6f), w * 0.24f, h * 0.24f);
        break;
    }
    case G_Refresh: {
        g->DrawArc(&pen, X(0.16f), Y(0.16f), w * 0.68f, h * 0.68f, 40, 260);
        g->DrawLine(&pen, X(0.7f), Y(0.16f), X(0.84f), Y(0.3f));
        g->DrawLine(&pen, X(0.84f), Y(0.3f), X(0.66f), Y(0.34f));
        break;
    }
    case G_Info: {
        g->DrawEllipse(&pen, X(0.14f), Y(0.14f), w * 0.72f, h * 0.72f);
        g->FillEllipse(&brush, X(0.46f), Y(0.28f), w * 0.08f, h * 0.08f);
        g->DrawLine(&pen, X(0.5f), Y(0.46f), X(0.5f), Y(0.72f));
        break;
    }
    case G_Lock: {
        g->DrawRectangle(&pen, X(0.22f), Y(0.46f), w * 0.56f, h * 0.4f);
        g->DrawArc(&pen, X(0.32f), Y(0.14f), w * 0.36f, h * 0.6f, 180, 180);
        g->FillEllipse(&brush, X(0.46f), Y(0.6f), w * 0.08f, h * 0.08f);
        break;
    }
    default:
        break;
    }
}

float Canvas::measure(const std::wstring &text, float sizePx, int weight, bool mono, float tracking)
{
    if (text.empty()) return 0;
    Font *font = makeFont(sizePx, weight, mono);
    Graphics *g = (Graphics *)graphics_;
    StringFormat fmt(StringFormat::GenericTypographic());
    fmt.SetFormatFlags(fmt.GetFormatFlags() | StringFormatFlagsNoWrap | StringFormatFlagsMeasureTrailingSpaces);
    RectF box, out;
    g->MeasureString(text.c_str(), (INT)text.size(), font, box, &fmt, &out);
    float width = out.Width + tracking * (float)(text.size() > 0 ? text.size() - 1 : 0);
    delete font;
    return width;
}

float Canvas::text(Rect r, const std::wstring &str, float sizePx, int weight, unsigned int color, int align, bool mono,
                   float tracking)
{
    if (str.empty()) return 0;
    Font *font = makeFont(sizePx, weight, mono);
    Graphics *g = (Graphics *)graphics_;
    StringFormat fmt(StringFormat::GenericTypographic());
    fmt.SetFormatFlags(fmt.GetFormatFlags() | StringFormatFlagsNoWrap | StringFormatFlagsMeasureTrailingSpaces);
    SolidBrush brush{Color(color)};
    float width = measure(str, sizePx, weight, mono, tracking);
    float x = r.x;
    if (align == 1) x = r.x + (r.w - width) * 0.5f;
    else if (align == 2) x = r.right() - width;
    if (tracking == 0) {
        g->DrawString(str.c_str(), (INT)str.size(), font, PointF(x, r.y), &fmt, &brush);
    } else {
        float cx = x;
        for (size_t i = 0; i < str.size(); i++) {
            wchar_t ch[2] = {str[i], 0};
            g->DrawString(ch, 1, font, PointF(cx, r.y), &fmt, &brush);
            float cw = measure(std::wstring(ch), sizePx, weight, mono, 0);
            cx += cw + tracking;
        }
    }
    delete font;
    return width;
}

void Canvas::textWrapped(Rect r, const std::wstring &str, float sizePx, int weight, unsigned int color, float lineHeight)
{
    if (str.empty()) return;
    Font *font = makeFont(sizePx, weight, false);
    Graphics *g = (Graphics *)graphics_;
    StringFormat fmt;
    fmt.SetAlignment(StringAlignmentNear);
    fmt.SetLineAlignment(StringAlignmentNear);
    fmt.SetTrimming(StringTrimmingNone);
    fmt.SetFormatFlags(StringFormatFlagsLineLimit);
    SolidBrush brush{Color(color)};
    g->DrawString(str.c_str(), (INT)str.size(), font, RectF(r.x, r.y, r.w, r.h), &fmt, &brush);
    (void)lineHeight;
    delete font;
}

void Canvas::pushClip(Rect r)
{
    Graphics *g = (Graphics *)graphics_;
    int state = g->Save();
    g->IntersectClip(RectF(r.x, r.y, r.w, r.h));
    clipStack_.push_back(state);
}

void Canvas::popClip()
{
    Graphics *g = (Graphics *)graphics_;
    if (clipStack_.empty()) return;
    int state = clipStack_.back();
    clipStack_.pop_back();
    g->Restore(state);
}

void Canvas::drawBitmap(Rect r, void *gdiplusBitmap, float cornerRadius)
{
    Bitmap *bmp = (Bitmap *)gdiplusBitmap;
    if (!bmp) return;
    Graphics *g = (Graphics *)graphics_;
    GraphicsPath path;
    roundPath(path, r, cornerRadius);
    int state = g->Save();
    g->SetClip(&path, CombineModeIntersect);
    g->DrawImage(bmp, r.x, r.y, r.w, r.h);
    g->Restore(state);
}

void Canvas::present(HDC target, int width, int height)
{
    Graphics screen(target);
    screen.SetCompositingMode(CompositingModeSourceOver);
    screen.DrawImage((Bitmap *)bitmap_, 0, 0, width, height);
}

}  // namespace ui
}  // namespace wraith
