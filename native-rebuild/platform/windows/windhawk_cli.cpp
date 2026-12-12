#include "platform/windows/windhawk_cli.h"

#include "platform/windows/text_util.h"

#include <windows.h>
#include <winhttp.h>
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
    if (exitCode != 0 && output.empty()) return {};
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
                status.dwCurrentState == SERVICE_START_PENDING;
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

}  // namespace lume::platform::windows
