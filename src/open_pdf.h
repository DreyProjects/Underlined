// Abre un PDF en una página concreta.
#pragma once

#include <string>

// Usa el lector predeterminado si sabe abrir en una página. Si no, usa Edge.
// Devuelve false si no se pudo abrir ningún programa.
bool openPdfAtPage(const std::wstring& pdf, int page);
