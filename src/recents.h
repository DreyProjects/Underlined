// Últimos PDF abiertos, del más reciente al más antiguo.
// Solo se guardan sus rutas, en %LOCALAPPDATA%\Underlined\recents.txt.
#pragma once

#include <string>
#include <vector>

class Recents {
public:
    static constexpr size_t LIMIT = 8;

    const std::vector<std::wstring>& paths() const { return paths_; }
    void load();
    void add(const std::wstring& pdf);
    void remove(const std::wstring& pdf);
    void clear();

private:
    void save() const;
    std::vector<std::wstring> paths_;
};
