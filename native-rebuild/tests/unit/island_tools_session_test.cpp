#include "apps/shell/dynamic_island_session.h"
#include "apps/shell/island_tools_preferences.h"
#include "platform/windows/dynamic_island/island_tools_data.h"
#include "platform/windows/text_util.h"
#include "vendor/nlohmann/json.hpp"
#include <objbase.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <stdexcept>
#include <vector>

namespace {
using namespace lume;
using Json = nlohmann::json;
void Check(bool value, const char* why) { if (!value) throw std::runtime_error(why); }
struct Files final : settings::IFileStore {
    std::map<std::string, std::string> values;
    bool failWrite = false, failRename = false;
    unsigned writes = 0;
    mutable std::size_t lastLimit = 0;
    bool Read(const std::string& path, std::string& out) const override {
        const auto it=values.find(path);if(it==values.end())return false;out=it->second;return true;
    }
    bool ReadBounded(const std::string& path, std::size_t limit, std::string& out) const override {
        lastLimit=limit;return Read(path,out)&&out.size()<=limit;
    }
    bool Exists(const std::string& path) const override { return values.count(path)!=0; }
    bool Write(const std::string& path,const std::string& value) override {
        ++writes;if(failWrite)return false;values[path]=value;return true;
    }
    bool Rename(const std::string& from,const std::string& to) override {
        if(failRename||!Exists(from))return false;values[to]=values[from];values.erase(from);return true;
    }
    bool Remove(const std::string& path) override { values.erase(path);return true; }
};
Json Send(shell::DynamicIslandSession& session,Json message) {
    message["version"]=1;message["scope"]="island-tools";
    const auto encoded=message.dump();const auto reply=session.HandleTools(std::wstring(encoded.begin(),encoded.end()));
    Check(reply.has_value(),"tools command receives a native acknowledgement");return Json::parse(*reply);
}
Json Snapshot(shell::DynamicIslandSession& session) { return Send(session,{{"action","snapshot"}}); }
Json Set(shell::DynamicIslandSession& session,const char* key,Json value) {
    return Send(session,{{"action","set"},{"key",key},{"value",std::move(value)}});
}
HWND Dispatcher() { return FindWindowExW(HWND_MESSAGE,nullptr,L"LumeIslandToolsDispatch",nullptr); }
void AutoPopupPreference() {
    Files files;
    shell::DynamicIslandSessionOptions options;
    options.preferencesPath="popup-island.json";
    const std::string path="popup-island-display.json";
    files.values[path]=R"({"version":1,"autoHide":false,"hoverExpand":true})";
    const auto set=[](shell::DynamicIslandSession& session, bool enabled) {
        const auto command=ui::ParsePageCommand(enabled?L"v1|dynamicIsland|autoPopupEnabled|true":
            L"v1|dynamicIsland|autoPopupEnabled|false");
        const auto reply=session.HandlePage(command);
        Check(reply.has_value(),"automatic popup command receives a native acknowledgement");
        return Json::parse(*reply);
    };
    {
        shell::DynamicIslandSession session(GetModuleHandleW(nullptr),options,&files);
        const auto state=Json::parse(session.State());
        Check(state["autoPopupEnabled"]==true&&state["autoHide"]==false&&state["hover"]==true&&files.writes==0,
            "old display preferences default automatic popups to on without rewriting the file");
        const auto reply=set(session,false);
        const auto confirmed=files.values[path];
        Check(reply["saved"]==true&&reply["autoPopupEnabled"]==false&&reply["autoHide"]==false&&reply["hover"]==true&&
            Json::parse(confirmed)["autoPopupEnabled"]==false,"turning automatic popups off saves only the selected behavior");
        for(const bool rename:{false,true}) {
            files.failWrite=!rename;files.failRename=rename;
            const auto failed=set(session,true);
            Check(failed["saved"]==false&&failed["error"]=="save"&&failed["autoPopupEnabled"]==false&&
                files.values[path]==confirmed&&!files.Exists(path+".tmp"),"failed writes and renames keep the confirmed popup preference");
        }
        files.failWrite=files.failRename=false;
    }
    {
        shell::DynamicIslandSession session(GetModuleHandleW(nullptr),options,&files);
        Check(Json::parse(session.State())["autoPopupEnabled"]==false,"new native session restores the disabled preference");
        const auto reply=session.HandlePage(ui::PageCommand::IslandResetAppearance);
        Check(reply&&Json::parse(*reply)["autoPopupEnabled"]==false,"appearance reset preserves the popup preference");
        const auto reset=session.HandlePage(ui::PageCommand::IslandReset);
        Check(reset&&Json::parse(*reset)["saved"]==true&&Json::parse(*reset)["autoPopupEnabled"]==true,
            "resetting all island settings restores the default popup preference");
        Check(set(session,false)["saved"]==true&&set(session,true)["autoPopupEnabled"]==true&&
            Json::parse(files.values[path])["autoPopupEnabled"]==true,"explicitly re-enabling writes the enabled preference");
    }
    files.values[path]=R"({"version":1,"autoPopupEnabled":"false","hoverExpand":true})";
    shell::DynamicIslandSession malformed(GetModuleHandleW(nullptr),options,&files);
    const auto state=Json::parse(malformed.State());
    Check(state["autoPopupEnabled"]==true&&state["hover"]==true,"an invalid popup flag leaves other saved display settings readable");
}
void ResetCurrentStyle() {
    using dynamic_island::ExpandedWidget;
    Files files;
    shell::DynamicIslandSessionOptions options;
    options.preferencesPath="island-reset.json";
    const std::string path="island-reset-display.json";
    const auto layout=dynamic_island::EncodeExpandedLayout({ExpandedWidget::Countdown,ExpandedWidget::Clock});
    const Json customized{{"version",1},{"shape","standard"},{"size","large"},{"material","frosted-glass"},
        {"clockStyle","flip"},{"calendarStyle","chinese-almanac"},{"expandedLayout",layout},{"screen",0},
        {"countdownDate",22000},{"countdownTitle","User countdown"},{"countdownCountUp",true},{"countdownReminder",true},
        {"lastCountdownNoticeDay",22000},{"countdownTextColor",0x123456},{"countdownTextAlpha",113},
        {"countdownBackgroundColor",0x654321},{"countdownBackgroundAlpha",155},
        {"countdownSolidColor",0xabcdef},{"countdownSolidAlpha",198},{"topmost",true},{"hoverExpand",true}};
    const auto reset=[](shell::DynamicIslandSession& session, std::wstring_view message) {
        const auto reply=session.HandlePage(ui::ParsePageCommand(message));
        Check(reply.has_value(),"island reset receives a native acknowledgement");
        return Json::parse(*reply);
    };
    const platform::windows::IslandDisplay defaults;
    for(const std::string_view style:{"standard","violet"}) {
        auto seeded=customized;
        seeded["countdownStyle"]=style;
        files.values[path]=seeded.dump();
        shell::DynamicIslandSession session(GetModuleHandleW(nullptr),options,&files);
        const auto appearance=reset(session,L"v1|dynamicIsland|resetAppearance");
        Check(appearance["saved"]==true&&appearance["shape"]=="standard"&&appearance["size"]=="standard"&&
            appearance["material"]=="none"&&appearance["topmost"]==true,
            "appearance reset keeps shape and display preferences while resetting size and material");
        auto expected=seeded;
        expected["size"]="standard";
        expected["material"]="none";
        const auto appearanceFile=files.values[path];
        const auto appearanceSaved=Json::parse(appearanceFile);
        for(const auto& entry:expected.items())
            Check(appearanceSaved[entry.key()]==entry.value(),"appearance reset preserves other display and countdown values");
        files.failRename=true;
        const auto rejected=reset(session,L"v1|dynamicIsland|reset");
        Check(rejected["saved"]==false&&rejected["error"]=="save"&&rejected["topmost"]==true&&
            files.values[path]==appearanceFile&&!files.Exists(path+".tmp"),"settings reset leaves confirmed values intact if persistence fails");
        files.failRename=false;
        const auto result=reset(session,L"v1|dynamicIsland|reset");
        Check(result["saved"]==true&&result["topmost"]==false&&result["hover"]==false&&result["enabled"]==false,
            "settings reset restores shared interaction defaults and keeps the island disabled");
        expected["topmost"]=false;
        expected["hoverExpand"]=false;
        if(style=="violet") {
            expected["countdownSolidColor"]=defaults.countdownSolidColor;
            expected["countdownSolidAlpha"]=defaults.countdownSolidAlpha;
        } else {
            expected["countdownTextColor"]=defaults.countdownTextColor;
            expected["countdownTextAlpha"]=defaults.countdownTextAlpha;
            expected["countdownBackgroundColor"]=defaults.countdownBackgroundColor;
            expected["countdownBackgroundAlpha"]=defaults.countdownBackgroundAlpha;
        }
        const auto saved=Json::parse(files.values[path]);
        for(const auto& entry:expected.items())
            Check(saved[entry.key()]==entry.value(),"settings reset preserves countdown content and the inactive style's custom palette");
    }
}
void Preferences() {
    Files files;files.values["island.json"]="main settings remain separate";
    shell::IslandToolsPreferences preferences(files,"island.json");
    Check(files.writes==0&&preferences.Snapshot().clipboardLimit==20&&preferences.Error().empty(),"fresh tools settings are read-only defaults");
    const shell::IslandToolsSettings next{false,false,1000};
    Check(preferences.Commit(next),"all settings atomically save");
    const auto original=files.values["island.json.tools-settings"];
    Check(files.values["island.json"]=="main settings remain separate"&&!files.Exists("island.json.tools-settings.tmp"),"tools save neither touches main preferences nor leaves a temporary file");
    for(bool rename:{false,true}) {
        files.failWrite=!rename;files.failRename=rename;
        Check(!preferences.Commit({true,true,1})&&preferences.Snapshot().clipboardLimit==1000&&
            !preferences.Snapshot().clipboardEnabled&&preferences.Error()=="save"&&
            files.values["island.json.tools-settings"]==original&&!files.Exists("island.json.tools-settings.tmp"),"write and rename failures preserve confirmed settings and source");
    }
    files.failWrite=files.failRename=false;
    Check(!preferences.Commit({true,true,0})&&!preferences.Commit({true,true,1001}),"native preference storage independently rejects capacity bounds");
    shell::IslandToolsPreferences reopened(files,"island.json");
    Check(files.lastLimit==1024&&reopened.Snapshot().clipboardLimit==1000&&!reopened.Snapshot().stashEnabled,"bounded preferences reload preserves the confirmed choices");
    for(const auto& invalid:std::vector<std::string>{"{}","null",std::string(1025,'x'),
        R"({"version":1,"preferences":{"clipboardEnabled":false,"stashEnabled":true,"clipboardLimit":0}})",
        R"({"version":1,"preferences":{"clipboardEnabled":false,"stashEnabled":true,"clipboardLimit":20,"extra":1}})",
        R"({"version":1.0,"preferences":{"clipboardEnabled":false,"stashEnabled":true,"clipboardLimit":20}})"}) {
        files.values["bad.json.tools-settings"]=invalid;const auto writes=files.writes;
        shell::IslandToolsPreferences bad(files,"bad.json");
        Check(bad.Error()=="load"&&bad.Snapshot().clipboardEnabled&&bad.Snapshot().stashEnabled&&bad.Snapshot().clipboardLimit==20&&
            files.writes==writes&&files.values["bad.json.tools-settings"]==invalid,"malformed settings use complete defaults without replacing the original file");
    }
}
void Commands() {
    Files files;shell::DynamicIslandSessionOptions options;options.preferencesPath="mock-island.json";
    shell::DynamicIslandSession session(GetModuleHandleW(nullptr),options,&files);
    auto state=Snapshot(session);const auto defaults=state["preferences"];
    Check(state.size()==9&&state["type"]=="island-tools-state"&&state["items"].empty()&&state["stashCount"]==0&&state["revision"]==0,"initial bridge snapshot matches the exact tools contract");
    Check(!session.HandleTools(L"{\"scope\":\"other\"}")&&!session.HandleTools(std::wstring(1025,L'x')),"foreign and oversized input is ignored");
    for(const Json& value:std::vector<Json>{0,1001,2.5,"10",true,Json::number_unsigned_t(-1)}) {
        state=Set(session,"clipboardLimit",value);
        Check(state["result"]=="applied"&&!state["saved"].get<bool>()&&state["error"]=="invalid"&&state["preferences"]==defaults,"capacity validation does not mutate confirmed settings");
    }
    state=Set(session,"clipboardLimit",1000);Check(state["saved"]==true&&state["preferences"]["clipboardLimit"]==1000,"bridge applies the maximum supported capacity");
    state=Set(session,"clipboardEnabled",false);Check(state["saved"]==true&&state["preferences"]["clipboardEnabled"]==false,"clipboard opt-out is confirmed");
    files.failRename=true;const auto confirmed=state["preferences"];
    state=Set(session,"stashEnabled",false);Check(state["result"]=="applied"&&state["error"]=="save"&&state["saved"]==false&&state["preferences"]==confirmed,"failed bridge save leaves runtime preferences unchanged");
    files.failRename=false;
    for(const char* action:{"copy","remove"}) {
        state=Send(session,{{"action",action},{"id","18446744073709551615"}});
        Check(state["result"]==(std::string(action)=="copy"?"copied":"removed")&&state["error"]=="missing"&&state["saved"]==false,"missing IDs acknowledge their original action");
        for(const auto* id:{"0","01","-1","1.0","18446744073709551616",""})
            Check(Send(session,{{"action",action},{"id",id}})["error"]=="invalid","IDs are exact nonzero uint64 decimal strings");
    }
    Check(!Dispatcher(),"tools bridge creates no persistent dispatcher before an active watch");
    Send(session,{{"action","watch"},{"value",true}});Check(!Dispatcher(),"hidden manager does not create a watcher dispatcher");
    session.SetToolsVisible(true);Send(session,{{"action","watch"},{"value",true}});
    const auto first=Dispatcher();Check(first&&!IsWindowVisible(first),"visible tools page owns only a message-only dispatcher");
    state=Send(session,{{"action","watch"},{"value",false}});
    Check(!IsWindow(first)&&!Dispatcher()&&state["items"].empty(),"leaving tools destroys the watcher and returns no history payload");
    Send(session,{{"action","watch"},{"value",true}});const auto second=Dispatcher();
    session.SetToolsVisible(false);Check(!IsWindow(second)&&!Dispatcher(),"hiding the host cancels tools work even without a frontend message");
    session.SetToolsVisible(true);Send(session,{{"action","watch"},{"value",true}});const auto last=Dispatcher();
    session.Shutdown();Check(!IsWindow(last)&&!session.HandleTools(L"{\"version\":1,\"scope\":\"island-tools\",\"action\":\"snapshot\"}"),"shutdown destroys the dispatcher and ignores late tools commands");
    shell::DynamicIslandSession reopened(GetModuleHandleW(nullptr),options,&files);
    Check(Snapshot(reopened)["preferences"]==confirmed,"new session reloads independently persisted tools preferences");
}
void History() {
    namespace fs=std::filesystem;using namespace platform::windows;
    const auto directory=fs::temp_directory_path()/(L"LumeToolsSession-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(GetTickCount64()));
    fs::create_directories(directory);const auto preferences=directory/L"island.json";
    const auto history=fs::path(preferences.wstring()+L".tools");
    for(const auto* name:{L"one.txt",L"two.png",L"staged.txt"}){std::ofstream output(directory/name);output<<"local fixture";}
    std::string textId,fileId;
    {
        IslandToolsData tools(history);IslandClip clip;clip.text=L"本地历史\nclipboard text";tools.Remember(clip);
        textId=std::to_string(tools.history.front()->id);clip={};clip.kind=IslandClip::Kind::Files;
        clip.files={(directory/L"one.txt").wstring(),(directory/L"two.png").wstring()};clip.effect=DROPEFFECT_MOVE;tools.Remember(clip);
        fileId=std::to_string(tools.history.front()->id);tools.files={(directory/L"staged.txt").wstring()};tools.Changed();tools.Flush();
    }
    {
        shell::DynamicIslandSessionOptions options;options.preferencesPath=text::Utf8(preferences.wstring());
        unsigned updates=0;options.notify=[&](const std::wstring& raw){if(Json::parse(raw).value("type","")=="island-tools-state")++updates;};
        shell::DynamicIslandSession session(GetModuleHandleW(nullptr),options);
        auto state=Snapshot(session);Check(state["items"].size()==2&&state["stashCount"]==1,"local encrypted history and staging are visible to the management bridge");
        Check(state["items"][0]["id"]==fileId&&state["items"][0]["kind"]=="files"&&state["items"][0]["detail"].get<std::string>().find("one.txt")!=std::string::npos&&
            state["items"][1]["id"]==textId&&state["items"][1]["text"]==text::Utf8(L"本地历史\nclipboard text"),"snapshot preserves stable string IDs, native file kind and Unicode text");
        session.SetToolsVisible(true);Send(session,{{"action","watch"},{"value",true}});
        SendMessageW(Dispatcher(),WM_TIMER,1,0);Check(updates==1,"active watcher updates reach the UI-thread notify port");
        state=Send(session,{{"action","remove"},{"id",textId}});
        Check(state["result"]=="removed"&&state["error"]==""&&state["saved"]==true&&state["items"].size()==1&&state["items"][0]["id"]==fileId,"remove addresses stable ID and keeps the other history item");
        Check(Send(session,{{"action","watch"},{"value",false}})["items"].empty(),"watch cancellation never reserializes private history");
        const auto before=updates;session.SetToolsVisible(false);
        MSG message{};while(PeekMessageW(&message,nullptr,0,0,PM_REMOVE)){TranslateMessage(&message);DispatchMessageW(&message);}
        Check(updates==before,"no queued watcher work survives route exit or host hiding");
    }
    {IslandToolsData restored(history);Check(restored.history.size()==1&&std::to_string(restored.history.front()->id)==fileId,"accepted history deletion persists without touching staged files");}
    fs::remove(history);fs::remove(fs::path(preferences.wstring()+L".tools-settings"));
    for(const auto* name:{L"one.txt",L"two.png",L"staged.txt"})fs::remove(directory/name);
    fs::remove(directory);
}
}
int main() {
    try {
        Check(SUCCEEDED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)),"initialize native apartment");
        ResetCurrentStyle();AutoPopupPreference();Preferences();Commands();History();CoUninitialize();
        std::cout<<"PASS style reset, popup preference, tools settings, protocol, local history and watcher lifecycle\n";return 0;
    }catch(const std::exception& error){std::cerr<<"FAIL: "<<error.what()<<'\n';return 1;}
}
