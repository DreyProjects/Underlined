// Ejecuta pdfannots y convierte su salida JSON en una lista de marcas.
#pragma once

#include <windows.h>

#include <mutex>
#include <string>
#include <vector>

struct Annotation {
    int page = 0;
    std::wstring pageLabel;  // número impreso en la página, si el PDF lo define
    std::wstring type;       // Highlight, Underline, Text...
    std::wstring text;       // texto marcado
    std::wstring note;       // comentario escrito por el usuario
    std::wstring section;    // capítulo según el índice del PDF
    long color = -1;         // 0xRRGGBB, o -1 si no tiene
};

enum class ExtractError { None, NotFound, CannotStart, CannotRead, BadOutput };

struct ExtractResult {
    std::vector<Annotation> annotations;
    ExtractError error = ExtractError::None;
    std::wstring detail;  // último mensaje de pdfannots, si falló
    bool cancelled = false;
};

class Extractor {
public:
    // Bloquea hasta que pdfannots termina: llamar desde un hilo secundario.
    ExtractResult run(const std::wstring& pdf);
    // Detiene la lectura en curso. Se puede llamar desde cualquier hilo.
    void cancel();
    // Prepara el objeto para otra lectura. Llamar antes de crear el hilo.
    void reset();

private:
    std::mutex mutex_;
    HANDLE job_ = nullptr;
    bool cancelled_ = false;
};

// Carpeta "lector" que acompaña a la app, con su propio Python y pdfannots. Vacía si no está.
std::wstring bundledReader();

// python.exe con el que funciona pdfannots: el incluido o, si falta, el del equipo. Vacío si no hay.
std::wstring pdfannotsPython();

std::string toUtf8(const std::wstring& s);
std::wstring fromUtf8(const std::string& s);
