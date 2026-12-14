#include "core/application_settings/application_settings.h"
#include "core/application_settings/json_codec.h"
#include <algorithm>
#include <array>
#include <charconv>
namespace lume::application_settings {
namespace {
std::optional<std::array<std::uint32_t, 4>> Version(std::string_view text) {
    if (text.empty() || text.size() > 43) return {};
    std::array<std::uint32_t, 4> parts{};
    unsigned count = 0;
    std::size_t start = 0;
    while (start < text.size()) {
        if (count == 4) return {};
        const auto end = text.find('.', start);
        const auto piece = text.substr(start, end == text.npos ? text.size() - start : end - start);
        if (piece.empty() || !std::all_of(piece.begin(), piece.end(), [](char c) { return c >= '0' && c <= '9'; })) return {};
        const auto result = std::from_chars(piece.data(), piece.data() + piece.size(), parts[count++]);
        if (result.ec != std::errc{} || result.ptr != piece.data() + piece.size()) return {};
        if (end == text.npos) break;
        start = end + 1;
        if (start == text.size()) return {};
    }
    if (count < 2) return {};
    return parts;
}
}
std::optional<int> CompareVersions(std::string_view left, std::string_view right) noexcept {
    const auto a = Version(left), b = Version(right);
    if (!a || !b) return {};
    return *a == *b ? 0 : *a < *b ? -1 : 1;
}
bool IsOfficialUpdateUrl(std::string_view url) noexcept {
    constexpr std::string_view prefix = "https://";
    if (url.size() > 4096 || url.substr(0, prefix.size()) != prefix) return false;
    for (const unsigned char c : url) if (c <= 32 || c >= 127 || c == '\\' || c == '#') return false;
    const auto end = url.find('/', prefix.size());
    if (end == url.npos) return false;
    const auto host = url.substr(prefix.size(), end - prefix.size());
    // Nova installers are distributed as GitHub Release assets. Keep the
    // allow-list exact: the upstream hosts must never answer an update again.
    return host == "github.com";
}

// GitHub's /releases/latest payload is not the flat manifest EvaluateManifest
// consumes. Translate it into the same shape so the existing strict checks
// (version, size, sha256, verified URL) still apply untouched. A release is
// only accepted with a NovaSetup-<version>.exe asset and an explicit
// "sha256:<64 hex>" line in the body; anything else fails closed.
std::string GitHubReleaseToManifest(std::string_view body) {
    try {
        const auto release = detail::ParseObject(body);
        const auto tag = release.at("tag_name").get<std::string>();
        // Accept both "1.2.0" and the common "v1.2.0" tag spelling.
        const auto version = (!tag.empty() && tag[0] == 'v') ? tag.substr(1) : tag;
        if (!CompareVersions(version, "0.0")) return {};
        if (!release.contains("assets") || !release["assets"].is_array()) return {};
        const std::string prefix(UpdateAssetPrefix);
        std::string url;
        std::uint64_t size = 0;
        for (const auto& asset : release["assets"]) {
            if (!asset.is_object() || !asset.contains("name") || !asset["name"].is_string()) continue;
            const auto name = asset["name"].get<std::string>();
            if (name.substr(0, prefix.size()) != prefix) continue;
            if (name.substr(prefix.size()) != version + ".exe") continue;
            if (!asset.contains("browser_download_url") || !asset["browser_download_url"].is_string()) continue;
            if (!asset.contains("size") || !asset["size"].is_number_unsigned()) continue;
            url = asset["browser_download_url"].get<std::string>();
            size = asset["size"].get<std::uint64_t>();
            break;
        }
        if (url.empty() || !IsOfficialUpdateUrl(url)) return {};
        std::string notes;
        if (release.contains("body") && release["body"].is_string()) notes = release["body"].get<std::string>();
        std::string checksum;
        const std::string key = "sha256:";
        for (std::size_t at = notes.find(key); at != notes.npos; at = notes.find(key, at + key.size())) {
            auto value = notes.substr(at + key.size());
            value.erase(0, value.find_first_not_of(" \t\r\n"));
            value.erase(value.find_first_not_of("0123456789abcdefABCDEF"));
            if (value.size() == 64) { checksum = value; break; }
        }
        if (checksum.empty()) return {};
        using Json = nlohmann::json;
        return Json{{"version", version}, {"runtime", NativeRuntime}, {"channel", NativeChannel},
                    {"downloadUrl", url}, {"sha256", checksum}, {"size", size}}.dump();
    } catch (...) { return {}; }
}
ManifestResult EvaluateManifest(std::string_view body, std::string_view current) noexcept {
    try {
        // Nova's transport reads GitHub Releases. Detect that payload and fold
        // it into the flat manifest the strict policy below already validates.
        // A plain manifest is still accepted so injected transports and older
        // tests keep working; an unusable GitHub release converts to "" and is
        // rejected as a manifest error, never treated as "current".
        if (body.find("\"tag_name\"") != body.npos && body.find("\"assets\"") != body.npos) {
            // Resolve the tag first: when the release we are already running
            // ships no installer asset (e.g. a portable-only release), the
            // answer is "current", not a manifest error. Newer releases still
            // go through the strict asset + checksum conversion below.
            try {
                const auto release = detail::ParseObject(body);
                const auto tag = release.at("tag_name").get<std::string>();
                const auto tagVersion = (!tag.empty() && tag[0] == 'v') ? tag.substr(1) : tag;
                if (const auto comparison = CompareVersions(tagVersion, current); comparison && *comparison <= 0)
                    return {{"current", tagVersion, 0}, {}};
            } catch (...) {}
            const auto converted = GitHubReleaseToManifest(body);
            if (converted.empty()) return {{"error", {}, 0}, "update-manifest"};
            return EvaluateManifest(converted, current);
        }
        const auto json = detail::ParseObject(body);
        const auto version = json.at("version").get<std::string>();
        const auto comparison = CompareVersions(version, current);
        if (!comparison) return {{"error", {}, 0}, "update-version"};
        if (*comparison <= 0) return {{"current", version, 0}, {}};
        if (!json.contains("runtime") || !json["runtime"].is_string() || json["runtime"] != NativeRuntime ||
            !json.contains("channel") || !json["channel"].is_string() || json["channel"] != NativeChannel)
            return {{"incompatible", version, 0}, "update-incompatible"};
        const auto url = json.at("downloadUrl").get<std::string>();
        const auto checksum = json.at("sha256").get<std::string>();
        const auto pathname = url.substr(0, url.find('?'));
        if (!IsOfficialUpdateUrl(url) || pathname.size() < 4 || pathname.substr(pathname.size() - 4) != ".exe" ||
            checksum.size() != 64 || !std::all_of(checksum.begin(), checksum.end(), [](char c) {
                return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
            })) return {{"error", version, 0}, "update-manifest"};
        if (!json.contains("size") || !json["size"].is_number_integer() || json["size"] < 2 ||
            json["size"] > 1073741824) return {{"error", version, 0}, "update-manifest"};
        return {{"available", version, 0}, {}, {url, checksum, json["size"].get<std::uint64_t>()}};
    } catch (...) { return {{"error", {}, 0}, "update-manifest"}; }
}
}
