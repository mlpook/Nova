#include "core/application_settings/application_settings.h"
#include <cstdlib>
#include <iostream>
#include <string>
using namespace lume::application_settings;
namespace {
void Check(bool ok, const char* reason) {
    if (!ok) { std::cerr << "FAIL: " << reason << '\n'; std::exit(1); }
}
}
int main() {
    Check(std::string(CurrentVersion) == "1.1.6", "new workspace identifies the 1.1.6 release");
    Check(CompareVersions(CurrentVersion,"1.0.3.3")==1,"1.1.6 supersedes four-segment 1.0.3.3");
    Check(CompareVersions("1.0.3.2", "1.0.2.1") == 1, "release is newer than the accepted baseline");
    Check(CompareVersions("1.0.3.2", "1.0.3") == 1, "fourth version segment identifies the patch release");
    Check(CompareVersions("1.0.2.2", "1.0.2.1") == 1, "compare the fourth version segment");
    Check(CompareVersions("1.0.2", "1.0.2.1") == -1, "missing fourth segment is zero");
    Check(CompareVersions("1.0", "1.0.0.0") == 0, "zero padding is numerically equivalent");
    Check(CompareVersions("1.10.0", "1.9.99") == 1, "numeric not lexical version comparison");
    for (const auto* bad : {"", "1", "1.", "1..2", "1.2.3.4.5", "1.2-beta", "-1.2", " 1.2", "1.2e2", "999999999999999999999.0"})
        Check(!CompareVersions(bad, CurrentVersion), "reject malformed or overflowing versions");
    Check(EvaluateManifest(R"({"version":"1.1.6"})").update.status == "current", "current native version does not require an installer");
    Check(EvaluateManifest(R"({"version":"1.0.2.1"})").update.status == "current", "accepted previous native version does not require an installer");
    Check(EvaluateManifest(R"({"version":"1.0.1","downloads":{}})").update.status == "current",
          "older official Electron manifest is current, without requiring irrelevant native download fields");
    Check(EvaluateManifest(R"({"version":"1.2.0","downloadUrl":"https://lumedesktop.com/old-electron.exe"})").update.status == "incompatible",
          "new Electron package without explicit native identity is blocked");
    Check(EvaluateManifest(R"({"version":"1.2.0","runtime":"electron","channel":"native-verification"})").update.status == "incompatible",
          "wrong runtime blocked");
    Check(EvaluateManifest(R"({"version":"1.2.0","runtime":"native-win32","channel":"stable"})").update.status == "incompatible",
          "wrong native channel blocked");
    for (const auto* body : {
        R"({"version":"1.2.0","runtime":null,"channel":"native-verification"})",
        R"({"version":"1.2.0","runtime":["native-win32"],"channel":"native-verification"})",
        R"({"version":"1.2.0","runtime":"native-win32","channel":1})"
    }) Check(EvaluateManifest(body).update.status == "incompatible", "new version requires explicit string identity, never a coerced one");
    const std::string valid = R"({"version":"1.1.6","runtime":"native-win32","channel":"native-verification","downloadUrl":"https://github.com/mlpook/Nova/releases/download/1.1.6/NovaSetup-1.1.6.exe","sha256":")" +
        std::string(64, 'a') + R"(","size":1024})";
    const auto release = EvaluateManifest(valid, "1.0.7");
    Check(release.update.status == "available" && release.update.version == "1.1.6" && release.error.empty() && release.installer.size == 1024,
          "valid native metadata exposes a verified download descriptor");
    // Nova only accepts installers hosted on github.com; the upstream project's
    // hosts must never answer a Nova update again.
    Check(IsOfficialUpdateUrl("https://github.com/mlpook/Nova/releases/download/1.2.0/NovaSetup-1.2.0.exe"),
          "GitHub release assets are the Nova update source");
    for (const auto* bad : {"https://github.com.evil.test/x.exe", "http://github.com/x.exe",
                            "https://user@github.com/x.exe", "https://github.com:443/x.exe",
                            "https://github.com\\evil/x.exe", "https://lumedesktop.com/x.exe",
                            "https://static.lumedesktop.com/x.exe", "https://github.com/x.exe#fragment"})
        Check(!IsOfficialUpdateUrl(bad), "strict GitHub-only URL policy");
    for (const auto* bad : {
        R"({"version":"1.1.6","version":"1.0.2.1"})", R"({"version":123})", "{", "[]",
        R"({"version":"1.1.6","runtime":"native-win32","channel":"native-verification"})"
    }) Check(EvaluateManifest(bad, "1.0.7").update.status == "error", "invalid native metadata is not current or downloadable");
    const auto sizeField = valid.find("\"size\":1024");
    for (const auto* size : {"true", "1", "1073741825", "1.0", "\"1024\""}) {
        auto invalidSize = valid;
        invalidSize.replace(sizeField, std::string("\"size\":1024").size(), std::string("\"size\":") + size);
        Check(EvaluateManifest(invalidSize, "1.0.7").update.status == "error", "installer metadata has strictly bounded integer size");
    }
    Check(EvaluateManifest(std::string(65537, ' ')).update.status == "error", "bounded manifest");

    // GitHub Releases payloads are the real Nova update source. They fold into
    // the same verified manifest; a release without an explicit sha256 in its
    // body, or with a mismatched asset, must fail closed.
    const auto githubRelease = [](std::string_view version, std::string_view asset, std::string_view notes) {
        std::string escaped(notes);
        for (std::size_t at = escaped.find('\n'); at != escaped.npos; at = escaped.find('\n', at + 2))
            escaped.replace(at, 1, "\\n");
        return std::string(R"({"tag_name":")") + std::string(version) + R"(","body":")" + escaped +
               R"(","assets":[{"name":")" + std::string(asset) + R"(","browser_download_url":"https://github.com/mlpook/Nova/releases/download/)" +
               std::string(version) + "/" + std::string(asset) + R"(","size":2048}]})";
    };
    const auto withHash = githubRelease("v1.2.0", "NovaSetup-1.2.0.exe",
                                        "release notes\nsha256:" + std::string(64, 'b') + "\nmore");
    const auto fromGithub = EvaluateManifest(withHash, "1.0.0");
    Check(fromGithub.update.status == "available" && fromGithub.update.version == "1.2.0" &&
          fromGithub.installer.size == 2048 && fromGithub.installer.sha256 == std::string(64, 'b'),
          "a signed GitHub release becomes a verified Nova update");
    Check(!GitHubReleaseToManifest(githubRelease("v1.2.0", "NovaSetup-1.2.0.exe", "no checksum here")).empty() == false,
          "a release without sha256 is refused");
    Check(GitHubReleaseToManifest(githubRelease("v1.2.0", "LumeSetup-1.2.0.exe",
          "sha256:" + std::string(64, 'b'))).empty(), "a non-Nova asset name is refused");
    Check(GitHubReleaseToManifest("{}").empty(), "a non-release payload converts to nothing");
    const auto portableOnly = githubRelease("v1.1.6", "NovaPortable-1.1.6.zip",
                                            "portable\nsha256:" + std::string(64, 'c'));
    Check(EvaluateManifest(portableOnly, "1.1.6").update.status == "current",
          "a portable-only release for the running version stays current instead of erroring");
    Check(EvaluateManifest(portableOnly, "1.0.7").update.status == "error",
          "a newer portable-only release without installer metadata still fails closed");
    std::cout << "application settings update policy passed\n";
}
