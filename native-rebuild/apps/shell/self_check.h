#pragma once
#include "vendor/nlohmann/json.hpp"
#include <filesystem>
#include <string>
#include <vector>

namespace lume::shell {
// Startup self-check for the problems users ask about most: missing runtime
// libraries (the "msvcp140.dll" error), the wallpaper player and its GPU
// decoding, and what keeps the transparent taskbar from starting. A check
// that cannot tell reports Unknown, never Ok. Read-only; safe off the UI thread.
// Notice covers a state that is fully known and working as designed, but that a
// user will look for and not find (e.g. Windows never auto-hides a top taskbar):
// reporting it as Unknown made a definite answer read like an unfinished check.
enum class CheckStatus { Ok, Notice, Problem, Unknown };
struct SelfCheck {
    std::string id;       // runtime | wallpaper | helpers | gpu-decode | taskbar
    CheckStatus status = CheckStatus::Unknown;
    std::string title;    // Chinese, shown to the user
    std::string detail;   // what was found
    std::string fix;      // what the user can do; empty when Ok
};
std::vector<SelfCheck> RunSelfChecks(const std::filesystem::path& installDirectory,
                                   const nlohmann::json& modules = nlohmann::json::object());
// Combine the environment check with the module's observed effect state. Kept
// separate so a live process can never stand in for confirmed taskbar effects.
void ApplyTaskbarRuntimeState(SelfCheck&, const nlohmann::json& modules);
const char* CheckStatusName(CheckStatus);
nlohmann::json SelfChecksJson(const std::vector<SelfCheck>&);
// Stable text of the problems only, to notify once per distinct set.
std::string SelfCheckSignature(const std::vector<SelfCheck>&);
}  // namespace lume::shell
