#include "document_view.h"
#include "settings.h"

#include <windowsx.h>
#include <shellapi.h>

#include <algorithm>
#include <cmath>
#include <numeric>
#include <random>

namespace {

enum : UINT_PTR { TIMER_TOAST = 1, TIMER_SCROLL, TIMER_DRAG, TIMER_CLOCK };

// Medidas del diseño, en píxeles a escala 100 %.
constexpr float PAD_X = 40, PAD_TOP = 22, PAD_BOTTOM = 80, MAX_WIDTH = 820;
constexpr float PAGE_W = 64, NOTE_W = 190, GAP = 16, TEXT_X = PAGE_W + GAP;
constexpr float ROW_PAD = 9, MARK_PAD = 4;
constexpr float REVIEW_SIDE = 88, REVIEW_BAR = 64, REVIEW_WIDTH = 860;  // modo repaso
constexpr float LINK_H = 58;           // cada enlace de un mensaje
constexpr float STACK_BELOW = 520;  // con menos ancho, la nota pasa debajo del texto

std::vector<D2D1_RECT_F> lineRects(IDWriteTextLayout* layout, UINT32 start, UINT32 end) {
    std::vector<D2D1_RECT_F> out;
    UINT32 count = 0;
    layout->GetLineMetrics(nullptr, 0, &count);
    std::vector<DWRITE_LINE_METRICS> lines(count);
    if (count == 0 || FAILED(layout->GetLineMetrics(lines.data(), count, &count))) return out;
    UINT32 pos = 0;
    float y = 0;
    for (const auto& line : lines) {
        const UINT32 s = std::max(start, pos), e = std::min(end, pos + line.length - line.trailingWhitespaceLength);
        if (s < e) {
            float x1, x2, dummy;
            DWRITE_HIT_TEST_METRICS m;
            layout->HitTestTextPosition(s, FALSE, &x1, &dummy, &m);
            layout->HitTestTextPosition(e - 1, TRUE, &x2, &dummy, &m);
            out.push_back({std::min(x1, x2), y, std::max(x1, x2), y + line.height});
        }
        pos += line.length;
        y += line.height;
    }
    return out;
}

float heightOf(IDWriteTextLayout* layout) {
    DWRITE_TEXT_METRICS m{};
    if (layout) layout->GetMetrics(&m);
    return m.height;
}

}  // namespace

std::wstring replaceNewlines(const std::wstring& s, const wchar_t* with) {
    std::wstring out;
    for (wchar_t c : s) {
        if (c == L'\r') continue;
        if (c == L'\n') out += with; else out += c;
    }
    return out;
}

std::wstring pageText(const Annotation& a) {
    const std::wstring n = std::to_wstring(a.page);
    return a.pageLabel.empty() || a.pageLabel == n ? n : n + L" (" + a.pageLabel + L")";
}

bool copyText(HWND owner, const std::wstring& text) {
    if (!OpenClipboard(owner)) return false;
    bool ok = false;
    const size_t bytes = (text.size() + 1) * sizeof(wchar_t);
    if (HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, bytes)) {
        memcpy(GlobalLock(mem), text.c_str(), bytes);
        GlobalUnlock(mem);
        EmptyClipboard();
        ok = SetClipboardData(CF_UNICODETEXT, mem) != nullptr;
        if (!ok) GlobalFree(mem);
    }
    CloseClipboard();
    return ok;
}

bool DocumentView::create(HWND parent, int id, HINSTANCE inst) {
    WNDCLASSEXW wc{sizeof wc};
    wc.style = CS_DBLCLKS;
    wc.lpfnWndProc = proc;
    wc.hInstance = inst;
    wc.lpszClassName = L"UnderlinedDocument";
    RegisterClassExW(&wc);
    dpi_ = GetDpiForWindow(parent) * settings.zoom / 100.f;
    wnd_ = CreateWindowExW(0, wc.lpszClassName, L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL, 0, 0, 0, 0,
                           parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), inst, this);
    DragAcceptFiles(wnd_, TRUE);
    return wnd_ != nullptr;
}

LRESULT CALLBACK DocumentView::proc(HWND wnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_NCCREATE) {
        auto* self = static_cast<DocumentView*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
        self->wnd_ = wnd;
        SetWindowLongPtrW(wnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }
    auto* self = reinterpret_cast<DocumentView*>(GetWindowLongPtrW(wnd, GWLP_USERDATA));
    return self ? self->handle(msg, wp, lp) : DefWindowProcW(wnd, msg, wp, lp);
}

// ---------------------------------------------------------------- Contenido

void DocumentView::reset() {
    KillTimer(wnd_, TIMER_CLOCK);
    KillTimer(wnd_, TIMER_SCROLL);
    timing_ = false;
    sections_.clear();
    rows_.clear();
    cells_.clear();
    activeRow_ = -1;
    anchor_ = caret_ = {};
    dragging_ = false;
    hotPage_ = pressedPage_ = -1;
    links_.clear();
    hotLink_ = pressedLink_ = -1;
    hotRemove_ = pressedRemove_ = false;
    scroll_ = scrollGoal_ = 0;
}

void DocumentView::showMessage(const std::wstring& title, const std::wstring& body, bool timer) {
    const bool wasTiming = timing_;
    reset();
    items_ = nullptr;
    visible_.clear();
    title_ = title;
    body_ = body;
    if (timer) {
        timing_ = true;
        if (!wasTiming) started_ = GetTickCount64();
        SetTimer(wnd_, TIMER_CLOCK, 1000, nullptr);
    }
    arrange();
}

void DocumentView::showLinks(const std::wstring& heading, std::vector<Link> links, const std::wstring& clear) {
    linksHeading_ = heading;
    linksClear_ = clear;
    clearWidth_ = 0;
    if (auto layout = gfx.layout(linksClear_, gfx.linkDetail.Get(), 400)) {
        DWRITE_TEXT_METRICS m{};
        layout->GetMetrics(&m);
        clearWidth_ = m.width;
    }
    links_ = std::move(links);
    arrange();
}

int DocumentView::linkAt(D2D1_POINT_2F p) const {
    for (size_t i = 0; i < links_.size(); ++i)
        if (p.y >= links_[i].y && p.y < links_[i].y + LINK_H && p.x >= left_ - 12 && p.x <= left_ + linkWidth_ + 12)
            return static_cast<int>(i);
    if (!links_.empty()) {
        const D2D1_RECT_F r = clearRect();
        if (p.x >= r.left && p.x <= r.right && p.y >= r.top && p.y <= r.bottom) return static_cast<int>(links_.size());
    }
    return -1;
}

// A la derecha del título de la lista, alineado con las ×.
D2D1_RECT_F DocumentView::clearRect() const {
    const float right = left_ + linkWidth_ + 4, top = links_[0].y - 42;
    return {right - clearWidth_ - 24, top, right, top + 32};
}

void DocumentView::openChosenLink() {
    if (hotLink_ >= 0 && hotLink_ < static_cast<int>(links_.size())) PostMessageW(GetParent(wnd_), WM_OPEN_LINK, hotLink_, 0);
}

D2D1_RECT_F DocumentView::removeRect(const Link& link) const {
    const float right = left_ + linkWidth_ + 4;
    return {right - 32, link.y + (LINK_H - 32) / 2, right, link.y + (LINK_H + 32) / 2};
}

bool DocumentView::removeAt(D2D1_POINT_2F p) const {
    const int i = linkAt(p);
    // Cuenta toda la altura de la fila, para no abrir el libro al fallar la × por poco.
    return i >= 0 && i < static_cast<int>(links_.size()) && p.x >= removeRect(links_[i]).left - 4;
}

void DocumentView::showMarks(const std::wstring& title, const std::vector<Annotation>& items,
                             const std::vector<size_t>& visible) {
    // Al buscar o cambiar de idioma, el repaso sigue en la misma marca si aún está visible.
    const size_t kept = current_ < visible_.size() ? visible_[current_] : 0;
    const bool changed = visible_ != visible;
    title_ = title;
    items_ = &items;
    visible_ = visible;
    const auto it = std::find(visible_.begin(), visible_.end(), kept);
    current_ = it == visible_.end() ? 0 : it - visible_.begin();
    if (changed) makeOrder(true);
    build();
}

void DocumentView::build() {
    const Strings& t = settings.text();
    const std::vector<Annotation>& items = *items_;
    const std::vector<size_t>& visible = visible_;
    reset();
    const std::wstring n = std::to_wstring(visible.size()), total = std::to_wstring(items.size());
    if (items.empty()) body_ = t.noMarks;
    else if (visible.empty()) body_ = t.noMatches;
    else if (visible.size() == items.size()) body_ = n + L" " + (items.size() == 1 ? t.mark : t.marks);
    else body_ = n + L" " + t.of + L" " + total + L" " + t.marks;

    // Agrupa por capítulo. Si el PDF no tiene índice, agrupa por página.
    const Annotation* previous = nullptr;
    for (size_t i = 0; i < visible.size(); ++i) {
        const Annotation& a = items[visible[i]];
        const bool same = previous && previous->section == a.section && (!a.section.empty() || previous->page == a.page);
        if (!same) {
            Section s;
            s.title = a.section.empty() ? std::wstring(t.page) + L" " + pageText(a) : replaceNewlines(a.section, L" ");
            s.layout = gfx.layout(s.title, gfx.heading.Get(), 100);
            s.first = i;
            sections_.push_back(std::move(s));
        }
        previous = &a;
        sections_.back().count++;
        if (!review_ || i == current_) addRow(a, sections_.size() - 1);
    }
    if (showingReview()) activeRow_ = 0;
    arrange();
}

void DocumentView::addRow(const Annotation& a, size_t section) {
    const Strings& t = settings.text();
    Row row;
    row.type = a.type;
    row.color = a.color;
    row.section = section;
    row.page = gfx.layout(std::wstring(t.pageShort) + L" " + std::to_wstring(a.page), gfx.page.Get(), 200);
    if (row.page) {
        DWRITE_TEXT_METRICS m;
        row.page->GetMetrics(&m);
        row.pageWidth = m.width;
    }
    auto add = [&](const std::wstring& text, bool note) {
        Cell c;
        c.text = replaceNewlines(text, L"\n");
        c.note = note;
        c.row = rows_.size();
        c.layout = gfx.layout(c.text, note ? gfx.note.Get() : gfx.mark.Get(), 100);
        cells_.push_back(std::move(c));
        return static_cast<int>(cells_.size()) - 1;
    };
    if (!a.text.empty()) row.textCell = add(a.text, false);
    else row.noteOnly = gfx.layout(t.noteOnly, gfx.page.Get(), 300);
    if (!a.note.empty()) row.noteCell = add(a.note, true);
    rows_.push_back(std::move(row));
}

// ---------------------------------------------------------------- Modo repaso

void DocumentView::setReview(bool on) {
    if (review_ == on) return;
    if (on) {
        // Empieza por la marca elegida o, si no hay, por la primera que se ve.
        current_ = 0;
        if (activeRow_ >= 0) current_ = activeRow_;
        else
            for (size_t i = 0; i < rows_.size(); ++i)
                if (rows_[i].y + rows_[i].height / 2 > scroll_) { current_ = i; break; }
    }
    review_ = on;
    hotArrow_ = 0;
    hotShuffle_ = false;
    if (!items_) return;
    if (on) makeOrder(!settings.shuffle);  // al azar, cada repaso empieza por una marca distinta
    build();
    if (on) SetFocus(wnd_);
    else activate(static_cast<int>(current_), true);
}

void DocumentView::goToStep(size_t step) {
    if (step >= order_.size() || step == step_) return;
    step_ = step;
    current_ = order_[step];
    build();
}

void DocumentView::makeOrder(bool keepCurrent) {
    order_.resize(visible_.size());
    std::iota(order_.begin(), order_.end(), size_t{0});
    step_ = current_;
    if (!settings.shuffle || order_.empty()) return;
    static std::mt19937 random{std::random_device{}()};
    std::shuffle(order_.begin(), order_.end(), random);
    // Al mezclar durante el repaso, la marca que se está viendo pasa a ser la primera.
    if (keepCurrent) std::iter_swap(order_.begin(), std::find(order_.begin(), order_.end(), current_));
    step_ = 0;
    current_ = order_[0];
}

void DocumentView::toggleShuffle() {
    settings.shuffle = !settings.shuffle;
    settings.save();
    makeOrder(true);
    InvalidateRect(wnd_, nullptr, FALSE);
}

D2D1_RECT_F DocumentView::shuffleRect() const {
    const D2D1_SIZE_F view = viewSize();
    const float width = view.width < 380 ? 36.f : 100.f;  // si no cabe el texto, solo el icono
    return {view.width - 16 - width, view.height - 50, view.width - 16, view.height - 18};
}

bool DocumentView::shuffleAt(D2D1_POINT_2F p) const {
    const D2D1_RECT_F r = shuffleRect();
    return showingReview() && p.x >= r.left && p.x <= r.right && p.y >= r.top && p.y <= r.bottom;
}

// El «pág. N» de cada marca abre el PDF en esa página, en la lista y en el repaso.
int DocumentView::pageAt(D2D1_POINT_2F p) const {
    if (showingReview()) {
        if (p.y - scroll_ > viewSize().height - REVIEW_BAR) return -1;
        for (const D2D1_RECT_F& r : lineRects(reviewHead_.Get(), headPageStart_, headPageStart_ + headPageLength_))
            if (p.x >= left_ + r.left - 3 && p.x <= left_ + r.right + 3 && p.y >= rows_[0].y + r.top - 3 &&
                p.y <= rows_[0].y + r.bottom + 3)
                return 0;
        return -1;
    }
    for (size_t i = 0; i < rows_.size(); ++i) {
        const float right = left_ + PAGE_W, top = rows_[i].y + ROW_PAD;
        if (p.y >= top + 2 && p.y <= top + 28 && p.x >= right - rows_[i].pageWidth - 10 && p.x <= right + 3) return static_cast<int>(i);
    }
    return -1;
}

void DocumentView::underline(IDWriteTextLayout* layout, UINT32 start, UINT32 length, bool on) {
    if (layout) layout->SetUnderline(on, {start, length});
}

int DocumentView::arrowAt(D2D1_POINT_2F p) const {
    if (!showingReview()) return 0;
    const D2D1_SIZE_F view = viewSize();
    if (p.y < 0 || p.y > view.height - REVIEW_BAR) return 0;
    if (p.x >= 0 && p.x < REVIEW_SIDE - 12) return -1;
    return p.x > view.width - REVIEW_SIDE + 12 && p.x <= view.width ? 1 : 0;
}

// Usa la letra más grande con la que la marca cabe entera. Si ni la menor cabe, se desplaza.
void DocumentView::arrangeReview() {
    const Strings& t = settings.text();
    const D2D1_SIZE_F view = viewSize();
    const float width = std::min(REVIEW_WIDTH, std::max(160.f, view.width - 2 * REVIEW_SIDE));
    const float room = view.height - REVIEW_BAR;
    left_ = REVIEW_SIDE;

    const Annotation& a = (*items_)[visible_[current_]];
    Row& row = rows_[0];
    std::wstring head = std::wstring(t.pageShort) + L" " + pageText(a);
    headPageLength_ = static_cast<UINT32>(head.size());
    if (!a.section.empty()) head = replaceNewlines(a.section, L" ") + L", " + head;
    headPageStart_ = static_cast<UINT32>(head.size()) - headPageLength_;
    if (row.textCell < 0) {
        std::wstring only = t.noteOnly;
        CharLowerBuffW(only.data(), static_cast<DWORD>(only.size()));
        head += L" (" + only + L")";
    }
    reviewHead_ = gfx.layout(head, gfx.body.Get(), width);

    Cell& main = cells_[0];  // el texto, o la nota si la marca no tiene texto
    Cell* note = cells_.size() > 1 ? &cells_[1] : nullptr;
    if (note) note->layout = gfx.layout(note->text, gfx.reviewNote.Get(), std::min(width, 620.f));
    const float headHeight = heightOf(reviewHead_.Get()) + 16;
    float total = 0;
    for (const auto& format : gfx.review) {
        main.layout = gfx.layout(main.text, format.Get(), width);
        total = headHeight + heightOf(main.layout.Get()) + (note ? 24 + heightOf(note->layout.Get()) : 0);
        if (total + 64 <= room) break;
    }
    row.y = std::max(32.f, (room - total) / 2);
    row.height = total;
    main.x = left_;
    main.y = row.y + headHeight;
    if (note) {
        note->x = left_;
        note->y = main.y + heightOf(main.layout.Get()) + 24;
    }
    contentHeight_ = row.y + total + 32 + REVIEW_BAR;
    if (total + 64 <= room) contentHeight_ = view.height;
}

void DocumentView::paintReview(Painter& p, D2D1_SIZE_F view) {
    const Theme& t = theme();
    const UINT32 color = markColor(rows_[0].color);
    const float scroll = std::round(scroll_ * dpi_ / 96.f) * 96.f / dpi_;
    D2D1_MATRIX_3X2_F move{};
    move._11 = move._22 = 1;
    p.fill({0, 0, view.width, view.height}, color);
    move._32 = -scroll;
    target_->SetTransform(&move);
    underline(reviewHead_.Get(), headPageStart_, headPageLength_, hotPage_ == 0);
    p.text(reviewHead_.Get(), left_, rows_[0].y, t.ink);
    for (size_t i = 0; i < cells_.size(); ++i) drawCell(p, static_cast<int>(i), t.ink);
    move._32 = 0;
    target_->SetTransform(&move);

    // Flechas. En la primera y la última marca se oculta la que no lleva a ninguna parte.
    const float mid = (view.height - REVIEW_BAR) / 2;
    for (int side : {-1, 1}) {
        if (side < 0 ? step_ == 0 : step_ + 1 >= visible_.size()) continue;
        const float x = side < 0 ? 16 : view.width - 16 - 48;
        const D2D1_RECT_F r{x, mid - 48, x + 48, mid + 48};
        if (hotArrow_ == side) p.round(r, 6, t.background);
        p.text(side < 0 ? L"\uE76B" : L"\uE76C", gfx.arrow.Get(), r, t.ink, DWRITE_TEXT_ALIGNMENT_CENTER);
    }

    // Posición y avance.
    p.fill({0, view.height - REVIEW_BAR, view.width, view.height}, color);
    const std::wstring position = std::to_wstring(step_ + 1) + L" " + settings.text().of + L" " + std::to_wstring(visible_.size());
    p.text(position, gfx.body.Get(), {0, view.height - 46, view.width, view.height - 20}, t.ink, DWRITE_TEXT_ALIGNMENT_CENTER);
    const D2D1_RECT_F s = shuffleRect();
    const UINT32 inside = settings.shuffle ? t.ink : hotShuffle_ ? t.background : color, label = settings.shuffle ? color : t.ink;
    p.round(s, 6, inside);
    p.outline(s, 6, t.ink, hotShuffle_ ? 2.f : 1.f);
    p.text(L"\uE8B1", gfx.icon.Get(), {s.left, s.top, s.left + 36, s.bottom}, label, DWRITE_TEXT_ALIGNMENT_CENTER);
    if (s.right - s.left > 40) p.text(settings.text().shuffle, gfx.segment.Get(), {s.left + 34, s.top, s.right - 6, s.bottom}, label);
    p.fill({0, view.height - 5, view.width * (step_ + 1) / visible_.size(), view.height}, t.ink);
}

// Calcula la posición de cada elemento según el ancho disponible.
void DocumentView::arrange() {
    if (showingReview()) {
        arrangeReview();
        updateScrollBar();
        scrollTo(scroll_);
        InvalidateRect(wnd_, nullptr, FALSE);
        return;
    }
    const float width = std::min(MAX_WIDTH, std::max(200.f, viewSize().width - 2 * PAD_X));
    const bool stacked = width < STACK_BELOW;
    const float textWidth = stacked ? width - TEXT_X : width - TEXT_X - GAP - NOTE_W;
    left_ = PAD_X;

    float y = PAD_TOP;
    titleLayout_ = gfx.layout(title_, gfx.title.Get(), width);
    y += heightOf(titleLayout_.Get()) + 6;
    std::wstring body = body_;
    if (timing_) body += L" (" + std::to_wstring((GetTickCount64() - started_) / 1000) + L" s)";
    bodyLayout_ = gfx.layout(body, gfx.body.Get(), std::min(width, 520.f));
    y += heightOf(bodyLayout_.Get());

    linkWidth_ = std::min(width, 620.f);
    if (!links_.empty()) y += 32 + 29 + 10;  // espacio, título de la lista y separación
    for (Link& link : links_) {
        link.y = y;
        y += LINK_H;
    }

    size_t next = 0;
    for (Row& row : rows_) {
        if (row.section == next) {
            Section& s = sections_[next++];
            y += 40;
            s.y = y;
            if (s.layout) s.layout->SetMaxWidth(std::max(1.f, width - TEXT_X));
            y += heightOf(s.layout.Get()) + 10;
        }
        row.y = y;
        float height = MARK_LINE;
        if (row.textCell >= 0) {
            Cell& c = cells_[row.textCell];
            c.layout->SetMaxWidth(std::max(1.f, textWidth - 2 * MARK_PAD));
            c.x = left_ + TEXT_X + MARK_PAD;
            c.y = y + ROW_PAD;
            height = std::max(height, heightOf(c.layout.Get()));
        }
        if (row.noteCell >= 0) {
            Cell& c = cells_[row.noteCell];
            c.layout->SetMaxWidth(stacked ? std::max(1.f, textWidth - 2 * MARK_PAD) : NOTE_W);
            const float drop = stacked ? height + 2 : MARK_BASELINE - NOTE_BASELINE;
            c.x = stacked ? left_ + TEXT_X + MARK_PAD : left_ + width - NOTE_W;
            c.y = y + ROW_PAD + drop;
            height = std::max(height, drop + heightOf(c.layout.Get()));
        }
        row.height = height + 2 * ROW_PAD;
        y += row.height;
    }
    contentHeight_ = y + (rows_.empty() ? PAD_TOP : PAD_BOTTOM);
    updateScrollBar();
    scrollTo(scroll_);
    InvalidateRect(wnd_, nullptr, FALSE);
}

// ---------------------------------------------------------------- Dibujo

void DocumentView::paint() {
    PAINTSTRUCT ps;
    BeginPaint(wnd_, &ps);
    RECT rc;
    GetClientRect(wnd_, &rc);
    if (!target_) {
        D2D1_RENDER_TARGET_PROPERTIES p{};
        p.dpiX = p.dpiY = dpi_;
        D2D1_HWND_RENDER_TARGET_PROPERTIES h{};
        h.hwnd = wnd_;
        h.pixelSize = {static_cast<UINT32>(rc.right), static_cast<UINT32>(rc.bottom)};
        gfx.d2d->CreateHwndRenderTarget(&p, &h, &target_);
    }
    if (target_) {
        const Theme& t = theme();
        const D2D1_SIZE_F view = viewSize();
        target_->BeginDraw();
        {
            Painter p(target_.Get());
            D2D1_MATRIX_3X2_F move{};
            move._11 = move._22 = 1;
            if (showingReview()) {
                paintReview(p, view);
            } else {
                p.fill({0, 0, view.width, view.height}, t.background);
                // Redondea al píxel para que el texto se vea nítido al desplazarse.
                move._32 = -std::round(scroll_ * dpi_ / 96.f) * 96.f / dpi_;
                target_->SetTransform(&move);

                p.text(titleLayout_.Get(), left_, PAD_TOP, t.ink);
                p.text(bodyLayout_.Get(), left_, PAD_TOP + heightOf(titleLayout_.Get()) + 6, t.ink);
                if (!links_.empty())
                    p.text(linksHeading_, gfx.heading.Get(), {left_, links_[0].y - 39, left_ + linkWidth_, links_[0].y - 8}, t.ink);
                for (size_t i = 0; i < links_.size(); ++i) {
                    const Link& link = links_[i];
                    if (hotLink_ == static_cast<int>(i)) p.round({left_ - 12, link.y, left_ + linkWidth_ + 12, link.y + LINK_H}, 4, t.sidebar);
                    p.text(link.title, gfx.linkTitle.Get(), {left_, link.y + 6, left_ + linkWidth_ - 40, link.y + 34}, t.accent);
                    p.text(link.detail, gfx.linkDetail.Get(), {left_, link.y + 32, left_ + linkWidth_ - 40, link.y + 52}, t.muted);
                    const bool hot = hotRemove_ && hotLink_ == static_cast<int>(i);
                    if (hot) p.round(removeRect(link), 4, t.hover);
                    p.text(L"\uE711", gfx.icon.Get(), removeRect(link), hot ? t.ink : t.muted, DWRITE_TEXT_ALIGNMENT_CENTER);
                }
                if (!links_.empty()) {
                    const D2D1_RECT_F r = clearRect();
                    if (hotLink_ == static_cast<int>(links_.size())) p.round(r, 4, t.hover);
                    p.outline(r, 4, t.border);
                    p.text(linksClear_, gfx.linkDetail.Get(), r, t.ink, DWRITE_TEXT_ALIGNMENT_CENTER);
                }
                for (const Section& s : sections_)
                    if (s.y < scroll_ + view.height && s.y + 200 > scroll_) p.text(s.layout.Get(), left_ + TEXT_X, s.y, t.ink);
                for (const Row& row : rows_)
                    if (row.y < scroll_ + view.height && row.y + row.height > scroll_) drawRow(p, row);
            }

            move._32 = 0;
            target_->SetTransform(&move);
            if (!toast_.empty()) {
                auto layout = gfx.layout(toast_, gfx.body.Get(), std::max(80.f, view.width - 80));
                DWRITE_TEXT_METRICS m{};
                if (layout) layout->GetMetrics(&m);
                const float w = m.width + 32, h = m.height + 20, x = (view.width - w) / 2, y = view.height - h - 24;
                p.round({x, y, x + w, y + h}, 6, t.ink);
                p.text(layout.Get(), x + 16, y + 10, t.background);
            }
            if (GetFocus() == wnd_ && !(SendMessageW(wnd_, WM_QUERYUISTATE, 0, 0) & UISF_HIDEFOCUS))
                p.outline({1, 1, view.width - 1, view.height - 1}, 2, t.accent, 2);
        }
        if (target_->EndDraw() == static_cast<HRESULT>(D2DERR_RECREATE_TARGET)) {
            target_.Reset();
            InvalidateRect(wnd_, nullptr, FALSE);
        }
    }
    EndPaint(wnd_, &ps);
}

void DocumentView::drawRow(Painter& p, const Row& row) {
    const Theme& t = theme();
    const bool active = activeRow_ >= 0 && &row == &rows_[activeRow_];
    const float right = left_ + PAGE_W, x = right - row.pageWidth - (active ? 5 : 0), y = row.y + ROW_PAD;
    if (active) p.round({x - 5, y + 4, right, y + 27}, 3, t.accent);
    const bool hot = hotPage_ >= 0 && &row == &rows_[hotPage_];
    underline(row.page.Get(), 0, 100, hot);
    p.text(row.page.Get(), x, y, active ? t.onAccent : hot ? t.accent : t.muted);

    if (row.textCell >= 0) {
        const Cell& c = cells_[row.textCell];
        const UINT32 color = markColor(row.color), line = lineColor(row.color);
        // Cada tipo de marca se dibuja como en el PDF: resaltado, línea debajo o tachado.
        for (const D2D1_RECT_F& r : lineRects(c.layout.Get(), 0, static_cast<UINT32>(c.text.size()))) {
            const float l = c.x + r.left, e = c.x + r.right, top = c.y + r.top;
            if (row.type == L"Underline" || row.type == L"Squiggly") p.fill({l, top + 24, e, top + 27}, line);
            else if (row.type == L"StrikeOut") p.fill({l, top + 14, e, top + 17}, line);
            else p.fill({l - MARK_PAD, top + 3, e + MARK_PAD, top + 27}, color);
        }
        drawCell(p, row.textCell, t.ink);
    } else {
        p.text(row.noteOnly.Get(), left_ + TEXT_X + MARK_PAD, y, t.muted);
    }
    if (row.noteCell >= 0) drawCell(p, row.noteCell, t.accent);
}

void DocumentView::drawCell(Painter& p, int index, UINT32 color) {
    const Cell& c = cells_[index];
    p.text(c.layout.Get(), c.x, c.y, color);
    const Position lo = std::min(anchor_, caret_), hi = std::max(anchor_, caret_);
    if (!hasSelection() || index < lo.cell || index > hi.cell) return;
    const UINT32 from = index == lo.cell ? lo.offset : 0;
    const UINT32 to = index == hi.cell ? hi.offset : static_cast<UINT32>(c.text.size());
    for (D2D1_RECT_F r : lineRects(c.layout.Get(), from, to)) {
        // Ajusta al píxel para que no queden rayas entre las líneas seleccionadas.
        r = {c.x + r.left, std::round(c.y + r.top), c.x + r.right, std::round(c.y + r.bottom)};
        target_->PushAxisAlignedClip(&r, D2D1_ANTIALIAS_MODE_ALIASED);
        p.fill(r, theme().accent);
        p.text(c.layout.Get(), c.x, c.y, theme().onAccent);
        target_->PopAxisAlignedClip();
    }
}

void DocumentView::themeChanged() { InvalidateRect(wnd_, nullptr, FALSE); }

void DocumentView::dpiChanged() {
    applyZoom();
}

// Agranda o reduce toda la vista de lectura, sin perder el punto por el que se iba leyendo.
void DocumentView::applyZoom() {
    size_t top = 0;
    while (top + 1 < rows_.size() && rows_[top].y + rows_[top].height <= scroll_) ++top;
    const bool keep = !showingReview() && !rows_.empty() && scroll_ > rows_[top].y;
    const float inside = keep ? (scroll_ - rows_[top].y) / rows_[top].height : 0;
    const float before = keep || rows_.empty() ? 0 : rows_[top].y - scroll_;
    const bool atStart = scroll_ <= 0;

    dpi_ = GetDpiForWindow(wnd_) * settings.zoom / 100.f;
    if (target_) target_->SetDpi(dpi_, dpi_);
    arrange();
    if (atStart || showingReview() || rows_.empty()) scrollTo(0);
    else scrollTo(rows_[top].y + inside * rows_[top].height - before);
}

void DocumentView::changeZoom(int steps) {
    constexpr int LEVELS[] = {80, 90, 100, 110, 125, 150, 175, 200};
    constexpr int LAST = ARRAYSIZE(LEVELS) - 1;
    int level = 0;
    while (level < LAST && LEVELS[level] < settings.zoom) ++level;
    const int zoom = LEVELS[std::clamp(level + steps, 0, LAST)];
    if (zoom != settings.zoom) {
        settings.zoom = zoom;
        settings.save();
        applyZoom();
    }
    toast(std::wstring(settings.text().size) + L" " + std::to_wstring(zoom) + L" %");
}

void DocumentView::toast(const std::wstring& text) {
    toast_ = text;
    SetTimer(wnd_, TIMER_TOAST, 3000, nullptr);
    InvalidateRect(wnd_, nullptr, FALSE);
}

// ---------------------------------------------------------------- Desplazamiento

D2D1_SIZE_F DocumentView::viewSize() const {
    RECT rc;
    GetClientRect(wnd_, &rc);
    return {dip(rc.right), dip(rc.bottom)};
}

D2D1_POINT_2F DocumentView::toDocument(LPARAM lp) const {
    return {dip(GET_X_LPARAM(lp)), dip(GET_Y_LPARAM(lp)) + scroll_};
}

void DocumentView::updateScrollBar() {
    SCROLLINFO si{sizeof si};
    si.fMask = SIF_RANGE | SIF_PAGE | SIF_POS;
    si.nMax = std::max(0, static_cast<int>(contentHeight_) - 1);
    si.nPage = static_cast<UINT>(viewSize().height);
    si.nPos = static_cast<int>(scroll_);
    SetScrollInfo(wnd_, SB_VERT, &si, TRUE);
}

void DocumentView::scrollTo(float y, bool smooth) {
    scrollGoal_ = std::clamp(y, 0.f, std::max(0.f, contentHeight_ - viewSize().height));
    BOOL animations = TRUE;
    SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &animations, 0);
    if (smooth && animations) {
        SetTimer(wnd_, TIMER_SCROLL, 15, nullptr);
        return;
    }
    KillTimer(wnd_, TIMER_SCROLL);
    if (scroll_ == scrollGoal_) return;
    scroll_ = scrollGoal_;
    updateScrollBar();
    InvalidateRect(wnd_, nullptr, FALSE);
}

void DocumentView::goToSection(size_t index) {
    if (index >= sections_.size()) return;
    if (showingReview()) goToStep(std::find(order_.begin(), order_.end(), sections_[index].first) - order_.begin());
    else scrollTo(sections_[index].y - 16, true);
}

// ---------------------------------------------------------------- Selección

bool DocumentView::hitCell(D2D1_POINT_2F p, int& cell) const {
    for (size_t i = 0; i < cells_.size(); ++i) {
        const Cell& c = cells_[i];
        const Row& row = rows_[c.row];
        if (p.y < row.y || p.y > row.y + row.height) continue;
        for (const D2D1_RECT_F& r : lineRects(c.layout.Get(), 0, static_cast<UINT32>(c.text.size())))
            if (p.x >= c.x + r.left - MARK_PAD && p.x <= c.x + r.right + MARK_PAD && p.y >= c.y + r.top &&
                p.y <= c.y + r.bottom) {
                cell = static_cast<int>(i);
                return true;
            }
    }
    return false;
}

DocumentView::Position DocumentView::nearest(D2D1_POINT_2F p) const {
    if (cells_.empty()) return {};
    if (p.y < rows_.front().y) return {0, 0};
    const Row* row = &rows_.back();
    for (const Row& r : rows_)
        if (p.y < r.y + r.height) { row = &r; break; }
    if (p.y > row->y + row->height)
        return {static_cast<int>(cells_.size()) - 1, static_cast<UINT32>(cells_.back().text.size())};

    int index = row->textCell;
    if (row->noteCell >= 0) {
        const Cell& n = cells_[row->noteCell];
        const bool beside = index < 0 || n.x > cells_[index].x + 1;
        if (index < 0 || (beside ? p.x >= n.x - GAP : p.y >= n.y)) index = row->noteCell;
    }
    if (index < 0) return {};
    const Cell& c = cells_[index];
    BOOL trailing, inside;
    DWRITE_HIT_TEST_METRICS m{};
    c.layout->HitTestPoint(p.x - c.x, p.y - c.y, &trailing, &inside, &m);
    return {index, std::min(static_cast<UINT32>(c.text.size()), m.textPosition + (trailing ? m.length : 0))};
}

void DocumentView::selectCell(int cell) {
    anchor_ = {cell, 0};
    caret_ = {cell, static_cast<UINT32>(cells_[cell].text.size())};
    InvalidateRect(wnd_, nullptr, FALSE);
}

std::wstring DocumentView::selectedText() const {
    std::wstring out;
    if (!hasSelection()) return out;
    const Position lo = std::min(anchor_, caret_), hi = std::max(anchor_, caret_);
    for (int i = lo.cell; i <= hi.cell; ++i) {
        const std::wstring& s = cells_[i].text;
        const size_t from = i == lo.cell ? lo.offset : 0, to = i == hi.cell ? hi.offset : s.size();
        if (i > lo.cell) out += L"\r\n";
        out += replaceNewlines(s.substr(from, to - from), L"\r\n");
    }
    return out;
}

// Copia lo seleccionado. Si no hay selección, copia la marca activa.
void DocumentView::copySelection() {
    std::wstring s = selectedText();
    if (s.empty() && activeRow_ >= 0) {
        const Row& row = rows_[activeRow_];
        const int cell = row.textCell >= 0 ? row.textCell : row.noteCell;
        if (cell >= 0) {
            selectCell(cell);
            s = selectedText();
        }
    }
    if (!s.empty() && !copyText(wnd_, s)) toast(settings.text().copyFailed);
}

void DocumentView::activate(int row, bool scroll) {
    if (row < 0 || row >= static_cast<int>(rows_.size())) return;
    activeRow_ = row;
    if (scroll) {
        const Row& r = rows_[row];
        const float height = viewSize().height;
        if (r.y < scroll_) scrollTo(row == 0 ? 0 : r.y - 8);
        else if (r.y + r.height > scroll_ + height) scrollTo(r.y + r.height + 8 - height);
    }
    InvalidateRect(wnd_, nullptr, FALSE);
}

void DocumentView::contextMenu(LPARAM lp) {
    if (cells_.empty()) return;
    POINT screen{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
    if (lp == -1) {  // abierto con el teclado
        const int px = static_cast<int>(60 * dpi_ / 96);
        screen = {px, px};
        ClientToScreen(wnd_, &screen);
    } else {
        // Clic derecho fuera de la selección: selecciona el texto que hay debajo.
        POINT pt = screen;
        ScreenToClient(wnd_, &pt);
        const D2D1_POINT_2F p = toDocument(MAKELPARAM(pt.x, pt.y));
        int cell;
        if (hitCell(p, cell)) {
            const Position at = nearest(p);
            const bool inside = hasSelection() && !(at < std::min(anchor_, caret_)) && !(std::max(anchor_, caret_) < at);
            if (!inside) {
                selectCell(cell);
                activate(static_cast<int>(cells_[cell].row), false);
            }
        }
    }
    const Strings& t = settings.text();
    HMENU menu = CreatePopupMenu();
    AppendMenuW(menu, hasSelection() || activeRow_ >= 0 ? MF_STRING : MF_GRAYED, 1, t.menuCopy);
    AppendMenuW(menu, MF_STRING, 2, t.menuSelectAll);
    const int choice = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, screen.x, screen.y, 0, wnd_, nullptr);
    DestroyMenu(menu);
    if (choice == 1) copySelection();
    if (choice == 2) SendMessageW(wnd_, WM_KEYDOWN, VK_SELECT, 0);
}

// ---------------------------------------------------------------- Mensajes

LRESULT DocumentView::handle(UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_PAINT:
            paint();
            return 0;
        case WM_ERASEBKGND:
            return 1;
        case WM_SIZE:
            if (target_) {
                const D2D1_SIZE_U size{LOWORD(lp), HIWORD(lp)};
                target_->Resize(&size);
            }
            arrange();
            return 0;
        case WM_GETDLGCODE:
            return DLGC_WANTARROWS;
        case WM_SETFOCUS:
        case WM_KILLFOCUS:
        case WM_UPDATEUISTATE:
            InvalidateRect(wnd_, nullptr, FALSE);
            break;
        case WM_MOUSEWHEEL: {
            if (GET_KEYSTATE_WPARAM(wp) & MK_CONTROL) {
                // Los paneles táctiles envían pasos pequeños: se suman hasta completar uno.
                zoomDelta_ += GET_WHEEL_DELTA_WPARAM(wp);
                const int steps = zoomDelta_ / WHEEL_DELTA;
                zoomDelta_ %= WHEEL_DELTA;
                if (steps) changeZoom(steps);
                return 0;
            }
            UINT lines = 3;
            SystemParametersInfoW(SPI_GETWHEELSCROLLLINES, 0, &lines, 0);
            const float step = lines == WHEEL_PAGESCROLL ? viewSize().height : lines * 32.f;
            scrollTo(scroll_ - GET_WHEEL_DELTA_WPARAM(wp) / static_cast<float>(WHEEL_DELTA) * step);
            return 0;
        }
        case WM_VSCROLL: {
            SCROLLINFO si{sizeof si};
            si.fMask = SIF_TRACKPOS;
            GetScrollInfo(wnd_, SB_VERT, &si);
            const float page = viewSize().height - 40;
            switch (LOWORD(wp)) {
                case SB_LINEUP: scrollTo(scroll_ - 40); break;
                case SB_LINEDOWN: scrollTo(scroll_ + 40); break;
                case SB_PAGEUP: scrollTo(scroll_ - page); break;
                case SB_PAGEDOWN: scrollTo(scroll_ + page); break;
                case SB_THUMBTRACK: case SB_THUMBPOSITION: scrollTo(static_cast<float>(si.nTrackPos)); break;
                case SB_TOP: scrollTo(0); break;
                case SB_BOTTOM: scrollTo(contentHeight_); break;
            }
            return 0;
        }
        case WM_SETCURSOR:
            if (LOWORD(lp) == HTCLIENT) {
                POINT pt;
                GetCursorPos(&pt);
                ScreenToClient(wnd_, &pt);
                if (!dragging_ && (arrowAt({dip(pt.x), dip(pt.y)}) || shuffleAt({dip(pt.x), dip(pt.y)}) || pageAt(toDocument(MAKELPARAM(pt.x, pt.y))) >= 0 ||
                                   linkAt(toDocument(MAKELPARAM(pt.x, pt.y))) >= 0)) {
                    SetCursor(LoadCursorW(nullptr, IDC_HAND));
                    return TRUE;
                }
                int cell;
                const bool text = dragging_ || hitCell(toDocument(MAKELPARAM(pt.x, pt.y)), cell);
                SetCursor(LoadCursorW(nullptr, text ? IDC_IBEAM : IDC_ARROW));
                return TRUE;
            }
            break;
        case WM_LBUTTONDOWN: {
            SetFocus(wnd_);
            if (const int step = arrowAt({dip(GET_X_LPARAM(lp)), dip(GET_Y_LPARAM(lp))})) {
                goToStep(step_ + step);
                return 0;
            }
            if (shuffleAt({dip(GET_X_LPARAM(lp)), dip(GET_Y_LPARAM(lp))})) {
                toggleShuffle();
                return 0;
            }
            const D2D1_POINT_2F p = toDocument(lp);
            pressedLink_ = linkAt(p);
            pressedRemove_ = removeAt(p);
            pressedPage_ = pageAt(p);
            if (pressedPage_ >= 0) {
                activeRow_ = pressedPage_;
                anchor_ = caret_;
                InvalidateRect(wnd_, nullptr, FALSE);
                return 0;
            }
            caret_ = nearest(p);
            if (!(wp & MK_SHIFT)) anchor_ = caret_;
            for (size_t i = 0; i < rows_.size(); ++i)
                if (p.y >= rows_[i].y && p.y < rows_[i].y + rows_[i].height) activeRow_ = static_cast<int>(i);
            if (!cells_.empty()) {
                dragging_ = true;
                SetCapture(wnd_);
                SetTimer(wnd_, TIMER_DRAG, 30, nullptr);
            }
            InvalidateRect(wnd_, nullptr, FALSE);
            return 0;
        }
        case WM_LBUTTONDBLCLK: {
            // Doble clic: selecciona el subrayado completo, o la nota completa.
            int cell;
            // Dos clics rápidos en una flecha avanzan dos marcas.
            if (arrowAt({dip(GET_X_LPARAM(lp)), dip(GET_Y_LPARAM(lp))}) || shuffleAt({dip(GET_X_LPARAM(lp)), dip(GET_Y_LPARAM(lp))}))
                return handle(WM_LBUTTONDOWN, wp, lp);
            if (pageAt(toDocument(lp)) >= 0) return 0;  // el primer clic ya abrió la página
            if (hitCell(toDocument(lp), cell)) selectCell(cell);
            return 0;
        }
        case WM_MOUSELEAVE:
            if (hotArrow_ || hotPage_ >= 0 || hotLink_ >= 0 || hotShuffle_) InvalidateRect(wnd_, nullptr, FALSE);
            hotLink_ = -1;
            hotRemove_ = false;
            hotShuffle_ = false;
            hotArrow_ = 0;
            hotPage_ = -1;
            return 0;
        case WM_MOUSEMOVE:
            if (const bool hot = !dragging_ && shuffleAt({dip(GET_X_LPARAM(lp)), dip(GET_Y_LPARAM(lp))}); hot != hotShuffle_) {
                hotShuffle_ = hot;
                TRACKMOUSEEVENT e{sizeof e, TME_LEAVE, wnd_, 0};
                TrackMouseEvent(&e);
                InvalidateRect(wnd_, nullptr, FALSE);
            }
            if (const int hot = linkAt(toDocument(lp)); hot != hotLink_ || removeAt(toDocument(lp)) != hotRemove_) {
                hotLink_ = hot;
                hotRemove_ = removeAt(toDocument(lp));
                TRACKMOUSEEVENT e{sizeof e, TME_LEAVE, wnd_, 0};
                TrackMouseEvent(&e);
                InvalidateRect(wnd_, nullptr, FALSE);
            }
            if (const int hot = dragging_ ? -1 : pageAt(toDocument(lp)); hot != hotPage_) {
                hotPage_ = hot;
                TRACKMOUSEEVENT e{sizeof e, TME_LEAVE, wnd_, 0};
                TrackMouseEvent(&e);
                InvalidateRect(wnd_, nullptr, FALSE);
            }
            if (const int hot = dragging_ ? 0 : arrowAt({dip(GET_X_LPARAM(lp)), dip(GET_Y_LPARAM(lp))}); hot != hotArrow_) {
                hotArrow_ = hot;
                TRACKMOUSEEVENT e{sizeof e, TME_LEAVE, wnd_, 0};
                TrackMouseEvent(&e);
                InvalidateRect(wnd_, nullptr, FALSE);
            }
            if (dragging_) {
                const Position at = nearest(toDocument(lp));
                if (!(at == caret_)) {
                    caret_ = at;
                    InvalidateRect(wnd_, nullptr, FALSE);
                }
            }
            return 0;
        case WM_LBUTTONUP:
            if (dragging_) ReleaseCapture();
            if (pressedPage_ >= 0 && pressedPage_ == pageAt(toDocument(lp)))
                PostMessageW(GetParent(wnd_), WM_OPEN_PAGE, visible_[showingReview() ? current_ : pressedPage_], 0);
            // Pulsar en la × y soltar fuera de ella (o al revés) no hace nada.
            if (pressedLink_ >= 0 && pressedLink_ == linkAt(toDocument(lp)) && pressedRemove_ == removeAt(toDocument(lp)))
                PostMessageW(GetParent(wnd_), pressedLink_ == static_cast<int>(links_.size()) ? WM_CLEAR_LINKS : pressedRemove_ ? WM_REMOVE_LINK : WM_OPEN_LINK,
                             pressedLink_, 0);
            pressedPage_ = pressedLink_ = -1;
            return 0;
        case WM_CAPTURECHANGED:
            dragging_ = false;
            KillTimer(wnd_, TIMER_DRAG);
            return 0;
        case WM_DROPFILES:  // la ventana principal abre el archivo
            return SendMessageW(GetParent(wnd_), msg, wp, lp);
        case WM_COPY:
            copySelection();
            return 0;
        case WM_CONTEXTMENU:
            contextMenu(lp);
            return 0;
        case WM_KEYDOWN: {
            const bool ctrl = GetKeyState(VK_CONTROL) < 0;
            const float page = viewSize().height - 40;
            if (!links_.empty() && (wp == VK_DOWN || wp == VK_UP)) {
                hotLink_ = std::clamp(hotLink_ + (wp == VK_DOWN ? 1 : -1), 0, static_cast<int>(links_.size()) - 1);
                hotRemove_ = false;
                const Link& link = links_[hotLink_];
                if (link.y < scroll_) scrollTo(link.y - 60);
                else if (link.y + LINK_H > scroll_ + viewSize().height) scrollTo(link.y + LINK_H + 8 - viewSize().height);
                InvalidateRect(wnd_, nullptr, FALSE);
                return 0;
            }
            if (showingReview() && !ctrl) {
                const size_t last = visible_.size() - 1;
                switch (wp) {
                    case VK_RIGHT: case VK_DOWN: case VK_SPACE: goToStep(std::min(last, step_ + 1)); return 0;
                    case VK_LEFT: case VK_UP: if (step_ > 0) goToStep(step_ - 1); return 0;
                    case VK_HOME: goToStep(0); return 0;
                    case VK_END: goToStep(last); return 0;
                }
            }
            if (ctrl && (wp == 'C' || wp == VK_INSERT)) copySelection();
            else if ((ctrl && wp == 'A') || wp == VK_SELECT) {
                if (!cells_.empty()) {
                    anchor_ = {0, 0};
                    caret_ = {static_cast<int>(cells_.size()) - 1, static_cast<UINT32>(cells_.back().text.size())};
                    InvalidateRect(wnd_, nullptr, FALSE);
                }
            } else if (wp == VK_DOWN) activate(activeRow_ + 1, true);
            else if (wp == VK_UP) activate(activeRow_ - 1, true);
            else if (wp == VK_NEXT) scrollTo(scroll_ + page);
            else if (wp == VK_PRIOR) scrollTo(scroll_ - page);
            else if (wp == VK_HOME) scrollTo(0);
            else if (wp == VK_END) scrollTo(contentHeight_);
            if (wp == VK_DOWN || wp == VK_UP) {
                anchor_ = caret_;
                InvalidateRect(wnd_, nullptr, FALSE);
            }
            return 0;
        }
        case WM_TIMER:
            if (wp == TIMER_TOAST) {
                KillTimer(wnd_, TIMER_TOAST);
                toast_.clear();
                InvalidateRect(wnd_, nullptr, FALSE);
            } else if (wp == TIMER_CLOCK) {
                arrange();
            } else if (wp == TIMER_SCROLL) {
                const float left = scrollGoal_ - scroll_;
                if (std::fabs(left) < 1) {
                    scrollTo(scrollGoal_);
                } else {
                    scroll_ += left * 0.25f;
                    updateScrollBar();
                    InvalidateRect(wnd_, nullptr, FALSE);
                }
            } else if (wp == TIMER_DRAG && dragging_) {
                // Al arrastrar fuera de la vista, sigue bajando o subiendo.
                POINT pt;
                GetCursorPos(&pt);
                ScreenToClient(wnd_, &pt);
                const float y = dip(pt.y), h = viewSize().height;
                if (y < 0 || y > h) {
                    scrollTo(scroll_ + (y < 0 ? y : y - h) * 0.5f);
                    caret_ = nearest({dip(pt.x), y + scroll_});
                    InvalidateRect(wnd_, nullptr, FALSE);
                }
            }
            return 0;
    }
    return DefWindowProcW(wnd_, msg, wp, lp);
}
