#include "graphics.h"
#include "settings.h"

#include <algorithm>
#include <cmath>

Graphics gfx;

namespace {

constexpr Theme LIGHT = {0xffffff, 0xecedf6, 0xdcdef0, 0x20222e, 0x5b5f78, 0x33388f, 0xffffff, 0xb9bdd9};
constexpr Theme DARK = {0x1b1d29, 0x242736, 0x34384d, 0xecedf5, 0xa9adc6, 0xb0b5ff, 0x1b1d29, 0x5a5f7d};

D2D1_COLOR_F toColor(UINT32 c) {
    return {(c >> 16 & 255) / 255.f, (c >> 8 & 255) / 255.f, (c & 255) / 255.f, 1.f};
}

UINT32 mix(UINT32 a, UINT32 b, double amountOfA) {
    UINT32 out = 0;
    for (int shift : {16, 8, 0}) {
        const double v = (a >> shift & 255) * amountOfA + (b >> shift & 255) * (1 - amountOfA);
        out |= static_cast<UINT32>(std::lround(v)) << shift;
    }
    return out;
}

double luminance(UINT32 c) {
    auto channel = [](double v) { v /= 255; return v <= 0.03928 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); };
    return 0.2126 * channel(c >> 16 & 255) + 0.7152 * channel(c >> 8 & 255) + 0.0722 * channel(c & 255);
}

double contrast(UINT32 a, UINT32 b) {
    const double x = luminance(a), y = luminance(b);
    return (std::max(x, y) + 0.05) / (std::min(x, y) + 0.05);
}

}  // namespace

const Theme& theme() { return settings.dark ? DARK : LIGHT; }

// En oscuro el color se apaga para no deslumbrar. En ambos temas se aclara u oscurece
// hasta que el texto tenga contraste suficiente (hay PDF con marcas azul marino o rojas).
UINT32 markColor(long pdfColor) {
    const Theme& t = theme();
    if (pdfColor < 0) return t.hover;
    double amount = settings.dark ? 0.38 : 1.0;
    UINT32 c = mix(static_cast<UINT32>(pdfColor), t.background, amount);
    while (contrast(c, t.ink) < 4.5 && amount > 0.1) {
        amount -= 0.05;
        c = mix(static_cast<UINT32>(pdfColor), t.background, amount);
    }
    return c;
}

UINT32 lineColor(long pdfColor) {
    const Theme& t = theme();
    if (pdfColor < 0) return t.muted;
    double amount = settings.dark ? 0.85 : 1.0;
    UINT32 c = mix(static_cast<UINT32>(pdfColor), t.background, amount);
    for (amount = 0.95; contrast(c, t.background) < 2 && amount > 0.2; amount -= 0.05)
        c = mix(static_cast<UINT32>(pdfColor), t.ink, amount);
    return c;
}

bool Graphics::init() {
    if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory), nullptr,
                                 reinterpret_cast<void**>(d2d.GetAddressOf()))))
        return false;
    if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                   reinterpret_cast<IUnknown**>(dwrite.GetAddressOf()))))
        return false;

    const auto semibold = DWRITE_FONT_WEIGHT_SEMI_BOLD;
    title = font({L"Sitka Display", L"Cambria", L"Georgia"}, 34, DWRITE_FONT_WEIGHT_NORMAL, 41, 31);
    heading = font({L"Sitka Heading", L"Cambria", L"Georgia"}, 24, DWRITE_FONT_WEIGHT_NORMAL, 29, 22);
    body = font({L"Sitka Text", L"Cambria", L"Georgia"}, 14, DWRITE_FONT_WEIGHT_NORMAL, 21, 15);
    mark = font({L"Sitka Text", L"Cambria", L"Georgia"}, 18, DWRITE_FONT_WEIGHT_NORMAL, MARK_LINE, MARK_BASELINE);
    page = font({L"Sitka Text", L"Cambria", L"Georgia"}, 14, DWRITE_FONT_WEIGHT_NORMAL, MARK_LINE, MARK_BASELINE);
    note = font({L"Segoe Print", L"Segoe UI"}, 14, DWRITE_FONT_WEIGHT_NORMAL, NOTE_LINE, NOTE_BASELINE);

    const float sizes[] = {46, 36, 28, 22};
    for (int i = 0; i < 4; ++i) {
        review[i] = font({L"Sitka Display", L"Cambria", L"Georgia"}, sizes[i], DWRITE_FONT_WEIGHT_NORMAL, sizes[i] * 1.3f,
                         sizes[i] * 0.98f);
        if (!review[i]) return false;
    }
    reviewNote = font({L"Segoe Print", L"Segoe UI"}, 18, DWRITE_FONT_WEIGHT_NORMAL, 27, 19);
    linkTitle = font({L"Sitka Text", L"Cambria", L"Georgia"}, 18);
    linkDetail = font({L"Segoe UI"}, 13);
    arrow = font({L"Segoe Fluent Icons", L"Segoe MDL2 Assets"}, 22);

    caption = font({L"Segoe UI Variable Text", L"Segoe UI"}, 12);
    action = font({L"Segoe UI"}, 14, semibold);
    chapterLines = font({L"Segoe UI"}, 14, DWRITE_FONT_WEIGHT_NORMAL, 19, 15);  // nombres de varias líneas
    count = font({L"Segoe UI"}, 14);
    segment = font({L"Segoe UI"}, 13);
    segmentOn = font({L"Segoe UI"}, 13, semibold);
    iconLarge = font({L"Segoe Fluent Icons", L"Segoe MDL2 Assets"}, 15);
    icon = font({L"Segoe Fluent Icons", L"Segoe MDL2 Assets"}, 10);
    if (!(title && heading && body && mark && page && note && caption && action && chapterLines && count && segment &&
          segmentOn && icon && iconLarge && reviewNote && arrow && linkTitle && linkDetail))
        return false;

    for (auto* f : {caption.Get(), action.Get(), count.Get(), segment.Get(), segmentOn.Get(), icon.Get(), iconLarge.Get(), arrow.Get(), linkTitle.Get(), linkDetail.Get()}) {
        f->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        f->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        ComPtr<IDWriteInlineObject> dots;
        DWRITE_TRIMMING trimming{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
        if (SUCCEEDED(dwrite->CreateEllipsisTrimmingSign(f, &dots))) f->SetTrimming(&trimming, dots.Get());
    }
    return true;
}

ComPtr<IDWriteTextFormat> Graphics::font(std::initializer_list<const wchar_t*> families, float size,
                                         DWRITE_FONT_WEIGHT weight, float lineHeight, float baseline) const {
    ComPtr<IDWriteFontCollection> fonts;
    dwrite->GetSystemFontCollection(&fonts);
    const wchar_t* chosen = *(families.end() - 1);
    for (const wchar_t* f : families) {
        UINT32 index;
        BOOL exists = FALSE;
        if (fonts && SUCCEEDED(fonts->FindFamilyName(f, &index, &exists)) && exists) {
            chosen = f;
            break;
        }
    }
    ComPtr<IDWriteTextFormat> format;
    dwrite->CreateTextFormat(chosen, nullptr, weight, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size,
                             L"es", &format);
    if (format && lineHeight > 0) format->SetLineSpacing(DWRITE_LINE_SPACING_METHOD_UNIFORM, lineHeight, baseline);
    return format;
}

ComPtr<IDWriteTextLayout> Graphics::layout(const std::wstring& text, IDWriteTextFormat* format, float width) const {
    ComPtr<IDWriteTextLayout> l;
    dwrite->CreateTextLayout(text.c_str(), static_cast<UINT32>(text.size()), format, std::max(1.f, width), 1e6f, &l);
    return l;
}

Painter::Painter(ID2D1RenderTarget* target) : target_(target) {
    const D2D1_COLOR_F black{0, 0, 0, 1};
    target_->CreateSolidColorBrush(&black, nullptr, &brush_);
}

ID2D1SolidColorBrush* Painter::brush(UINT32 color) {
    const D2D1_COLOR_F c = toColor(color);
    brush_->SetColor(&c);
    return brush_.Get();
}

void Painter::fill(D2D1_RECT_F r, UINT32 color) { target_->FillRectangle(&r, brush(color)); }

void Painter::round(D2D1_RECT_F r, float radius, UINT32 color) {
    const D2D1_ROUNDED_RECT rr{r, radius, radius};
    target_->FillRoundedRectangle(&rr, brush(color));
}

void Painter::outline(D2D1_RECT_F r, float radius, UINT32 color, float width) {
    const float h = width / 2;
    const D2D1_ROUNDED_RECT rr{{r.left + h, r.top + h, r.right - h, r.bottom - h}, radius, radius};
    target_->DrawRoundedRectangle(&rr, brush(color), width, nullptr);
}

void Painter::text(const std::wstring& s, IDWriteTextFormat* format, D2D1_RECT_F r, UINT32 color,
                   DWRITE_TEXT_ALIGNMENT align) {
    format->SetTextAlignment(align);
    target_->DrawText(s.c_str(), static_cast<UINT32>(s.size()), format, &r, brush(color),
                      D2D1_DRAW_TEXT_OPTIONS_CLIP, DWRITE_MEASURING_MODE_NATURAL);
    // El formato se comparte: sin esto, los textos que se midan después saldrían centrados.
    format->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
}

void Painter::text(IDWriteTextLayout* layout, float x, float y, UINT32 color) {
    if (layout) target_->DrawTextLayout({x, y}, layout, brush(color), D2D1_DRAW_TEXT_OPTIONS_NONE);
}
