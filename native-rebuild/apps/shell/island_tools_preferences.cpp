#include "apps/shell/island_tools_preferences.h"
#include "vendor/nlohmann/json.hpp"

namespace lume::shell {
namespace {
using Json = nlohmann::json;
constexpr std::size_t MaxFileBytes = 1024;
Json Encode(const IslandToolsSettings& value) {
    return {{"clipboardEnabled", value.clipboardEnabled}, {"stashEnabled", value.stashEnabled},
        {"clipboardLimit", value.clipboardLimit}};
}
bool Decode(const Json& value, IslandToolsSettings& out) {
    if (!value.is_object() || value.size() != 3 || !value.contains("clipboardEnabled") ||
        !value["clipboardEnabled"].is_boolean() || !value.contains("stashEnabled") ||
        !value["stashEnabled"].is_boolean() || !value.contains("clipboardLimit") ||
        !value["clipboardLimit"].is_number_integer() || value["clipboardLimit"] < 1 ||
        value["clipboardLimit"] > 1000) return false;
    out = {value["clipboardEnabled"].get<bool>(), value["stashEnabled"].get<bool>(),
        value["clipboardLimit"].get<int>()};
    return true;
}
}
IslandToolsPreferences::IslandToolsPreferences(settings::IFileStore& files, const std::string& islandPath)
    : files_(files), path_(islandPath.empty() ? std::string{} : islandPath + ".tools-settings") { Load(); }
void IslandToolsPreferences::Load() {
    if (path_.empty() || !files_.Exists(path_)) return;
    std::string data;
    if (files_.ReadBounded(path_, MaxFileBytes, data)) {
        const auto value = Json::parse(data, nullptr, false);
        if (value.is_object() && value.size() == 2 && value.contains("version") &&
            value["version"].is_number_integer() && value["version"] == 1 && value.contains("preferences") &&
            Decode(value["preferences"], preferences_)) return;
    }
    error_ = "load";
}
bool IslandToolsPreferences::Commit(const IslandToolsSettings& next) {
    if (next.clipboardLimit < 1 || next.clipboardLimit > 1000) { error_ = "invalid"; return false; }
    if (path_.empty()) { error_ = "save"; return false; }
    const auto temporary = path_ + ".tmp";
    const auto data = Json{{"version", 1}, {"preferences", Encode(next)}}.dump();
    if (files_.Write(temporary, data) && files_.Rename(temporary, path_)) {
        preferences_ = next; error_.clear(); return true;
    }
    files_.Remove(temporary); error_ = "save"; return false;
}
}
