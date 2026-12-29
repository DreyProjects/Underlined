// Preferencias del usuario: tema, idioma, tamaño de letra y orden del repaso. Se guardan en %LOCALAPPDATA%\Underlined\settings.ini.
#pragma once

#include "strings.h"

#include <string>

struct Settings {
    bool dark = false;
    bool english = false;
    bool shuffle = false;  // repasar en orden aleatorio
    int zoom = 100;  // tamaño de la vista de lectura, en %

    const Strings& text() const { return english ? ENGLISH : SPANISH; }
    const InfoStrings& info() const { return english ? ENGLISH_INFO : SPANISH_INFO; }
    void load();
    void save() const;
};

extern Settings settings;

std::wstring settingsFolder();
