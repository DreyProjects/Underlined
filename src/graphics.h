// Colores, tipografías y dibujo con Direct2D y DirectWrite.
#pragma once

#include <windows.h>
#include <d2d1.h>
#include <dwrite.h>
#include <wrl/client.h>

#include <initializer_list>
#include <string>

using Microsoft::WRL::ComPtr;

struct Theme {
    UINT32 background, sidebar, hover, ink, muted, accent, onAccent, border;
};

const Theme& theme();                 // tema activo según las preferencias
UINT32 markColor(long pdfColor);      // color del marcador, ajustado para que el texto se lea
UINT32 lineColor(long pdfColor);      // igual, para líneas de subrayado y tachado
inline COLORREF gdiColor(UINT32 c) { return RGB(c >> 16 & 255, c >> 8 & 255, c & 255); }

// Tipografías de la app. Las medidas están en píxeles a escala 100 %.
struct Graphics {
    ComPtr<ID2D1Factory> d2d;
    ComPtr<IDWriteFactory> dwrite;
    ComPtr<IDWriteTextFormat> title, heading, body, mark, page, note;    // documento
    ComPtr<IDWriteTextFormat> review[4], reviewNote, arrow, linkTitle, linkDetail;              // modo repaso, de mayor a menor
    ComPtr<IDWriteTextFormat> caption, action, chapterLines, count, segment, segmentOn, icon, iconLarge;  // ventana y barra lateral

    bool init();
    ComPtr<IDWriteTextLayout> layout(const std::wstring& text, IDWriteTextFormat* format, float width) const;

private:
    ComPtr<IDWriteTextFormat> font(std::initializer_list<const wchar_t*> families, float size,
                                   DWRITE_FONT_WEIGHT weight = DWRITE_FONT_WEIGHT_NORMAL, float lineHeight = 0,
                                   float baseline = 0) const;
};
extern Graphics gfx;

// Línea base común de la primera línea de cada marca, para alinear página, texto y nota.
constexpr float MARK_LINE = 29.7f, MARK_BASELINE = 21.f;
constexpr float NOTE_LINE = 20.5f, NOTE_BASELINE = 15.f;

// Dibuja sobre un destino de Direct2D con un único pincel.
class Painter {
public:
    explicit Painter(ID2D1RenderTarget* target);
    void fill(D2D1_RECT_F r, UINT32 color);
    void round(D2D1_RECT_F r, float radius, UINT32 color);
    void outline(D2D1_RECT_F r, float radius, UINT32 color, float width = 1);
    void text(const std::wstring& s, IDWriteTextFormat* format, D2D1_RECT_F r, UINT32 color,
              DWRITE_TEXT_ALIGNMENT align = DWRITE_TEXT_ALIGNMENT_LEADING);
    void text(IDWriteTextLayout* layout, float x, float y, UINT32 color);

private:
    ID2D1SolidColorBrush* brush(UINT32 color);
    ID2D1RenderTarget* target_;
    ComPtr<ID2D1SolidColorBrush> brush_;
};

// Dibuja en un HDC (ventana principal y controles). Las coordenadas son relativas a `area`.
template <class F>
void paintDC(HDC dc, const RECT& area, UINT dpi, F draw) {
    static ComPtr<ID2D1DCRenderTarget> target;
    if (!target) {
        D2D1_RENDER_TARGET_PROPERTIES p{};
        p.pixelFormat = {DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE};
        if (FAILED(gfx.d2d->CreateDCRenderTarget(&p, &target))) return;
    }
    if (FAILED(target->BindDC(dc, &area))) return;
    target->SetDpi(static_cast<float>(dpi), static_cast<float>(dpi));
    target->BeginDraw();
    {
        Painter p(target.Get());
        draw(p);
    }
    if (target->EndDraw() == static_cast<HRESULT>(D2DERR_RECREATE_TARGET)) target.Reset();
}
