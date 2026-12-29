#include "open_pdf.h"
#include "extractor.h"

#include <windows.h>
#include <shellapi.h>
#include <shlwapi.h>

#include <algorithm>
#include <iterator>

namespace {

std::wstring defaultReader() {
    wchar_t exe[2048];
    DWORD n = ARRAYSIZE(exe);
    return AssocQueryStringW(ASSOCF_NONE, ASSOCSTR_EXECUTABLE, L".pdf", L"open", exe, &n) == S_OK ? exe : L"";
}

std::wstring findEdge() {
    for (HKEY root : {HKEY_LOCAL_MACHINE, HKEY_CURRENT_USER}) {
        wchar_t exe[2048];
        DWORD size = sizeof exe;
        if (RegGetValueW(root, L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\App Paths\\msedge.exe", nullptr,
                         RRF_RT_REG_SZ, nullptr, exe, &size) == ERROR_SUCCESS &&
            GetFileAttributesW(exe) != INVALID_FILE_ATTRIBUTES)
            return exe;
    }
    return {};
}

// file:///C:/Mis%20libros/a%C3%B1o.pdf#page=84
std::wstring fileUrl(const std::wstring& pdf, int page) {
    std::wstring url = pdf.rfind(L"\\\\", 0) == 0 ? L"file:" : L"file:///";
    for (unsigned char c : toUtf8(pdf)) {
        if (c == '\\') url += L'/';
        else if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || strchr("/:-_.~", c)) url += c;
        else {
            wchar_t hex[4];
            wsprintfW(hex, L"%%%02X", c);
            url += hex;
        }
    }
    return url + L"#page=" + std::to_wstring(page);
}

// Argumentos para abrir en la página, o vacío si no se sabe cómo pedírselo a ese programa.
std::wstring arguments(const std::wstring& exe, const std::wstring& pdf, int page) {
    std::wstring name = exe.substr(exe.find_last_of(L"\\/") + 1);
    CharLowerBuffW(name.data(), static_cast<DWORD>(name.size()));
    auto is = [&](std::initializer_list<const wchar_t*> names) {
        return std::any_of(names.begin(), names.end(), [&](const wchar_t* n) { return name == n; });
    };
    const std::wstring n = std::to_wstring(page);
    if (is({L"msedge.exe", L"chrome.exe", L"brave.exe", L"vivaldi.exe", L"firefox.exe"})) return L"\"" + fileUrl(pdf, page) + L"\"";
    if (is({L"acrobat.exe", L"acrord32.exe", L"foxitpdfreader.exe", L"foxitreader.exe", L"foxitpdfeditor.exe", L"pdfxedit.exe"}))
        return L"/A \"page=" + n + L"\" \"" + pdf + L"\"";
    if (is({L"sumatrapdf.exe"})) return L"-page " + n + L" \"" + pdf + L"\"";
    return {};
}

bool start(const std::wstring& exe, const std::wstring& args) {
    std::wstring cmd = L"\"" + exe + L"\" " + args;
    STARTUPINFOW si{sizeof si};
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) return false;
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
}

}  // namespace

bool openPdfAtPage(const std::wstring& pdf, int page) {
    for (const std::wstring& exe : {defaultReader(), findEdge()}) {
        if (exe.empty()) continue;
        const std::wstring args = arguments(exe, pdf, page);
        if (!args.empty() && start(exe, args)) return true;
    }
    // Sin Edge: al menos abre el archivo con su programa.
    return reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, L"open", pdf.c_str(), nullptr, nullptr, SW_SHOWNORMAL)) > 32;
}
