// Vista de lectura: los subrayados como un resumen continuo, con las notas al margen.
#pragma once

#include "extractor.h"
#include "graphics.h"

#include <string>
#include <vector>

// Aviso a la ventana principal: se pulsó el número de página de la marca `wParam`.
constexpr UINT WM_OPEN_PAGE = WM_APP + 2;
// Se pulsó el enlace número `wParam` de los que acompañan a un mensaje.
constexpr UINT WM_OPEN_LINK = WM_APP + 3;
// Se pulsó la × del enlace número `wParam`.
constexpr UINT WM_REMOVE_LINK = WM_APP + 4;
// Se pulsó la opción de borrar toda la lista de enlaces.
constexpr UINT WM_CLEAR_LINKS = WM_APP + 5;

class DocumentView {
public:
    struct Section {
        std::wstring title;
        int count = 0;
        size_t first = 0;  // primera marca, como posición en la lista visible
        float y = 0;
        ComPtr<IDWriteTextLayout> layout;
    };

    bool create(HWND parent, int id, HINSTANCE inst);
    HWND hwnd() const { return wnd_; }

    // Muestra las marcas indicadas por `visible`. `items` debe seguir existiendo mientras se muestren.
    void showMarks(const std::wstring& title, const std::vector<Annotation>& items, const std::vector<size_t>& visible);
    struct Link {
        std::wstring title, detail;
        float y = 0;
    };
    // Muestra un mensaje en lugar de marcas. Con `timer` añade los segundos transcurridos.
    void showMessage(const std::wstring& title, const std::wstring& body, bool timer = false);
    // Añade al mensaje una lista de enlaces con su título y un botón para borrarla.
    void showLinks(const std::wstring& heading, std::vector<Link> links, const std::wstring& clear);
    void openChosenLink();  // Intro abre el enlace elegido con las flechas
    void toast(const std::wstring& text);

    const std::vector<Section>& sections() const { return sections_; }
    void goToSection(size_t index);
    // Modo repaso: una marca a la vez, en grande.
    void setReview(bool on);
    bool reviewing() const { return review_; }
    void themeChanged();
    void dpiChanged();

private:
    // Un texto seleccionable: el subrayado o la nota de una marca.
    struct Cell {
        std::wstring text;
        ComPtr<IDWriteTextLayout> layout;
        size_t row = 0;
        bool note = false;
        float x = 0, y = 0;
    };
    struct Row {
        std::wstring type;
        long color = -1;
        size_t section = 0;
        int textCell = -1, noteCell = -1;
        ComPtr<IDWriteTextLayout> page, noteOnly;
        float pageWidth = 0, y = 0, height = 0;
    };
    struct Position {
        int cell = 0;
        UINT32 offset = 0;
        bool operator<(const Position& o) const { return cell != o.cell ? cell < o.cell : offset < o.offset; }
        bool operator==(const Position& o) const { return cell == o.cell && offset == o.offset; }
    };

    static LRESULT CALLBACK proc(HWND, UINT, WPARAM, LPARAM);
    LRESULT handle(UINT, WPARAM, LPARAM);

    void reset();
    void build();
    void addRow(const Annotation& a, size_t section);
    void arrange();
    void arrangeReview();
    void paintReview(Painter& p, D2D1_SIZE_F view);
    void goToStep(size_t step);
    void makeOrder(bool keepCurrent);  // orden del repaso: el del libro o al azar
    void toggleShuffle();
    D2D1_RECT_F shuffleRect() const;   // botón «Al azar», abajo a la derecha del repaso
    bool shuffleAt(D2D1_POINT_2F client) const;
    int arrowAt(D2D1_POINT_2F client) const;  // -1 anterior, 1 siguiente, 0 ninguna
    int linkAt(D2D1_POINT_2F document) const;  // links_.size() es la opción de borrar
    D2D1_RECT_F clearRect() const;                   // botón de borrar toda la lista
    D2D1_RECT_F removeRect(const Link& link) const;  // la × de un enlace
    bool removeAt(D2D1_POINT_2F document) const;
    int pageAt(D2D1_POINT_2F document) const;  // fila cuyo «pág. N» está bajo el punto, o -1
    void underline(IDWriteTextLayout* layout, UINT32 start, UINT32 length, bool on);
    bool showingReview() const { return review_ && !visible_.empty(); }
    void paint();
    void drawRow(Painter& p, const Row& row);
    void drawCell(Painter& p, int index, UINT32 color);

    float dip(int px) const { return px * 96.f / dpi_; }
    D2D1_SIZE_F viewSize() const;
    D2D1_POINT_2F toDocument(LPARAM lp) const;
    void scrollTo(float y, bool smooth = false);
    void updateScrollBar();
    void applyZoom();
    void changeZoom(int steps);

    bool hitCell(D2D1_POINT_2F p, int& cell) const;     // ¿hay texto justo debajo del punto?
    Position nearest(D2D1_POINT_2F p) const;            // posición de texto más cercana
    void selectCell(int cell);
    bool hasSelection() const { return !(anchor_ == caret_); }
    std::wstring selectedText() const;
    void copySelection();
    void activate(int row, bool scroll);
    void contextMenu(LPARAM lp);

    HWND wnd_ = nullptr;
    float dpi_ = 96;        // puntos por pulgada de la pantalla, multiplicados por el tamaño elegido
    int zoomDelta_ = 0;
    ComPtr<ID2D1HwndRenderTarget> target_;

    std::wstring title_, body_;
    bool timing_ = false;
    ULONGLONG started_ = 0;
    ComPtr<IDWriteTextLayout> titleLayout_, bodyLayout_;
    const std::vector<Annotation>* items_ = nullptr;
    std::vector<size_t> visible_;
    bool review_ = false;
    size_t current_ = 0;  // marca que se repasa, como posición en visible_
    std::vector<size_t> order_;  // posiciones de visible_ en el orden en que se repasan
    size_t step_ = 0;            // posición en order_: order_[step_] == current_
    bool hotShuffle_ = false;
    int hotArrow_ = 0;
    std::wstring linksHeading_, linksClear_;
    float clearWidth_ = 0;
    std::vector<Link> links_;
    float linkWidth_ = 0;
    int hotLink_ = -1, pressedLink_ = -1;
    bool hotRemove_ = false, pressedRemove_ = false;
    int hotPage_ = -1, pressedPage_ = -1;
    UINT32 headPageStart_ = 0, headPageLength_ = 0;  // «pág. N» dentro del encabezado del repaso
    ComPtr<IDWriteTextLayout> reviewHead_;
    std::vector<Section> sections_;
    std::vector<Row> rows_;
    std::vector<Cell> cells_;

    float left_ = 40, contentHeight_ = 0, scroll_ = 0, scrollGoal_ = 0;
    int activeRow_ = -1;
    Position anchor_, caret_;
    bool dragging_ = false;
    std::wstring toast_;
};

bool copyText(HWND owner, const std::wstring& text);
std::wstring replaceNewlines(const std::wstring& s, const wchar_t* with);
std::wstring pageText(const Annotation& a);
