// Versiones de la app y de pdfannots: consultar si hay una nueva y actualizar pdfannots.
// Todas estas funciones esperan a la red o a otro programa: llamar desde un hilo secundario.
#pragma once

#include <string>

struct UpdateResult {
    enum Status { Current, Available, Unreachable, NotPublished, NotInstalled, Updated, Failed } status = Failed;
    std::wstring version;  // la que se encontró o quedó instalada
    std::wstring url;      // página de descarga de la app
    std::wstring detail;   // último mensaje, si falló
};

std::wstring installedPdfannots();  // vacío si no está instalado
UpdateResult checkPdfannots();
UpdateResult updatePdfannots();
UpdateResult checkApp();

// ¿Es `a` posterior a `b`? Compara número a número: 0.10 es posterior a 0.9.
bool isNewer(const std::wstring& a, const std::wstring& b);
