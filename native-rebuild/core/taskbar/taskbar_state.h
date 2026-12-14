#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace lume::taskbar {
enum class HideBehavior { AutoHide, FullyHidden };
// Values match the ABE_* screen edges and the shell's own TaskbarLocation DWORD,
// so reading and writing the location never needs a translation table.
enum class Location { Left = 0, Top = 1, Right = 2, Bottom = 3 };
const char* LocationName(Location);
bool ParseLocation(const std::string&, Location&);
struct Preferences {
    bool enabled = false;
    bool transparentTaskbar = true;
    bool autoHideTaskbar = false;
    HideBehavior hideBehavior = HideBehavior::AutoHide;
    // The location is opt-in: Windows keeps owning the screen edge until the
    // user picks one, so a fresh install never moves somebody's taskbar.
    bool customLocation = false;
    Location location = Location::Bottom;
};
inline bool operator==(const Preferences& a, const Preferences& b) {
    return a.enabled == b.enabled && a.transparentTaskbar == b.transparentTaskbar &&
           a.autoHideTaskbar == b.autoHideTaskbar && a.hideBehavior == b.hideBehavior &&
           a.customLocation == b.customLocation && a.location == b.location;
}
enum class Mode { Unknown, Classic, Windows11X64, Windows11Arm64 };
enum class Error {
    None, Load, Save, Busy, Unsupported, MissingPayload, PayloadIntegrity, Conflict,
    Discover, ReadAppearance, ApplyAppearance, ReadAutoHide, ApplyAutoHide,
    CoreStart, CoreExited, CoreStop, Cancelled, Recovery, Watch, SystemEffectsDisabled,
    ReadVisibility, ApplyVisibility, FrameworkInstall, CoreAccessDenied,
    CoreRestartRequired, CoreAttachTimeout, CoreEffectUnconfirmed, CoreFailure,
    ReadLocation, ApplyLocation
};
inline bool RequiresExplicitRetry(Error error) {
    return error == Error::FrameworkInstall || error == Error::CoreAccessDenied ||
           error == Error::CoreRestartRequired || error == Error::CoreAttachTimeout ||
           error == Error::CoreFailure;
}
const char* ErrorName(Error);
const char* ModeName(Mode);
struct Appearance {
    std::uint64_t window = 0;
    std::uint32_t process = 0;
    std::uint64_t processCreated = 0;
    std::uint32_t accent = 0, flags = 0, color = 0, animation = 0;
};
inline bool SameTarget(const Appearance& a, const Appearance& b) {
    return a.window == b.window && a.process == b.process && a.processCreated == b.processCreated;
}
struct Visibility : Appearance {
    std::uint32_t extendedStyle = 0, colorKey = 0, layeredFlags = 0;
    std::uint8_t alpha = 255;
    bool visible = true;
};
// The recovery journal is committed before every first system mutation. Clearing
// ownership is committed only after restoration succeeds, so replay is idempotent.
struct Record {
    Preferences preferences;
    bool ownsAutoHide = false;
    bool originalAutoHide = false;
    // The screen edge is journaled like auto-hide: the first write remembers what
    // the user had, and the edge is only restored once it is confirmed different.
    bool ownsLocation = false;
    Location originalLocation = Location::Bottom;
    bool ownsCore = false;
    std::vector<Appearance> appearances;
    std::vector<Visibility> hiddenTaskbars;
};
inline bool HasRecovery(const Record& record) {
    return record.ownsAutoHide || record.ownsLocation || record.ownsCore ||
           !record.appearances.empty() || !record.hiddenTaskbars.empty();
}
// A live core is not evidence that Explorer's XAML background was found or
// changed. This evidence comes from the verified, current core's status channel.
struct TransparencyStatus {
    std::string effectStatus = "inactive";
    std::string taskbarType = "unknown";
    std::string stage;
    std::int32_t hresult = 0;
    std::uint32_t registeredTaskbars = 0, backgrounds = 0, appliedTaskbars = 0;
};
struct Status {
    Preferences preferences;
    Mode mode = Mode::Unknown;
    Error error = Error::None;
    bool running = false;
    bool pendingRecovery = false;
    std::size_t taskbars = 0;
    // True while user preferences or an auto-hide demand need the worker.
    bool active = false;
    // Hiding is applied independently of transparency, including Dock demand.
    bool hideApplied = false, effectiveAutoHide = false, fullyHidden = false, autoHideDemand = false;
    // A custom edge is applied independently of transparency as well.
    bool locationApplied = false;
    Location location = Location::Bottom;
};
}  // namespace lume::taskbar
