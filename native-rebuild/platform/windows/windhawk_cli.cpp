#include "platform/windows/windhawk_cli.h"

#include "platform/windows/text_util.h"
#include "platform/windows/diagnostics/runtime_log.h"
#include "platform/windows/local_settings_file_store.h"

#include <windows.h>
#include <shellapi.h>
#include <tlhelp32.h>
#include <winhttp.h>
#include <algorithm>
#include <cctype>
#include <cwctype>
#include <filesystem>
#include <fstream>
#include <functional>
#include <stdlib.h>
#include <string>
#include <thread>
#include <vector>

namespace lume::platform::windows {
namespace {

std::wstring ModuleDirectory() {
    std::vector<wchar_t> buffer(MAX_PATH);
    for (;;) {
        const DWORD length = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
        if (length == 0) return {};
        if (length < buffer.size()) {
            std::wstring path(buffer.data(), length);
            const auto slash = path.find_last_of(L'\\');
            return slash == std::wstring::npos ? std::wstring{} : path.substr(0, slash);
        }
        buffer.resize(buffer.size() * 2);
    }
}

// Reads everything the child wrote, waiting for it to exit. The pipe is drained
// before the exit status is trusted so short-lived children never lose output.
std::string Drain(HANDLE read, HANDLE process, unsigned timeoutMs) {
    std::string output;
    const ULONGLONG deadline = GetTickCount64() + timeoutMs;
    bool exited = false;
    for (;;) {
        DWORD available = 0;
        if (PeekNamedPipe(read, nullptr, 0, nullptr, &available, nullptr) && available > 0) {
            char buffer[8192];
            DWORD got = 0;
            const DWORD request = available < sizeof(buffer) ? available : static_cast<DWORD>(sizeof(buffer));
            if (ReadFile(read, buffer, request, &got, nullptr) && got > 0) {
                output.append(buffer, got);
                continue;
            }
        }
        if (!exited) exited = WaitForSingleObject(process, 40) == WAIT_OBJECT_0;
        if (exited) {
            // One more pass: the child may have exited with bytes still queued.
            if (PeekNamedPipe(read, nullptr, 0, nullptr, &available, nullptr) && available > 0) continue;
            break;
        }
        if (GetTickCount64() >= deadline) {
            TerminateProcess(process, 1);
            WaitForSingleObject(process, 500);
            break;
        }
    }
    return output;
}

}  // namespace

std::wstring WindhawkCliPath() {
    const std::wstring directory = ModuleDirectory();
    if (directory.empty()) return {};
    return directory + L"\\engine\\windhawk-cli.exe";
}

std::string RunWindhawkCli(const std::string& arguments, unsigned timeoutMs) {
    const std::wstring executable = WindhawkCliPath();
    if (executable.empty()) return {};
    if (GetFileAttributesW(executable.c_str()) == INVALID_FILE_ATTRIBUTES) return {};
    if (arguments.size() > 30000) return {};

    SECURITY_ATTRIBUTES attributes{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
    HANDLE readEnd = INVALID_HANDLE_VALUE;
    HANDLE writeEnd = INVALID_HANDLE_VALUE;
    if (!CreatePipe(&readEnd, &writeEnd, &attributes, 0)) return {};
    SetHandleInformation(readEnd, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    startup.hStdOutput = writeEnd;
    startup.hStdError = writeEnd;

    std::wstring command = L"\"" + executable + L"\" " + lume::text::Wide(arguments);
    std::vector<wchar_t> mutableCommand(command.begin(), command.end());
    mutableCommand.push_back(L'\0');

    std::wstring workingDirectory = executable;
    const auto slash = workingDirectory.find_last_of(L'\\');
    if (slash != std::wstring::npos) workingDirectory.resize(slash);

    PROCESS_INFORMATION process{};
    const BOOL created = CreateProcessW(executable.c_str(), mutableCommand.data(), nullptr, nullptr, TRUE,
        CREATE_NO_WINDOW, nullptr, workingDirectory.c_str(), &startup, &process);
    // Our copy of the write end must go, otherwise the pipe never reports EOF.
    CloseHandle(writeEnd);
    if (!created) {
        CloseHandle(readEnd);
        return {};
    }

    const std::string output = Drain(readEnd, process.hProcess, timeoutMs);
    DWORD exitCode = 1;
    GetExitCodeProcess(process.hProcess, &exitCode);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    CloseHandle(readEnd);
    if (exitCode != 0) {
        diag::Log("engine-cli", "command failed exit=" + std::to_string(exitCode) +
            " args=" + arguments + " output=" + output);
        return {};
    }
    return output;
}

std::string PostJsonOverHttp(const std::wstring& url, const std::string& body,
    const std::string& authorization, unsigned timeoutMs) {
    wchar_t host[256]{};
    wchar_t path[4096]{};
    URL_COMPONENTS parts{};
    parts.dwStructSize = sizeof(parts);
    parts.lpszHostName = host;
    parts.dwHostNameLength = 256;
    parts.lpszUrlPath = path;
    parts.dwUrlPathLength = 4096;
    if (!WinHttpCrackUrl(url.c_str(), 0, 0, &parts)) return {};

    HINTERNET session = WinHttpOpen(L"Nova/1.1", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
        WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session) return {};
    WinHttpSetTimeouts(session, static_cast<int>(timeoutMs), static_cast<int>(timeoutMs),
        static_cast<int>(timeoutMs), static_cast<int>(timeoutMs));

    HINTERNET connection = WinHttpConnect(session, std::wstring(host, parts.dwHostNameLength).c_str(),
        parts.nPort, 0);
    if (!connection) {
        WinHttpCloseHandle(session);
        return {};
    }
    const DWORD flags = parts.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0;
    HINTERNET request = WinHttpOpenRequest(connection, L"POST",
        std::wstring(path, parts.dwUrlPathLength).c_str(), nullptr, WINHTTP_NO_REFERER,
        WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
    if (!request) {
        WinHttpCloseHandle(connection);
        WinHttpCloseHandle(session);
        return {};
    }

    std::wstring headers = L"Content-Type: application/json; charset=utf-8\r\n";
    if (!authorization.empty()) headers += lume::text::Wide("Authorization: " + authorization + "\r\n");
    std::string response;
    const BOOL sent = WinHttpSendRequest(request, headers.c_str(), static_cast<DWORD>(-1),
        const_cast<char*>(body.data()), static_cast<DWORD>(body.size()),
        static_cast<DWORD>(body.size()), 0);
    if (sent && WinHttpReceiveResponse(request, nullptr)) {
        for (;;) {
            DWORD available = 0;
            if (!WinHttpQueryDataAvailable(request, &available) || available == 0) break;
            std::string chunk(available, '\0');
            DWORD read = 0;
            if (!WinHttpReadData(request, chunk.data(), available, &read) || read == 0) break;
            chunk.resize(read);
            response += chunk;
            if (response.size() > 4 * 1024 * 1024) break;
        }
    }
    WinHttpCloseHandle(request);
    WinHttpCloseHandle(connection);
    WinHttpCloseHandle(session);
    return response;
}

bool HttpGetToFile(const std::wstring& url, const std::wstring& path, unsigned timeoutMs,
    const std::function<void(int)>& onProgress) {
    if (url.empty() || path.empty()) return false;
    wchar_t host[256]{};
    wchar_t urlPath[4096]{};
    URL_COMPONENTS parts{};
    parts.dwStructSize = sizeof(parts);
    parts.lpszHostName = host;
    parts.dwHostNameLength = 256;
    parts.lpszUrlPath = urlPath;
    parts.dwUrlPathLength = 4096;
    if (!WinHttpCrackUrl(url.c_str(), 0, 0, &parts)) return false;

    HINTERNET session = WinHttpOpen(L"Nova/1.1", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
        WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session) return false;
    WinHttpSetTimeouts(session, static_cast<int>(timeoutMs), static_cast<int>(timeoutMs),
        static_cast<int>(timeoutMs), static_cast<int>(timeoutMs));
    HINTERNET connection = WinHttpConnect(session,
        std::wstring(host, parts.dwHostNameLength).c_str(), parts.nPort, 0);
    if (!connection) {
        WinHttpCloseHandle(session);
        return false;
    }
    const DWORD flags = parts.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0;
    HINTERNET request = WinHttpOpenRequest(connection, L"GET",
        std::wstring(urlPath, parts.dwUrlPathLength).c_str(), nullptr, WINHTTP_NO_REFERER,
        WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
    if (!request) {
        WinHttpCloseHandle(connection);
        WinHttpCloseHandle(session);
        return false;
    }
    // GitHub's CDN answers 302 to its own host; follow it transparently.
    DWORD redirect = WINHTTP_OPTION_REDIRECT_POLICY_ALWAYS;
    WinHttpSetOption(request, WINHTTP_OPTION_REDIRECT_POLICY, &redirect, sizeof(redirect));

    bool ok = false;
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    if (file && WinHttpSendRequest(request, WINHTTP_NO_ADDITIONAL_HEADERS, 0,
            WINHTTP_NO_REQUEST_DATA, 0, 0, 0) && WinHttpReceiveResponse(request, nullptr)) {
        DWORD status = 0;
        DWORD size = sizeof(status);
        WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
            WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX);
        if (status >= 200 && status < 300) {
            // Content-Length may be absent when the CDN uses chunked encoding;
            // -1 tells the UI to show an indeterminate bar instead of a fake %.
            unsigned long long total = 0;
            {
                wchar_t length_header[64]{};
                DWORD length_size = sizeof(length_header);
                if (WinHttpQueryHeaders(request, WINHTTP_QUERY_CONTENT_LENGTH,
                        WINHTTP_HEADER_NAME_BY_INDEX, length_header, &length_size,
                        WINHTTP_NO_HEADER_INDEX))
                    total = _wcstoui64(length_header, nullptr, 10);
            }
            if (onProgress) onProgress(total ? 0 : -1);
            size_t written = 0;
            for (;;) {
                DWORD available = 0;
                if (!WinHttpQueryDataAvailable(request, &available) || available == 0) break;
                std::string chunk(available, '\0');
                DWORD read = 0;
                if (!WinHttpReadData(request, chunk.data(), available, &read) || read == 0) break;
                file.write(chunk.data(), static_cast<std::streamsize>(read));
                written += read;
                if (onProgress && total)
                    onProgress(static_cast<int>(written * 100 / total));
                if (written > 16 * 1024 * 1024) break;
            }
            ok = written > 0;
        }
    }
    file.close();
    WinHttpCloseHandle(request);
    WinHttpCloseHandle(connection);
    WinHttpCloseHandle(session);
    if (!ok) DeleteFileW(path.c_str());
    return ok;
}

std::string QuoteWindowsArgument(const std::string& argument) {    std::string quoted = "\"";
    size_t backslashes = 0;
    for (const char c : argument) {
        if (c == '\\') { backslashes++; quoted.push_back(c); continue; }
        if (c == '"') {
            quoted.append(backslashes + 1, '\\');
            quoted.push_back('"');
            backslashes = 0;
            continue;
        }
        backslashes = 0;
        quoted.push_back(c);
    }
    quoted.append(backslashes, '\\');
    quoted.push_back('"');
    return quoted;
}

void RunWindhawkCliDetached(std::string arguments) {
    std::thread([arguments]() { RunWindhawkCli(arguments, 600000); }).detach();
}

std::string RunWindhawkMcp(const std::string& script, unsigned timeoutMs) {
    const std::wstring executable = WindhawkCliPath();
    if (executable.empty()) return {};
    if (GetFileAttributesW(executable.c_str()) == INVALID_FILE_ATTRIBUTES) return {};

    SECURITY_ATTRIBUTES attributes{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
    HANDLE childStdout = INVALID_HANDLE_VALUE, stdoutWrite = INVALID_HANDLE_VALUE;
    HANDLE childStdin = INVALID_HANDLE_VALUE, stdinRead = INVALID_HANDLE_VALUE;
    if (!CreatePipe(&childStdout, &stdoutWrite, &attributes, 0)) return {};
    if (!CreatePipe(&stdinRead, &childStdin, &attributes, 0)) {
        CloseHandle(childStdout);
        CloseHandle(stdoutWrite);
        return {};
    }
    SetHandleInformation(childStdout, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(childStdin, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdInput = stdinRead;
    startup.hStdOutput = stdoutWrite;
    startup.hStdError = stdoutWrite;

    std::wstring command = L"\"" + executable + L"\" mcp serve";
    std::vector<wchar_t> mutableCommand(command.begin(), command.end());
    mutableCommand.push_back(L'\0');
    std::wstring workingDirectory = executable;
    if (const auto slash = workingDirectory.find_last_of(L'\\'); slash != std::wstring::npos)
        workingDirectory.resize(slash);

    PROCESS_INFORMATION process{};
    const BOOL created = CreateProcessW(executable.c_str(), mutableCommand.data(), nullptr, nullptr, TRUE,
        CREATE_NO_WINDOW, nullptr, workingDirectory.c_str(), &startup, &process);
    CloseHandle(stdoutWrite);
    CloseHandle(stdinRead);
    if (!created) {
        CloseHandle(childStdout);
        CloseHandle(childStdin);
        return {};
    }

    // The whole conversation is written up front; the server answers in order.
    size_t offset = 0;
    while (offset < script.size()) {
        DWORD written = 0;
        const DWORD chunk = static_cast<DWORD>(script.size() - offset);
        if (!WriteFile(childStdin, script.data() + offset, chunk, &written, nullptr) || written == 0) break;
        offset += written;
    }
    // Closing stdin would end the server, so keep the handle open and read on a budget.
    std::string output;
    const ULONGLONG deadline = GetTickCount64() + timeoutMs;
    ULONGLONG lastByte = GetTickCount64();
    for (;;) {
        DWORD available = 0;
        if (PeekNamedPipe(childStdout, nullptr, 0, nullptr, &available, nullptr) && available > 0) {
            char buffer[8192];
            DWORD got = 0;
            const DWORD request = available < sizeof(buffer) ? available : static_cast<DWORD>(sizeof(buffer));
            if (ReadFile(childStdout, buffer, request, &got, nullptr) && got > 0) {
                output.append(buffer, got);
                lastByte = GetTickCount64();
                continue;
            }
        }
        // tools/list streams in; the last message is only usable once the socket
        // goes quiet, so wait for a short gap instead of cutting mid-object.
        if (output.find("\"id\":2") != std::string::npos &&
            GetTickCount64() - lastByte > 400) break;
        if (WaitForSingleObject(process.hProcess, 40) == WAIT_OBJECT_0) break;
        if (GetTickCount64() >= deadline) break;
    }
    TerminateProcess(process.hProcess, 0);
    WaitForSingleObject(process.hProcess, 500);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    CloseHandle(childStdout);
    CloseHandle(childStdin);
    return output;
}

namespace {

// 服务在 SCM 里的名字必须留 "Windhawk"：windhawk.exe 的 service.cpp 是按这个名字
// 反查自己的（tray/UI 用它判断服务在不在），改成别的名字后内核自己都找不到服务，
// 会不停弹「Windhawk error：指定的服务未安装」。对外露出的是显示名，那部分已经
// 改成 Nova Engine。引擎侧的数据路径、注册表键都独立于这个名字。
constexpr wchar_t kEngineService[] = L"Windhawk";

bool WaitForServiceState(SC_HANDLE service, DWORD wanted, unsigned timeoutMs) {
    const ULONGLONG deadline = GetTickCount64() + timeoutMs;
    for (;;) {
        SERVICE_STATUS_PROCESS status{};
        DWORD needed = 0;
        if (!QueryServiceStatusEx(service, SC_STATUS_PROCESS_INFO,
                reinterpret_cast<LPBYTE>(&status), sizeof(status), &needed)) return false;
        if (status.dwCurrentState == wanted) return true;
        // 中间态（正在启动/正在停止）继续等，终态不合预期就放弃。
        if (status.dwCurrentState != SERVICE_START_PENDING &&
            status.dwCurrentState != SERVICE_STOP_PENDING &&
            status.dwCurrentState != wanted) return false;
        if (GetTickCount64() >= deadline) return false;
        Sleep(120);
    }
}

}  // namespace

// 内核默认会把 windhawk.dll 注入到每一个新进程，包括 Nova 自己：模块的设计前提
// 是跑在目标程序里，进了 shell 进程就会在启动阶段直接访问空指针，日志一行都留不下。
// 所以每次拉起内核前，把 shell 的可执行名补进每个模块的自定义排除表。
namespace {

std::wstring ShellExecutableName() {
    std::vector<wchar_t> buffer(MAX_PATH);
    for (;;) {
        const DWORD length = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
        if (length == 0) return {};
        if (length < buffer.size()) {
            const std::wstring path(buffer.data(), length);
            const auto slash = path.find_last_of(L'\\');
            return slash == std::wstring::npos ? path : path.substr(slash + 1);
        }
        buffer.resize(buffer.size() * 2);
    }
}

// windhawk.ini 的 [Storage] RegistryKey 决定模块记录放在哪；读不到就用默认值。
// 这份 ini 和 windhawk-cli.exe 同在 engine 子目录，不在主程序目录；RegistryKey
// 的值还可能带 HKLM\ / HKEY_LOCAL_MACHINE\ 前缀，而 RegOpenKeyExW 的第二参数
// 只能是相对于已传入 HKEY 的子键路径，两种写法都必须先规整。
std::wstring ModsRegistryPath() {
    const std::wstring ini = ModuleDirectory() + L"\\engine\\windhawk.ini";
    std::ifstream stream(ini, std::ios::binary);
    std::string line;
    if (stream) {
        while (std::getline(stream, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.rfind("RegistryKey=", 0) == 0) {
                std::string value = line.substr(12);
                while (!value.empty() && (value.front() == ' ' || value.front() == '\t')) value.erase(value.begin());
                while (!value.empty() && (value.back() == ' ' || value.back() == '\t')) value.pop_back();
                std::wstring wide;
                wide.reserve(value.size());
                for (const char c : value) wide.push_back(static_cast<wchar_t>(static_cast<unsigned char>(c)));
                for (const wchar_t* prefix : {L"HKEY_LOCAL_MACHINE\\", L"HKLM\\"}) {
                    const size_t prefixLength = wcslen(prefix);
                    if (wide.size() >= prefixLength &&
                        CompareStringOrdinal(wide.data(), static_cast<int>(prefixLength),
                            prefix, static_cast<int>(prefixLength), TRUE) == CSTR_EQUAL) {
                        wide.erase(0, prefixLength);
                        break;
                    }
                }
                if (wide.empty()) break;
                return wide + L"\\Engine\\Mods";
            }
        }
    }
    return L"SOFTWARE\\NovaEngine\\Engine\\Mods";
}

std::vector<std::wstring> Split(const std::wstring& value) {
    std::vector<std::wstring> parts;
    std::wstring current;
    for (const wchar_t c : value) {
        if (c == L'|') { if (!current.empty()) parts.push_back(current); current.clear(); }
        else current.push_back(c);
    }
    if (!current.empty()) parts.push_back(current);
    return parts;
}

bool Contains(const std::vector<std::wstring>& parts, const std::wstring& name) {
    for (const auto& part : parts)
        if (CompareStringOrdinal(part.c_str(), -1, name.c_str(), -1, TRUE) == CSTR_EQUAL) return true;
    return false;
}

bool IsWritable(HKEY root, const std::wstring& path) {
    HKEY key = nullptr;
    if (RegOpenKeyExW(root, path.c_str(), 0, KEY_READ | KEY_WRITE, &key) != ERROR_SUCCESS) return false;
    RegCloseKey(key);
    return true;
}

}  // namespace

int EnsureShellExcludedFromInjection() {
    const std::wstring shell = ShellExecutableName();
    if (shell.empty()) return 0;
    // 旧名字也一并排掉：改名前后装过的模块记录都还在。
    std::vector<std::wstring> wanted{shell, L"LumeShell.exe", L"Nova.exe"};
    const std::wstring root = ModsRegistryPath();
    if (!IsWritable(HKEY_LOCAL_MACHINE, root)) return 0;
    HKEY mods = nullptr;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, root.c_str(), 0, KEY_READ | KEY_WRITE, &mods) != ERROR_SUCCESS)
        return 0;
    int changed = 0;
    for (DWORD index = 0;; ++index) {
        wchar_t name[512]{};
        DWORD length = 512;
        if (RegEnumKeyExW(mods, index, name, &length, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) break;
        HKEY mod = nullptr;
        if (RegOpenKeyExW(mods, name, 0, KEY_READ | KEY_WRITE, &mod) != ERROR_SUCCESS) continue;
        DWORD bytes = 0;
        DWORD type = 0;
        std::wstring current;
        // 先取长度再读，避免用户已有的排除表超过栈缓冲区时被清空。
        if (RegQueryValueExW(mod, L"ExcludeCustom", nullptr, &type, nullptr, &bytes) == ERROR_SUCCESS &&
            (type == REG_SZ || type == REG_EXPAND_SZ) && bytes >= sizeof(wchar_t)) {
            std::vector<wchar_t> data(bytes / sizeof(wchar_t) + 1, L'\0');
            if (RegQueryValueExW(mod, L"ExcludeCustom", nullptr, &type, reinterpret_cast<LPBYTE>(data.data()), &bytes) == ERROR_SUCCESS)
                current.assign(data.data(), bytes / sizeof(wchar_t));
        }
        while (!current.empty() && current.back() == L'\0') current.pop_back();
        auto parts = Split(current);
        bool touched = false;
        for (const auto& candidate : wanted) {
            if (candidate.empty() || Contains(parts, candidate)) continue;
            parts.push_back(candidate);
            touched = true;
        }
        if (touched) {
            std::wstring joined;
            for (const auto& part : parts) {
                if (!joined.empty()) joined.push_back(L'|');
                joined += part;
            }
            if (RegSetValueExW(mod, L"ExcludeCustom", 0, REG_SZ, reinterpret_cast<const BYTE*>(joined.c_str()),
                    static_cast<DWORD>((joined.size() + 1) * sizeof(wchar_t))) == ERROR_SUCCESS)
                ++changed;
        }
        RegCloseKey(mod);
    }
    RegCloseKey(mods);
    return changed;
}

namespace {

bool EqualsIgnoreCase(const std::string& left, const std::string& right) {
    if (left.size() != right.size()) return false;
    for (size_t i = 0; i < left.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(left[i])) !=
            std::tolower(static_cast<unsigned char>(right[i]))) return false;
    }
    return true;
}

// CLI 的逗号分隔列表输出（如 engine.exclude）统一在这里切开。
std::vector<std::string> SplitCsv(std::string value) {
    std::vector<std::string> parts;
    size_t begin = 0;
    while (begin <= value.size()) {
        const size_t comma = value.find(',', begin);
        const std::string part = value.substr(begin, comma == std::string::npos
            ? std::string::npos : comma - begin);
        size_t first = part.find_first_not_of(" \t\r\n");
        if (first != std::string::npos) {
            const size_t last = part.find_last_not_of(" \t\r\n");
            const std::string item = part.substr(first, last - first + 1);
            if (!item.empty() && item != "<empty list>") parts.push_back(item);
        }
        if (comma == std::string::npos) break;
        begin = comma + 1;
    }
    return parts;
}

}  // namespace

// 引擎的全局进程排除表 engine.exclude 对所有模块生效（包括以后新装的），比逐
// 模块的 ExcludeCustom 更稳：后者要直写 HKLM，标准 UAC 下的中完整性进程会失败。
// CLI 经 SYSTEM 服务落盘；返回的 0 mods 只表示本轮没有新增逐模块排除项。
bool EnsureGlobalEngineExclusion() {
    const std::string shell = lume::text::Utf8(ShellExecutableName());
    if (shell.empty()) return false;
    std::string current = RunWindhawkCli("app settings get engine.exclude", 8000);
    for (int attempt = 0; attempt < 20 && current.empty(); ++attempt) {
        // SCM reports RUNNING before the engine RPC endpoint and its settings
        // backend are ready. Keep startup ordered: exclusions must be confirmed
        // before Nova creates WebView2 or any other injectable child process.
        if (attempt) Sleep(150);
        current = RunWindhawkCli("app settings get engine.exclude", 8000);
    }
    if (current.empty()) return false;
    auto parts = SplitCsv(current);

    // Nova 本体和它的 WebView2 进程都不能被通用模块注入；旧名字保留兼容。
    bool changed = false;
    for (const char* required : {"LumeShell.exe", "Nova.exe", "msedgewebview2.exe"}) {
        bool found = false;
        for (const auto& part : parts)
            if (EqualsIgnoreCase(part, required)) { found = true; break; }
        if (!found) {
            parts.emplace_back(required);
            changed = true;
        }
    }
    if (!changed) return true;
    std::string joined;
    for (size_t i = 0; i < parts.size(); ++i) {
        if (i) joined += ", ";
        joined += parts[i];
    }
    const std::string arguments = "app settings set engine.exclude " +
        QuoteWindowsArgument(joined) + " --yes --confirm-app-restart";
    if (RunWindhawkCli(arguments, 20000).empty()) return false;
    const std::string verified = RunWindhawkCli("app settings get engine.exclude", 8000);
    for (const char* required : {"LumeShell.exe", "Nova.exe", "msedgewebview2.exe"}) {
        bool found = false;
        for (const auto& part : SplitCsv(verified))
            if (EqualsIgnoreCase(part, required)) { found = true; break; }
        if (!found) return false;
    }
    return true;
}

namespace {

// 读进程命令行（Win8.1+ 的 ProcessCommandLineInformation，PROCESS_QUERY_LIMITED_INFORMATION
// 就够）。读不到返回空串。用它区分 windhawk.exe 的三种角色：-service（服务宿主）、
// -tool-mod（工具助手）、无参（用户手动拉起的 UI）——只允许结束 -tool-mod。
// 注意该信息类的约定：ProcessInformationLength 传的是调用方字符串缓冲的字节数
// （UNICODE_STRING.MaximumLength），不是结构体大小；传错会返回 STATUS_INFO_LENGTH_MISMATCH。
std::wstring ProcessCommandLine(HANDLE process) {
    using NtQueryInformationProcessFn = LONG (NTAPI*)(HANDLE, ULONG, PVOID, ULONG, PULONG);
    static const auto query = reinterpret_cast<NtQueryInformationProcessFn>(
        GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQueryInformationProcess"));
    if (!query) return {};
    constexpr ULONG kProcessCommandLineInformation = 60;
    wchar_t buffer[32000]{};
    struct { USHORT Length; USHORT MaximumLength; PWSTR Buffer; } info{};
    info.Buffer = buffer;
    info.MaximumLength = static_cast<USHORT>(sizeof(buffer));
    ULONG returned = 0;
    if (query(process, kProcessCommandLineInformation, &info,
            static_cast<ULONG>(info.MaximumLength), &returned) < 0) return {};
    if (info.Length == 0 || info.Buffer == nullptr) return {};
    return std::wstring(info.Buffer, info.Length / sizeof(wchar_t));
}

bool CommandLineHasFlag(const std::wstring& commandLine, const wchar_t* flag) {
    // 命令行是 "path\windhawk.exe" -service ...，按 token 边界找，避免 -servicex 误命中。
    const std::wstring needle = std::wstring(L" ") + flag;
    const std::wstring padded = L" " + commandLine + L" ";
    for (size_t pos = padded.find(needle); pos != std::wstring::npos;
         pos = padded.find(needle, pos + 1)) {
        const wchar_t next = padded[pos + needle.size()];
        if (next == L' ' || next == L'"') return true;
    }
    return false;
}

// 判断一个进程是不是本引擎里“可以强杀”的那类：
//   windhawk-mod.exe  → 引擎助手，杀；
//   windhawk.exe      且命令行含 -tool-mod → 工具助手，杀；
//   windhawk.exe      含 -service → 服务宿主，交给 SCM 优雅停止，这里不强杀
//                     （强杀会让 SCM 状态与实际进程不一致）；
//   windhawk.exe      无参（用户手动开的 UI）或命令行读不到 → 不动；
//   windhawk-ui.exe 等其他 windhawk-* → UI/无关二进制，不动。
bool IsEngineProcessToStop(const std::wstring& name, const std::wstring& commandLine) {
    if (name == L"windhawk-mod.exe") return true;
    if (name == L"windhawk.exe") {
        if (commandLine.empty()) return false;  // 读不到就别冒险，宁可留给下次
        return CommandLineHasFlag(commandLine, L"-tool-mod");
    }
    return false;
}

}  // namespace

// 工具型 mod（-tool-mod）是 windhawk.exe 拉起的独立长驻进程，不属于 Windows
// 服务；只停服务它们会继续活着，关闭 Nova 后任务栏和桌面效果还在跑。
// 只碰本引擎目录（<module>\engine\）下的 windhawk-mod.exe 与 windhawk.exe(-service/
// -tool-mod)；用户手动拉起的 UI（无参 windhawk.exe / windhawk-ui.exe）和别的安装
// 一律不碰。服务宿主本身交给 SCM 停，这里不强杀。
void StopEngineProcesses() {
    const std::wstring directory = ModuleDirectory();
    if (directory.empty()) return;
    const std::wstring prefix = directory + L"\\engine\\";
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) return;
    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    if (Process32FirstW(snapshot, &entry)) {
        do {
            if (entry.th32ProcessID == GetCurrentProcessId()) continue;
            std::wstring name(entry.szExeFile);
            std::transform(name.begin(), name.end(), name.begin(), ::towlower);
            if (name != L"windhawk.exe" && name != L"windhawk-mod.exe") continue;
            HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_TERMINATE,
                FALSE, entry.th32ProcessID);
            if (!process) continue;
            std::wstring path(32768, L'\0');
            DWORD length = static_cast<DWORD>(path.size());
            if (QueryFullProcessImageNameW(process, 0, path.data(), &length)) {
                path.resize(length);
                if (path.size() > prefix.size() &&
                    CompareStringOrdinal(path.data(), static_cast<int>(prefix.size()),
                        prefix.data(), static_cast<int>(prefix.size()), TRUE) == CSTR_EQUAL) {
                    if (IsEngineProcessToStop(name, ProcessCommandLine(process)))
                        TerminateProcess(process, 0);
                }
            }
            CloseHandle(process);
        } while (Process32NextW(snapshot, &entry));
    }
    CloseHandle(snapshot);
}

void SuppressEngineInUseDialog() {
    std::thread([] {
        const std::wstring directory = ModuleDirectory();
        if (directory.empty()) return;
        std::wstring prefix = directory + L"\\";
        for (;;) {
            Sleep(2000);
            EnumWindows([](HWND window, LPARAM parameter) -> BOOL {
                if (!IsWindowVisible(window)) return TRUE;
                wchar_t title[256]{};
                GetWindowTextW(window, title, 256);
                const bool inUse = wcsstr(title, L"模组任务使用中") != nullptr;
                const bool tweaker = wcsstr(title, L"Explorer TreeItem Tweaker") != nullptr;
                if (!inUse && !tweaker) return TRUE;
                // 这个 mod 的“建议重启 Explorer”提示没有实际操作价值，直接当 Cancel 关掉。
                if (tweaker) { PostMessageW(window, WM_CLOSE, 0, 0); return TRUE; }
                DWORD pid = 0;
                GetWindowThreadProcessId(window, &pid);
                HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
                if (!process) return TRUE;
                std::wstring path(32768, L'\0');
                DWORD length = static_cast<DWORD>(path.size());
                if (QueryFullProcessImageNameW(process, 0, path.data(), &length)) {
                    path.resize(length);
                    const auto& root = *reinterpret_cast<const std::wstring*>(parameter);
                    if (path.size() > root.size() &&
                        CompareStringOrdinal(path.data(), static_cast<int>(root.size()),
                            root.data(), static_cast<int>(root.size()), TRUE) == CSTR_EQUAL)
                        PostMessageW(window, WM_CLOSE, 0, 0);
                }
                CloseHandle(process);
                return TRUE;
            }, reinterpret_cast<LPARAM>(&prefix));
        }
    }).detach();
}

namespace {

// 便携包（解压即用）没有安装程序，服务注册这一步必须在首次运行时自己补上。
// 只有提权进程能写 SCM 和 HKLM，而主进程必须保持未提权（提权后 WebView2 的
// CreateCoreWebView2Controller 会返回 0x80080005 直接黑屏），所以这里走
// 「主进程探测 -> runas 拉起自己的静默安装分支 -> 装完退出 -> 主进程继续」。
constexpr wchar_t kServiceInstallSwitch[] = L"--engine-service-install";

bool IsServiceInstallInvocation() {
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv) return false;
    bool found = false;
    for (int i = 1; i < argc; ++i) {
        if (CompareStringOrdinal(argv[i], -1, kServiceInstallSwitch, -1, TRUE) == CSTR_EQUAL) {
            found = true;
            break;
        }
    }
    LocalFree(argv);
    return found;
}

std::wstring ExpectedServiceBinaryPath() {
    const std::wstring directory = ModuleDirectory();
    if (directory.empty()) return {};
    return L"\"" + directory + L"\\engine\\windhawk.exe\" -service";
}

// 服务存在、且 ImagePath 正好指向本目录的引擎，才算“这边已经装好了”。
// 便携包被挪到别的盘/别的目录时这里会返回 false，于是重新校准一次。
bool EngineServicePointsHere() {
    const std::wstring expected = ExpectedServiceBinaryPath();
    if (expected.empty()) return false;
    const SC_HANDLE manager = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
    if (!manager) return false;
    bool matches = false;
    const SC_HANDLE service = OpenServiceW(manager, kEngineService, SERVICE_QUERY_CONFIG);
    if (service) {
        DWORD needed = 0;
        QueryServiceConfigW(service, nullptr, 0, &needed);
        if (needed) {
            std::vector<BYTE> buffer(needed);
            auto* config = reinterpret_cast<QUERY_SERVICE_CONFIGW*>(buffer.data());
            if (QueryServiceConfigW(service, config, needed, &needed) && config->lpBinaryPathName) {
                matches = CompareStringOrdinal(config->lpBinaryPathName, -1, expected.c_str(), -1, TRUE) == CSTR_EQUAL;
            }
        }
        CloseServiceHandle(service);
    }
    CloseServiceHandle(manager);
    return matches;
}

// 提权分支：创建/重指服务，按需启动，配置崩溃重启，并隐藏内核自带的托盘图标。
int InstallEngineServiceElevated() {
    const std::wstring directory = ModuleDirectory();
    if (directory.empty()) return 2;
    const std::wstring binaryPath = ExpectedServiceBinaryPath();
    const std::wstring engineExecutable = directory + L"\\engine\\windhawk.exe";
    if (GetFileAttributesW(engineExecutable.c_str()) == INVALID_FILE_ATTRIBUTES) {
        diag::Log("app", "engine service install aborted: engine payload missing");
        return 3;
    }
    const SC_HANDLE manager = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT | SC_MANAGER_CREATE_SERVICE);
    if (!manager) {
        diag::Log("app", "engine service install aborted: SCM open failed");
        return 4;
    }
    int code = 0;
    SC_HANDLE service = OpenServiceW(manager, kEngineService,
        SERVICE_CHANGE_CONFIG | SERVICE_QUERY_CONFIG | SERVICE_STOP);
    if (service) {
        if (!ChangeServiceConfigW(service, SERVICE_NO_CHANGE, SERVICE_DEMAND_START, SERVICE_NO_CHANGE,
                binaryPath.c_str(), nullptr, nullptr, nullptr, nullptr, nullptr, L"Nova Engine")) {
            diag::Log("app", "engine service repoint failed");
            code = 5;
        }
        CloseServiceHandle(service);
    } else {
        service = CreateServiceW(manager, kEngineService, L"Nova Engine",
            SERVICE_CHANGE_CONFIG | SERVICE_QUERY_CONFIG | SERVICE_STOP,
            SERVICE_WIN32_OWN_PROCESS, SERVICE_DEMAND_START, SERVICE_ERROR_NORMAL,
            binaryPath.c_str(), nullptr, nullptr, nullptr, nullptr, nullptr);
        if (!service) {
            diag::Log("app", "engine service create failed");
            code = 6;
        } else {
            CloseServiceHandle(service);
        }
    }
    CloseServiceHandle(manager);
    if (code) return code;
    const SC_HANDLE failureManager = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
    if (failureManager) {
        const SC_HANDLE failureService = OpenServiceW(failureManager, kEngineService, SERVICE_CHANGE_CONFIG);
        if (failureService) {
            // 崩溃后 1s / 5s / 10s 重启，失败计数一天后清零。
            SC_ACTION actions[3] = {{SC_ACTION_RESTART, 1000}, {SC_ACTION_RESTART, 5000}, {SC_ACTION_RESTART, 10000}};
            SERVICE_FAILURE_ACTIONSW failure{};
            failure.dwResetPeriod = 86400;
            failure.cActions = 3;
            failure.lpsaActions = actions;
            ChangeServiceConfig2W(failureService, SERVICE_CONFIG_FAILURE_ACTIONS, &failure);
            CloseServiceHandle(failureService);
        }
        CloseServiceHandle(failureManager);
    }
    // Portable=0 时应用设置读注册表，托盘只保留 Nova：把内核自己的图标关掉。
    HKEY key = nullptr;
    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\NovaEngine\\Settings", 0, nullptr, 0,
            KEY_SET_VALUE, nullptr, &key, nullptr) == ERROR_SUCCESS) {
        const DWORD one = 1;
        RegSetValueExW(key, L"HideTrayIcon", 0, REG_DWORD, reinterpret_cast<const BYTE*>(&one), sizeof(one));
        RegCloseKey(key);
    }
    diag::Log("app", "engine service registered for " + lume::text::Utf8(directory));
    return 0;
}

bool RelaunchElevatedForServiceInstall() {
    std::wstring executable(32768, L'\0');
    const DWORD length = GetModuleFileNameW(nullptr, executable.data(), static_cast<DWORD>(executable.size()));
    if (!length || length >= executable.size()) return false;
    executable.resize(length);
    SHELLEXECUTEINFOW info{};
    info.cbSize = sizeof(info);
    info.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_FLAG_NO_UI;
    info.lpVerb = L"runas";
    info.lpFile = executable.c_str();
    info.lpParameters = kServiceInstallSwitch;
    info.nShow = SW_HIDE;
    if (!ShellExecuteExW(&info)) {
        diag::Log("app", "engine service install elevation declined");
        return false;
    }
    DWORD exitCode = static_cast<DWORD>(-1);
    if (info.hProcess) {
        WaitForSingleObject(info.hProcess, 120000);
        GetExitCodeProcess(info.hProcess, &exitCode);
        CloseHandle(info.hProcess);
    }
    return exitCode == 0;
}

}  // namespace

int RelaunchIfElevated() {
    // The elevated installer branch must stay elevated; it never shows a window.
    if (IsServiceInstallInvocation()) return -1;
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return -1;
    TOKEN_ELEVATION elevation{};
    DWORD bytes = 0;
    const bool elevated = GetTokenInformation(token, TokenElevation, &elevation,
        sizeof(elevation), &bytes) && elevation.TokenIsElevated != 0;
    CloseHandle(token);
    if (elevated) {
        // WebView2 cannot start a renderer under an elevated token, so the window
        // comes up black. Restarting through explorer does not help on shells that
        // are themselves elevated, and failing the launch is worse than a window the
        // user can close, so this only marks the run for whoever reads the log.
        diag::Log("app", "elevated launch: WebView2 renderers may refuse to start, "
            "the window can stay blank; run Nova as a standard user");
    }
    return -1;
}

int EnsureEngineServiceReady() {
    // 提权分支：什么都不创建，装完服务就带着退出码结束。
    if (IsServiceInstallInvocation()) return InstallEngineServiceElevated();
    if (EngineServicePointsHere()) return -1;
    diag::Log("app", "engine service missing or pointing at another folder; requesting elevation");
    if (RelaunchElevatedForServiceInstall()) {
        diag::Log("app", EngineServicePointsHere() ? "engine service ready for this folder"
                                                   : "engine service still not pointing here");
    }
    return -1;
}

bool SetWindhawkEngineRunning(bool running) {
    const SC_HANDLE manager = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
    if (!manager) return false;
    const SC_HANDLE service = OpenServiceW(manager, kEngineService,
        SERVICE_QUERY_STATUS | SERVICE_START | SERVICE_STOP);
    bool ok = false;
    if (service) {
        SERVICE_STATUS_PROCESS status{};
        DWORD needed = 0;
        if (QueryServiceStatusEx(service, SC_STATUS_PROCESS_INFO,
                reinterpret_cast<LPBYTE>(&status), sizeof(status), &needed)) {
            const bool live = status.dwCurrentState == SERVICE_RUNNING ||
                status.dwCurrentState == SERVICE_START_PENDING ||
                status.dwCurrentState == SERVICE_STOP_PENDING;
            if (running) {
                if (live) ok = true;
                else ok = StartServiceW(service, 0, nullptr) != 0 &&
                    WaitForServiceState(service, SERVICE_RUNNING, 20000);
            }
            else if (!live) ok = true;
            else {
                SERVICE_STATUS ignored{};
                // 停止会连带卸掉注入到各进程里的模块，并结束引擎的辅助进程，
                // 所以要等到 STOPPED 再返回，避免退出时残留。
                ok = ControlService(service, SERVICE_CONTROL_STOP, &ignored) != 0 &&
                    WaitForServiceState(service, SERVICE_STOPPED, 20000);
            }
        }
        CloseServiceHandle(service);
    }
    CloseServiceHandle(manager);
    return ok;
}

namespace {

// 命令行里只要出现 "--engine-watchdog" 就认定是看门狗调用（避免畸形参数被当成
// 普通启动、又拉起一个完整 Nova）。带合法 pid 时返回 true 并写入 parentPid。
bool IsWatchdogInvocation(bool& validPid, DWORD& parentPid) {
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv) return false;
    bool watchdog = false;
    validPid = false;
    for (int i = 1; i < argc; ++i) {
        if (CompareStringOrdinal(argv[i], -1, L"--engine-watchdog", -1, TRUE) == CSTR_EQUAL) {
            watchdog = true;
            if (i + 1 < argc) {
                parentPid = static_cast<DWORD>(_wcstoui64(argv[i + 1], nullptr, 10));
                validPid = parentPid != 0;
            }
            break;
        }
    }
    LocalFree(argv);
    return watchdog;
}

}  // namespace

bool AnotherNovaInstanceOwnsShell() {
    HANDLE singleton = CreateMutexW(nullptr, FALSE, L"Local\\LumeNativeShell1021");
    if (!singleton) return true;  // Fail closed: never stop an engine we cannot attribute.
    const bool owned = GetLastError() == ERROR_ALREADY_EXISTS;
    CloseHandle(singleton);
    return owned;
}

int RunEngineWatchdogIfRequested() {
    bool validPid = false;
    DWORD parentPid = 0;
    if (!IsWatchdogInvocation(validPid, parentPid)) return -1;
    // This branch returns before the normal start-up path sets a log root, so
    // every outcome here used to be invisible: nothing in the log recorded
    // whether the cleanup ran at all, which made "the app is closed but the mods
    // still run" impossible to diagnose. Point at the shell's own folder first.
    if (const auto dataRoot = GetUserDataRootPath(); !dataRoot.empty())
        diag::Initialize(std::filesystem::u8path(dataRoot) / L"Diagnostics");
    // 停服失败才是用户看到的那一幕：模块还挂在 explorer 里。把结果写下来，
    // 以后不必再靠进程列表反推。先停服务（会连带卸载已注入的模块），再扫残留。
    const auto sweep = [](const char* reason) {
        if (AnotherNovaInstanceOwnsShell()) {
            diag::Log("engine-watchdog", std::string(reason) +
                ": another shell owns the engine, left running on purpose");
            return;
        }
        const bool stopped = SetWindhawkEngineRunning(false);
        StopEngineProcesses();
        diag::Log("engine-watchdog", std::string(reason) +
            (stopped ? ": engine service stopped, helpers swept" : ": engine stop FAILED, helpers swept"));
    };
    diag::Log("engine-watchdog", "watching pid " + std::to_string(parentPid) +
        (validPid ? "" : " (invalid pid, nothing to wait for)"));
    // pid 不合法时不做任何收尾，直接退出，免得把仍在运行的 Nova 的服务误停。
    if (!validPid) return 0;
    // 打开父进程句柄；拿到的是进程对象本身，不会被 PID 回收影响。父进程明明还在、
    // 只是暂时拿不到句柄（访问被拒等）时，宁可不动服务直接退出，绝不误停。
    HANDLE parent = nullptr;
    for (int attempt = 0; attempt < 10 && !parent; ++attempt) {
        parent = OpenProcess(SYNCHRONIZE, FALSE, parentPid);
        if (parent) break;
        if (GetLastError() == ERROR_INVALID_PARAMETER) {
            // PID 已经不存在：父进程在我们打开前就没了，直接去收尾。
            sweep("parent already gone");
            return 0;
        }
        Sleep(100);
    }
    if (!parent) return 0;
    WaitForSingleObject(parent, INFINITE);
    CloseHandle(parent);
    // 主程序已经没了。先检查是否有新实例已经接管；有的话绝不能把新内核停掉。
    sweep("parent exited");
    return 0;
}

// 第二个 Nova.exe 和主程序同名，任务管理器「结束任务」、或任何按名字批量结束
// 进程的工具，都会把看门狗一起带走，注入服务就留下来了——这正是「关掉软件后
// 模块还在跑」的那条路。改成同目录下的独立镜像名：目录不变，StopEngineProcesses
// 仍能算出 <安装目录>\engine\；名字不同，就不会被连带清扫。
std::wstring WatchdogImage(const std::wstring& self) {
    const std::wstring directory = ModuleDirectory();
    if (directory.empty()) return {};
    const std::wstring candidate = directory + L"\\engine-watchdog.exe";
    WIN32_FILE_ATTRIBUTE_DATA mine{}, copy{};
    if (!GetFileAttributesExW(self.c_str(), GetFileExInfoStandard, &mine)) return {};
    if (GetFileAttributesExW(candidate.c_str(), GetFileExInfoStandard, &copy) &&
        copy.nFileSizeLow == mine.nFileSizeLow &&
        copy.ftLastWriteTime.dwLowDateTime == mine.ftLastWriteTime.dwLowDateTime &&
        copy.ftLastWriteTime.dwHighDateTime == mine.ftLastWriteTime.dwHighDateTime)
        return candidate;
    // 升级后必须换新，否则看门狗会继续跑旧版本的收尾逻辑。
    if (!CopyFileW(self.c_str(), candidate.c_str(), FALSE)) return {};
    return candidate;
}

void StartEngineWatchdog() {
    wchar_t path[32768]{};
    if (!GetModuleFileNameW(nullptr, path, static_cast<DWORD>(ARRAYSIZE(path)))) return;
    const std::wstring self(path);
    // 复制不出来（只读安装目录等）就退回用自身：同名看门狗总比没有强。
    std::wstring image = WatchdogImage(self);
    if (image.empty()) image = self;
    // 用同一个可执行体拉起分离的看门狗：不引入新依赖，也不需要改部署清单。
    const std::wstring command = L"\"" + image + L"\" --engine-watchdog " +
        std::to_wstring(GetCurrentProcessId());
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    // 关掉外层 job 或「结束任务」会连带收掉子进程，看门狗往往还没来得及停服就
    // 一起没了。先试着脱离 job 启动；外层 job 不允许脱离时 CreateProcess 会失败，
    // 那就退回普通子进程，至少保留原有能力，绝不因为这一步把启动搞挂。
    DWORD failure = ERROR_SUCCESS;
    for (const DWORD flags : {CREATE_NO_WINDOW | CREATE_BREAKAWAY_FROM_JOB, CREATE_NO_WINDOW}) {
        std::vector<wchar_t> line(command.begin(), command.end());
        line.push_back(L'\0');
        if (CreateProcessW(image.c_str(), line.data(), nullptr, nullptr, FALSE, flags,
                nullptr, nullptr, &startup, &process)) {
            const std::string name = lume::text::Utf8(image.substr(image.find_last_of(L'\\') + 1));
            diag::Log("engine-watchdog", "started " + name + " pid=" +
                std::to_string(process.dwProcessId) +
                ((flags & CREATE_BREAKAWAY_FROM_JOB) ? " breakaway=1" : " breakaway=0"));
            CloseHandle(process.hThread);
            CloseHandle(process.hProcess);
            return;
        }
        failure = GetLastError();
    }
    // No watchdog means an abnormal exit would leave the injection service and its
    // mods running, so a failure here is worth a line even though startup goes on.
    diag::Log("engine-watchdog", "could not start, error=" + std::to_string(failure));
}

}  // namespace lume::platform::windows
