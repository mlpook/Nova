#pragma once
#include <functional>
#include <string>

namespace lume::platform::windows {
// Absolute path of the windhawk-cli.exe that ships inside the Nova install
// directory (D:\lume\engine\windhawk-cli.exe next to NovaShell.exe).
std::wstring WindhawkCliPath();
// Runs the CLI with a UTF-8 argument line and returns its captured stdout.
// An empty string means: CLI missing, non-zero exit, or the timeout fired.
std::string RunWindhawkCli(const std::string& arguments, unsigned timeoutMs);
// Runs the CLI detached; used for slow operations whose result the page reads
// back through a later status poll (repository download, mod install).
void RunWindhawkCliDetached(std::string arguments);
// Feeds a script to `mcp serve` on stdin and returns whatever it wrote to
// stdout before the time budget ran out. The server never exits on its own, so
// it is terminated once the read window closes.
std::string RunWindhawkMcp(const std::string& script, unsigned timeoutMs);
// The injection engine is a Windows service (NovaEngine) registered with manual
// start, so it only runs while this app runs. Starting waits until the service
// reports running; stopping waits until it has fully stopped, which is also
// when every injected module unloads from the target processes.
// Returns false when the caller lacks the rights to control the service.
bool SetWindhawkEngineRunning(bool running);
// Escapes one argument so CreateProcessW's parser hands the child the exact
// bytes, quotes and trailing backslashes included.
std::string QuoteWindowsArgument(const std::string& argument);
// Posts a JSON body and returns the response body. Empty means the request
// failed (DNS, transport, TLS, non-2xx). Follows the system proxy settings.
std::string PostJsonOverHttp(const std::wstring& url, const std::string& body,
    const std::string& authorization, unsigned timeoutMs);
// GETs a URL and streams it into `path`. Returns false on transport failure or
// non-2xx. `onProgress` receives 0..100 (or -1 when the length is unknown).
bool HttpGetToFile(const std::wstring& url, const std::wstring& path, unsigned timeoutMs,
    const std::function<void(int)>& onProgress = {});
}
