// Pure process-name filter for the minimize animation hook.
//
// LumeMinimizeHost64.exe installs WH_CBT and WH_CALLWNDPROCRET with
// targetThread == 0 whenever the animation is desktop wide, so the hook DLL is
// mapped into every GUI process of the desktop, including Chromium helpers such
// as msedgewebview2.exe and Nova itself. Running capture or DWM animation work
// on top of those processes' own message loops breaks their compositor (the
// WebView2 surface went black), so the callbacks must bail out before any of
// the eligibility / start / shown logic runs.
//
// This header is deliberately dependency free (no <windows.h>, no CRT) so the
// matching rules can be unit tested without linking user32 or kernel32.
#pragma once

namespace lume::minimize_animation {

// ASCII-only case folding: every name we compare is ASCII and this keeps the
// result independent from the current locale (unlike towlower).
inline constexpr wchar_t FoldAsciiCase(wchar_t value) {
    return value >= L'A' && value <= L'Z' ? static_cast<wchar_t>(value - L'A' + L'a') : value;
}

inline bool EqualsNoCase(const wchar_t* left, const wchar_t* right) {
    if (!left || !right) return false;
    while (*left && *right) {
        if (FoldAsciiCase(*left) != FoldAsciiCase(*right)) return false;
        ++left;
        ++right;
    }
    return *left == *right;
}

// Returns the file name part of a path or bare name (both '\' and '/' accepted).
inline const wchar_t* FileNamePart(const wchar_t* path) {
    if (!path) return nullptr;
    const wchar_t* base = path;
    for (const wchar_t* cursor = path; *cursor; ++cursor)
        if (*cursor == L'\\' || *cursor == L'/') base = cursor + 1;
    return base;
}

// True for a full module path ("D:\lume\Nova.exe") or a bare name ("nova.exe").
inline bool IsHookExcludedProcessName(const wchar_t* executable) {
    const wchar_t* name = FileNamePart(executable);
    if (!name || !*name) return false;
    static const wchar_t* const kExcluded[] = {
        L"Nova.exe",            // the shell itself
        L"LumeShell.exe",       // shell entry point shipped in release builds
        L"msedgewebview2.exe",  // Chromium helper hosting the Nova UI
    };
    for (const wchar_t* candidate : kExcluded)
        if (EqualsNoCase(name, candidate)) return true;
    return false;
}

}  // namespace lume::minimize_animation
