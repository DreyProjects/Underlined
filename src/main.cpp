// Underlined: ventana principal y barra lateral.
// La vista de lectura está en document_view.cpp y la extracción en extractor.cpp.
#include "document_view.h"
#include "extractor.h"
#include "graphics.h"
#include "info_view.h"
#include "open_pdf.h"
#include "recents.h"
#include "settings.h"

#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <commdlg.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <uxtheme.h>

#include <algorithm>
#include <cstdio>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace {

enum : int { ID_OPEN = 100, ID_COPY, ID_SAVE, ID_REVIEW, ID_HOME, ID_INFO, ID_SEARCH, ID_LIGHT, ID_DARK, ID_SPANISH, ID_ENGLISH, ID_CHAPTERS,
             ID_DOCUMENT, ID_FOCUS_SEARCH, ID_COLOR = 200 };
constexpr UINT WM_EXTRACTED = WM_APP + 1;

// Medidas del diseño, en píxeles a escala 100 %.
constexpr int SIDEBAR = 210, TITLE = 34, SIDE_X = 16, SIDE_W = 178, CAPTION_W = 46;
constexpr int SEARCH_Y = 52, SEARCH_H = 36, ACTIONS_Y = 101, ACTION_H = 35;
constexpr int THEME_Y = 288, LANGUAGE_Y = 325, SEGMENT_H = 33, CHAPTERS_Y = 374, CHAPTER_H = 32;
// Círculos de color: fila centrada bajo los selectores. Los capítulos bajan para hacerles sitio.
constexpr int COLORS_Y = 370, COLOR_SIZE = 28, COLORS_PER_ROW = 6;
constexpr size_t MAX_COLORS = 18;

// Un color de marcador presente en el PDF.
struct MarkColor {
    long color;
    size_t count;
    HWND button;
};

struct App {
    HWND wnd{}, home{}, open{}, copy{}, save{}, review{}, info{}, search{}, light{}, dark{}, spanish{}, english{}, chapters{};
    DocumentView document;
    InfoView infoView;
    HFONT searchFont{};
    HBRUSH searchBrush{}, sidebarBrush{};
    UINT dpi = 96;
    HWND hot{};             // control bajo el ratón
    int hotChapter = -1;
    int hotCaption = 0;     // botón de la barra de título bajo el ratón (HTCLOSE...)
    int pressedCaption = 0;

    std::wstring pdf, pendingPdf;
    ULONGLONG pdfTime = 0;  // última modificación del PDF cuando se leyó
    bool atHome = true;     // se ve la pantalla de inicio, aunque haya un PDF leído
    std::vector<Annotation> items;
    std::vector<size_t> visible;
    std::vector<MarkColor> colors;
    int colorFilter = -1;   // posición en colors, o -1 para verlas todas
    bool busy = false;
    Recents recents;
    Extractor extractor;
    std::thread worker;
} app;

int px(int v) { return MulDiv(v, app.dpi, 96); }

std::wstring fileName(const std::wstring& path) {
    const size_t p = path.find_last_of(L"\\/");
    return p == std::wstring::npos ? path : path.substr(p + 1);
}

std::wstring baseName(const std::wstring& path) {
    const std::wstring n = fileName(path);
    return n.substr(0, n.find_last_of(L'.'));
}

std::wstring windowText(HWND h) {
    std::wstring s(GetWindowTextLengthW(h), L'\0');
    if (!s.empty()) GetWindowTextW(h, s.data(), static_cast<int>(s.size()) + 1);
    return s;
}

// Busca sin distinguir mayúsculas ni acentos.
bool contains(const std::wstring& text, const std::wstring& query) {
    return !text.empty() &&
           FindNLSStringEx(LOCALE_NAME_INVARIANT, FIND_FROMSTART | LINGUISTIC_IGNORECASE | LINGUISTIC_IGNOREDIACRITIC,
                           text.c_str(), static_cast<int>(text.size()), query.c_str(), static_cast<int>(query.size()),
                           nullptr, nullptr, nullptr, 0) >= 0;
}

// Dos amarillos casi iguales de lectores distintos cuentan como el mismo color.
bool sameColor(long a, long b) {
    if (a < 0 || b < 0) return a == b;
    int distance = 0;
    for (int shift : {16, 8, 0}) distance = std::max(distance, std::abs(static_cast<int>((a >> shift & 255) - (b >> shift & 255))));
    return distance <= 16;
}

// ---------------------------------------------------------------- Contenido

void updateButtons() {
    const Strings& t = settings.text();
    SetWindowTextW(app.open, app.busy ? t.cancel : app.atHome ? t.openFirst : t.open);
    const bool ready = !app.busy && !app.visible.empty();
    EnableWindow(app.copy, ready);
    EnableWindow(app.save, ready);
    SetWindowTextW(app.review, app.document.reviewing() ? t.reviewExit : t.review);
    EnableWindow(app.review, ready || (!app.busy && app.document.reviewing()));
    EnableWindow(app.home, !app.busy && (!app.atHome || app.infoView.visible()));
    EnableWindow(app.search, !app.busy);
    for (size_t i = 0; i < app.colors.size(); ++i) {
        const MarkColor& c = app.colors[i];
        EnableWindow(c.button, !app.busy);
        // Nombre para lectores de pantalla: "Color 1, 4 marcas".
        const std::wstring name = std::wstring(t.color) + L" " + std::to_wstring(i + 1) + L", " + std::to_wstring(c.count) +
                                  L" " + (c.count == 1 ? t.mark : t.marks);
        SetWindowTextW(c.button, name.c_str());
    }
}

// Muestra u oculta la pantalla de información en el lugar de la vista de lectura.
void showInfo(bool visible) {
    if (app.infoView.visible() == visible) return;
    // Al cerrarla, el teclado pasa a la lectura solo si estaba aquí: no se lo quita al campo de búsqueda.
    const bool focused = IsChild(app.infoView.hwnd(), GetFocus()) || GetFocus() == app.infoView.hwnd();
    ShowWindow(app.document.hwnd(), visible ? SW_HIDE : SW_SHOWNA);
    app.infoView.show(visible);
    if (!visible && focused) SetFocus(app.document.hwnd());
    updateButtons();
    InvalidateRect(app.info, nullptr, FALSE);
}

// Vuelve a mostrar el contenido según la búsqueda, el idioma y el estado.
void refresh() {
    const Strings& t = settings.text();
    app.visible.clear();
    if (app.busy) {
        app.document.showMessage(baseName(app.pendingPdf), std::wstring(t.reading) + L" " + t.readingBody, true);
    } else if (app.atHome) {
        app.document.showMessage(t.welcomeTitle, t.welcomeBody);
        std::vector<DocumentView::Link> links;
        for (const std::wstring& path : app.recents.paths()) links.push_back({baseName(path), path.substr(0, path.find_last_of(L"\\/"))});
        if (!links.empty()) app.document.showLinks(t.recentTitle, std::move(links), t.recentClear);
    } else {
        const std::wstring query = windowText(app.search);
        for (size_t i = 0; i < app.items.size(); ++i) {
            const Annotation& a = app.items[i];
            if (app.colorFilter >= 0 && !sameColor(a.color, app.colors[app.colorFilter].color)) continue;
            if (query.empty() || contains(a.text, query) || contains(a.note, query) || contains(a.section, query))
                app.visible.push_back(i);
        }
        app.document.showMarks(baseName(app.pdf), app.items, app.visible);
    }
    app.hotChapter = -1;
    SendMessageW(app.chapters, WM_SETREDRAW, FALSE, 0);
    ListBox_ResetContent(app.chapters);
    for (const auto& s : app.document.sections()) ListBox_AddString(app.chapters, s.title.c_str());
    SendMessageW(app.chapters, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(app.chapters, nullptr, TRUE);
    updateButtons();
}

LRESULT CALLBACK hoverProc(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);
void layout();

// Crea un círculo por cada color del PDF, del más usado al menos usado.
void rebuildColors() {
    app.colorFilter = -1;
    app.hot = nullptr;
    for (const MarkColor& c : app.colors) DestroyWindow(c.button);
    app.colors.clear();
    for (const Annotation& a : app.items) {
        auto it = std::find_if(app.colors.begin(), app.colors.end(), [&](const MarkColor& c) { return sameColor(c.color, a.color); });
        if (it == app.colors.end()) app.colors.push_back({a.color, 1, nullptr});
        else it->count++;
    }
    // Con un solo color no hay nada que filtrar.
    if (app.colors.size() < 2) app.colors.clear();
    std::stable_sort(app.colors.begin(), app.colors.end(), [](const MarkColor& a, const MarkColor& b) { return a.count > b.count; });
    if (app.colors.size() > MAX_COLORS) app.colors.resize(MAX_COLORS);

    HWND previous = app.english;  // orden del tabulador: después del idioma
    for (size_t i = 0; i < app.colors.size(); ++i) {
        HWND h = CreateWindowExW(0, L"BUTTON", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW, 0, 0, 0, 0, app.wnd,
                                 reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_COLOR + i)), GetModuleHandleW(nullptr), nullptr);
        SetWindowSubclass(h, hoverProc, 1, 0);
        SetWindowPos(h, previous, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        app.colors[i].button = previous = h;
    }
    layout();
}

// Pulsar un color muestra solo sus marcas. Pulsarlo otra vez las muestra todas.
void toggleColor(int index) {
    if (app.busy || index >= static_cast<int>(app.colors.size())) return;
    app.colorFilter = app.colorFilter == index ? -1 : index;
    refresh();
    for (const MarkColor& c : app.colors) InvalidateRect(c.button, nullptr, FALSE);
}

void loadPdf(const std::wstring& path) {
    if (app.busy) return;
    showInfo(false);
    if (app.infoView.updating()) {  // no se puede usar pdfannots mientras se reemplaza
        app.document.toast(settings.info().waitUpdate);
        return;
    }
    if (app.worker.joinable()) app.worker.join();
    wchar_t full[4096];  // la ruta completa hace falta para abrir luego el PDF en una página
    const DWORD n = GetFullPathNameW(path.c_str(), ARRAYSIZE(full), full, nullptr);
    app.pendingPdf = n > 0 && n < ARRAYSIZE(full) ? full : path;
    app.document.setReview(false);
    app.extractor.reset();
    app.busy = true;
    app.infoView.setReading(true);
    refresh();
    app.worker = std::thread([path, wnd = app.wnd] {
        // La ventana recibe el resultado y se encarga de liberarlo.
        auto* result = new ExtractResult(app.extractor.run(path));
        if (!PostMessageW(wnd, WM_EXTRACTED, 0, reinterpret_cast<LPARAM>(result))) delete result;
    });
}

ULONGLONG modifiedTime(const std::wstring& path) {
    WIN32_FILE_ATTRIBUTE_DATA d{};
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &d)) return 0;
    return static_cast<ULONGLONG>(d.ftLastWriteTime.dwHighDateTime) << 32 | d.ftLastWriteTime.dwLowDateTime;
}

// Cambia entre la pantalla de inicio y el libro leído, que se conserva para volver a él al instante.
void setHome(bool home) {
    app.document.setReview(false);
    app.atHome = home;
    SetFocus(app.document.hwnd());  // el botón Inicio se apaga y no puede conservar el teclado
    app.colorFilter = -1;
    SetWindowTextW(app.search, L"");
    SetWindowTextW(app.wnd, home ? L"Underlined" : (fileName(app.pdf) + L" - Underlined").c_str());
    refresh();
    layout();
}

void onExtracted(std::unique_ptr<ExtractResult> r) {
    app.worker.join();
    app.busy = false;
    app.infoView.setReading(false);
    const bool ok = !r->cancelled && r->error == ExtractError::None;
    if (ok) {
        app.pdf = app.pendingPdf;
        app.items = std::move(r->annotations);
        app.pdfTime = modifiedTime(app.pdf);
        rebuildColors();
        app.recents.add(app.pdf);
        setHome(false);
    } else {
        refresh();
    }
    if (ok || r->cancelled) return;

    const Strings& t = settings.text();
    std::wstring message = r->error == ExtractError::NotFound      ? t.errorNotFound
                           : r->error == ExtractError::CannotStart ? t.errorStart
                           : r->error == ExtractError::CannotRead  ? t.errorRead
                                                                   : t.errorOutput;
    if (!r->detail.empty()) message += std::wstring(L"\n\n") + t.errorDetail + L" " + r->detail;
    MessageBoxW(app.wnd, message.c_str(), t.errorTitle, MB_ICONERROR);
}

void openRecent(size_t index) {
    if (app.busy || index >= app.recents.paths().size()) return;
    const std::wstring path = app.recents.paths()[index];
    if (GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES) {
        // Si es el libro que ya está leído y no ha cambiado, no hace falta leerlo otra vez.
        if (lstrcmpiW(path.c_str(), app.pdf.c_str()) == 0 && modifiedTime(path) == app.pdfTime) {
            app.recents.add(app.pdf);
            setHome(false);
        } else {
            loadPdf(path);
        }
        return;
    }
    // Ya no está ahí: se quita de la lista.
    app.recents.remove(path);
    if (app.atHome) refresh();
    updateButtons();
    app.document.toast(settings.text().pdfMissing);
}

void toggleReview() {
    app.document.setReview(!app.document.reviewing());
    updateButtons();
}

void chooseAndLoad() {
    wchar_t path[4096] = L"";
    OPENFILENAMEW o{sizeof o};
    o.hwndOwner = app.wnd;
    o.lpstrFilter = settings.text().pdfFilter;
    o.lpstrFile = path;
    o.nMaxFile = ARRAYSIZE(path);
    o.Flags = OFN_FILEMUSTEXIST | OFN_HIDEREADONLY | OFN_NOCHANGEDIR;
    if (GetOpenFileNameW(&o)) loadPdf(path);
}

std::wstring countText(size_t n) {
    const Strings& t = settings.text();
    return std::to_wstring(n) + L" " + (n == 1 ? t.mark : t.marks);
}

void copyAll() {
    if (app.busy || app.visible.empty()) return;
    const Strings& t = settings.text();
    std::wstring s;
    for (size_t i : app.visible) {
        const Annotation& a = app.items[i];
        if (!s.empty()) s += L"\r\n\r\n";
        s += replaceNewlines(a.text, L"\r\n");
        if (!a.note.empty()) s += (a.text.empty() ? L"" : L"\r\n") + std::wstring(t.note) + L": " + replaceNewlines(a.note, L"\r\n");
    }
    app.document.toast(copyText(app.wnd, s) ? std::wstring(t.copied) + L" " + countText(app.visible.size()) : t.copyFailed);
}

std::wstring exportText(bool markdown) {
    const Strings& t = settings.text();
    std::wstring s = (markdown ? L"# " : L"") + baseName(app.pdf) + L"\n";
    std::wstring section;
    for (size_t i : app.visible) {
        const Annotation& a = app.items[i];
        if (a.section != section) {
            section = a.section;
            if (!section.empty()) s += (markdown ? L"\n## " : L"\n") + replaceNewlines(section, L" ") + L"\n";
        }
        s += (markdown ? L"\n**" : L"\n") + std::wstring(t.page) + L" " + pageText(a) + (markdown ? L"**\n" : L"\n");
        if (!a.text.empty())
            s += markdown ? L"\n> " + replaceNewlines(a.text, L"\n> ") + L"\n" : replaceNewlines(a.text, L"\n") + L"\n";
        if (!a.note.empty())
            s += (markdown ? L"\n" : L"") + std::wstring(t.note) + L": " + replaceNewlines(a.note, L"\n") + L"\n";
    }
    return s;
}

void saveToFile() {
    if (app.busy || app.visible.empty()) return;
    const Strings& t = settings.text();
    wchar_t path[4096] = L"";
    lstrcpynW(path, (baseName(app.pdf) + t.saveSuffix).c_str(), ARRAYSIZE(path));
    OPENFILENAMEW o{sizeof o};
    o.hwndOwner = app.wnd;
    o.lpstrFilter = t.saveFilter;
    o.lpstrFile = path;
    o.nMaxFile = ARRAYSIZE(path);
    o.lpstrDefExt = L"md";
    o.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY | OFN_NOCHANGEDIR;
    if (!GetSaveFileNameW(&o)) return;

    const std::string utf8 = toUtf8(exportText(o.nFilterIndex != 2));
    bool ok = false;
    if (FILE* f = _wfopen(path, L"wb")) {
        ok = fwrite(utf8.data(), 1, utf8.size(), f) == utf8.size();
        ok = fclose(f) == 0 && ok;
    }
    if (ok) app.document.toast(std::wstring(t.savedAs) + L" " + path);
    else MessageBoxW(app.wnd, t.saveError, t.saveErrorTitle, MB_ICONERROR);
}

// ---------------------------------------------------------------- Tema e idioma

void applyTheme() {
    const Theme& t = theme();
    // Windows no documenta cómo oscurecer menús y barras de desplazamiento clásicas:
    // estas dos funciones de uxtheme solo tienen número. Si faltan, se quedan claras.
    if (HMODULE ux = GetModuleHandleW(L"uxtheme.dll")) {
        using SetMode = int(WINAPI*)(int);
        using Flush = void(WINAPI*)();
        if (auto set = reinterpret_cast<SetMode>(reinterpret_cast<void*>(GetProcAddress(ux, MAKEINTRESOURCEA(135)))))
            set(settings.dark ? 2 : 3);
        if (auto flush = reinterpret_cast<Flush>(reinterpret_cast<void*>(GetProcAddress(ux, MAKEINTRESOURCEA(136))))) flush();
    }
    const BOOL dark = settings.dark;
    DwmSetWindowAttribute(app.wnd, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof dark);
    const wchar_t* style = settings.dark ? L"DarkMode_Explorer" : L"Explorer";
    SetWindowTheme(app.document.hwnd(), style, nullptr);
    SetWindowTheme(app.chapters, style, nullptr);

    if (app.searchBrush) DeleteObject(app.searchBrush);
    if (app.sidebarBrush) DeleteObject(app.sidebarBrush);
    app.searchBrush = CreateSolidBrush(gdiColor(t.background));
    app.sidebarBrush = CreateSolidBrush(gdiColor(t.sidebar));
    SetWindowTheme(app.infoView.hwnd(), style, nullptr);
    app.infoView.refresh();
    app.document.themeChanged();
    RedrawWindow(app.wnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
}

void applyLanguage() {
    const Strings& t = settings.text();
    SetWindowTextW(app.home, t.home);
    SetWindowTextW(app.info, settings.info().button);
    app.infoView.refresh();
    SetWindowTextW(app.copy, t.copyAll);
    SetWindowTextW(app.save, t.save);
    SetWindowTextW(app.light, t.light);
    SetWindowTextW(app.dark, t.dark);
    refresh();
    RedrawWindow(app.wnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN);
}

// ---------------------------------------------------------------- Dibujo de la ventana

D2D1_RECT_F box(int x, int y, int w, int h) {
    return {static_cast<float>(x), static_cast<float>(y), static_cast<float>(x + w), static_cast<float>(y + h)};
}

void paintWindow() {
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(app.wnd, &ps);
    RECT rc;
    GetClientRect(app.wnd, &rc);
    paintDC(dc, rc, app.dpi, [&](Painter& p) {
        const Theme& t = theme();
        const int w = MulDiv(rc.right, 96, app.dpi), h = MulDiv(rc.bottom, 96, app.dpi);
        p.fill(box(0, 0, w + 1, h + 1), t.background);
        p.fill(box(0, 0, SIDEBAR, h + 1), t.sidebar);
        p.text(L"Underlined", gfx.caption.Get(), box(14, 0, 180, TITLE), t.ink);

        const struct { int hit; const wchar_t* glyph; } buttons[] = {
            {HTMINBUTTON, L"\uE921"}, {HTMAXBUTTON, IsZoomed(app.wnd) ? L"\uE923" : L"\uE922"}, {HTCLOSE, L"\uE8BB"}};
        for (int i = 0; i < 3; ++i) {
            const D2D1_RECT_F r = box(w - (3 - i) * CAPTION_W, 0, CAPTION_W + (i == 2), TITLE - 2);
            const bool hot = app.hotCaption == buttons[i].hit, close = buttons[i].hit == HTCLOSE;
            if (hot) p.fill(r, close ? 0xc42b1c : t.hover);
            p.text(buttons[i].glyph, gfx.icon.Get(), r, hot && close ? 0xffffff : t.ink, DWRITE_TEXT_ALIGNMENT_CENTER);
        }

        const D2D1_RECT_F s = box(SIDE_X, SEARCH_Y, SIDE_W, SEARCH_H);
        const bool focused = GetFocus() == app.search;
        p.round(s, 4, t.background);
        p.outline(s, 4, focused ? t.accent : t.border, focused ? 2.f : 1.f);
        p.round(box(SIDE_X, THEME_Y, SIDE_W, SEGMENT_H), 6, t.hover);
        p.round(box(SIDE_X, LANGUAGE_Y, SIDE_W, SEGMENT_H), 6, t.hover);
    });
    EndPaint(app.wnd, &ps);
}

void drawButton(const DRAWITEMSTRUCT& d) {
    const bool segment = d.CtlID >= ID_LIGHT && d.CtlID <= ID_ENGLISH;
    const bool on = (d.CtlID == ID_LIGHT && !settings.dark) || (d.CtlID == ID_DARK && settings.dark) ||
                    (d.CtlID == ID_SPANISH && !settings.english) || (d.CtlID == ID_ENGLISH && settings.english);
    const bool disabled = d.itemState & ODS_DISABLED, hot = app.hot == d.hwndItem && !disabled;
    const bool focus = (d.itemState & ODS_FOCUS) && !(d.itemState & ODS_NOFOCUSRECT);
    paintDC(d.hDC, d.rcItem, app.dpi, [&](Painter& p) {
        const Theme& t = theme();
        const int w = MulDiv(d.rcItem.right, 96, app.dpi), h = MulDiv(d.rcItem.bottom, 96, app.dpi);
        const D2D1_RECT_F r = box(0, 0, w, h);
        p.fill(box(0, 0, w + 1, h + 1), segment ? t.hover : t.sidebar);
        if (segment ? on : hot) p.round(r, 4, segment ? t.background : t.hover);
        const std::wstring text = windowText(d.hwndItem);
        if (segment) p.text(text, on ? gfx.segmentOn.Get() : gfx.segment.Get(), r, hot && !on ? t.accent : t.ink, DWRITE_TEXT_ALIGNMENT_CENTER);
        else if (d.CtlID == ID_INFO) {
            if (app.infoView.visible() && !hot) p.round(r, 4, t.hover);
            p.text(L"\uE946", gfx.iconLarge.Get(), r, app.infoView.visible() || hot ? t.accent : t.ink, DWRITE_TEXT_ALIGNMENT_CENTER);
        } else p.text(text, gfx.action.Get(), box(6, 0, w - 12, h), disabled ? t.border : t.accent,
                    DWRITE_TEXT_ALIGNMENT_CENTER);
        if (focus) p.outline(r, 4, t.accent, 2);
    });
}

void drawColor(const DRAWITEMSTRUCT& d) {
    const int index = static_cast<int>(d.CtlID) - ID_COLOR;
    if (index >= static_cast<int>(app.colors.size())) return;
    // En oscuro usa el tono más vivo de las líneas: en un círculo pequeño el apagado no se distingue.
    const long color = app.colors[index].color;
    const bool on = app.colorFilter == index, disabled = d.itemState & ODS_DISABLED;
    const bool hot = app.hot == d.hwndItem && !disabled;
    const bool focus = (d.itemState & ODS_FOCUS) && !(d.itemState & ODS_NOFOCUSRECT);
    paintDC(d.hDC, d.rcItem, app.dpi, [&](Painter& p) {
        const Theme& t = theme();
        const float s = COLOR_SIZE, inset = on ? 6.f : hot ? 4.f : 5.f;
        const D2D1_RECT_F dot{inset, inset, s - inset, s - inset};
        p.fill({0, 0, s + 1, s + 1}, t.sidebar);
        p.round(dot, s / 2 - inset, disabled ? t.hover : settings.dark ? lineColor(color) : markColor(color));
        p.outline(dot, s / 2 - inset, t.border);
        if (on) p.outline({2, 2, s - 2, s - 2}, s / 2 - 2, t.accent, 2);
        if (focus) p.outline({0, 0, s, s}, 4, t.accent, 1);
    });
}

// Nombre del capítulo en las líneas que necesite, para que siempre se lea completo.
ComPtr<IDWriteTextLayout> chapterLayout(size_t index, int listWidth) {
    return gfx.layout(app.document.sections()[index].title, gfx.chapterLines.Get(), static_cast<float>(listWidth - 52));
}

int chapterHeight(size_t index) {
    if (index >= app.document.sections().size()) return px(CHAPTER_H);
    // Se mide como si hubiera barra de desplazamiento, que quita ancho cuando aparece.
    const int bar = MulDiv(GetSystemMetricsForDpi(SM_CXVSCROLL, app.dpi), 96, app.dpi);
    DWRITE_TEXT_METRICS m{};
    if (auto layout = chapterLayout(index, SIDE_W - bar)) layout->GetMetrics(&m);
    return std::min(255, px(static_cast<int>(m.height) + CHAPTER_H - 19));  // 255 es el máximo de Windows
}

void drawChapter(const DRAWITEMSTRUCT& d) {
    const auto& sections = app.document.sections();
    if (d.itemID >= sections.size()) return;
    const bool focus = (d.itemState & ODS_SELECTED) && GetFocus() == app.chapters;
    paintDC(d.hDC, d.rcItem, app.dpi, [&](Painter& p) {
        const Theme& t = theme();
        const int w = MulDiv(d.rcItem.right - d.rcItem.left, 96, app.dpi), h = MulDiv(d.rcItem.bottom - d.rcItem.top, 96, app.dpi);
        p.fill(box(0, 0, w + 1, h + 1), t.sidebar);
        if (focus || app.hotChapter == static_cast<int>(d.itemID)) p.round(box(0, 0, w, h), 4, t.hover);
        p.text(chapterLayout(d.itemID, w).Get(), 10, (CHAPTER_H - 19) / 2.f, t.ink);
        p.text(std::to_wstring(sections[d.itemID].count), gfx.count.Get(), box(w - 44, 0, 34, CHAPTER_H), t.ink,
               DWRITE_TEXT_ALIGNMENT_TRAILING);
    });
}

// Dibuja «Buscar» cuando el campo está vacío. El aviso propio de Windows no se lee en oscuro.
LRESULT CALLBACK searchProc(HWND h, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR) {
    const LRESULT result = DefSubclassProc(h, msg, wp, lp);
    if (msg == WM_PAINT && GetWindowTextLengthW(h) == 0) {
        HDC dc = GetDC(h);
        HGDIOBJ old = SelectObject(dc, app.searchFont);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, gdiColor(theme().muted));
        RECT rc;
        GetClientRect(h, &rc);
        rc.left += px(2);
        HideCaret(h);
        DrawTextW(dc, settings.text().search, -1, &rc, DT_SINGLELINE | DT_NOPREFIX | DT_TOP);
        ShowCaret(h);
        SelectObject(dc, old);
        ReleaseDC(h, dc);
    }
    return result;
}

// Resalta el control bajo el ratón y atiende los clics en la lista de capítulos.
LRESULT CALLBACK hoverProc(HWND h, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR) {
    if (msg == WM_MOUSEMOVE) {
        if (app.hot != h) {
            app.hot = h;
            TRACKMOUSEEVENT e{sizeof e, TME_LEAVE, h, 0};
            TrackMouseEvent(&e);
            InvalidateRect(h, nullptr, FALSE);
        }
        if (h == app.chapters) {
            const LRESULT r = SendMessageW(h, LB_ITEMFROMPOINT, 0, lp);
            const int item = HIWORD(r) ? -1 : LOWORD(r);
            if (item != app.hotChapter) {
                app.hotChapter = item;
                InvalidateRect(h, nullptr, FALSE);
            }
        }
    } else if (msg == WM_MOUSELEAVE) {
        app.hot = nullptr;
        app.hotChapter = -1;
        InvalidateRect(h, nullptr, FALSE);
    } else if (msg == WM_LBUTTONUP && h == app.chapters) {
        // También al pulsar el capítulo que ya estaba elegido.
        const LRESULT r = SendMessageW(h, LB_ITEMFROMPOINT, 0, lp);
        if (!HIWORD(r)) {
            showInfo(false);
            app.document.goToSection(LOWORD(r));
        }
    }
    return DefSubclassProc(h, msg, wp, lp);
}

// ---------------------------------------------------------------- Ventana

void layout() {
    RECT rc;
    GetClientRect(app.wnd, &rc);
    auto place = [](HWND h, int x, int y, int w, int height) { MoveWindow(h, px(x), px(y), px(w), px(height), TRUE); };
    const int text = 20;
    place(app.search, SIDE_X + 10, SEARCH_Y + (SEARCH_H - text) / 2, SIDE_W - 20, text);
    place(app.info, SIDE_X + SIDE_W - 28, 6, 28, 28);
    place(app.home, SIDE_X, ACTIONS_Y, SIDE_W, ACTION_H);
    place(app.open, SIDE_X, ACTIONS_Y + ACTION_H, SIDE_W, ACTION_H);
    place(app.copy, SIDE_X, ACTIONS_Y + 2 * ACTION_H, SIDE_W, ACTION_H);
    place(app.save, SIDE_X, ACTIONS_Y + 3 * ACTION_H, SIDE_W, ACTION_H);
    place(app.review, SIDE_X, ACTIONS_Y + 4 * ACTION_H, SIDE_W, ACTION_H);
    const int half = (SIDE_W - 8) / 2;
    place(app.light, SIDE_X + 3, THEME_Y + 3, half, SEGMENT_H - 6);
    place(app.dark, SIDE_X + 5 + half, THEME_Y + 3, half, SEGMENT_H - 6);
    place(app.spanish, SIDE_X + 3, LANGUAGE_Y + 3, half, SEGMENT_H - 6);
    place(app.english, SIDE_X + 5 + half, LANGUAGE_Y + 3, half, SEGMENT_H - 6);
    for (const MarkColor& c : app.colors) ShowWindow(c.button, app.atHome ? SW_HIDE : SW_SHOWNA);
    const int colors = app.atHome ? 0 : static_cast<int>(app.colors.size()), rows = (colors + COLORS_PER_ROW - 1) / COLORS_PER_ROW;
    for (int i = 0; i < colors; ++i) {
        const int row = i / COLORS_PER_ROW, inRow = std::min(COLORS_PER_ROW, colors - row * COLORS_PER_ROW);
        const int x = SIDE_X + (SIDE_W - inRow * COLOR_SIZE) / 2 + i % COLORS_PER_ROW * COLOR_SIZE;
        place(app.colors[i].button, x, COLORS_Y + row * COLOR_SIZE, COLOR_SIZE, COLOR_SIZE);
    }
    // Los capítulos ocupan todo lo que queda hasta abajo.
    const int chaptersY = colors ? COLORS_Y + rows * COLOR_SIZE + 12 : CHAPTERS_Y;
    MoveWindow(app.chapters, px(SIDE_X), px(chaptersY), px(SIDE_W), std::max(0L, rc.bottom - px(chaptersY + 12)), TRUE);
    MoveWindow(app.infoView.hwnd(), px(SIDEBAR), px(TITLE), std::max(0L, rc.right - px(SIDEBAR)),
               std::max(0L, rc.bottom - px(TITLE)), TRUE);
    MoveWindow(app.document.hwnd(), px(SIDEBAR), px(TITLE), std::max(0L, rc.right - px(SIDEBAR)),
               std::max(0L, rc.bottom - px(TITLE)), TRUE);
    InvalidateRect(app.wnd, nullptr, FALSE);
}

void applyDpi() {
    if (app.searchFont) DeleteObject(app.searchFont);
    app.searchFont = CreateFontW(-px(14), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
    SendMessageW(app.search, WM_SETFONT, reinterpret_cast<WPARAM>(app.searchFont), TRUE);
    for (int i = 0; i < ListBox_GetCount(app.chapters); ++i) ListBox_SetItemHeight(app.chapters, i, chapterHeight(i));
}

void createControls(HINSTANCE inst) {
    auto make = [&](const wchar_t* cls, const wchar_t* text, DWORD style, int id) {
        return CreateWindowExW(0, cls, text, WS_CHILD | WS_VISIBLE | WS_TABSTOP | style, 0, 0, 0, 0, app.wnd,
                               reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), inst, nullptr);
    };
    // Son controles de Windows dibujados por la app: conservan el teclado y los lectores de pantalla.
    app.search = make(L"EDIT", L"", ES_AUTOHSCROLL, ID_SEARCH);
    app.home = make(L"BUTTON", L"", BS_OWNERDRAW, ID_HOME);
    app.open = make(L"BUTTON", L"", BS_OWNERDRAW, ID_OPEN);
    app.copy = make(L"BUTTON", L"", BS_OWNERDRAW, ID_COPY);
    app.save = make(L"BUTTON", L"", BS_OWNERDRAW, ID_SAVE);
    app.review = make(L"BUTTON", L"", BS_OWNERDRAW, ID_REVIEW);
    app.light = make(L"BUTTON", L"", BS_OWNERDRAW, ID_LIGHT);
    app.dark = make(L"BUTTON", L"", BS_OWNERDRAW, ID_DARK);
    app.spanish = make(L"BUTTON", L"Español", BS_OWNERDRAW, ID_SPANISH);
    app.english = make(L"BUTTON", L"English", BS_OWNERDRAW, ID_ENGLISH);
    app.chapters = make(L"LISTBOX", L"", LBS_OWNERDRAWVARIABLE | LBS_HASSTRINGS | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT | WS_VSCROLL, ID_CHAPTERS);
    for (HWND h : {app.home, app.open, app.copy, app.save, app.review, app.light, app.dark, app.spanish, app.english, app.chapters})
        SetWindowSubclass(h, hoverProc, 1, 0);
    SetWindowSubclass(app.search, searchProc, 1, 0);
    app.info = make(L"BUTTON", L"", BS_OWNERDRAW, ID_INFO);
    SetWindowSubclass(app.info, hoverProc, 1, 0);
    app.document.create(app.wnd, ID_DOCUMENT, inst);
    app.infoView.create(app.wnd, inst);
    applyDpi();
}

int frameThickness() {
    return GetSystemMetricsForDpi(SM_CYSIZEFRAME, app.dpi) + GetSystemMetricsForDpi(SM_CXPADDEDBORDER, app.dpi);
}

// La app dibuja su propia barra de título, pero Windows sigue moviendo, ajustando y cerrando la ventana.
LRESULT hitTest(WPARAM wp, LPARAM lp) {
    const LRESULT base = DefWindowProcW(app.wnd, WM_NCHITTEST, wp, lp);
    if (base != HTCLIENT) return base;
    POINT pt{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
    ScreenToClient(app.wnd, &pt);
    if (pt.y >= px(TITLE)) return HTCLIENT;
    if (!IsZoomed(app.wnd) && pt.y < px(5)) return HTTOP;
    RECT rc;
    GetClientRect(app.wnd, &rc);
    const int fromRight = rc.right - 1 - pt.x;
    if (fromRight < px(CAPTION_W)) return HTCLOSE;
    if (fromRight < px(2 * CAPTION_W)) return HTMAXBUTTON;
    if (fromRight < px(3 * CAPTION_W)) return HTMINBUTTON;
    return HTCAPTION;
}

void setHotCaption(int hit) {
    if (app.hotCaption == hit) return;
    app.hotCaption = hit;
    RECT rc;
    GetClientRect(app.wnd, &rc);
    rc.bottom = px(TITLE);
    InvalidateRect(app.wnd, &rc, FALSE);
}

bool isCaptionButton(WPARAM hit) { return hit == HTMINBUTTON || hit == HTMAXBUTTON || hit == HTCLOSE; }

void onCommand(int id, int code, HWND from) {
    if (id >= ID_COLOR) {
        if (code == BN_CLICKED) {
            showInfo(false);
            toggleColor(id - ID_COLOR);
        }
        return;
    }
    switch (id) {
        case IDOK: {  // Intro sobre un botón
            HWND f = GetFocus();
            if (f == app.document.hwnd()) app.document.openChosenLink();
            const int focused = GetDlgCtrlID(f);
            if (GetParent(f) == app.infoView.hwnd()) SendMessageW(f, BM_CLICK, 0, 0);
            if (GetParent(f) == app.wnd && ((focused >= ID_OPEN && focused <= ID_ENGLISH && focused != ID_SEARCH) || focused >= ID_COLOR))
                SendMessageW(f, BM_CLICK, 0, 0);
            break;
        }
        case IDCANCEL:  // Esc borra la búsqueda o sale del repaso
            if (GetFocus() == app.search && GetWindowTextLengthW(app.search) > 0) SetWindowTextW(app.search, L"");
            else if (app.infoView.visible()) showInfo(false);
            else if (app.document.reviewing()) toggleReview();
            break;
        case ID_OPEN:
            // El botón cambia a "Cancelar" durante la lectura; Ctrl+O no debe cancelar.
            if (!app.busy) chooseAndLoad();
            else if (from) app.extractor.cancel();
            break;
        case ID_COPY: copyAll(); break;
        case ID_SAVE: saveToFile(); break;
        case ID_INFO: showInfo(!app.infoView.visible()); break;
        case ID_REVIEW:
            showInfo(false);
            toggleReview();
            break;
        case ID_HOME:
            showInfo(false);
            setHome(true);
            break;
        case ID_LIGHT:
        case ID_DARK:
            settings.dark = id == ID_DARK;
            settings.save();
            applyTheme();
            break;
        case ID_SPANISH:
        case ID_ENGLISH:
            settings.english = id == ID_ENGLISH;
            settings.save();
            applyLanguage();
            break;
        case ID_FOCUS_SEARCH:
            SetFocus(app.search);
            SendMessageW(app.search, EM_SETSEL, 0, -1);
            break;
        case ID_SEARCH:
            if (code == EN_CHANGE && !app.busy) {
                showInfo(false);
                refresh();
            }
            if (code == EN_CHANGE) InvalidateRect(app.search, nullptr, TRUE);
            if (code == EN_SETFOCUS || code == EN_KILLFOCUS) {
                const RECT r{px(SIDE_X), px(SEARCH_Y), px(SIDE_X + SIDE_W), px(SEARCH_Y + SEARCH_H)};
                InvalidateRect(app.wnd, &r, FALSE);
            }
            break;
        case ID_CHAPTERS:
            if (code == LBN_SELCHANGE) showInfo(false);
            if (code == LBN_SELCHANGE) app.document.goToSection(ListBox_GetCurSel(app.chapters));
            if (code == LBN_SETFOCUS || code == LBN_KILLFOCUS) InvalidateRect(app.chapters, nullptr, FALSE);
            break;
    }
}

LRESULT CALLBACK wndProc(HWND wnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_CREATE:
            app.wnd = wnd;
            app.dpi = GetDpiForWindow(wnd);
            createControls(reinterpret_cast<CREATESTRUCTW*>(lp)->hInstance);
            DragAcceptFiles(wnd, TRUE);
            applyTheme();
            applyLanguage();
            SetWindowPos(wnd, nullptr, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER);
            return 0;
        case WM_NCCALCSIZE:
            if (wp) {
                RECT& r = reinterpret_cast<NCCALCSIZE_PARAMS*>(lp)->rgrc[0];
                const LONG top = r.top;
                DefWindowProcW(wnd, msg, wp, lp);
                r.top = top + (IsZoomed(wnd) ? frameThickness() : 0);
                return 0;
            }
            break;
        case WM_NCACTIVATE:
            return DefWindowProcW(wnd, msg, wp, -1);
        case WM_NCHITTEST:
            return hitTest(wp, lp);
        case WM_NCMOUSEMOVE: {
            setHotCaption(isCaptionButton(wp) ? static_cast<int>(wp) : 0);
            TRACKMOUSEEVENT e{sizeof e, TME_LEAVE | TME_NONCLIENT, wnd, 0};
            TrackMouseEvent(&e);
            break;
        }
        case WM_NCMOUSELEAVE:
            setHotCaption(0);
            app.pressedCaption = 0;
            break;
        case WM_NCLBUTTONDOWN:
        case WM_NCLBUTTONDBLCLK:
            app.pressedCaption = isCaptionButton(wp) ? static_cast<int>(wp) : 0;
            if (app.pressedCaption) return 0;
            break;
        case WM_NCLBUTTONUP:
            if (app.pressedCaption && app.pressedCaption == static_cast<int>(wp)) {
                app.pressedCaption = 0;
                setHotCaption(0);
                PostMessageW(wnd, WM_SYSCOMMAND,
                             wp == HTCLOSE ? SC_CLOSE : wp == HTMINBUTTON ? SC_MINIMIZE : IsZoomed(wnd) ? SC_RESTORE : SC_MAXIMIZE, 0);
                return 0;
            }
            break;
        case WM_PAINT:
            paintWindow();
            return 0;
        case WM_ERASEBKGND:
            return 1;
        case WM_SIZE:
            if (wp != SIZE_MINIMIZED) layout();
            return 0;
        case WM_GETMINMAXINFO:
            reinterpret_cast<MINMAXINFO*>(lp)->ptMinTrackSize = {px(660), px(540)};
            return 0;
        case WM_DPICHANGED: {
            app.dpi = HIWORD(wp);
            applyDpi();
            const RECT* r = reinterpret_cast<RECT*>(lp);
            SetWindowPos(wnd, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
            app.document.dpiChanged();
            app.infoView.refresh();
            return 0;
        }
        case WM_LBUTTONDOWN:
            // Clic en el borde del campo de búsqueda.
            if (GET_X_LPARAM(lp) < px(SIDEBAR) && GET_Y_LPARAM(lp) >= px(SEARCH_Y) && GET_Y_LPARAM(lp) < px(SEARCH_Y + SEARCH_H))
                SetFocus(app.search);
            return 0;
        case WM_MOUSEWHEEL:
            return SendMessageW(app.infoView.visible() ? app.infoView.hwnd() : app.document.hwnd(), msg, wp, lp);
        case WM_CTLCOLOREDIT:
        case WM_CTLCOLORSTATIC:  // campo de búsqueda desactivado
            SetTextColor(reinterpret_cast<HDC>(wp), gdiColor(theme().ink));
            SetBkColor(reinterpret_cast<HDC>(wp), gdiColor(theme().background));
            return reinterpret_cast<LRESULT>(app.searchBrush);
        case WM_CTLCOLORBTN:
        case WM_CTLCOLORLISTBOX:
            return reinterpret_cast<LRESULT>(app.sidebarBrush);
        case WM_MEASUREITEM: {
            auto& m = *reinterpret_cast<MEASUREITEMSTRUCT*>(lp);
            if (m.CtlID == ID_CHAPTERS) m.itemHeight = chapterHeight(m.itemID);
            return TRUE;
        }
        case WM_DRAWITEM: {
            const auto& d = *reinterpret_cast<DRAWITEMSTRUCT*>(lp);
            if (d.CtlID == ID_CHAPTERS) drawChapter(d);
            else if (d.CtlID >= ID_COLOR) drawColor(d);
            else drawButton(d);
            return TRUE;
        }
        case WM_COMMAND:
            onCommand(LOWORD(wp), HIWORD(wp), reinterpret_cast<HWND>(lp));
            return 0;
        case WM_DROPFILES: {
            HDROP drop = reinterpret_cast<HDROP>(wp);
            std::wstring path(DragQueryFileW(drop, 0, nullptr, 0), L'\0');
            DragQueryFileW(drop, 0, path.data(), static_cast<UINT>(path.size()) + 1);
            DragFinish(drop);
            if (app.busy) app.document.toast(settings.text().busy);
            else loadPdf(path);
            return 0;
        }
        case WM_EXTRACTED:
            onExtracted(std::unique_ptr<ExtractResult>(reinterpret_cast<ExtractResult*>(lp)));
            return 0;
        case WM_OPEN_PAGE:
            if (!app.busy && wp < app.items.size()) {
                const Strings& t = settings.text();
                if (GetFileAttributesW(app.pdf.c_str()) == INVALID_FILE_ATTRIBUTES) app.document.toast(t.pdfMissing);
                else if (!openPdfAtPage(app.pdf, app.items[wp].page)) app.document.toast(t.pdfNotOpened);
            }
            return 0;
        case WM_CLEAR_LINKS:
            if (!app.busy) {
                app.recents.clear();
                refresh();
            }
            return 0;
        case WM_REMOVE_LINK:  // solo quita el libro de la lista: el PDF no se toca
            if (!app.busy && wp < app.recents.paths().size()) {
                const std::wstring path = app.recents.paths()[wp];
                app.recents.remove(path);
                refresh();
                app.document.toast(settings.text().recentRemoved);
            }
            return 0;
        case WM_OPEN_LINK:
            openRecent(wp);
            return 0;
        case WM_DESTROY:
            app.extractor.cancel();
            if (app.worker.joinable()) app.worker.join();
            app.infoView.wait();  // cortar a medias una actualización podría estropear pdfannots
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(wnd, msg, wp, lp);
}

}  // namespace

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int show) {
    INITCOMMONCONTROLSEX icc{sizeof icc, ICC_STANDARD_CLASSES};
    InitCommonControlsEx(&icc);
    settings.load();
    app.recents.load();
    if (!gfx.init()) {
        MessageBoxW(nullptr, L"Direct2D no está disponible en este equipo.", L"Underlined", MB_ICONERROR);
        return 1;
    }

    WNDCLASSEXW wc{sizeof wc};
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = wndProc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    wc.lpszClassName = L"UnderlinedWindow";
    RegisterClassExW(&wc);

    const UINT dpi = GetDpiForSystem();
    HWND wnd = CreateWindowExW(0, wc.lpszClassName, L"Underlined", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, CW_USEDEFAULT,
                               CW_USEDEFAULT, MulDiv(1120, dpi, 96), MulDiv(760, dpi, 96), nullptr, nullptr, inst, nullptr);
    if (!wnd) return 1;
    ShowWindow(wnd, show);

    // Permite "Abrir con" y soltar un PDF sobre el .exe.
    int argc = 0;
    if (LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc)) {
        if (argc > 1) loadPdf(argv[1]);
        LocalFree(argv);
    }

    ACCEL keys[] = {{FCONTROL | FVIRTKEY, 'O', ID_OPEN},
                    {FCONTROL | FVIRTKEY, 'S', ID_SAVE},
                    {FCONTROL | FVIRTKEY, 'F', ID_FOCUS_SEARCH}};
    HACCEL accel = CreateAcceleratorTableW(keys, ARRAYSIZE(keys));
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (TranslateAcceleratorW(wnd, accel, &msg) || IsDialogMessageW(wnd, &msg)) continue;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return 0;
}
