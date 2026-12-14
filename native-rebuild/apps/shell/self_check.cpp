#include "apps/shell/self_check.h"
#include "platform/windows/text_util.h"
#include "platform/windows/taskbar/taskbar_frameworks.h"

#include <windows.h>
#include <bcrypt.h>
#include <d3d11.h>
#include <dxgi.h>
#include <tlhelp32.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cwctype>
#include <fstream>
#include <map>
#include <set>
#include <sstream>

namespace lume::shell {
namespace {
namespace fs = std::filesystem;
using Microsoft::WRL::ComPtr;
using lume::text::Utf8;

std::wstring Lower(std::wstring value) {
    std::transform(value.begin(), value.end(), value.begin(), [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
    return value;
}
DWORD Build() {
    using RtlGetVersionFn = LONG(WINAPI*)(OSVERSIONINFOW*);
    OSVERSIONINFOW version{};
    version.dwOSVersionInfoSize = sizeof(version);
    if (const auto ntdll = GetModuleHandleW(L"ntdll.dll"))
        if (const auto get = reinterpret_cast<RtlGetVersionFn>(GetProcAddress(ntdll, "RtlGetVersion"))) get(&version);
    return version.dwBuildNumber;
}
std::string Sha256(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    if (!in) return {};
    BCRYPT_HASH_HANDLE hash = nullptr;
    if (BCryptCreateHash(BCRYPT_SHA256_ALG_HANDLE, &hash, nullptr, 0, nullptr, 0, 0) != 0) return {};
    std::array<char, 1 << 16> buffer{};
    while (in) {
        in.read(buffer.data(), buffer.size());
        if (in.gcount() > 0) BCryptHashData(hash, reinterpret_cast<PUCHAR>(buffer.data()), static_cast<ULONG>(in.gcount()), 0);
    }
    std::array<unsigned char, 32> digest{};
    const bool ok = BCryptFinishHash(hash, digest.data(), static_cast<ULONG>(digest.size()), 0) == 0;
    BCryptDestroyHash(hash);
    if (!ok) return {};
    static constexpr char hex[] = "0123456789ABCDEF";
    std::string text;
    for (const auto byte : digest) { text.push_back(hex[byte >> 4]); text.push_back(hex[byte & 15]); }
    return text;
}
const char* Arch() {
    USHORT process = 0, native = 0;
    using Fn = BOOL(WINAPI*)(HANDLE, USHORT*, USHORT*);
    if (const auto get = reinterpret_cast<Fn>(GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "IsWow64Process2")))
        if (get(GetCurrentProcess(), &process, &native) && native == IMAGE_FILE_MACHINE_ARM64) return "arm64";
    return "x64";
}

// The self-check used to print the taskbar core's own token straight into the
// sentence ("阶段=effect-applied"), which tells a user nothing. Every value the
// core can publish is translated here; the raw token is still kept in the
// parentheses so a feedback report stays traceable.
const char* StageName(const std::string& stage) {
    static constexpr std::array<std::pair<const char*, const char*>, 10> names{{
        {"effect-applied", "透明背景已应用，核心回报成功"},
        {"effect-query", "正在查询任务栏背景画刷"},
        {"background-pending", "正在等待任务栏背景就绪"},
        {"background-read", "已读取任务栏背景"},
        {"background-verified", "已核对任务栏背景"},
        {"protocol-probe", "正在探测任务栏接入协议"},
        {"service-version", "正在核对任务栏服务版本"},
        {"payload-in-use", "任务栏核心文件正被占用"},
        {"core-report-stale", "任务栏核心的状态报告已过期"},
        {"invalid-effect-confirmation", "透明效果回报不完整，任务栏数量对不上"},
    }};
    for (const auto& item : names) if (stage == item.first) return item.second;
    return nullptr;
}

// Every Error:: value taskbar_store.cpp can serialize, in user-facing words.
const char* ErrorNameZh(const std::string& error) {
    static constexpr std::array<std::pair<const char*, const char*>, 26> names{{
        {"load", "读取任务栏设置失败"},
        {"save", "保存任务栏设置失败"},
        {"busy", "上一个任务栏操作还没结束"},
        {"unsupported", "当前系统不支持这项任务栏设置"},
        {"missing-payload", "缺少任务栏核心文件"},
        {"payload-integrity", "任务栏核心文件校验不通过"},
        {"conflict", "另一份 Nova 正在接管任务栏"},
        {"discover", "无法枚举系统任务栏窗口"},
        {"read-appearance", "无法读取任务栏外观"},
        {"apply-appearance", "无法应用任务栏外观"},
        {"read-auto-hide", "无法读取自动隐藏状态"},
        {"apply-auto-hide", "无法修改自动隐藏"},
        {"core-start", "任务栏核心启动失败"},
        {"core-exited", "任务栏核心意外退出"},
        {"core-stop", "任务栏核心没能正常退出"},
        {"cancelled", "任务栏操作被取消"},
        {"recovery", "恢复任务栏原设置失败"},
        {"watch", "任务栏状态监听中断"},
        {"system-effects-disabled", "系统效果被关闭"},
        {"read-visibility", "无法读取任务栏显示状态"},
        {"apply-visibility", "无法隐藏或恢复任务栏"},
        {"framework-install", "任务栏依赖框架安装失败"},
        {"read-location", "无法读取任务栏位置"},
        {"apply-location", "无法移动任务栏"},
        {"runtime", "任务栏运行时还没准备好"},
        {"unknown", "未知错误"},
    }};
    for (const auto& item : names) if (error == item.first) return item.second;
    return nullptr;
}

const char* EdgeName(const std::string& location) {
    if (location == "left") return "左侧";
    if (location == "top") return "顶部";
    if (location == "right") return "右侧";
    return "底部";
}

// "msvcp140.dll was not found": Nova itself links the runtime statically; the
// taskbar core uses the copies shipped beside it, and mpv the Windows UCRT.
SelfCheck Runtime(const fs::path& install) {
    SelfCheck check{"runtime", CheckStatus::Unknown, "运行库（msvcp140 等）", {}, {}};
    std::vector<std::string> problems;
    const auto ucrt = LoadLibraryExW(L"ucrtbase.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (ucrt) FreeLibrary(ucrt);
    else problems.push_back("系统缺少 Universal C Runtime（ucrtbase.dll）");
    const auto folder = install / L"taskbar-runtime";
    std::map<std::string, std::string> expected;
    std::ifstream sums(folder / L"SHA256SUMS.txt");
    for (std::string line; std::getline(sums, line);) {
        const auto star = line.find(" *");
        if (star == 64) expected[line.substr(star + 2)] = line.substr(0, 64);
    }
    const std::string arch = Arch();
    std::size_t checked = 0;
    for (const auto* name : {"msvcp140.dll", "msvcp140_atomic_wait.dll", "vcruntime140.dll", "vcruntime140_1.dll"}) {
        const auto relative = arch + "/" + name;
        const auto file = folder / fs::u8path(relative);
        std::error_code error;
        if (!fs::is_regular_file(file, error)) {
            if (arch == "arm64" && std::string(name) == "vcruntime140_1.dll") continue;  // x64 only
            problems.push_back("缺少 taskbar-runtime\\" + arch + "\\" + name);
            continue;
        }
        const auto want = expected.find(relative);
        if (want == expected.end()) continue;
        const auto got = Sha256(file);
        if (got.empty()) continue;
        ++checked;
        if (got != want->second) problems.push_back("taskbar-runtime\\" + arch + "\\" + name + " 已被改动");
    }
    if (!problems.empty()) {
        check.status = CheckStatus::Problem;
        for (const auto& item : problems) check.detail += (check.detail.empty() ? "" : "；") + item;
        check.fix = "多半是安全软件删除或替换了这些文件：把 Nova 安装目录加入安全软件的信任区后重新安装 Nova。"
                    "若提示缺少 ucrtbase.dll，请运行 Windows 更新。";
    } else if (checked) {
        check.status = CheckStatus::Ok;
        check.detail = arch + std::string(" 运行库 ") + std::to_string(checked) + "/" +
                       std::to_string(arch == "arm64" ? 3 : 4) + " 个文件齐全，SHA-256 与安装包一致";
    } else if (problems.empty()) {
        // Files may all be present while SHA256SUMS.txt is gone: say so instead
        // of implying the runtime was verified.
        std::size_t present = 0;
        for (const auto* name : {"msvcp140.dll", "vcruntime140.dll"}) {
            std::error_code error;
            if (fs::is_regular_file(folder / fs::u8path(arch + "/" + name), error)) ++present;
        }
        check.detail = present ? "运行库文件存在，但缺少 taskbar-runtime\\SHA256SUMS.txt，无法核对是否被替换"
                               : "缺少 taskbar-runtime\\" + arch + " 运行库目录，且没有校验清单";
        check.fix = "请重新解压完整的便携包，或重新安装 Nova，以恢复运行库校验清单。";
    }
    return check;
}

SelfCheck Wallpaper(const fs::path& install) {
    SelfCheck check{"wallpaper", CheckStatus::Ok, "动态壁纸播放器", "mpv、解密插件、D3D 编译库共 3 个文件齐全", {}};
    std::vector<std::string> missing;
    for (const auto* name : {L"wallpaper-runtime\\mpv.exe", L"wallpaper-runtime\\lume-mpv-stream.dll", L"wallpaper-runtime\\d3dcompiler_43.dll"}) {
        std::error_code error;
        if (!fs::is_regular_file(install / name, error)) missing.push_back(Utf8(name));
    }
    if (!missing.empty()) {
        check.status = CheckStatus::Problem;
        check.detail = "缺少";
        for (const auto& item : missing) check.detail += " " + item;
        check.fix = "安全软件可能拦截或删除了壁纸播放器：把 Nova 安装目录加入信任区后重新安装 Nova。";
    }
    return check;
}

// Helper programs security software tends to quarantine: without
// LumeIconHost.exe the organizer shows no icons (items still open in process).
SelfCheck Helpers(const fs::path& install) {
    SelfCheck check{"helpers", CheckStatus::Ok, "辅助程序", "图标收纳（LumeIconHost）与本地音乐（LumeMusicHost）齐全", {}};
    std::string missing;
    for (const auto* name : {L"LumeIconHost.exe", L"LumeMusicHost.exe"}) {
        std::error_code error;
        if (!fs::is_regular_file(install / name, error)) missing += (missing.empty() ? "" : "、") + Utf8(name);
    }
    if (!missing.empty()) {
        check.status = CheckStatus::Problem;
        check.detail = "缺少 " + missing + "（图标收纳的图标、本地音乐可能无法使用）";
        check.fix = "安全软件可能删除了这些文件：把 Nova 安装目录加入信任区后重新安装 Nova。";
    }
    return check;
}

// Whether the GPU decodes the codecs official wallpapers use. Without it mpv
// falls back to software decoding: it still plays, at a much higher CPU cost.
SelfCheck GpuDecode() {
    SelfCheck check{"gpu-decode", CheckStatus::Unknown, "壁纸显卡解码", {}, {}};
    ComPtr<ID3D11Device> device;
    D3D_FEATURE_LEVEL level{};
    if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_VIDEO_SUPPORT, nullptr, 0,
                                 D3D11_SDK_VERSION, &device, &level, nullptr))) {
        if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION,
                                     &device, &level, nullptr))) {
            check.status = CheckStatus::Problem;
            check.detail = "无法创建 Direct3D 11 硬件设备";
            check.fix = "请安装或更新显卡驱动（不要使用 Windows 自带的“基本显示适配器”驱动）。";
            return check;
        }
        check.status = CheckStatus::Problem;
        check.detail = "显卡驱动不提供视频解码";
        check.fix = "动态壁纸会改用 CPU 解码，耗电和占用更高：请更新显卡驱动，或在设置中开启平衡模式。";
        return check;
    }
    ComPtr<ID3D11VideoDevice> video;
    if (FAILED(device.As(&video))) { check.detail = "无法查询视频解码能力"; return check; }
    // Naming the adapter makes the line actionable: "supports HEVC" is only
    // useful together with the GPU it came from.
    std::string adapterName;
    if (ComPtr<IDXGIDevice> dxgi; SUCCEEDED(device.As(&dxgi))) {
        if (ComPtr<IDXGIAdapter> adapter; SUCCEEDED(dxgi->GetAdapter(&adapter))) {
            DXGI_ADAPTER_DESC desc{};
            if (SUCCEEDED(adapter->GetDesc(&desc))) {
                std::wstring name = desc.Description;
                while (!name.empty() && (name.back() == L' ' || name.back() == L'\0')) name.pop_back();
                adapterName = Utf8(name);
            }
        }
    }
    const std::string prefix = adapterName.empty() ? std::string{} : adapterName + "：";
    static const GUID H264 = {0x1b81be68, 0xa0c7, 0x11d3, {0xb9, 0x84, 0x00, 0xc0, 0x4f, 0x2e, 0x73, 0xc5}};
    static const GUID Hevc = {0x5b11d51b, 0x2f4c, 0x4452, {0xbc, 0xc3, 0x09, 0xf2, 0xa1, 0x16, 0x0c, 0xc0}};
    bool h264 = false, hevc = false;
    for (UINT i = 0, count = video->GetVideoDecoderProfileCount(); i < count; ++i) {
        GUID profile{};
        if (FAILED(video->GetVideoDecoderProfile(i, &profile))) continue;
        h264 = h264 || IsEqualGUID(profile, H264);
        hevc = hevc || IsEqualGUID(profile, Hevc);
    }
    if (h264) {
        check.status = CheckStatus::Ok;
        check.detail = prefix + "支持 H.264 与 HEVC 硬件解码";
        if (!hevc) check.detail = prefix + "支持 H.264 硬件解码；不支持 HEVC，HEVC 壁纸将用 CPU 解码";
    } else {
        check.status = CheckStatus::Problem;
        check.detail = prefix + "显卡驱动没有提供 H.264 硬件解码能力";
        check.fix = "动态壁纸会改用 CPU 解码，耗电和占用更高：请更新显卡驱动，或在设置中开启平衡模式。";
    }
    return check;
}

// What keeps Nova's transparent taskbar from working: another tool already
// styling the taskbar, a core from another Nova copy, a missing core file.
bool OwnCore(const PROCESSENTRY32W& entry, HANDLE process) {
    if (entry.th32ParentProcessID != GetCurrentProcessId()) return false;
    FILETIME ownerCreated{}, childCreated{}, exited{}, kernel{}, user{};
    // The core is staged into the data directory before launch. Its path is
    // shared by installations and cannot establish process ownership. Check
    // creation times as well so a recycled parent PID cannot look like ours.
    return GetProcessTimes(GetCurrentProcess(), &ownerCreated, &exited, &kernel, &user) &&
        GetProcessTimes(process, &childCreated, &exited, &kernel, &user) &&
        CompareFileTime(&childCreated, &ownerCreated) >= 0;
}
SelfCheck Taskbar(const fs::path& install, bool transparency = true) {
    SelfCheck check{"taskbar", CheckStatus::Ok, "透明任务栏", "运行环境检查通过，尚未验证透明效果", {}};
    const auto core = install / L"taskbar-runtime" / fs::u8path(Arch()) / L"LumeTaskbarCore.exe";
    std::error_code error;
    std::vector<std::string> problems;
    std::string unknownFramework;
    bool missingFramework = false;
    const bool windows11 = Build() >= 22000;
    const bool missingCore = transparency && windows11 && !fs::is_regular_file(core, error);
    if (missingCore) problems.push_back("缺少 LumeTaskbarCore.exe");
    if (transparency && windows11) {
        using namespace platform::windows;
        const auto frameworks = QueryTaskbarFrameworks(std::string(Arch()) == "arm64");
        if (frameworks.hresult < 0) {
            std::ostringstream code; code << "0x" << std::hex << static_cast<std::uint32_t>(frameworks.hresult);
            unknownFramework = "无法检查当前用户的任务栏框架（" + code.str() + "）";
        } else {
            if (frameworks.vclibsVersion < TaskbarVCLibsMinimum)
                problems.push_back("缺少可用的 Microsoft.VCLibs.140.00（14.0.33519.0 或更高版本，" + std::string(Arch()) + "）");
            if (frameworks.winuiVersion < TaskbarWinUIMinimum)
                problems.push_back("缺少满足当前版本要求的 Microsoft.UI.Xaml.2.8（" + std::string(Arch()) + "）");
            missingFramework = !frameworks.Ready();
        }
    }
    // Only tools that certainly restyle the taskbar; a guess would send users
    // after the wrong program.
    static constexpr std::array<const wchar_t*, 3> rivals{L"translucenttb.exe", L"roundedtb.exe", L"taskbarx.exe"};
    std::set<std::string> found;
    const auto snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    bool listed = false;
    if (snapshot != INVALID_HANDLE_VALUE) {
        PROCESSENTRY32W entry{};
        entry.dwSize = sizeof(entry);
        for (BOOL more = Process32FirstW(snapshot, &entry); more; more = Process32NextW(snapshot, &entry)) {
            listed = true;
            const auto name = Lower(entry.szExeFile);
            for (const auto rival : rivals) if (transparency && name.find(rival) != std::wstring::npos) found.insert(Utf8(entry.szExeFile));
            if (transparency && name == L"lumetaskbarcore.exe") {
                // Another instance can use exactly the same cache or install
                // path. Only a verified child of this process is ours.
                wchar_t path[32768]{};
                DWORD size = 32768;
                const auto process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, entry.th32ProcessID);
                if (process) {
                    if (!OwnCore(entry, process) && QueryFullProcessImageNameW(process, 0, path, &size))
                        found.insert("另一份 Nova 的任务栏核心（" + Utf8(path) + "）");
                    CloseHandle(process);
                }
            }
        }
        CloseHandle(snapshot);
    }
    for (const auto& item : found) problems.push_back("正在运行 " + item);
    // StartAllBack / ExplorerPatcher replace the taskbar without a process of
    // their own: their DLLs show in the diagnostic report's Explorer modules.
    if (!problems.empty() || !unknownFramework.empty()) {
        check.status = problems.empty() ? CheckStatus::Unknown : CheckStatus::Problem;
        check.detail.clear();
        for (const auto& item : problems) check.detail += (check.detail.empty() ? "" : "；") + item;
        if (!unknownFramework.empty()) check.detail += (check.detail.empty() ? "" : "；") + unknownFramework;
        if (missingFramework || !unknownFramework.empty())
            check.fix += "请重新启用透明任务栏，Nova 会自动补齐所需框架；若仍失败，请导出诊断报告。";
        if (!found.empty())
            check.fix += "同时只能有一个程序修改任务栏：退出上面列出的程序（或其开机启动）后，重新打开透明任务栏。";
        if (missingCore)
            check.fix += "请把 Nova 安装目录加入安全软件信任区后重新安装，以恢复缺少的核心文件。";
    } else if (!listed) {
        check.status = CheckStatus::Unknown;
        check.detail = "无法列出正在运行的程序";
    }
    return check;
}
}  // namespace
void ApplyTaskbarRuntimeState(SelfCheck& check, const nlohmann::json& modules) {
    const auto unknown = [&] {
        if (check.status == CheckStatus::Ok) {
            check.status = CheckStatus::Unknown;
            check.detail = "运行环境检查通过，尚未收到任务栏效果确认";
        }
    };
    if (!modules.is_object()) { unknown(); return; }
    const auto found = modules.find("taskbar-state");
    if (found == modules.end() || !found->is_object()) { unknown(); return; }
    const auto& state = *found;
    const auto flag = [&](const char* name) {
        const auto item = state.find(name);
        return item != state.end() && item->is_boolean() && item->get<bool>();
    };
    const auto errorValue = state.find("error");
    const auto error = errorValue != state.end() && errorValue->is_string()
        ? errorValue->get<std::string>() : std::string{};
    const auto effectValue = state.find("effectStatus");
    const auto effect = effectValue != state.end() && effectValue->is_string()
        ? effectValue->get<std::string>() : std::string{};
    const auto stageValue = state.find("stage");
    const auto stage = stageValue != state.end() && stageValue->is_string()
        ? stageValue->get<std::string>().substr(0, 96) : std::string{};
    const auto hrValue = state.find("hresult");
    const auto hr = hrValue != state.end() && hrValue->is_number_integer()
        ? hrValue->get<std::int64_t>() : 0;
    const auto text = [&](const char* key) {
        const auto item = state.find(key);
        return item != state.end() && item->is_string() ? item->get<std::string>() : std::string{};
    };
    const auto counter = [&](const char* key) -> std::uint32_t {
        const auto item = state.find(key);
        return item != state.end() && item->is_number_integer() && item->get<std::int64_t>() > 0
            ? static_cast<std::uint32_t>(item->get<std::int64_t>()) : 0;
    };
    // A bare "已确认" hides how much of the shell was actually reached; the
    // taskbar core already reports registered/applied counts, so print them.
    const auto registered = counter("registeredTaskbars"), applied = counter("appliedTaskbars");
    const auto effectCounts = registered
        ? "（" + std::to_string(applied) + "/" + std::to_string(registered) + " 个任务栏已应用）" : std::string{};
    std::string evidence;
    if (!stage.empty()) {
        evidence += "阶段=" + stage;
        if (const auto* name = StageName(stage)) evidence += std::string("，") + name;
    }
    if (hr != 0) {
        std::ostringstream code;
        code << "0x" << std::hex << static_cast<std::uint32_t>(hr);
        evidence += (evidence.empty() ? "" : "，") + code.str();
    }
    const auto location = text("location");
    const auto hideBehavior = text("hideBehavior");
    const bool hiding = (flag("enabled") && flag("autoHideTaskbar")) || flag("autoHideDemand");
    const bool hideApplied = hiding && flag("hideApplied") && flag("effectiveAutoHide");
    const auto hideDetail = flag("fullyHidden") ? "任务栏完全隐藏已应用" :
        flag("autoHideDemand") && !flag("autoHideTaskbar") ? "Dock 请求的任务栏自动隐藏已应用" : "任务栏自动隐藏已应用";
    if (!error.empty() || (flag("pendingRecovery") && !flag("applying"))) {
        const auto detail = error == "core-access-denied"
            ? "任务栏透明服务接入系统任务栏时被拒绝访问（0x80070005），已停止自动重试"
            : error == "core-restart-required" ? "任务栏接入模块仍被 Explorer 占用或版本不一致，需要重新加载，已停止自动重试"
            : error == "core-attach-timeout" ? "任务栏接入系统 XAML 超时（0x80070102），已停止自动重试"
            : error == "core-failure" ? "任务栏透明服务运行失败，已停止自动重试"
            : error == "core-effect-unconfirmed" ? "任务栏服务正在运行，但尚未确认背景透明效果"
            : error.empty() ? std::string("原任务栏设置仍待恢复")
            : std::string("任务栏运行失败：") + (ErrorNameZh(error) ? ErrorNameZh(error) : "未知错误") + "（" + error + "）";
        check.detail = check.status == CheckStatus::Ok ? detail : check.detail + "；" + detail;
        if (hideApplied) check.detail += std::string("；") + hideDetail;
        check.status = CheckStatus::Problem;
        check.fix += error == "core-restart-required"
            ? "请保存工作后重启 Windows，再启动当前安装的 Nova；不需要反复切换透明开关。"
            : "请导出问题反馈报告，以核对任务栏背景、运行错误和权限信息。";
    } else if (check.status == CheckStatus::Ok) {
        if (flag("applying") || (flag("enabled") && !flag("running"))) {
            check.status = CheckStatus::Unknown;
            check.detail = "任务栏服务正在启动，尚未确认效果（初始化中，通常 1 到 2 秒）";
        } else if (flag("enabled") && flag("transparentTaskbar") && effect != "applied") {
            check.status = effect == "failed" ? CheckStatus::Problem : CheckStatus::Unknown;
            check.detail = effect == "failed" ? "任务栏背景透明效果应用失败" : "任务栏服务正在运行，但尚未确认背景透明效果";
            check.detail += effectCounts;
            if (hideApplied) check.detail += std::string("；") + hideDetail;
            check.fix = "请导出问题反馈报告，以核对实际背景匹配和画刷应用状态。";
        } else if (hiding && !hideApplied) {
            // One vague sentence used to cover three unrelated situations, and the
            // most common of them is not a pending state at all: Windows accepts
            // ABM_SETSTATE everywhere but only honours it on the bottom edge.
            if (flag("customLocation") && location != "bottom" && hideBehavior != "fully-hidden") {
                check.status = CheckStatus::Notice;
                check.detail = std::string("任务栏自动隐藏不会生效：任务栏已被移到") + EdgeName(location) +
                               "，而 Windows 只在屏幕底部支持自动隐藏（背景透明不受影响）";
                check.fix = "把任务栏移回底部；或在任务栏设置里把隐藏方式改成「完全隐藏」，"
                            "后者由 Nova 自己实现，四个边缘都能用。";
            } else if (flag("autoHideDemand") && !flag("autoHideTaskbar")) {
                check.status = CheckStatus::Unknown;
                check.detail = "Dock 已请求任务栏自动隐藏，Windows 尚未回报生效（等待系统确认，通常 1 秒内完成）";
            } else if (flag("autoHideTaskbar")) {
                check.status = CheckStatus::Unknown;
                check.detail = "已向 Windows 请求任务栏自动隐藏，尚未确认生效" + effectCounts;
            } else {
                check.status = CheckStatus::Unknown;
                check.detail = "尚未确认任务栏隐藏效果";
            }
        } else if (flag("enabled") && flag("transparentTaskbar")) {
            check.detail = "任务栏背景透明效果已确认" + effectCounts;
            if (hideApplied) check.detail += std::string("；") + hideDetail;
        } else if (hideApplied) check.detail = hideDetail;
        else check.detail = "任务栏效果已关闭，运行环境检查通过";
    }
    if (!evidence.empty() && (check.status != CheckStatus::Ok || hr != 0)) check.detail += "（" + evidence + "）";
}

namespace {
int CountRunning(const wchar_t* exeName) {
    const auto snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) return -1;
    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    int total = 0;
    for (BOOL more = Process32FirstW(snapshot, &entry); more; more = Process32NextW(snapshot, &entry))
        if (_wcsicmp(entry.szExeFile, exeName) == 0) ++total;
    CloseHandle(snapshot);
    return total;
}
}  // namespace

// The engine is a separate program that injects the Windhawk mods into Explorer.
// Everything above this line checks the shell's own files; without this one the
// report says 全部正常 while every module silently failed to load.
SelfCheck Modules(const fs::path& installDirectory) {
    SelfCheck check{"modules", CheckStatus::Ok, "美化模块", {}, {}};
    const auto engine = installDirectory / "engine";
    if (!fs::exists(engine / "windhawk.exe")) {
        check.status = CheckStatus::Problem;
        check.detail = "缺少美化引擎 windhawk.exe";
        check.fix = "请重新解压完整的便携包，或重新安装 Nova。";
        return check;
    }
    std::error_code ec;
    size_t compiled = 0;
    for (const auto* arch : {"64", "arm64", "32"}) {
        const auto folder = engine / "Data" / "Engine" / "Mods" / arch;
        if (!fs::is_directory(folder, ec)) continue;
        for (const auto& item : fs::directory_iterator(folder, ec))
            if (item.path().extension() == ".dll") ++compiled;
    }
    const int engines = CountRunning(L"windhawk.exe");
    const int hosts = CountRunning(L"windhawk-mod.exe");
    // "正在注入 N 个" read like N modules were still loading. The counter is the
    // number of target processes a mod host is attached to, so say that instead.
    check.detail = "已安装 " + std::to_string(compiled) + " 个模块，正在向 " + std::to_string((std::max)(hosts, 0)) +
                   " 个程序注入" + (compiled ? "" : "（没有可用模块文件）");
    if (compiled == 0) {
        // A fresh install ships no mods on purpose: the store installs them on demand,
        // so nothing installed is a normal state, not a fault.
        check.detail = "尚未安装任何模块，可在「美化模块」中浏览并安装";
    } else if (engines <= 0) {
        check.status = CheckStatus::Problem;
        check.detail += "；美化引擎 windhawk.exe 没有运行";
        check.fix = "请在「美化模块」页重新打开任意模块，Nova 会重新启动引擎。";
    } else if (hosts <= 0) {
        check.status = CheckStatus::Unknown;
        check.detail += "；引擎已启动，但还没有程序接受注入（资源管理器可能正在重启）";
        check.fix = "若资源管理器刚重启，请等待几秒后刷新此页。";
    }
    return check;
}

std::vector<SelfCheck> RunSelfChecks(const fs::path& installDirectory, const nlohmann::json& modules) {
    std::vector<SelfCheck> checks;
    const auto guard = [&](SelfCheck (*run)(const fs::path&), const char* id, const char* title) {
        try { checks.push_back(run(installDirectory)); }
        catch (...) { checks.push_back({id, CheckStatus::Unknown, title, "检查时出错", {}}); }
    };
    guard(Runtime, "runtime", "运行库（msvcp140 等）");
    guard(Wallpaper, "wallpaper", "动态壁纸播放器");
    guard(Helpers, "helpers", "辅助程序");
    guard(Modules, "modules", "美化模块");
    try { checks.push_back(GpuDecode()); } catch (...) { checks.push_back({"gpu-decode", CheckStatus::Unknown, "壁纸显卡解码", "检查时出错", {}}); }
    bool transparency = true;
    if (modules.is_object()) {
        const auto state = modules.find("taskbar-state");
        if (state != modules.end() && state->is_object()) {
            const auto enabled = state->find("transparentTaskbar");
            if (enabled != state->end() && enabled->is_boolean()) transparency = enabled->get<bool>();
        }
    }
    try { checks.push_back(Taskbar(installDirectory, transparency)); }
    catch (...) { checks.push_back({"taskbar", CheckStatus::Unknown, "任务栏美化", "检查时出错", {}}); }
    ApplyTaskbarRuntimeState(checks.back(), modules);
    return checks;
}

const char* CheckStatusName(CheckStatus status) {
    return status == CheckStatus::Ok ? "ok" : status == CheckStatus::Notice ? "notice"
        : status == CheckStatus::Problem ? "problem" : "unknown";
}

nlohmann::json SelfChecksJson(const std::vector<SelfCheck>& checks) {
    auto list = nlohmann::json::array();
    for (const auto& check : checks)
        list.push_back({{"id", check.id}, {"status", CheckStatusName(check.status)}, {"title", check.title},
                        {"detail", check.detail}, {"fix", check.fix}});
    return list;
}

std::string SelfCheckSignature(const std::vector<SelfCheck>& checks) {
    std::string text;
    for (const auto& check : checks)
        if (check.status == CheckStatus::Problem) text += check.id + ":" + check.detail + "\n";
    return text;
}
}  // namespace lume::shell
