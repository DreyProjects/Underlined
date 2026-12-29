#include "recents.h"
#include "extractor.h"
#include "settings.h"

#include <windows.h>

#include <algorithm>
#include <cstdio>

namespace {

std::wstring file() { return settingsFolder() + L"\\recents.txt"; }

bool samePath(const std::wstring& a, const std::wstring& b) {
    return CompareStringOrdinal(a.c_str(), -1, b.c_str(), -1, TRUE) == CSTR_EQUAL;
}

}  // namespace

void Recents::load() {
    paths_.clear();
    FILE* f = _wfopen(file().c_str(), L"rb");
    if (!f) return;
    std::string data;
    char buf[4096];
    while (const size_t n = fread(buf, 1, sizeof buf, f)) data.append(buf, n);
    fclose(f);
    for (size_t start = 0; start < data.size() && paths_.size() < LIMIT;) {
        const size_t end = std::min(data.find('\n', start), data.size());
        std::wstring path = fromUtf8(data.substr(start, end - start));
        if (!path.empty() && path.back() == L'\r') path.pop_back();
        if (!path.empty()) paths_.push_back(std::move(path));
        start = end + 1;
    }
}

void Recents::add(const std::wstring& pdf) {
    std::erase_if(paths_, [&](const std::wstring& p) { return samePath(p, pdf); });
    paths_.insert(paths_.begin(), pdf);
    if (paths_.size() > LIMIT) paths_.resize(LIMIT);
    save();
}

void Recents::remove(const std::wstring& pdf) {
    std::erase_if(paths_, [&](const std::wstring& p) { return samePath(p, pdf); });
    save();
}

void Recents::clear() {
    paths_.clear();
    DeleteFileW(file().c_str());
}

void Recents::save() const {
    if (settingsFolder().empty()) return;
    CreateDirectoryW(settingsFolder().c_str(), nullptr);
    std::string data;
    for (const std::wstring& p : paths_) data += toUtf8(p) + "\n";
    if (FILE* f = _wfopen(file().c_str(), L"wb")) {
        fwrite(data.data(), 1, data.size(), f);
        fclose(f);
    }
}
