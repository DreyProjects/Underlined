#include "info_view.h"
#include "settings.h"
#include "version.h"

#include <commctrl.h>
#include <shellapi.h>

#include <algorithm>
#include <memory>

#define WIDE2(s) L##s
#define WIDE(s) WIDE2(s)

namespace {

constexpr UINT WM_FINISHED = WM_APP + 1;
enum : int { ID_APP = 1000, ID_TOOL };
constexpr float LEFT = 40, TOP = 22, WIDTH = 620;
constexpr int BUTTON_H = 34;

std::wstring releaseDate() {
    SYSTEMTIME d{};
    d.wYear = APP_YEAR;
    d.wMonth = APP_MONTH;
    d.wDay = APP_DAY;
    wchar_t s[100] = L"";
    if (settings.english) GetDateFormatEx(L"en-US", 0, &d, L"MMMM d, yyyy", s, ARRAYSIZE(s), nullptr);
    else GetDateFormatEx(L"es-ES", 0, &d, L"d 'de' MMMM 'de' yyyy", s, ARRAYSIZE(s), nullptr);
    return s;
}

// Sustituye «%» por la versión.
std::wstring with(const wchar_t* text, const std::wstring& version) {
    std::wstring s = text;
    const size_t p = s.find(L'%');
    return p == std::wstring::npos ? s : s.replace(p, 1, version);
}

}  // namespace

InfoView::~InfoView() { wait(); }

void InfoView::wait() {
    if (worker_.joinable()) worker_.join();
}

bool InfoView::create(HWND parent, HINSTANCE inst) {
    WNDCLASSEXW wc{sizeof wc};
    wc.lpfnWndProc = proc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = L"UnderlinedInfo";
    RegisterClassExW(&wc);
    wnd_ = CreateWindowExW(WS_EX_CONTROLPARENT, wc.lpszClassName, L"", WS_CHILD | WS_CLIPCHILDREN | WS_VSCROLL, 0, 0, 0, 0, parent,
                           nullptr, inst, this);
    if (!wnd_) return false;
    for (auto [button, id] : {std::pair{&appButton_, ID_APP}, std::pair{&toolButton_, ID_TOOL}}) {
        *button = CreateWindowExW(0, L"BUTTON", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW, 0, 0, 0, 0, wnd_,
                                  reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), inst, nullptr);
        SetWindowSubclass(*button, buttonProc, 1, reinterpret_cast<DWORD_PTR>(this));
    }
    DragAcceptFiles(wnd_, TRUE);
    return true;
}

LRESULT CALLBACK InfoView::proc(HWND wnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_NCCREATE) {
        auto* self = static_cast<InfoView*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
        self->wnd_ = wnd;
        SetWindowLongPtrW(wnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }
    auto* self = reinterpret_cast<InfoView*>(GetWindowLongPtrW(wnd, GWLP_USERDATA));
    return self ? self->handle(msg, wp, lp) : DefWindowProcW(wnd, msg, wp, lp);
}

LRESULT CALLBACK InfoView::buttonProc(HWND h, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR data) {
    auto* self = reinterpret_cast<InfoView*>(data);
    if (msg == WM_MOUSEMOVE && self->hot_ != h) {
        self->hot_ = h;
        TRACKMOUSEEVENT e{sizeof e, TME_LEAVE, h, 0};
        TrackMouseEvent(&e);
        InvalidateRect(h, nullptr, FALSE);
    } else if (msg == WM_MOUSELEAVE) {
        self->hot_ = nullptr;
        InvalidateRect(h, nullptr, FALSE);
    }
    return DefSubclassProc(h, msg, wp, lp);
}

void InfoView::show(bool visible) {
    if (visible_ == visible) return;
    visible_ = visible;
    if (visible) {
        scroll_ = 0;
        refresh();
        if (!toolKnown_) start(Task::ReadVersion);
    }
    ShowWindow(wnd_, visible ? SW_SHOW : SW_HIDE);
    if (visible) SetFocus(IsWindowEnabled(appButton_) ? appButton_ : wnd_);
}

void InfoView::setReading(bool reading) {
    reading_ = reading;
    refresh();
}

// ---------------------------------------------------------------- Tareas

void InfoView::start(Task task) {
    if (task_ != Task::None) return;
    wait();
    task_ = task;
    if (task == Task::CheckApp) hasApp_ = false;
    if (task == Task::CheckTool) hasTool_ = false;
    refresh();
    worker_ = std::thread([task, wnd = wnd_] {
        auto result = std::make_unique<UpdateResult>();
        switch (task) {
            case Task::CheckApp: *result = checkApp(); break;
            case Task::CheckTool: *result = checkPdfannots(); break;
            case Task::UpdateTool: *result = updatePdfannots(); break;
            default: result->version = installedPdfannots();
        }
        // La ventana recibe el resultado y lo libera.
        if (PostMessageW(wnd, WM_FINISHED, static_cast<WPARAM>(task), reinterpret_cast<LPARAM>(result.get()))) result.release();
    });
}

void InfoView::finished(Task task, const UpdateResult& result) {
    wait();
    task_ = Task::None;
    if (task == Task::CheckApp) {
        app_ = result;
        hasApp_ = true;
    } else if (task == Task::ReadVersion) {
        toolVersion_ = result.version;
        toolKnown_ = true;
    } else {
        tool_ = result;
        hasTool_ = true;
        if (result.status == UpdateResult::Current || result.status == UpdateResult::Updated) toolVersion_ = result.version;
        if (result.status == UpdateResult::NotInstalled) toolVersion_.clear();
    }
    refresh();
}

std::wstring InfoView::describe(const UpdateResult& r, bool tool) const {
    const InfoStrings& t = settings.info();
    switch (r.status) {
        case UpdateResult::Current: return tool ? t.toolCurrent : t.appCurrent;
        case UpdateResult::Available: return with(tool ? t.toolAvailable : t.appAvailable, r.version);
        case UpdateResult::Unreachable: return t.unreachable;
        case UpdateResult::NotPublished: return t.notPublished;
        case UpdateResult::NotInstalled: return t.toolMissing;
        case UpdateResult::Updated: return with(t.toolUpdated, r.version);
        default: return std::wstring(t.toolFailed) + (r.detail.empty() ? L"" : L" " + r.detail);
    }
}

// ---------------------------------------------------------------- Contenido

void InfoView::refresh() {
    const InfoStrings& t = settings.info();
    const bool newApp = hasApp_ && app_.status == UpdateResult::Available && !app_.url.empty();
    const bool newTool = hasTool_ && tool_.status == UpdateResult::Available;
    SetWindowTextW(appButton_, newApp ? with(t.download, app_.version).c_str() : t.checkApp);
    SetWindowTextW(toolButton_, newTool ? with(t.updateTool, tool_.version).c_str() : t.checkTool);
    const bool idle = task_ == Task::None;
    EnableWindow(appButton_, idle || task_ == Task::ReadVersion);
    EnableWindow(toolButton_, idle && !reading_);
    arrange();
}

void InfoView::arrange() {
    if (!wnd_) return;
    const InfoStrings& t = settings.info();
    const UINT dpi = GetDpiForWindow(wnd_);
    RECT rc;
    GetClientRect(wnd_, &rc);
    const float width = std::min(WIDTH, std::max(200.f, rc.right * 96.f / dpi - 2 * LEFT));
    lines_.clear();
    float y = TOP;
    auto add = [&](const std::wstring& s, IDWriteTextFormat* format, float gap, bool muted = false, float indent = 0) {
        Line line{gfx.layout(s, format, width - indent), LEFT + indent, y, muted};
        DWRITE_TEXT_METRICS m{};
        if (line.layout) line.layout->GetMetrics(&m);
        lines_.push_back(line);
        y += m.height + gap;
    };
    auto place = [&](HWND button) {
        wchar_t text[200];
        GetWindowTextW(button, text, ARRAYSIZE(text));
        DWRITE_TEXT_METRICS m{};
        if (auto l = gfx.layout(text, gfx.segment.Get(), 600)) l->GetMetrics(&m);
        MoveWindow(button, MulDiv(static_cast<int>(LEFT), dpi, 96), MulDiv(static_cast<int>(y) - scroll_, dpi, 96),
                   MulDiv(static_cast<int>(m.width) + 32, dpi, 96), MulDiv(BUTTON_H, dpi, 96), TRUE);
        y += BUTTON_H + 8;
    };

    add(WIDE(APP_NAME), gfx.title.Get(), 6);
    add(std::wstring(t.developedBy) + L" " + WIDE(APP_DEVELOPER), gfx.body.Get(), 2);
    add(std::wstring(t.version) + L" " + WIDE(APP_VERSION), gfx.body.Get(), 2);
    add(std::wstring(t.lastUpdate) + L" " + releaseDate(), gfx.body.Get(), 12);
    place(appButton_);
    if (task_ == Task::CheckApp) add(t.checking, gfx.body.Get(), 0, true);
    else if (hasApp_) add(describe(app_, false), gfx.body.Get(), 0, true);

    y += 24;
    add(t.toolTitle, gfx.heading.Get(), 8);
    add(t.toolAbout, gfx.body.Get(), 2);
    if (toolKnown_) add(toolVersion_.empty() ? t.toolMissing : std::wstring(t.toolInstalled) + L" " + toolVersion_, gfx.body.Get(), 2);
    y += 10;
    place(toolButton_);
    if (task_ == Task::CheckTool) add(t.checking, gfx.body.Get(), 0, true);
    else if (task_ == Task::UpdateTool) add(t.updating, gfx.body.Get(), 0, true);
    else if (reading_) add(t.waitReading, gfx.body.Get(), 0, true);
    else if (hasTool_ && !(tool_.status == UpdateResult::NotInstalled && toolKnown_)) add(describe(tool_, true), gfx.body.Get(), 0, true);

    y += 24;
    add(with(t.newsTitle, WIDE(APP_VERSION)), gfx.heading.Get(), 8);
    for (const wchar_t* item : t.news) {
        if (!item) break;
        const float top = y;
        add(item, gfx.body.Get(), 5, false, 18);
        const float after = y;
        y = top;
        add(L"•", gfx.body.Get(), 0);
        y = after;
    }
    height_ = static_cast<int>(y) + 32;

    const int page = MulDiv(rc.bottom, 96, dpi);
    const int limit = std::max(0, height_ - page);
    if (scroll_ > limit) {
        scroll_ = limit;
        arrange();
        return;
    }
    SCROLLINFO si{sizeof si};
    si.fMask = SIF_RANGE | SIF_PAGE | SIF_POS;
    si.nMax = height_ - 1;
    si.nPage = page;
    si.nPos = scroll_;
    SetScrollInfo(wnd_, SB_VERT, &si, TRUE);
    InvalidateRect(wnd_, nullptr, FALSE);
}

void InfoView::scrollTo(int y) {
    RECT rc;
    GetClientRect(wnd_, &rc);
    y = std::clamp(y, 0, std::max(0, height_ - MulDiv(rc.bottom, 96, GetDpiForWindow(wnd_))));
    if (y == scroll_) return;
    scroll_ = y;
    arrange();
}

void InfoView::paint() {
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(wnd_, &ps);
    RECT rc;
    GetClientRect(wnd_, &rc);
    paintDC(dc, rc, GetDpiForWindow(wnd_), [&](Painter& p) {
        const Theme& t = theme();
        p.fill({0, 0, 10000, 10000}, t.background);
        for (const Line& l : lines_) p.text(l.layout.Get(), l.x, l.y - scroll_, l.muted ? t.muted : t.ink);
    });
    EndPaint(wnd_, &ps);
}

void InfoView::drawButton(const DRAWITEMSTRUCT& d) {
    const UINT dpi = GetDpiForWindow(wnd_);
    const bool disabled = d.itemState & ODS_DISABLED, hot = hot_ == d.hwndItem && !disabled;
    const bool focus = (d.itemState & ODS_FOCUS) && !(d.itemState & ODS_NOFOCUSRECT);
    wchar_t text[200];
    GetWindowTextW(d.hwndItem, text, ARRAYSIZE(text));
    paintDC(d.hDC, d.rcItem, dpi, [&](Painter& p) {
        const Theme& t = theme();
        const D2D1_RECT_F r{0, 0, d.rcItem.right * 96.f / dpi, d.rcItem.bottom * 96.f / dpi};
        p.fill({0, 0, r.right + 1, r.bottom + 1}, t.background);
        if (hot) p.round(r, 4, t.hover);
        p.outline(r, 4, focus ? t.accent : t.border, focus ? 2.f : 1.f);
        p.text(text, gfx.segment.Get(), r, disabled ? t.border : t.ink, DWRITE_TEXT_ALIGNMENT_CENTER);
    });
}

LRESULT InfoView::handle(UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_PAINT: paint(); return 0;
        case WM_ERASEBKGND: return 1;
        case WM_SIZE: arrange(); return 0;
        case WM_DRAWITEM: drawButton(*reinterpret_cast<DRAWITEMSTRUCT*>(lp)); return TRUE;
        case WM_DROPFILES: return SendMessageW(GetParent(wnd_), msg, wp, lp);
        case WM_MOUSEWHEEL:
            if (!(GET_KEYSTATE_WPARAM(wp) & MK_CONTROL)) scrollTo(scroll_ - GET_WHEEL_DELTA_WPARAM(wp) * 90 / WHEEL_DELTA);
            return 0;
        case WM_VSCROLL: {
            SCROLLINFO si{sizeof si};
            si.fMask = SIF_TRACKPOS | SIF_PAGE;
            GetScrollInfo(wnd_, SB_VERT, &si);
            switch (LOWORD(wp)) {
                case SB_LINEUP: scrollTo(scroll_ - 40); break;
                case SB_LINEDOWN: scrollTo(scroll_ + 40); break;
                case SB_PAGEUP: scrollTo(scroll_ - static_cast<int>(si.nPage)); break;
                case SB_PAGEDOWN: scrollTo(scroll_ + static_cast<int>(si.nPage)); break;
                case SB_THUMBTRACK: case SB_THUMBPOSITION: scrollTo(si.nTrackPos); break;
            }
            return 0;
        }
        case WM_COMMAND:
            if (HIWORD(wp) != BN_CLICKED) return 0;
            if (LOWORD(wp) == ID_APP) {
                if (hasApp_ && app_.status == UpdateResult::Available && !app_.url.empty())
                    ShellExecuteW(nullptr, L"open", app_.url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                else start(Task::CheckApp);
            } else if (LOWORD(wp) == ID_TOOL) {
                start(hasTool_ && tool_.status == UpdateResult::Available ? Task::UpdateTool : Task::CheckTool);
            }
            return 0;
        case WM_FINISHED:
            finished(static_cast<Task>(wp), *std::unique_ptr<UpdateResult>(reinterpret_cast<UpdateResult*>(lp)));
            return 0;
    }
    return DefWindowProcW(wnd_, msg, wp, lp);
}
