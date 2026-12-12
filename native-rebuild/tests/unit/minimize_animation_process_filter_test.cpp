// Unit coverage for the minimize animation hook process filter.
//
// The WH_CBT / WH_CALLWNDPROCRET hooks are system wide (targetThread == 0), so
// the hook DLL is mapped into Nova, the shell and every Chromium helper. Those
// processes must be skipped before the hook logic runs. The filter below is a
// pure function, so this test needs no hook DLL, no user32 and no window.
#include "platform/windows/minimize_animation/minimize_animation_process_filter.h"
#include <cstdio>

namespace {
int failures = 0;

void Expect(bool condition, const char* what) {
    if (condition) {
        std::printf("ok   %s\n", what);
    } else {
        ++failures;
        std::printf("FAIL %s\n", what);
    }
}

void ExpectExcluded(const wchar_t* name, const char* what) {
    Expect(lume::minimize_animation::IsHookExcludedProcessName(name), what);
}

void ExpectAllowed(const wchar_t* name, const char* what) {
    Expect(!lume::minimize_animation::IsHookExcludedProcessName(name), what);
}
}  // namespace

int main() {
    // The three names the hook must never animate inside.
    ExpectExcluded(L"D:\\lume\\Nova.exe", "full path Nova.exe is excluded");
    ExpectExcluded(L"D:\\lume\\LumeShell.exe", "full path LumeShell.exe is excluded");
    ExpectExcluded(L"D:\\lume\\msedgewebview2.exe", "full path msedgewebview2.exe is excluded");
    ExpectExcluded(L"Nova.exe", "bare Nova.exe is excluded");
    ExpectExcluded(L"LumeShell.exe", "bare LumeShell.exe is excluded");
    ExpectExcluded(L"msedgewebview2.exe", "bare msedgewebview2.exe is excluded");
    const wchar_t* webview = L"C:\\Program Files\\Nova\\msedgewebview2.exe";
    ExpectExcluded(webview, "installed webview helper path is excluded");
    const wchar_t* webviewSub = L"C:\\Program Files\\Nova\\EBWebView\\msedgewebview2.exe";
    ExpectExcluded(webviewSub, "nested webview helper path is excluded");

    // Case insensitivity, including mixed case.
    ExpectExcluded(L"nova.exe", "lower case nova.exe is excluded");
    ExpectExcluded(L"NOVA.EXE", "upper case NOVA.EXE is excluded");
    ExpectExcluded(L"nOvA.eXe", "mixed case nOvA.eXe is excluded");
    ExpectExcluded(L"LUMESHELL.EXE", "upper case LUMESHELL.EXE is excluded");
    ExpectExcluded(L"lumeshell.exe", "lower case lumeshell.exe is excluded");
    ExpectExcluded(L"MSEDGEWEBVIEW2.EXE", "upper case MSEDGEWEBVIEW2.EXE is excluded");
    ExpectExcluded(L"MsEdgeWebView2.Exe", "mixed case MsEdgeWebView2.Exe is excluded");

    // Forward slashes and trailing-directory shapes.
    ExpectExcluded(L"D:/lume/Nova.exe", "forward slash path Nova.exe is excluded");
    ExpectExcluded(L"D:/lume/engine/msedgewebview2.exe", "forward slash webview path is excluded");

    // Ordinary applications keep the animation.
    ExpectAllowed(L"C:\\Windows\\explorer.exe", "explorer.exe is not excluded");
    ExpectAllowed(L"explorer.exe", "bare explorer.exe is not excluded");
    ExpectAllowed(L"C:\\Windows\\System32\\notepad.exe", "notepad.exe is not excluded");
    ExpectAllowed(L"chrome.exe", "chrome.exe is not excluded");
    ExpectAllowed(L"Nova.exe.bak", "Nova.exe.bak is not excluded");
    ExpectAllowed(L"Nova", "Nova without extension is not excluded");
    ExpectAllowed(L"LumeShell.exe.old", "LumeShell.exe.old is not excluded");
    ExpectAllowed(L"lume.exe", "lume.exe is not excluded");
    ExpectAllowed(L"", "empty name is not excluded");
    ExpectAllowed(nullptr, "null name is not excluded");

    if (failures == 0) {
        std::printf("minimize-animation-process-filter: all checks passed\n");
        return 0;
    }
    std::printf("minimize-animation-process-filter: %d failure(s)\n", failures);
    return 1;
}
