#include "extractor.h"
#include "chapters.h"
#include "json.h"

#include <stdexcept>
#include <thread>

std::string toUtf8(const std::wstring& s) {
    if (s.empty()) return {};
    const int len = static_cast<int>(s.size());
    std::string out(WideCharToMultiByte(CP_UTF8, 0, s.data(), len, nullptr, 0, nullptr, nullptr), '\0');
    WideCharToMultiByte(CP_UTF8, 0, s.data(), len, out.data(), static_cast<int>(out.size()), nullptr, nullptr);
    return out;
}

std::wstring fromUtf8(const std::string& s) {
    if (s.empty()) return {};
    const int len = static_cast<int>(s.size());
    std::wstring out(MultiByteToWideChar(CP_UTF8, 0, s.data(), len, nullptr, 0), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), len, out.data(), static_cast<int>(out.size()));
    return out;
}

namespace {

// Busca pdfannots.exe en el PATH y, si no está, en las instalaciones de Python del usuario.
std::wstring findPdfannots() {
    wchar_t buf[4096];
    DWORD n = SearchPathW(nullptr, L"pdfannots.exe", nullptr, ARRAYSIZE(buf), buf, nullptr);
    if (n > 0 && n < ARRAYSIZE(buf)) return buf;

    n = GetEnvironmentVariableW(L"LOCALAPPDATA", buf, ARRAYSIZE(buf));
    if (n == 0 || n >= ARRAYSIZE(buf)) return {};
    const std::wstring local = buf;
    for (const wchar_t* sub : {L"\\Python\\", L"\\Programs\\Python\\"}) {
        const std::wstring root = local + sub;
        WIN32_FIND_DATAW fd;
        HANDLE find = FindFirstFileW((root + L"*").c_str(), &fd);
        if (find == INVALID_HANDLE_VALUE) continue;
        std::wstring found;
        do {
            const std::wstring exe = root + fd.cFileName + L"\\Scripts\\pdfannots.exe";
            if (GetFileAttributesW(exe.c_str()) != INVALID_FILE_ATTRIBUTES) found = exe;
        } while (found.empty() && FindNextFileW(find, &fd));
        FindClose(find);
        if (!found.empty()) return found;
    }
    return {};
}

// Python que corresponde a ese pdfannots.exe: en la carpeta de encima o, en un entorno virtual, en la misma.
std::wstring findPython(const std::wstring& pdfannots) {
    const std::wstring scripts = pdfannots.substr(0, pdfannots.find_last_of(L"\\/"));
    const std::wstring parent = scripts.substr(0, scripts.find_last_of(L"\\/"));
    for (const std::wstring& folder : {scripts, parent}) {
        const std::wstring exe = folder + L"\\python.exe";
        if (GetFileAttributesW(exe.c_str()) != INVALID_FILE_ATTRIBUTES) return exe;
    }
    return {};
}

std::string readAll(HANDLE pipe) {
    std::string out;
    char buf[8192];
    DWORD n = 0;
    while (ReadFile(pipe, buf, sizeof buf, &n, nullptr) && n > 0) out.append(buf, n);
    return out;
}

std::wstring lastLine(const std::string& s) {
    const size_t end = s.find_last_not_of(" \r\n");
    if (end == std::string::npos) return {};
    const size_t start = s.find_last_of('\n', end);
    return fromUtf8(s.substr(start == std::string::npos ? 0 : start + 1, end - (start == std::string::npos ? 0 : start + 1) + 1));
}

std::vector<Annotation> parseAnnotations(const std::string& utf8) {
    const json::Value root = json::parse(fromUtf8(utf8));
    std::vector<Annotation> out;
    for (const json::Value& v : root.items) {
        Annotation a;
        a.page = static_cast<int>(v.number(L"page"));
        a.pageLabel = v.text(L"page_label");
        a.type = v.text(L"type");
        a.text = v.text(L"text");
        a.note = v.text(L"contents");
        a.section = v.text(L"prior_outline");
        const std::wstring color = v.text(L"color");
        if (color.size() == 7 && color[0] == L'#') a.color = wcstol(color.c_str() + 1, nullptr, 16);
        out.push_back(std::move(a));
    }
    return out;
}

}  // namespace

std::wstring bundledReader() {
    wchar_t exe[4096];
    const DWORD n = GetModuleFileNameW(nullptr, exe, ARRAYSIZE(exe));
    if (n == 0 || n >= ARRAYSIZE(exe)) return {};
    const std::wstring path = exe, folder = path.substr(0, path.find_last_of(L'\\')) + L"\\lector";
    return GetFileAttributesW((folder + L"\\python.exe").c_str()) != INVALID_FILE_ATTRIBUTES ? folder : L"";
}

std::wstring pdfannotsPython() {
    const std::wstring bundled = bundledReader();
    if (!bundled.empty()) return bundled + L"\\python.exe";
    const std::wstring exe = findPdfannots();
    return exe.empty() ? L"" : findPython(exe);
}

void Extractor::reset() {
    std::lock_guard lock(mutex_);
    cancelled_ = false;
}

void Extractor::cancel() {
    std::lock_guard lock(mutex_);
    cancelled_ = true;
    if (job_) TerminateJobObject(job_, 1);
}

ExtractResult Extractor::run(const std::wstring& pdf) {
    ExtractResult result;
    const std::wstring python = pdfannotsPython();
    const std::wstring exe = python.empty() ? findPdfannots() : python;
    if (exe.empty()) {
        result.error = ExtractError::NotFound;
        return result;
    }

    // Sin esto, Python escribiría los acentos en la codificación antigua de Windows.
    SetEnvironmentVariableW(L"PYTHONUTF8", L"1");
    SetEnvironmentVariableW(L"PYTHONIOENCODING", L"utf-8");

    SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, TRUE};
    HANDLE outRead{}, outWrite{}, errRead{}, errWrite{};
    if (!CreatePipe(&outRead, &outWrite, &sa, 0)) {
        result.error = ExtractError::CannotStart;
        return result;
    }
    if (!CreatePipe(&errRead, &errWrite, &sa, 0)) {
        CloseHandle(outRead);
        CloseHandle(outWrite);
        result.error = ExtractError::CannotStart;
        return result;
    }
    SetHandleInformation(outRead, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(errRead, HANDLE_FLAG_INHERIT, 0);

    // pdfannots.exe lanza a su vez python.exe. El "job" permite detenerlo todo a la vez.
    HANDLE job = CreateJobObjectW(nullptr, nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof limits);

    STARTUPINFOW si{sizeof si};
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdOutput = outWrite;
    si.hStdError = errWrite;
    PROCESS_INFORMATION pi{};
    // Un nombre de archivo de Windows no puede contener comillas, así que basta con rodearlo.
    std::wstring cmd = L"\"" + exe + L"\"";
    if (!python.empty()) cmd += std::wstring(L" -X utf8 -c \"") + CHAPTERS_SCRIPT + L"\"";
    cmd += L" -f json \"" + pdf + L"\"";
    const BOOL started = CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, TRUE,
                                        CREATE_NO_WINDOW | CREATE_SUSPENDED, nullptr, nullptr, &si, &pi);
    CloseHandle(outWrite);
    CloseHandle(errWrite);

    if (started) {
        AssignProcessToJobObject(job, pi.hProcess);
        {
            std::lock_guard lock(mutex_);
            job_ = job;
            if (cancelled_) TerminateJobObject(job, 1);
        }
        ResumeThread(pi.hThread);

        // Se leen las dos salidas a la vez para que ninguna se llene y bloquee a pdfannots.
        std::string errors;
        std::thread errorReader([&] { errors = readAll(errRead); });
        const std::string output = readAll(outRead);
        errorReader.join();
        WaitForSingleObject(pi.hProcess, INFINITE);
        DWORD code = 1;
        GetExitCodeProcess(pi.hProcess, &code);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);

        {
            std::lock_guard lock(mutex_);
            job_ = nullptr;
            result.cancelled = cancelled_;
        }
        if (!result.cancelled) {
            if (code != 0) {
                result.error = ExtractError::CannotRead;
                result.detail = lastLine(errors);
            } else {
                try {
                    result.annotations = parseAnnotations(output);
                } catch (const std::exception&) {
                    result.error = ExtractError::BadOutput;
                }
            }
        }
    } else {
        result.error = ExtractError::CannotStart;
        result.detail = exe;
    }
    CloseHandle(job);
    CloseHandle(outRead);
    CloseHandle(errRead);
    return result;
}
