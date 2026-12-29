// Pantalla de información: versión, autor, novedades y actualizaciones.
#pragma once

#include "graphics.h"
#include "updates.h"

#include <string>
#include <thread>
#include <vector>

class InfoView {
public:
    ~InfoView();
    bool create(HWND parent, HINSTANCE inst);
    HWND hwnd() const { return wnd_; }

    void show(bool visible);
    bool visible() const { return visible_; }
    void refresh();                   // al cambiar de tema, idioma o escala
    void setReading(bool reading);    // mientras se lee un PDF no se puede actualizar pdfannots
    bool updating() const { return task_ == Task::UpdateTool; }
    void wait();                      // espera a la tarea en curso antes de cerrar la app

private:
    enum class Task { None, ReadVersion, CheckApp, CheckTool, UpdateTool };
    struct Line {
        ComPtr<IDWriteTextLayout> layout;
        float x, y;
        bool muted;
    };

    static LRESULT CALLBACK proc(HWND, UINT, WPARAM, LPARAM);
    static LRESULT CALLBACK buttonProc(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);
    LRESULT handle(UINT, WPARAM, LPARAM);
    void arrange();
    void paint();
    void drawButton(const DRAWITEMSTRUCT& d);
    void scrollTo(int y);
    void start(Task task);
    void finished(Task task, const UpdateResult& result);
    std::wstring describe(const UpdateResult& r, bool tool) const;

    HWND wnd_ = nullptr, appButton_ = nullptr, toolButton_ = nullptr, hot_ = nullptr;
    bool visible_ = false, reading_ = false;
    Task task_ = Task::None;
    std::thread worker_;
    std::wstring toolVersion_;
    bool toolKnown_ = false, hasApp_ = false, hasTool_ = false;
    UpdateResult app_, tool_;
    std::vector<Line> lines_;
    int scroll_ = 0, height_ = 0;  // en píxeles a escala 100 %
};
