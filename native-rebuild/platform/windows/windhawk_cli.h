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
// Portable-package first run: the folder has no installer, so the injection
// service must be created or repointed to <this folder>\engine\windhawk.exe the
// first time the app starts somewhere new. The check itself needs no rights; a
// mismatch re-launches this executable with --engine-service-install through
// UAC and waits for it, keeping the window process itself non-elevated (an
// elevated shell cannot create its WebView2 controller). Returns -1 when the
// caller should keep starting normally, or the exit code this process must
// terminate with when it is itself the elevated installer branch.
int EnsureEngineServiceReady();
// WebView2 will not bring up a renderer for an elevated window process, so an
// "run as administrator" launch ends in a completely black window. Detect that
// and hand the launch to the shell, which starts this executable again at medium
// integrity. Returns -1 when the caller should keep starting normally (either it
// is not elevated, or the hand-off failed and continuing is still the best
// outcome), or the exit code this process must terminate with.
int RelaunchIfElevated();
// Appends the shell's own executable to every mod's custom exclusion list.
// The engine otherwise injects windhawk.dll into this process as well, and a
// mod that does not expect to run inside the shell takes the whole app down at
// startup (access violation before the first log line). Best effort: returns
// how many mods were changed, 0 when the registry is not writable.
int EnsureShellExcludedFromInjection();
// Adds the shell executable to the engine-wide process exclusion list
// (`engine.exclude`) through windhawk-cli. Unlike the per-mod registry write,
// this goes through the SYSTEM service and therefore works from the
// non-elevated shell; it also covers mods installed later. Call after the
// engine service is running. Returns true when the exclusion is in place.
bool EnsureGlobalEngineExclusion();
// Stops this engine's helper processes left after the service stops: windhawk-mod.exe
// and windhawk.exe running with -service/-tool-mod, but only under <module>\engine\.
// It never touches other installs, the service host (SCM owns that), or a Windhawk UI
// the user launched by hand (argument-less windhawk.exe / windhawk-ui.exe).
void StopEngineProcesses();
// Closes the engine's "mod tasks in use" monitor window. It exists to offer a
// button into the official Windhawk UI, which the Nova shell replaces.
void SuppressEngineInUseDialog();
// When the shell dies abnormally its own shutdown code never runs, leaving the
// injection service and its -tool-mod helpers alive after Nova is gone. Start a
// detached watchdog (same exe, --engine-watchdog <pid>) that waits on the
// parent's process handle and, once it is gone for any reason, stops the service
// and sweeps the helpers. RunEngineWatchdogIfRequested() returns the watchdog's
// exit code, or -1 when this process is a normal launch.
int RunEngineWatchdogIfRequested();
void StartEngineWatchdog();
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
