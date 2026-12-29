#include "updates.h"
#include "extractor.h"
#include "json.h"
#include "version.h"

#include <windows.h>
#include <winhttp.h>

#include <exception>
#include <filesystem>
#include <memory>
#include <vector>

#define WIDE2(s) L##s
#define WIDE(s) WIDE2(s)

namespace {

struct Response {
    DWORD status = 0;  // 0 si no hubo conexión
    std::string body;
};

// Descarga un texto por HTTPS. No envía ningún dato del usuario.
Response get(const wchar_t* host, const std::wstring& path) {
    struct Close { void operator()(void* h) const { WinHttpCloseHandle(h); } };
    using Handle = std::unique_ptr<void, Close>;
    Response r;
    Handle session(WinHttpOpen(L"Underlined/" WIDE(APP_VERSION), WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, nullptr, 0));
    if (!session) return r;
    WinHttpSetTimeouts(session.get(), 8000, 8000, 8000, 8000);
    Handle connection(WinHttpConnect(session.get(), host, INTERNET_DEFAULT_HTTPS_PORT, 0));
    if (!connection) return r;
    Handle request(WinHttpOpenRequest(connection.get(), L"GET", path.c_str(), nullptr, nullptr, nullptr, WINHTTP_FLAG_SECURE));
    if (!request || !WinHttpSendRequest(request.get(), nullptr, 0, nullptr, 0, 0, 0) || !WinHttpReceiveResponse(request.get(), nullptr))
        return r;
    DWORD status = 0, size = sizeof status;
    WinHttpQueryHeaders(request.get(), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &status, &size, nullptr);
    char buf[8192];
    DWORD n = 0;
    while (WinHttpReadData(request.get(), buf, sizeof buf, &n)) {
        if (n == 0) {
            r.status = status;
            break;
        }
        r.body.append(buf, n);
        if (r.body.size() > 8 * 1024 * 1024) break;  // ninguna respuesta válida es tan grande
    }
    return r;
}

// Ejecuta Python sin ventana y devuelve lo que escribe. `code` es 0 si terminó bien.
std::string runPython(const std::wstring& arguments, DWORD& code) {
    code = 1;
    const std::wstring python = pdfannotsPython();
    SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, TRUE};
    HANDLE read{}, write{};
    if (python.empty() || !CreatePipe(&read, &write, &sa, 0)) return {};
    SetHandleInformation(read, HANDLE_FLAG_INHERIT, 0);
    STARTUPINFOW si{sizeof si};
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdOutput = si.hStdError = write;
    PROCESS_INFORMATION pi{};
    std::wstring cmd = L"\"" + python + L"\" -X utf8 " + arguments;
    const BOOL started = CreateProcessW(python.c_str(), cmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);
    CloseHandle(write);
    std::string out;
    if (started) {
        char buf[4096];
        DWORD n = 0;
        while (ReadFile(read, buf, sizeof buf, &n, nullptr) && n > 0) out.append(buf, n);
        WaitForSingleObject(pi.hProcess, INFINITE);
        GetExitCodeProcess(pi.hProcess, &code);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
    CloseHandle(read);
    return out;
}

std::wstring lastLine(std::string s) {
    s.erase(s.find_last_not_of(" \r\n") + 1);
    return fromUtf8(s.substr(s.find_last_of('\n') + 1));
}

std::vector<int> numbers(const std::wstring& version) {
    std::vector<int> out;
    size_t i = !version.empty() && (version[0] == L'v' || version[0] == L'V') ? 1 : 0;
    while (i < version.size() && version[i] >= L'0' && version[i] <= L'9') {
        int n = 0;
        while (i < version.size() && version[i] >= L'0' && version[i] <= L'9' && n < 100000) n = n * 10 + (version[i++] - L'0');
        out.push_back(n);
        if (i < version.size() && version[i] == L'.') ++i;
        else break;
    }
    while (!out.empty() && out.back() == 0) out.pop_back();  // 1.0 es igual que 1
    return out;
}

}  // namespace

bool isNewer(const std::wstring& a, const std::wstring& b) { return numbers(a) > numbers(b); }

std::wstring installedPdfannots() {
    DWORD code;
    const std::string out = runPython(L"-c \"import importlib.metadata as m; print(m.version('pdfannots'))\"", code);
    return code == 0 ? lastLine(out) : L"";
}

UpdateResult checkPdfannots() {
    UpdateResult r;
    const std::wstring installed = installedPdfannots();
    if (installed.empty()) {
        r.status = UpdateResult::NotInstalled;
        return r;
    }
    r.status = UpdateResult::Unreachable;
    const Response page = get(L"pypi.org", L"/pypi/pdfannots/json");
    if (page.status != 200) return r;
    try {
        const json::Value root = json::parse(fromUtf8(page.body));
        const std::wstring latest = root.fields.at(L"info").text(L"version");
        if (latest.empty()) return r;
        const bool newer = isNewer(latest, installed);
        r.status = newer ? UpdateResult::Available : UpdateResult::Current;
        r.version = newer ? latest : installed;
    } catch (const std::exception&) {
    }
    return r;
}

// Actualiza el pdfannots incluido en la carpeta "lector". La versión nueva se prepara en otra carpeta y solo
// reemplaza a la actual si funciona: un corte de internet no puede dejar la app sin lector.
UpdateResult updateBundled(const std::filesystem::path& reader) {
    UpdateResult r;
    std::error_code error;
    const auto current = reader / L"lib", fresh = reader / L"lib.nueva", old = reader / L"lib.anterior";
    std::filesystem::remove_all(fresh, error);
    std::filesystem::remove_all(old, error);

    DWORD code;
    std::string out = runPython(L"\"" + (reader / L"pip.whl" / L"pip").wstring() +
                                L"\" install --quiet --no-input --no-cache-dir --disable-pip-version-check --only-binary :all: --target \"" +
                                fresh.wstring() + L"\" pdfannots", code);
    if (code == 0) {
        // Comprueba que la versión descargada se puede cargar antes de usarla.
        out = runPython(L"-c \"import sys; sys.path = [p for p in sys.path if not p.endswith('lib')] + [sys.argv[1]]; import pdfannots.cli\" \"" +
                        fresh.wstring() + L"\"", code);
    }
    if (code != 0) {
        r.detail = lastLine(out);
        std::filesystem::remove_all(fresh, error);
        return r;
    }
    std::filesystem::rename(current, old, error);
    if (!error) {
        std::filesystem::rename(fresh, current, error);
        if (error) {
            std::error_code ignored;
            std::filesystem::rename(old, current, ignored);  // vuelve a dejarlo como estaba
        }
    }
    if (error) r.detail = fromUtf8(error.message());
    else r.status = UpdateResult::Updated;
    r.version = installedPdfannots();
    std::filesystem::remove_all(fresh, error);
    std::filesystem::remove_all(old, error);
    return r;
}

UpdateResult updatePdfannots() {
    const std::wstring bundled = bundledReader();
    if (!bundled.empty()) return updateBundled(bundled);
    UpdateResult r;
    DWORD code;
    const std::string out = runPython(L"-m pip install --upgrade --no-input --disable-pip-version-check pdfannots", code);
    r.version = installedPdfannots();
    r.status = code == 0 && !r.version.empty() ? UpdateResult::Updated : UpdateResult::Failed;
    if (r.status == UpdateResult::Failed) r.detail = lastLine(out);
    return r;
}

UpdateResult checkApp() {
    UpdateResult r;
    const std::wstring repository = WIDE(APP_UPDATE_REPOSITORY);
    r.status = UpdateResult::NotPublished;
    if (repository.empty()) return r;
    const Response page = get(L"api.github.com", L"/repos/" + repository + L"/releases/latest");
    if (page.status == 404) return r;
    r.status = UpdateResult::Unreachable;
    if (page.status != 200) return r;
    try {
        const json::Value root = json::parse(fromUtf8(page.body));
        const std::wstring latest = root.text(L"tag_name"), url = root.text(L"html_url");
        if (latest.empty()) return r;
        r.version = latest[0] == L'v' ? latest.substr(1) : latest;
        r.status = isNewer(latest, WIDE(APP_VERSION)) ? UpdateResult::Available : UpdateResult::Current;
        if (url.rfind(L"https://github.com/", 0) == 0) r.url = url;
    } catch (const std::exception&) {
    }
    return r;
}
