#include "apps/shell/desktop_application.h"
#include "platform/windows/folia_music_runtime.h"
#include "apps/shell/desktop_service_lifecycle.h"
#include "platform/windows/text_util.h"
#include "platform/windows/windhawk_cli.h"
#include "platform/windows/lume_window_ids.h"
#include "platform/windows/ui_stall_trace.h"
#include "apps/shell/calendar_session.h"
#include "platform/windows/music_desktop_controls.h"
#include "platform/windows/calendar/todo_sheet_window.h"
#include "platform/windows/control_center/control_center_window.h"
#include "core/todo/todo_time.h"
#include "apps/shell/performance_session.h"
#include "apps/shell/pomodoro_session.h"
#include "apps/shell/countdown_session.h"
#include "apps/shell/moments_session.h"
#include "apps/shell/balanced_game_policy.h"
#include "apps/shell/spectrum_session.h"
#include "apps/shell/resource_snapshot.h"
#include "apps/shell/almanac_session.h"
#include "apps/shell/today_todo_session.h"
#include "apps/shell/weather_session.h"
#include "platform/windows/weather/weather_view.h"
#include "apps/shell/organizer_session.h"
#include "apps/shell/desktop_icons_session.h"
#include "apps/shell/taskbar_session.h"
#include "apps/shell/minimize_animation_session.h"
#include "apps/shell/music_preferences_session.h"
#include "apps/shell/music_library_coordinator.h"
#include "apps/shell/notes_session.h"
#include "core/settings/json_settings_codec.h"
#include "core/settings/settings_store.h"
#include "apps/shell/diagnostic_operations.h"
#include "apps/shell/diagnostic_job_session.h"
#include "apps/shell/self_check.h"
#include "core/application_settings/application_settings.h"
#include "platform/windows/diagnostics/runtime_log.h"
#include "apps/shell/island_adapter.h"
#include "apps/shell/island_media_adapter.h"
#include "apps/shell/material_capture_permission.h"
#include "apps/shell/material_capture_permission_session.h"
#include "apps/shell/todo_board.h"
#include "apps/shell/glass_settings_session.h"
#include "apps/shell/external_lyrics.h"
#include "core/ui/clock_page_state.h"
#include "core/ui/system_feature_page_commands.h"
#include "core/ui/music_library_protocol.h"
#include "platform/windows/clock_runtime.h"
#include "platform/windows/local_settings_file_store.h"
#include "platform/windows/music_login_diagnosis.h"
#include "platform/windows/music_score_source.h"
#include "platform/windows/webview_page_window.h"
#include "platform/windows/reminder/local_reminder_runtime.h"
#include "platform/windows/shell_activation.h"
#include "platform/windows/music_system_fonts.h"
#include "platform/windows/widget_ui/desktop_level.h"
#include "platform/windows/widget_ui/LumeWidgetPositionEditor.h"
#include "apps/shell/picker_graphics.h"
#include "apps/shell/widget_instances.h"
#include "apps/shell/clock_session.h"
#include <objbase.h>
#include <array>
#include <filesystem>
#include <deque>
#include <memory>
#include <mutex>
#include <thread>
#include <set>
#include <map>
#include <chrono>
#include <atomic>
#include <cmath>
#include <fstream>
#include <iterator>
#include <optional>
#include <thread>
#include <shellapi.h>
#include <shlobj.h>
#include <winsvc.h>
#include <utility>
#include <type_traits>

namespace lume::shell {
using namespace platform::windows;
namespace {
using lume::text::Utf8;
using lume::text::Wide;
TaskbarPaths TaskbarConfiguration(const DesktopApplicationOptions& options) {
    auto paths=options.taskbarPaths;
    if(options.verification)paths.allowSystemEffects=false;
    return paths;
}
MinimizeAnimationScope AnimationScope(const DesktopApplicationOptions& options) {
    if(!options.verification)return {};
    auto scope=options.verificationMinimizeScope;
    // An omitted verification fixture must never install desktop-wide hooks.
    if(!scope.threadId){scope.threadId=GetCurrentThreadId();scope.processId=GetCurrentProcessId();}
    return scope;
}
WallpaperSessionOptions WallpaperOptions(const DesktopApplicationOptions& options,bool balancedMode,
    std::function<void(std::string,std::string)> downloaded,
    std::function<void(std::string,std::string,std::function<void(std::string)>)> authorize) {
    auto wallpaper=options.wallpaperOptions;
    wallpaper.verification=options.verification;
    wallpaper.balancedMode=balancedMode;
    if(!wallpaper.downloadCompleted)wallpaper.downloadCompleted=std::move(downloaded);
    if(!options.verification)wallpaper.authorizeDownload=std::move(authorize);
    return wallpaper;
}
ApplicationSettingsOptions SettingsOptions(const DesktopApplicationOptions& options,
    std::function<bool(unsigned)> panelShortcut) {
    auto settings=options.applicationSettings;
    settings.verification=options.verification;
    settings.applyPanelShortcut=std::move(panelShortcut);
    return settings;
}
AccountSessionOptions AccountOptions(const DesktopApplicationOptions& options) {
    auto account=options.accountOptions;account.verification=options.verification;return account;
}
MusicSessionOptions MusicOptions(const DesktopApplicationOptions& options,
                                 std::function<void()> wake) {
    auto music = options.music;
    if (!music.wake) music.wake = std::move(wake);
    return music;
}
MusicProviderAccountOptions MusicAccountOptions(const DesktopApplicationOptions& options,
                                                std::function<void()> wake) {
    auto accounts = options.musicAccounts;
    accounts.verification = options.verification;
    accounts.wake = std::move(wake);
    if (!accounts.verification && !accounts.execute)
        accounts.runtime = SharedFoliaMusicRuntime(accounts.root);
    return accounts;
}
MusicBackgroundSessionOptions MusicBackgroundOptions(const DesktopApplicationOptions& options,
                                                      std::function<void()> wake) {
    auto background = options.musicBackground;
    background.verification = options.verification;
    background.initiallyVisible = false;
    background.wake = std::move(wake);
    if(background.wallpaperLibraryRoot.empty())background.wallpaperLibraryRoot=options.wallpaperOptions.root;
    return background;
}
MusicFontAssetSessionOptions MusicFontOptions(const DesktopApplicationOptions& options,
                                             std::function<std::vector<std::string>()> selected) {
    auto fonts=options.musicFonts;
    fonts.verification=options.verification;
    if(!fonts.selectedFamilies)fonts.selectedFamilies=std::move(selected);
    return fonts;
}
UpdateNotificationOptions UpdateOptions(const DesktopApplicationOptions& options,
                                       UpdateNotificationSession::RequestCheck check,
                                       std::function<bool(const update_notification::Notice&)> show,
                                       std::function<bool(const update_notification::Notice&)> automatic,
                                       std::function<bool()> enabled) {
    auto notifications=options.updateNotification;notifications.verification=options.verification;
    // Only an explicitly injected update transport may drive a verification schedule.
    if(options.verification&&options.applicationSettings.testPorts.updates&&!notifications.testPorts.requestCheck)
        notifications.testPorts.requestCheck=std::move(check);
    if(!notifications.showInApp)notifications.showInApp=std::move(show);
    if(!notifications.showAutomatic)notifications.showAutomatic=std::move(automatic);
    if(!notifications.automaticEnabled)notifications.automaticEnabled=std::move(enabled);
    // Lite build: the update channel was removed from Settings, so never schedule
    // an automatic update check that could surface a timeout in the UI.
    notifications.automaticEnabled=[](){return false;};
    return notifications;
}
}
struct DesktopApplication::State {
    void DrainMaterialCapturePermission() {
        const auto result=materialPermission.Drain();
        if(exiting||!result)return;
        if(result->native)DispatchNativeMaterial(*result->native,true);
        else Dispatch(result->command,true,result->target);
    }
    void DispatchNativeMaterial(NativeMaterialRequest request,bool permissionChecked=false){
        if(exiting)return;
        if(!permissionChecked&&materialPermission.Defer(request,thread,options.verification))return;
        if(request.target==NativeMaterialTarget::Note){
            if(const auto message=notes.HandleMaterialSelection(request))Post(*message);
        } else if(request.target==NativeMaterialTarget::MusicDesktop){
            if(const auto message=musicDesktop.HandleMaterialSelection(request))Post(*message);
            // An added music widget answers for its own window; the page shows the first only.
            else for(auto& extra:musicDesktopExtras)if(extra&&extra->HandleMaterialSelection(request))break;
        }
        Wake();
    }
    // Both desktop entry points use the same editor and TodoSession.
    void OpenIslandTodoEditor(const std::string& id,calendar::Date day,HWND sourceWindow=nullptr){
        if(exiting||!todos)return;
        if(islandEditor.IsOpen()){SetForegroundWindow(islandEditor.Handle());return;}
        const auto snapshot=todos->Read();
        if(!snapshot.writable)return;
        const auto& time=todos->Time();const auto now=WindowsLocalTime::NowMillis();
        todo::Command seed;seed.scope=snapshot.scope;std::optional<todo::TaskView> existing;
        if(!id.empty()){
            const auto found=std::find_if(snapshot.tasks.begin(),snapshot.tasks.end(),[&](const auto& t){return t.id==id&&!t.deletedAt;});
            if(found==snapshot.tasks.end())return;
            existing=*found;seed.id=found->id;seed.type=todo::CommandType::Update;
        } else {
            seed.patch.schedule=todo::DefaultSchedule(day,now,time);
            if(!seed.patch.schedule)return;
        }
        OpenIslandSheet(std::move(seed),std::move(existing),now,sourceWindow,TodoSheetWindow::Mode::Task,
            [this](const todo::Command& command){
                todo::CommandResult result;result.error=todo::Error::ReadOnly;
                if(exiting||!todos)return result;
                return todos->Dispatch(command);
            });
    }
    void OpenIslandSheet(todo::Command seed,std::optional<todo::TaskView> existing,todo::Millis now,
                         HWND sourceWindow,TodoSheetWindow::Mode mode,TodoSheetWindow::Save save,
                         std::optional<TodoSheetWindow::CountdownAppearance> countdownAppearance={}){
        HWND owner=sourceWindow;
        if(!owner&&mode==TodoSheetWindow::Mode::Task)owner=dynamicIsland.Handle();
        RECT anchor{};
        if(!IsWindow(owner)||!GetWindowRect(owner,&anchor))return;
        const unsigned dpi=GetDpiForWindow(owner);
        calendar::Preferences appearance;appearance.ActiveAppearance().material=calendar::Material::FrostedGlass;
        islandEditor.Open(instance,owner,anchor,dpi,appearance,todos->Time(),
            std::move(seed),now,std::move(existing),std::move(save),{},WindowsLocalTime::NowMillis,mode,countdownAppearance);
    }
    void OpenIslandCountdownEditor(HWND owner){
        if(exiting||!todos)return;
        if(islandEditor.IsOpen()){SetForegroundWindow(islandEditor.Handle());return;}
        const auto& time=todos->Time();const auto now=WindowsLocalTime::NowMillis();
        const auto current=dynamicIsland.CountdownSettings();
        const auto localNow=time.ToLocal(now);
        const auto date=current.date>0?calendar::AddDays({1970,1,1},current.date):
            (localNow?std::optional<calendar::Date>{localNow->date}:std::nullopt);
        if(!date)return;
        const auto schedule=todo::DefaultSchedule(*date,now,time);if(!schedule)return;
        todo::TaskView existing;existing.id="lume-countdown";existing.title=current.title;existing.schedule=*schedule;existing.day=*date;
        if(current.reminder){existing.reminder.kind=todo::ReminderKind::Relative;existing.reminder.leadMilliseconds=0;}
        todo::Command seed;seed.type=todo::CommandType::Update;seed.id=existing.id;
        std::optional<TodoSheetWindow::CountdownAppearance> appearance;
        const bool solid=current.style==IslandCountdownStyle::Violet;
        appearance.emplace();
        appearance->singleColor=solid;appearance->textColor=current.textColor;
        appearance->backgroundColor=solid?current.solidColor:current.backgroundColor;
        appearance->textAlpha=current.textAlpha;appearance->backgroundAlpha=solid?current.solidAlpha:current.backgroundAlpha;
        appearance->countUp=current.countUp;
        OpenIslandSheet(std::move(seed),std::move(existing),now,owner,TodoSheetWindow::Mode::Countdown,
            [this,date](const todo::Command& command){
                todo::CommandResult result;
                result.error=todo::Error::WriteFailed;
                if(exiting||command.type!=todo::CommandType::Update)return result;
                auto next=dynamicIsland.CountdownSettings();
                if(command.patch.title)next.title=*command.patch.title;
                auto target=*date;
                if(command.patch.schedule){
                    const auto local=todos->Time().ToLocal(command.patch.schedule->startAt);
                    if(!local){result.error=todo::Error::InvalidTime;return result;}
                    target=local->date;
                }
                next.date=calendar::DaysSinceUnixEpoch(target);
                if(next.date<=0){result.error=todo::Error::InvalidTime;return result;}
                if(command.patch.reminder)next.reminder=command.patch.reminder->kind!=todo::ReminderKind::None;
                if(const auto colors=islandEditor.CountdownColors()){
                    next.countUp=colors->countUp;
                    if(colors->singleColor){next.solidColor=colors->backgroundColor;next.solidAlpha=colors->backgroundAlpha;}
                    else{next.textColor=colors->textColor;next.backgroundColor=colors->backgroundColor;
                        next.textAlpha=colors->textAlpha;next.backgroundAlpha=colors->backgroundAlpha;}
                }
                if(dynamicIsland.SaveCountdownSettings(std::move(next))){
                    result.ok=result.committed=result.changed=true;result.error=todo::Error::None;
                }
                return result;
            },appearance);
    }
    // The countdown widget's title and date, in the editor the island's countdown uses.
    void OpenCountdownWidgetEditor(HWND owner,const countdown::Event& current,std::function<bool(std::string,int)> save){
        if(exiting||!todos)return;
        if(islandEditor.IsOpen()){SetForegroundWindow(islandEditor.Handle());return;}
        const auto& time=todos->Time();const auto now=WindowsLocalTime::NowMillis();
        const auto localNow=time.ToLocal(now);
        const auto date=current.date>0?calendar::AddDays({1970,1,1},current.date):
            (localNow?std::optional<calendar::Date>{localNow->date}:std::nullopt);
        if(!date)return;
        const auto schedule=todo::DefaultSchedule(*date,now,time);if(!schedule)return;
        todo::TaskView existing;existing.id="lume-countdown-widget";existing.title=current.title;existing.schedule=*schedule;existing.day=*date;
        todo::Command seed;seed.type=todo::CommandType::Update;seed.id=existing.id;
        OpenIslandSheet(std::move(seed),std::move(existing),now,owner,TodoSheetWindow::Mode::Countdown,
            [this,date,title=current.title,save=std::move(save)](const todo::Command& command){
                todo::CommandResult result;
                result.error=todo::Error::WriteFailed;
                if(exiting||command.type!=todo::CommandType::Update)return result;
                auto text=command.patch.title?*command.patch.title:title;
                // The widget keeps a short title: cut at a character boundary.
                if(text.size()>countdown::kTitleLimit){
                    std::size_t end=countdown::kTitleLimit;
                    while(end>0&&(static_cast<unsigned char>(text[end])&0xc0)==0x80)--end;
                    text.resize(end);
                }
                auto target=*date;
                if(command.patch.schedule){
                    const auto local=todos->Time().ToLocal(command.patch.schedule->startAt);
                    if(!local){result.error=todo::Error::InvalidTime;return result;}
                    target=local->date;
                }
                const int days=calendar::DaysSinceUnixEpoch(target);
                if(days<=0){result.error=todo::Error::InvalidTime;return result;}
                if(save(std::move(text),days)){result.ok=result.committed=result.changed=true;result.error=todo::Error::None;}
                return result;
            });
    }
    // Music from another player, for its minimized window in the Dock.
    std::optional<NowPlaying> NowPlayingCover() {
        const auto media=systemMedia.Snapshot();
        if(!media||media->app.empty()||media->artwork.empty())return std::nullopt;
        if(media->artwork!=dockCoverKey){dockCoverKey=media->artwork;dockCover=platform::windows::DecodeMediaArtwork(dockCoverKey);}
        if(!dockCover)return std::nullopt;
        return NowPlaying{media->app,dockCover};
    }
    DynamicIslandSessionOptions IslandOptions() {
        DynamicIslandSessionOptions value;
        value.preferencesPath=options.dynamicIslandPreferencesPath;
        value.notify=[this](const std::wstring& message){if(!exiting){Post(message);Wake();}};
        value.control=[this](dynamic_island::Action action,const dynamic_island::Media& media){
            const auto snapshot=music.Snapshot();
            if(exiting||!snapshot.current||snapshot.session!=media.session||snapshot.current->id!=media.id)return;
            ui::MusicPageCommand command;command.session=media.session;command.id=media.id;
            command.action=action==dynamic_island::Action::Previous?ui::MusicAction::Previous:
                action==dynamic_island::Action::Next?ui::MusicAction::Next:ui::MusicAction::Toggle;
            musicCommands.push_back(command);Wake();
        };
        if(!options.verification) {
            value.externalMedia=[this]{
                auto media=systemMedia.Snapshot();
                if(media)externalLyrics.Apply(*media);
                else externalLyrics.Clear();
                return media;
            };
            value.externalControl=[this](dynamic_island::Action action){systemMedia.Control(action);};
            value.externalSetPlaying=[this](bool playing){systemMedia.SetPlaying(playing);};
        }
        value.openSettings=[this]{Open(ManagerPage::DynamicIsland);};
        value.openUpdateSettings=[this]{Open(ManagerPage::About);};
        value.openReminderSettings=[this]{
            if(exiting)return;
            islandSettingsSection="notifications";
            Open(ManagerPage::DynamicIsland);
        };
        value.openPomodoroSettings=[this]{Open(ManagerPage::Pomodoro);};
        value.openCountdownSettings=[this]{
            if(exiting)return;
            const auto island=dynamicIsland.Handle();
            OpenIslandCountdownEditor(IsWindow(island)?island:window.Handle());
        };
        value.editWidget=[this](dynamic_island::ExpandedWidget widget,HWND owner){
            if(widget==dynamic_island::ExpandedWidget::Countdown){OpenIslandCountdownEditor(owner);return;}
            islandSettingsSection=dynamic_island::ExpandedWidgetIds[static_cast<std::size_t>(widget)];
            Open(ManagerPage::DynamicIsland);
        };
        value.previewWallpaper=[] {
            wchar_t executable[32768]{};
            const auto length=GetModuleFileNameW(nullptr,executable,32768);
            if(!length||length>=32768)return std::wstring{};
            return (std::filesystem::path(executable).parent_path()/L"ui/assets/island-preview/forest.jpg").wstring();
        };
        // Same store as the calendar and today todo widgets: reads go to it on
        // demand and toggles dispatch through it, so every view stays in sync.
        value.todos.forDay=[this](calendar::Date day){return exiting?std::vector<platform::windows::IslandTodo>{}:islandTodos.ForDay(day);};
        value.todos.find=[this](const std::string& id)->std::optional<platform::windows::IslandTodo>{if(exiting)return std::nullopt;return islandTodos.Find(id);};
        value.todos.hasTodos=[this](calendar::Date day){return !exiting&&islandTodos.HasTodos(day);};
        value.todos.toggle=[this](const platform::windows::IslandTodo& row){if(!exiting)islandTodos.Toggle(row);};
        value.todos.openCalendar=[this]{if(!exiting)Open(ManagerPage::Calendar);};
        value.todos.openTask=[this](const std::string& id){if(!exiting&&!calendar->OpenTodo(id))Open(ManagerPage::Calendar);};
        value.todos.writable=[this]{return !exiting&&todos&&todos->Read().writable;};
        value.todos.edit=[this](const std::string& id,calendar::Date day){OpenIslandTodoEditor(id,day);};
        value.todos.remove=[this](const platform::windows::IslandTodo& row){if(!exiting)islandTodos.Remove(row);};
        // Weather page: a bounded projection of the weather component's current
        // reading. Reads are on demand, so the island adds no fetching of its own.
        value.weather=[this]{return exiting?dynamic_island::Weather{}:IslandWeather(weather->Reading());};
        value.weatherUpdatedAt=[this]{
            const auto reading=weather->Reading();
            if(exiting||!reading.snapshot)return std::uint64_t{0};
            const auto& data=*reading.snapshot;const auto observed=std::min(data.updatedAt,data.validAt);
            return observed>0?static_cast<std::uint64_t>(observed):std::uint64_t{0};
        };
        value.openWeatherSettings=[this]{if(!exiting)Open(ManagerPage::Weather);};
        value.openPerformanceSettings=[this]{if(!exiting)Open(ManagerPage::Performance);};
        value.weatherActive=[this](bool active){islandWeatherConsumer=active;SyncWeatherConsumers();};
        return value;
    }
    void CalendarWeatherChanged() {
        bool active=false;
        calendar.ForEach([&](CalendarSession& session){active=active||session.WeatherRequested();});
        calendarWeatherConsumer=active;SyncWeatherConsumers();if(active)RefreshCalendarWeather();
    }
    void SyncWeatherConsumers() {
        if(!exiting)weather->SetSharedConsumer(islandWeatherConsumer||calendarWeatherConsumer);
    }
    void RefreshCalendarWeather() {
        if(exiting||!calendarWeatherConsumer)return;
        const auto shared=IslandWeather(weather->Reading());
        platform::windows::CalendarWeather value;
        value.available=shared.available;value.failed=shared.failed;value.isDay=shared.isDay;
        value.hasRange=shared.hasRange;value.temperature=shared.temperature;
        value.low=shared.low;value.high=shared.high;value.code=shared.code;value.condition=shared.condition;
        calendar.ForEach([&](CalendarSession& session){session.SetWeather(value);});
    }
    State(HINSTANCE instance,DesktopApplicationOptions options):instance(instance),options(std::move(options)),
        diagnostics(diagnostics::FeatureEnabled ? this->options.diagnosticsPath : std::string{}),
        preferences(store.Load(this->options.clockPreferencesPath)),
        clock(this->options.clockPreferencesPath,ui::PageCommand::ClockInstanceFirst,ui::PageCommand::ClockEnable,
            [this](const std::wstring& message,bool attention){
                if(exiting)return;
                Post(message);if(attention)Open(ManagerPage::Clock);Wake();},
            [this,instance](std::string path,ClockSession::Notify notify){
                const auto open=[this,file=path]{if(!exiting){clock.Show(file);Open(ManagerPage::Clock);}};
                // The first time widget lives in the application's settings
                // file; an added one keeps a settings file of its own.
                if(path==this->options.clockPreferencesPath)
                    return std::make_unique<ClockSession>(instance,preferences.clock,[this](const settings::ClockSettings& value){
                        auto next=preferences;next.clock=value;
                        if(!store.Save(this->options.clockPreferencesPath,next))return false;
                        preferences=std::move(next);return true;
                    },std::move(notify),open);
                auto own=std::make_shared<settings::SettingsSnapshot>(store.Load(path));
                return std::make_unique<ClockSession>(instance,own->clock,[this,path,own](const settings::ClockSettings& value){
                    auto next=*own;next.clock=value;
                    if(!store.Save(path,next))return false;
                    *own=std::move(next);return true;
                },std::move(notify),open);},
            [](const ClockSession& session){return session.Snapshot().enabled;}),todos(std::make_shared<TodoSession>(this->options.calendarPreferencesPath)),
        calendar(this->options.calendarPreferencesPath,ui::PageCommand::CalendarInstanceFirst,ui::PageCommand::CalendarEnable,
            [this](const std::wstring& message,bool attention){Post(message);if(remindersStarted)reminders.UpdateAppearance(Appearance());if(attention)Open(ManagerPage::Calendar);Wake();},
            [this,instance](std::string path,CalendarSession::Notify notify){
                auto open=[this,file=path]{calendar.Show(file);Open(ManagerPage::Calendar);};
                auto session=std::make_unique<CalendarSession>(instance,std::move(path),std::move(notify),std::move(open),todos);
                // Any calendar on 样式四 keeps the shared weather reading alive.
                session->SetWeatherConsumer([this](bool){CalendarWeatherChanged();});
                return session;},
            [](const CalendarSession& session){return session.Snapshot().enabled;}),
        todayTodo(instance,this->options.todayTodoPreferencesPath,
            Notifier(),
            [this]{Open(ManagerPage::TodayTodo);},todos->Port(),nullptr,
            [this](const std::string& id,calendar::Date day,HWND owner){OpenIslandTodoEditor(id,day,owner);}),
        performance(this->options.performancePreferencesPath,ui::PageCommand::PerformanceInstanceFirst,ui::PageCommand::PerformanceEnable,
            Notifier(ManagerPage::Performance),
            [this,instance](std::string path,PerformanceSession::Notify notify){
                // 打开设置 on a widget shows that widget's settings.
                auto open=[this,file=path]{performance.Show(file);Open(ManagerPage::Performance);};
                return std::make_unique<PerformanceSession>(instance,std::move(path),std::move(notify),std::move(open));},
            [](const PerformanceSession& session){return session.Snapshot().enabled;}),
        pomodoro(this->options.pomodoroPreferencesPath,ui::PageCommand::PomodoroInstanceFirst,ui::PageCommand::PomodoroEnable,
            Notifier(ManagerPage::Pomodoro),
            [this,instance](std::string path,PomodoroSession::Notify notify){
                auto open=[this,file=path]{pomodoro.Show(file);Open(ManagerPage::Pomodoro);};
                auto session=std::make_unique<PomodoroSession>(instance,std::move(path),std::move(notify),std::move(open));
                session->SetCompletionHandler([this](pomodoro::Phase phase){
                    if(!exiting)dynamicIsland.RecordPomodoroReminder(phase);
                });
                return session;
            },
            [](const PomodoroSession& session){return session.Snapshot().enabled;}),
        countdown(this->options.countdownPreferencesPath,ui::PageCommand::CountdownInstanceFirst,ui::PageCommand::CountdownEnable,
            Notifier(ManagerPage::Countdown),
            [this,instance](std::string path,CountdownSession::Notify notify){
                auto open=[this,file=path]{countdown.Show(file);Open(ManagerPage::Countdown);};
                auto session=std::make_unique<CountdownSession>(instance,std::move(path),std::move(notify),std::move(open));
                session->SetEditor([this](HWND owner,const countdown::Event& current,std::function<bool(std::string,int)> save){
                    OpenCountdownWidgetEditor(owner,current,std::move(save));});
                return session;},
            [](const CountdownSession& session){return session.Snapshot().enabled;}),
        moments(this->options.momentsPreferencesPath,ui::PageCommand::MomentsInstanceFirst,ui::PageCommand::MomentsEnable,
            Notifier(ManagerPage::Moments),
            [this,instance](std::string path,MomentsSession::Notify notify){
                auto open=[this,file=path]{moments.Show(file);Open(ManagerPage::Moments);};
                return std::make_unique<MomentsSession>(instance,std::move(path),std::move(notify),std::move(open));},
            [](const MomentsSession& session){return session.Snapshot().enabled;}),
        spectrum(this->options.spectrumPreferencesPath,ui::PageCommand::SpectrumInstanceFirst,ui::PageCommand::SpectrumEnable,
            Notifier(ManagerPage::Spectrum),
            [this,instance](std::string path,SpectrumSession::Notify notify){
                // 打开设置 on a widget shows that widget's settings.
                auto open=[this,file=path]{spectrum.Show(file);Open(ManagerPage::Spectrum);};
                return std::make_unique<SpectrumSession>(instance,std::move(path),std::move(notify),std::move(open));},
            [](const SpectrumSession& session){return session.Snapshot().window.enabled;}),
        almanac(this->options.almanacPreferencesPath,ui::PageCommand::AlmanacInstanceFirst,ui::PageCommand::AlmanacEnable,
            Notifier(ManagerPage::Almanac),
            [this,instance](std::string path,AlmanacSession::Notify notify){
                // 打开设置 on a widget shows that widget's settings.
                auto open=[this,file=path]{almanac.Show(file);Open(ManagerPage::Almanac);};
                return std::make_unique<AlmanacSession>(instance,std::move(path),std::move(notify),std::move(open));},
            [](const AlmanacSession& session){return session.Snapshot().enabled;}),
        weather(this->options.weatherPreferencesPath,ui::PageCommand::WeatherInstanceFirst,ui::PageCommand::WeatherEnable,
            [this](const std::wstring& message,bool attention){Post(message);if(attention)Open(ManagerPage::Weather);dynamicIsland.RefreshWeather();RefreshCalendarWeather();Wake();},
            [this,instance](std::string path,WeatherSession::Notify notify){
                // 打开设置 on a widget shows that widget's settings.
                auto open=[this,file=path]{weather.Show(file);Open(ManagerPage::Weather);};
                return std::make_unique<WeatherSession>(instance,std::move(path),std::move(notify),std::move(open));},
            [](const WeatherSession& session){return session.Snapshot().window.enabled;}),
        organizer(instance,this->options.organizerPreferencesPath,
            Notifier(ManagerPage::Organizer),
            [this]{Open(ManagerPage::Organizer);},nullptr,{},{},!this->options.verification),
        radial(instance,[this]{auto value=this->options.radial;value.verification=this->options.verification;return value;}(),
            Notifier(ManagerPage::Radial),
            [this](bool shortcut){radialShortcutSettings=shortcut;Open(ManagerPage::Radial);}),
        dock(instance,[this]{auto value=this->options.dock;value.verification=this->options.verification;
                value.animationScope=AnimationScope(this->options);
                value.managerWindow=[this]{return window.Handle();};
                if(!value.nowPlaying)value.nowPlaying=[this]{return NowPlayingCover();};return value;}(),
            Notifier(ManagerPage::Dock),
            [this]{Open(ManagerPage::Home);},[this]{Open(ManagerPage::Dock);},[this]{return visible;}),
        systemMedia(),
        dynamicIsland(instance, IslandOptions()),
        desktopIcons(instance,this->options.desktopIconsPreferencesPath,
            Notifier(ManagerPage::Icons),
            nullptr,this->options.verification&&this->options.verificationDesktopIcons?
                this->options.verificationDesktopIcons:FindDesktopIconsTargets),
        taskbar(instance,TaskbarConfiguration(this->options),
            Notifier(ManagerPage::Taskbar),
            nullptr,this->options.verification?this->options.verificationTaskbar:TaskbarRuntime::PortFactory{}),
        minimize(instance,this->options.minimizePreferencesPath,
            Notifier(ManagerPage::MinimizeAnimation),
            nullptr,AnimationScope(this->options)),
        applicationSettings(instance,SettingsOptions(this->options,
                [this](unsigned code){return ApplyPanelShortcut(code);}),
            [this](const std::wstring& message){
                if(!applicationSettings.HasWork()) {
                    const auto settings=applicationSettings.Preferences();
                    window.SetInterfaceScale(settings.interfaceScale);
                    SetGamePreferences(settings);
                    ReconcilePanelShortcut();
                }
                Post(message);
                if(!exiting){dynamicIsland.SetEnglish(applicationSettings.Preferences().language=="en");lume::platform::windows::TodoSheetWindow::SetEnglish(applicationSettings.Preferences().language=="en");lume::platform::windows::ControlCenterWindow::SetEnglish(applicationSettings.Preferences().language=="en");updateNotifications.SetLanguage(applicationSettings.Preferences().language=="en");updateNotifications.Wake();Wake();}
            },
            [this](bool balanced){return wallpaper.SetBalancedMode(balanced);}),
        wallpaper(instance,WallpaperOptions(this->options,applicationSettings.BalancedMode(),
            [this](std::string id,std::string source){if(!exiting)account.RecordWallpaperDownload(std::move(id),std::move(source));},
            [this](std::string id,std::string source,std::function<void(std::string)> completed){
                if(exiting){completed("WALLPAPER_CANCELLED");return;}
                account.AuthorizeWallpaperDownload(std::move(id),std::move(source),std::move(completed));}),
            Poster()),
        musicBackground(MusicBackgroundOptions(this->options,[this]{Wake();}),files),
        account(instance,AccountOptions(this->options),
            Poster()),
        music(PlaybackOptions()),
        musicAccounts(MusicAccountOptions(this->options,[this]{Wake();})),
        musicOnline(OnlineOptions()),
        musicLibrary(LibraryOptions()),
        appInstance(instance),
        musicDesktop(instance,DesktopMusicOptions(),
            [this](const ui::MusicPageCommand& command){MusicDesktopCommand(command);},[this]{Open(ManagerPage::MusicDesktop);}),
        notes(instance,NotesSessionOptions{this->options.notesPath,this->options.notesWidgetPath,this->options.verification,nullptr,
            Poster()}),
        musicPreferences(std::filesystem::u8path(this->options.musicPreferencesPath),files),
        musicFonts(MusicFontOptions(this->options,[this]{return SelectedFontFamilies();})),
        updateNotifications(instance,UpdateOptions(this->options,[this](bool manual){return RequestUpdate(manual);},
            [this](const update_notification::Notice& notice){return PresentUpdate(notice);},
            [this](const update_notification::Notice& notice){return !exiting&&dynamicIsland.ShowUpdateNotice(notice.version);},
            [this]{return !exiting&&applicationSettings.Preferences().updateReminders&&dynamicIsland.UpdateRemindersEnabled();}),
            [this](bool manual){return RequestUpdate(manual);},[this]{Wake();}),
        reminders(instance,files,todos->BaseDirectory().empty()?std::string{}:todos->BaseDirectory()+"/local/reminder-ledger.json",
            LocalReminderPorts{[this]{return todos->Read();},&todos->Time(),WindowsLocalTime::NowMillis,
                [this]{todos->RefreshTime();},[this](const std::string& id){return !exiting&&calendar->OpenTodo(id);},
                [this]{ReminderStatus();Wake();},
                this->options.verification ? this->options.verificationReminderAllowed : std::function<bool()>{},
                // With the dynamic island on, reminders appear in it instead of the popup.
                [this](const ReminderNotice& notice){return !exiting&&dynamicIsland.ShowNotice(notice.taskId,notice.title,notice.time);},
                [this](const ReminderNotice& notice){if(!exiting)dynamicIsland.RecordTodoReminder(notice.title,notice.time,notice.taskId);}}) {
        applicationSettings.SetUpdateObserver([this](bool manual,const application_settings::ManifestResult& result){
            if(exiting)return;
            updateNotifications.SetLanguage(applicationSettings.Preferences().language=="en");
            updateNotifications.OnCheckCompleted(manual,result);
        });
        todos->SetChanged([this]{
            if(exiting)return;
            islandTodos.Changed();
            calendar.ForEach([](CalendarSession& session){session.RefreshTodos();});todayTodo.Refresh();dynamicIsland.RefreshTodos();
            if(remindersStarted)reminders.Refresh();
            if(ready&&visible)Post(todoBoard.State());
        });
        window.ConfigureWallpaper(
            [this](const ui::WallpaperPageCommand& command){
                if(exiting)return;
                if(command.action==ui::WallpaperAction::Stats||command.action==ui::WallpaperAction::Like||
                    command.action==ui::WallpaperAction::EndStats) {
                    if(command.action!=ui::WallpaperAction::EndStats&&!wallpaper.IsOfficialId(command.id)) {
                        account.HandleWallpaper({ui::WallpaperAction::EndStats});return;
                    }
                    account.HandleWallpaper(command);
                }
                else wallpaper.HandlePage(command,window.Handle());
            },
            wallpaper.MediaDirectory(),
            [this](std::vector<std::wstring> paths){wallpaper.HandleDroppedFiles(std::move(paths));});
        window.ConfigureMusicDrop([this](std::vector<std::wstring> paths){
            if(!this->options.musicLibrary.root.empty()) {
                if(!musicLibrary.Import(std::move(paths)))musicLibraryCoordinator.Failure("busy");
            }
            else if(this->options.verification)music.ImportLocalFiles(std::move(paths));
        });
        window.ConfigureMusicFonts(musicFonts.AssetDirectory().wstring(),
            [this](std::wstring_view filename){return musicFonts.AssetSize(filename);});
        window.SetInterfaceScale(applicationSettings.Preferences().interfaceScale);
        window.ConfigureThreadWake(lume::window_ids::ShellWakeMessage,[this]{DrainPendingWork();});
        window.ConfigureApplicationCommands([this](std::wstring_view message){
            if(exiting)return;
            if(const auto windhawk=ParseWindhawkCommand(message)){HandleWindhawkCommand(*windhawk);return;}
            if(const auto report=ParseDiagnosticReportCommand(message)) {
                if(report->action=="open-logs")OpenLogFolder();
                else if(report->action=="copy")StartDiagnosticJob(DiagnosticJob::Copy,report->note);
                else if(report->action=="self-check")StartDiagnosticJob(DiagnosticJob::Check,{});
                else StartDiagnosticJob(DiagnosticJob::Report,report->note);
                return;
            }
            if(const auto diagnosticsAction=diagnostics::ParseCommand(message)) {
                if(!diagnostics::FeatureEnabled)return;
                if(*diagnosticsAction==diagnostics::Action::Clear)diagnosticOperations.Clear();
                PostDiagnosticsState();
            } else if(const auto command=ui::ParseApplicationSettingsPageJson(message)) {
                if(command->action==ui::ApplicationSettingsAction::PreviewInterfaceScale) {
                    window.SetInterfaceScale(command->scalePercent);
                    return;
                }
                if(command->action==ui::ApplicationSettingsAction::CheckUpdate&&updateNotifications.RequestManual()) {
                    if(!exiting)Post(applicationSettings.State());
                } else if(const auto reply=applicationSettings.HandlePage(*command,window.Handle()))Post(*reply);
            } else if(const auto rename=ui::ParseOrganizerRenamePageJson(message)) {
                if(const auto reply=organizer.RenameFromPage(*rename)){Post(*reply);Wake();}
            } else if(const auto accountCommand=ui::ParseAccountPageJson(message))account.HandlePage(*accountCommand,window.Handle());
            else if(const auto notificationReply=dynamicIsland.HandleNotifications(message)){
                Post(*notificationReply);updateNotifications.Wake();
            }
            else if(const auto toolsReply=dynamicIsland.HandleTools(message))Post(*toolsReply);
            else if(const auto glassReply=glassSettings.Handle(message))Post(*glassReply);
            else if(const auto boardReply=todoBoard.Handle(message))Post(*boardReply);
            else if(const auto providerCommand=ParseMusicProviderAccountCommand(message)) {
                Post(musicAccounts.HandlePage(*providerCommand));
                musicOnline.AccountsChanged();
            }
            else if(const auto onlineCommand=ParseMusicOnlineCommand(message)) {
                Post(musicOnline.HandlePage(*onlineCommand));
            }
            else if(const auto libraryCommand=ui::ParseMusicLibraryCommand(message)) {
                musicLibraryCoordinator.Command(*libraryCommand);
            }
            else if(const auto replies=NotesReply(message)) {
                for(const auto& reply:*replies)Post(reply);
            }
            else if(const auto reply=musicDesktop.HandleMessage(std::wstring(message))) {
                Post(*reply);
            }
            else if(const auto systemFontsReply=music::fonts::HandleMusicSystemFonts(message)) {
                Post(*systemFontsReply);
            }
            else if(const auto fontReply=musicFonts.HandleMessage(message,window.Handle())) {
                Post(*fontReply);
            }
            else if(const auto backgroundCommand=ui::ParseMusicBackgroundPageJson(message)) {
                Post(musicBackground.HandlePage(*backgroundCommand,window.Handle()));
            }
            else if(const auto preferencesCommand=ui::ParseMusicPreferencesPageJson(message)) {
                Post(musicPreferences.HandlePage(*preferencesCommand));
            } else if(const auto musicCommand=ui::ParseMusicPageJson(message)) {
                if(musicCommand->action==ui::MusicAction::Close ||
                   (musicCommand->action==ui::MusicAction::Visibility&&!musicCommand->flag)) {
                    musicAccounts.CancelActive();musicFonts.Cancel();
                    musicOnline.Cancel();
                    musicLibrary.SetVisible(false);
                    musicBackground.CancelActive();musicBackground.SetVisible(false);
                } else if(musicCommand->action==ui::MusicAction::Open ||
                          (musicCommand->action==ui::MusicAction::Visibility&&musicCommand->flag)) {
                    musicBackground.SetVisible(true);
                    musicLibrary.SetVisible(true);
                    Post(musicBackground.State());
                }
                musicCommands.push_back(*musicCommand);
                Wake();
            }
        });
        const MaterialSelectionHandler selectMaterial=[this](ui::PageCommand command,HWND source){Dispatch(command,false,source);};
        const NativeMaterialSelectionHandler selectNativeMaterial=[this](NativeMaterialRequest request){DispatchNativeMaterial(std::move(request));};
        notes.SetMaterialSelectionHandler(selectNativeMaterial);
        musicDesktop.SetMaterialSelectionHandler(selectNativeMaterial);
        calendar.SetMaterialSelectionHandler(selectMaterial);
        calendar.SetOwner([this]{return window.Handle();});
        // Each widget has its own glass settings and corner radius; the page
        // edits those of the widget it shows.
        {
            namespace scope=lume::platform::windows::glass_scope;
            const auto reset=[this](uint32_t which){glassSettings.ResetScope(which);glassSettings.Flush();};
            const auto changed=[this]{if(!exiting)Post(glassSettings.State());};
            weather.SetGlassKind(scope::Weather,reset,changed);
            performance.SetGlassKind(scope::Performance,reset,changed);
            almanac.SetGlassKind(scope::Almanac,reset,changed);
            calendar.SetGlassKind(scope::Calendar,reset,changed);
            clock.SetGlassKind(scope::Clock,reset,changed);
            pomodoro.SetGlassKind(scope::Pomodoro,reset,changed);
            countdown.SetGlassKind(scope::Countdown,reset,changed);
            moments.SetGlassKind(scope::Moments,reset,changed);
            // An organizer window that gets a scope of its own starts with the
            // organizer's settings, so nothing changes until it is tuned.
            organizer.SetGlassHandlers([this](uint32_t which){glassSettings.CopyScope(scope::Organizer,which);glassSettings.Flush();},changed);
            glassSettings.SetResolver([this](uint32_t kind){
                return kind==scope::Weather?weather.SelectedGlassScope():kind==scope::Performance?performance.SelectedGlassScope():
                    kind==scope::Almanac?almanac.SelectedGlassScope():kind==scope::Calendar?calendar.SelectedGlassScope():
                    kind==scope::Clock?clock.SelectedGlassScope():kind==scope::Pomodoro?pomodoro.SelectedGlassScope():
                    kind==scope::Countdown?countdown.SelectedGlassScope():kind==scope::Moments?moments.SelectedGlassScope():kind==scope::Organizer?organizer.SelectedGlassScope():kind;
            });
        }
        clock.SetOwner([this]{return window.Handle();});
        performance.SetMaterialSelectionHandler(selectMaterial);
        pomodoro.SetMaterialSelectionHandler(selectMaterial);
        countdown.SetMaterialSelectionHandler(selectMaterial);
        countdown.SetOwner([this]{return window.Handle();});
        moments.SetMaterialSelectionHandler(selectMaterial);
        moments.SetOwner([this]{return window.Handle();});
        almanac.SetMaterialSelectionHandler(selectMaterial);
        weather.SetMaterialSelectionHandler(selectMaterial);
        todayTodo.SetMaterialSelectionHandler(selectMaterial);
        organizer.SetMaterialSelectionHandler(selectMaterial);
        dock.SetMaterialSelectionHandler(selectMaterial);
        dynamicIsland.SetMaterialSelectionHandler(selectMaterial);
        radial.SetMaterialSelectionHandler(selectMaterial);
        window.ConfigureVisibility([this](bool visible){
            dynamicIsland.SetToolsVisible(visible&&ready&&!exiting);
            if(!visible)materialPermission.Cancel();
            if(!visible)dynamicIsland.ReleasePreview();
            if(!visible){radial.CancelCapture();musicAccounts.CancelActive();musicOnline.Cancel();musicLibrary.SetVisible(false);musicFonts.Cancel();musicBackground.CancelActive();musicBackground.SetVisible(false);}
            if(visible && ready && !exiting) {PostCurrentState();updateNotifications.RetryPresentation();}
        });
        ConfigureServiceLifecycle();
    }
    MusicSessionOptions PlaybackOptions() {
        auto value=MusicOptions(options,[this]{Wake();});
        if (!options.verification && !value.createHost) {
            auto runtime = SharedFoliaMusicRuntime(options.musicAccounts.root);
            value.issuedSource = [runtime](std::string_view source) { return runtime->SourceAllowed(source); };
        }
        value.analysisActive=[this]{ return dynamicIsland.AnalysisActive(); };
        if(!value.resolveSource && !value.resolveAudioSource)value.resolveAudioSource=[this](const auto& track,auto quality,const auto& cancelled){
            return musicOnline.ResolveAudioSource(track,quality,cancelled);
        };
        if(!value.readOnlineLyrics)value.readOnlineLyrics=[this](const auto& track,const auto& cancelled){
            return musicOnline.LoadLyrics(track,cancelled);
        };
        return value;
    }
    std::optional<std::vector<std::wstring>> NotesReply(std::wstring_view message) {
        if(!options.notesVisible)return {};
        return notes.HandleMessage(std::wstring(message));
    }
    std::optional<std::wstring> RadialReply(ui::PageCommand command) {
        if(!options.radialVisible)return {};
        return radial.HandlePage(command);
    }
    MusicOnlineOptions OnlineOptions() {
        auto value=options.musicOnline;
        value.verification=options.verification;
        if (!value.verification && !value.execute) value.runtime = SharedFoliaMusicRuntime(options.musicAccounts.root);
        if(!value.acquire)value.acquire=[this](auto provider){return musicAccounts.AcquireCredentials(provider);};
        if(!value.current)value.current=[this](const auto& lease){return musicAccounts.IsCurrent(lease);};
        value.wake=[this]{Wake();};
        value.play=[this](std::vector<music::Track> tracks,std::string id,std::string action){
            if(action=="play")music.PlayTracks(std::move(tracks),std::move(id));
            else music.EnqueueTracks(std::move(tracks),action=="insertNext");
            Wake();
        };
        return value;
    }
    MusicLibraryWorkerOptions LibraryOptions() {
        auto value=options.musicLibrary;
        value.wake=[this]{Wake();};
        return value;
    }
    MusicDesktopSessionOptions DesktopMusicOptions() {
        auto value=options.musicDesktop;
        value.verification=options.verification;
        value.notify=[this](const auto& state){if(!exiting)Post(state);};
        value.wake=[this]{Wake();};
        value.create=[this]{CreateMusicDesktop();};
        return value;
    }
    // The session number of another program's music in a music widget; Nova's
    // own sessions count up from one.
    static constexpr std::uint64_t kExternalMusicSession=0xFFFFFFFFFFFFFF00ull;
    bool MusicWidgetOnDesktop()const{
        if(musicDesktop.Enabled())return true;
        for(const auto& extra:musicDesktopExtras)if(extra&&extra->Enabled())return true;
        return false;
    }
    // What another player is playing, as the music widget's snapshot; nothing
    // while Nova has a track of its own or no other player is active.
    std::optional<music::MusicSnapshot> ExternalMusic(const music::MusicSnapshot& own){
        if(own.current||options.verification||!MusicWidgetOnDesktop())return std::nullopt;
        const auto media=systemMedia.Snapshot();
        if(!media||!media->available||media->app.empty()||media->id.empty()||media->id.size()>128)return std::nullopt;
        music::Track track;
        track.id=media->id;track.title=Utf8(media->title);track.artist=Utf8(media->artist);track.artwork=media->artwork;
        track.duration=std::isfinite(media->duration)&&media->duration>0?media->duration:0;
        music::MusicSnapshot shown;
        shown.session=kExternalMusicSession;shown.current=track;shown.queue={track};
        shown.playing=media->playing;shown.status=media->playing?music::PlaybackStatus::Playing:music::PlaybackStatus::Paused;
        shown.position=media->positionKnown&&std::isfinite(media->position)?std::max(0.0,media->position):0;
        return shown;
    }
    void FeedMusicWidgets(const music::MusicSnapshot& own){
        const auto other=ExternalMusic(own);
        const auto& shown=other?*other:own;
        musicDesktop.Update(shown,other.has_value());
        for(auto& extra:musicDesktopExtras)if(extra&&extra->Enabled())extra->Update(shown,other.has_value());
    }
    // Once a second: another player's track, position and state are only
    // learnt by asking. Nova's own playback arrives through DrainPendingWork.
    inline static State* externalMusicOwner=nullptr;
    static void CALLBACK ExternalMusicTick(HWND,UINT,UINT_PTR,DWORD){
        auto* self=externalMusicOwner;
        if(!self||self->exiting||self->appliedGameIdle||!self->MusicWidgetOnDesktop())return;
        const auto own=self->music.Snapshot();
        if(!own.current)self->FeedMusicWidgets(own);
    }
    void MusicDesktopCommand(const ui::MusicPageCommand& command){
        if(command.session==kExternalMusicSession){
            if(exiting)return;
            // The widget shows another player: its buttons work that player.
            if(command.action==ui::MusicAction::Toggle)systemMedia.Control(dynamic_island::Action::Toggle);
            else if(command.action==ui::MusicAction::Previous)systemMedia.Control(dynamic_island::Action::Previous);
            else if(command.action==ui::MusicAction::Next)systemMedia.Control(dynamic_island::Action::Next);
            return;
        }
        const auto current=music.Snapshot();
        if(exiting||command.session!=current.session||!current.current||command.id!=current.current->id)return;
        musicCommands.push_back(command);Wake();
    }
    // The music widgets added with 新建音乐. Each keeps its own preferences in
    // "<music widget path>.instance-<n>.json"; the page knows the first only.
    std::string MusicDesktopExtraPath(std::size_t index)const{
        return options.musicDesktop.path+".instance-"+std::to_string(index+1)+".json";
    }
    std::unique_ptr<MusicDesktopSession> MakeMusicDesktopExtra(std::size_t index){
        auto value=DesktopMusicOptions();
        value.path=MusicDesktopExtraPath(index);
        value.mediaControls=false;
        value.notify={};
        auto session=std::make_unique<MusicDesktopSession>(appInstance,std::move(value),
            [this](const ui::MusicPageCommand& command){MusicDesktopCommand(command);},[this]{Open(ManagerPage::MusicDesktop);});
        session->SetMaterialSelectionHandler([this](NativeMaterialRequest request){DispatchNativeMaterial(std::move(request));});
        return session;
    }
    void RestoreMusicDesktopExtras(){
        if(options.musicDesktop.path.empty())return;
        std::error_code error;
        for(std::size_t index=0;index<musicDesktopExtras.size();++index){
            if(musicDesktopExtras[index]){musicDesktopExtras[index]->Restore();continue;}
            if(!std::filesystem::exists(std::filesystem::u8path(MusicDesktopExtraPath(index)),error))continue;
            auto session=MakeMusicDesktopExtra(index);
            session->Restore();
            // A closed widget's file stays until its slot is reused.
            if(session->Enabled()){session->Update(music.Snapshot());musicDesktopExtras[index]=std::move(session);}
        }
    }
    void CreateMusicDesktop(){
        if(exiting||options.musicDesktop.path.empty())return;
        for(std::size_t index=0;index<musicDesktopExtras.size();++index){
            if(musicDesktopExtras[index]&&musicDesktopExtras[index]->Enabled())continue;
            // The free slot starts from the defaults: its file goes, with the
            // backup the store would otherwise recover from.
            musicDesktopExtras[index].reset();
            std::error_code error;
            const auto file=std::filesystem::u8path(MusicDesktopExtraPath(index));
            const auto name=file.filename().wstring();
            std::vector<std::filesystem::path> stale;
            for(std::filesystem::directory_iterator entry(file.parent_path(),error),end;!error&&entry!=end;entry.increment(error))
                if(entry->path().filename().wstring().rfind(name,0)==0)stale.push_back(entry->path());
            for(const auto& path:stale)std::filesystem::remove_all(path,error);
            auto session=MakeMusicDesktopExtra(index);
            session->Restore();
            session->HandleMessage(L"{\"version\":1,\"scope\":\"music-desktop\",\"action\":\"setEnabled\",\"value\":true}");
            if(session->Enabled()){session->Update(music.Snapshot());musicDesktopExtras[index]=std::move(session);}
            Wake();
            return;
        }
    }
    std::vector<std::string> SelectedFontFamilies() {
        std::vector<std::string> result;
        const auto current=nlohmann::json::parse(musicPreferences.State());
        result.push_back(current.at("preferences").at("fontFamily").get<std::string>());
        // Deletion must preserve both durable preference generations.
        for(const auto& suffix:{std::string{},std::string{".bak"}}) {
            const auto path=options.musicPreferencesPath+suffix;
            if(options.musicPreferencesPath.empty())continue;
            std::error_code statusError;
            const auto status=std::filesystem::symlink_status(std::filesystem::u8path(path),statusError);
            if(statusError==std::errc::no_such_file_or_directory)continue;
            if(statusError || status.type()!=std::filesystem::file_type::regular)
                throw std::runtime_error("font references unavailable");
            std::string bytes;
            if(!files.ReadBounded(path,music::kMusicPreferencesMaxBytes,bytes))throw std::runtime_error("font references unavailable");
            const auto record=music::detail::ParseMusicPreferencesJson(bytes);
            music::MusicPreferences value;
            if(!music::DecodeMusicPreferences(record.at("preferences"),value))throw std::runtime_error("font references invalid");
            result.push_back(value.fontFamily);
        }
        return result;
    }
    bool RequestUpdate(bool manual){
        if(exiting||!applicationSettings.RequestUpdateCheck(manual))return false;
        Post(applicationSettings.State());return true;
    }
    bool PresentUpdate(const update_notification::Notice& notice){
        if(exiting)return false;
        // Never open/restore the manager for an asynchronous update result. A
        // user may have switched to a game since requesting a manual check.
        const auto manager=window.Handle();
        if(!notice.manual||!ready||!visible||!manager||IsIconic(manager)||
            GetAncestor(GetForegroundWindow(),GA_ROOT)!=manager)return true;
        using update_notification::NoticeKind;
        const char* kind=notice.kind==NoticeKind::Current?"current":
            notice.kind==NoticeKind::Available?"available":
            notice.kind==NoticeKind::Incompatible?"incompatible":
            notice.kind==NoticeKind::Disabled?"disabled":"error";
        const auto message=nlohmann::json{{"version",1},{"type","app-update-notice"},
            {"kind",kind},{"updateVersion",notice.kind==NoticeKind::Error?"":notice.version},
            {"error",notice.error},{"manual",notice.manual}}.dump(-1,' ',true);
        Post(std::wstring(message.begin(),message.end()));
        return !exiting;
    }
    // Every session callback that only forwards a state message to the page.
    std::function<void(const std::wstring&)> Poster(){return [this](const std::wstring& message){Post(message);Wake();};}
    // The same, and on attention brings the manager up on page.
    std::function<void(const std::wstring&,bool)> Notifier(std::optional<ManagerPage> page={}){
        return [this,page](const std::wstring& message,bool attention){Post(message);if(attention&&page)Open(*page);Wake();};
    }
    void ConfigureServiceLifecycle(){
        const auto start=[](auto& service){return [target=&service]{target->Restore();};};
        const auto stop=[](auto& service){return [target=&service]{
            if constexpr(std::is_same_v<decltype(target->Shutdown()),bool>)return target->Shutdown();
            else {target->Shutdown();return true;}
        };};
        // Registration is startup order. Priorities preserve the production
        // teardown order independently of how features are declared below.
        lifecycle.Add({"wallpaper",150,start(wallpaper),stop(wallpaper),[this]{return wallpaper.HasWork();}});
        lifecycle.Add({"clock",290,start(clock),stop(clock),[this]{return clock->Running();}});
        lifecycle.Add({"calendar",280,start(calendar),stop(calendar),[this]{return calendar->Running();}});
        lifecycle.Add({"performance",250,start(performance),stop(performance),[this]{return performance.Handle()!=nullptr;}});
        lifecycle.Add({"spectrum",260,start(spectrum),stop(spectrum),[this]{return spectrum.Handle()!=nullptr;}});
        lifecycle.Add({"pomodoro",262,start(pomodoro),stop(pomodoro),[this]{return pomodoro.Handle()!=nullptr;}});
        lifecycle.Add({"countdown",264,start(countdown),stop(countdown),[this]{return countdown.Handle()!=nullptr;}});
        lifecycle.Add({"moments",266,start(moments),stop(moments),[this]{return moments.Handle()!=nullptr;}});
        lifecycle.Add({"almanac",240,start(almanac),stop(almanac),[this]{return almanac.Handle()!=nullptr;}});
        lifecycle.Add({"today-todo",230,start(todayTodo),stop(todayTodo),[this]{return todayTodo.Handle()!=nullptr;}});
        lifecycle.Add({"weather",220,start(weather),stop(weather),[this]{return weather.Handle()!=nullptr;}});
        lifecycle.Add({"organizer",210,start(organizer),stop(organizer),[this]{return organizer.Handle()!=nullptr;}});
        lifecycle.Add({"desktop-icons",200,start(desktopIcons),stop(desktopIcons),[this]{return desktopIcons.Running()||desktopIcons.HasRecovery();}});
        lifecycle.Add({"taskbar",310,start(taskbar),stop(taskbar),[this]{return taskbar.HasWork()||(taskbar.Preferences().enabled&&taskbar.Preferences().transparentTaskbar);}});
        lifecycle.Add({"minimize",300,[this]{if(options.minimizeVisible)minimize.Restore();},stop(minimize),[this]{return minimize.Running();}});
        lifecycle.Add({"radial",30,[this]{if(options.radialVisible)radial.Restore();},stop(radial),[this]{return radial.Running();}});
        lifecycle.Add({"dock",40,start(dock),stop(dock),[this]{return dock.Running()||dock.Snapshot().enabled;}});
        lifecycle.Add({"island",50,[this]{
            const bool english=applicationSettings.Preferences().language=="en";
            dynamicIsland.SetEnglish(english);TodoSheetWindow::SetEnglish(english);ControlCenterWindow::SetEnglish(english);dynamicIsland.Restore();
        },stop(dynamicIsland),[this]{return dynamicIsland.Running();}});
        lifecycle.Add({"music-background",170,start(musicBackground),stop(musicBackground),[this]{return musicBackground.HasWork();}});
        lifecycle.Add({"music-library",110,[this]{if(!options.musicLibrary.root.empty())musicLibrary.Restore();},stop(musicLibrary),[this]{return musicLibrary.HasWork();}});
        lifecycle.Add({"music-desktop",70,[this]{if(!options.musicDesktop.path.empty()){musicDesktop.Restore();RestoreMusicDesktopExtras();}},
            [this]{for(auto& extra:musicDesktopExtras)if(extra)extra->Shutdown();musicDesktop.Shutdown();return true;},[this]{return musicDesktop.Running();}});
        lifecycle.Add({"notes",60,[this]{if(options.notesVisible)notes.Restore();},stop(notes),[this]{return notes.Active();}});
        lifecycle.Add({"application-settings",142,start(applicationSettings),stop(applicationSettings),[this]{return applicationSettings.HasWork();}});
        lifecycle.Add({"account",143,start(account),stop(account),[this]{return account.HasWork();}});
        lifecycle.Add({"diagnostic-jobs",10,{},stop(diagnosticJobs),{}});
        lifecycle.Add({"material-permission",20,{},[this]{materialPermission.Cancel();return true;},{}});
        lifecycle.Add({"music-fonts",80,{},stop(musicFonts),{}});
        lifecycle.Add({"music-save-queue",90,{},[this]{musicLibraryCoordinator.SaveQueue(music.Snapshot());return true;},{}});
        lifecycle.Add({"music",100,{},stop(music),[this]{return music.HasWork();}});
        lifecycle.Add({"music-online",120,{},stop(musicOnline),[this]{return musicOnline.HasWork();}});
        lifecycle.Add({"music-accounts",130,{},stop(musicAccounts),[this]{return musicAccounts.HasWork();}});
        lifecycle.Add({"update-notifications",140,{},[this]{updateNotifications.Shutdown();applicationSettings.SetUpdateObserver({});return true;},[this]{return updateNotifications.HasWork();}});
        lifecycle.Add({"settings-flush",144,{},[this]{applicationSettings.FlushPreferences();glassSettings.Flush();return true;},{}});
        lifecycle.Add({"settings-join",160,{},[this]{applicationSettings.JoinShutdown();return true;},{}});
        lifecycle.Add({"reminders",180,{},stop(reminders),[this]{return reminders.HasWork();}});
    }
    ~State(){todos->SetChanged({});lifecycle.Shutdown();}
    ReminderAppearance Appearance()const{
        const auto& p=calendar->Snapshot();ReminderAppearance out;
        const auto color=[](calendar::Rgba value){return RGB((value.rgb>>16)&255,(value.rgb>>8)&255,value.rgb&255);};
        out.foreground=color(p.TextColor());out.accent=color(p.HighlightColor());
        if(calendar.Handle())GetWindowRect(calendar.Handle(),&out.anchor);
        return out;
    }
    void ReminderStatus(){
        if(!ready||exiting)return;
        Post(reminders.Error()==LocalReminderError::None
            ?L"{\"version\":1,\"type\":\"reminder-status\",\"available\":true}"
            :L"{\"version\":1,\"type\":\"reminder-status\",\"available\":false}");
    }
    void Wake(){if(thread)PostThreadMessageW(thread,lume::window_ids::ShellWakeMessage,0,0);}
    void RecordDiagnosticMessage(std::string_view bytes) {diagnosticOperations.Record(bytes);}
    void Post(const std::wstring& message){
        TraceState(message);
        bool newEvent=false;
        bool mismatchChanged=false;
        if constexpr(diagnostics::FeatureEnabled) {
          const auto bytes=Utf8(message);
          if(!bytes.empty()) {
            const auto before=diagnostics.Snapshot();
            RecordDiagnosticMessage(bytes);
            const auto after=diagnostics.Snapshot();
            newEvent=LatestEventIdentity(before)!=LatestEventIdentity(after);
            mismatchChanged=before.value("mismatches",nlohmann::json::array())!=
                after.value("mismatches",nlohmann::json::array());
        } }
        window.Post(message);
        const auto observer=options.onMessage;
        if(options.verification&&observer)observer(message);
        if((newEvent||mismatchChanged)&&ready&&visible&&!exiting)PostDiagnosticsState();
        if(newEvent&&!visible&&!exiting)NotifyDiagnosticIssue();
    }
    // Each module state change that touches its health goes to the runtime
    // log, so a report shows when (and in which order) things went wrong.
    void TraceState(const std::wstring& message) {
        if(options.verification||message.size()>262144||message.find(L"-state\"")==std::wstring::npos)return;
        const auto value=nlohmann::json::parse(Utf8(message),nullptr,false);
        if(!value.is_object())return;
        const auto type=value.value("type",std::string{});
        if(type.size()<7||type.compare(type.size()-6,6,"-state")!=0||type.rfind("music",0)==0||type=="resource-snapshot")return;
        std::string signature;
        // The taskbar's screen edge and custom-position switch belong here too:
        // they are the only settings whose whole effect is invisible in this
        // signature, so a bug in them left no trace in the log at all.
        for(const auto* field:{"error","catalogError","weatherError","materialStatus","loadStatus","status","enabled","running","mode","pendingRecovery","customLocation","location"}) {
            const auto item=value.find(field);
            if(item==value.end())continue;
            if(item->is_string())signature+=std::string(" ")+field+"="+item->get<std::string>();
            else if(item->is_boolean())signature+=std::string(" ")+field+"="+(item->get<bool>()?"true":"false");
        }
        auto& last=tracedStates[type];
        if(signature.empty()||last==signature)return;
        last=signature;
        lume::platform::windows::diag::Log("state",type+signature);
    }
    nlohmann::json ModuleStates() {
        auto modules=nlohmann::json::object();
        for(const auto& snapshot:{clock.State(),calendar.State(),performance.State(),spectrum.State(),pomodoro.State(),countdown.State(),moments.State(),
            almanac.State(),todayTodo.State(),weather.State(),organizer.State(),dock.State(),desktopIcons.State(),
            taskbar.State(),minimize.State(),wallpaper.State(),applicationSettings.State()}) {
            const auto value=nlohmann::json::parse(Utf8(snapshot),nullptr,false);
            if(value.is_object())modules[value.value("type",std::string("unknown"))]=value;
        }
        return modules;
    }
    void PostReportState(const nlohmann::json& state) {
        auto message=state;message["version"]=1;message["type"]="diagnostic-report-state";
        const auto wide=Wide(message.dump(-1,' ',false,nlohmann::json::error_handler_t::replace));
        if(!wide.empty())window.Post(wide);
    }
    // Module snapshots are captured on the UI thread before entering the job session.
    DiagnosticReportInput DiagnosticInput(const std::string& note) {
        DiagnosticReportInput input;
        input.dataDirectory=std::filesystem::u8path(options.applicationSettings.dataDirectory);
        input.logDirectory=lume::platform::windows::diag::Directory();
        wchar_t executable[MAX_PATH]{};
        if(GetModuleFileNameW(nullptr,executable,MAX_PATH))input.installDirectory=std::filesystem::path(executable).parent_path();
        input.version=lume::application_settings::CurrentVersion;
        input.note=note;
        input.modules=ModuleStates();
        return input;
    }
    void CreateReport(const std::string& note){StartDiagnosticJob(DiagnosticJob::Report,note);}
    void StartDiagnosticJob(DiagnosticJob kind,const std::string& note) {
        const bool page=kind!=DiagnosticJob::StartupCheck;
        if(diagnosticJobs.Running()){if(page)PostReportState({{"status","working"},{"action",JobAction(kind)}});return;}
        if(page)PostReportState({{"status","working"},{"action",JobAction(kind)}});
        if(diagnosticJobs.Start(kind,DiagnosticInput(note),thread)==DiagnosticJobSession::StartResult::ThreadFailed&&page)
            PostReportState({{"status","failed"},{"action",JobAction(kind)},{"error","DIAGNOSTIC_REPORT_THREAD"}});
    }
    // ---- Windhawk integration -------------------------------------------------
    // The page sends one JSON object per command and WebView2 hands it over as a
    // JSON string literal, so the outer quotes are unwrapped and the inner text
    // parsed. Every payload the page sees has already had the CLI's
    // {schemaVersion,success,data} envelope removed here.
    struct WindhawkCommand {
        std::string action;
        std::string id;
        nlohmann::json payload=nlohmann::json::object();
    };

    static bool SafeWindhawkId(const std::string& id) {
        if(id.size()>96)return false;
        for(const char c:id) {
            const bool safe=(c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||
                c=='-'||c=='_'||c=='@'||c=='.';
            if(!safe)return false;
        }
        return true;
    }

    static std::optional<WindhawkCommand> ParseWindhawkCommand(std::wstring_view message) {
        if(message.size()<8||message.size()>262144)return std::nullopt;
        const auto outer=nlohmann::json::parse(Utf8(std::wstring(message)),nullptr,false);
        if(outer.is_discarded()||!outer.is_string())return std::nullopt;
        const auto inner=nlohmann::json::parse(outer.get<std::string>(),nullptr,false);
        if(inner.is_discarded()||!inner.is_object())return std::nullopt;
        if(inner.value("scope",std::string())!="windhawk")return std::nullopt;
        WindhawkCommand command;
        command.action=inner.value("action",std::string());
        command.id=inner.value("id",std::string());
        if(!SafeWindhawkId(command.id))return std::nullopt;
        static const char* const actions[]={"list","show","toggle","install","remove","update",
            "repo","versions","settingsSave","advancedSave","localizeApply","mcpProbe","copy","source","llmChat",
            "serviceState"};
        bool known=false;
        for(const auto* action:actions)if(command.action==action)known=true;
        if(!known)return std::nullopt;
        if(inner.contains("payload")&&inner["payload"].is_object())command.payload=inner["payload"];
        return command;
    }

    static std::wstring EnvironmentPath(const wchar_t* variable,const wchar_t* tail) {
        wchar_t buffer[1024]{};
        const DWORD length=GetEnvironmentVariableW(variable,buffer,1024);
        if(!length||length>=1024)return {};
        std::wstring path(buffer,length);
        path+=tail;
        return path;
    }

    static std::wstring WindhawkRepoCache() {
        std::wstring directory=EnvironmentPath(L"LOCALAPPDATA",L"\\Nova");
        if(directory.empty())return {};
        CreateDirectoryW(directory.c_str(),nullptr);
        return directory+L"\\windhawk-repo.json";
    }

    static std::wstring TemporaryJsonFile() {
        wchar_t directory[MAX_PATH]{};
        const DWORD length=GetTempPathW(MAX_PATH,directory);
        std::wstring path=length&&length<MAX_PATH?std::wstring(directory,length):std::wstring(L".\\");
        path+=L"lume-windhawk-payload.json";
        return path;
    }

    static bool ReadWholeFile(const std::wstring& path,std::string& text) {
        if(path.empty())return false;
        std::ifstream file(path,std::ios::binary);
        if(!file)return false;
        text.assign(std::istreambuf_iterator<char>(file),std::istreambuf_iterator<char>());
        return !text.empty();
    }
    static void WriteWholeFile(const std::wstring& path,const std::string& text) {
        if(path.empty())return;
        std::ofstream file(path,std::ios::binary|std::ios::trunc);
        if(!file)return;
        file.write(text.data(),static_cast<std::streamsize>(text.size()));
    }

    // Compiling a mod prints progress lines to stdout before the JSON answer, so
    // the payload is located instead of assumed to be the whole output.
    static nlohmann::json ParseCliOutput(const std::string& raw) {
        if(raw.empty())return nullptr;
        const auto direct=nlohmann::json::parse(raw,nullptr,false);
        if(!direct.is_discarded()&&direct.is_object())return direct;
        size_t end=raw.size();
        while(end>0) {
            const auto start=raw.rfind('{',end-1);
            if(start==std::string::npos)break;
            int depth=0;
            size_t stop=start;
            bool inString=false;
            for(size_t i=start;i<raw.size();i++) {
                const char c=raw[i];
                if(c=='"'&&(i==0||raw[i-1]!='\\'))inString=!inString;
                if(inString)continue;
                if(c=='{')depth++;
                else if(c=='}') {depth--;if(depth==0) {stop=i;break;}}
            }
            if(stop>start) {
                const auto document=nlohmann::json::parse(raw.substr(start,stop-start+1),nullptr,false);
                if(!document.is_discarded()&&document.is_object())return document;
            }
            if(start==0)break;
            end=start;
        }
        return nullptr;
    }

    // Runs the CLI and returns the payload with its envelope stripped. A null
    // result means the call failed or the CLI reported success=false; `error`
    // keeps the CLI's own message so the UI can say why instead of spinning.
    static nlohmann::json CliDataEx(const std::string& arguments,unsigned timeoutMs,std::string& error) {
        const std::string raw=lume::platform::windows::RunWindhawkCli(arguments,timeoutMs);
        const auto document=ParseCliOutput(raw);
        if(document.is_discarded()||!document.is_object()) {
            if(error.empty()&&!raw.empty())error=raw.substr(0,400);
            return nullptr;
        }
        if(!document.value("success",false)) {
            if(const auto entry=document.find("error");entry!=document.end()&&entry->is_object()) {
                error=entry->value("message",std::string());
                const std::string code=entry->value("code",std::string());
                if(!code.empty())error=code+": "+error;
            }
            if(error.empty())error="CLI reported failure";
            return nullptr;
        }
        if(const auto entry=document.find("data");entry!=document.end()&&entry->is_object())return *entry;
        return nullptr;
    }

    static nlohmann::json CliData(const std::string& arguments,unsigned timeoutMs) {
        std::string ignored;
        return CliDataEx(arguments,timeoutMs,ignored);
    }

    // 程序所在目录（LumeShell.exe 旁边）。
    static std::wstring InstallRoot() {
        wchar_t buffer[MAX_PATH]{};
        const DWORD length=GetModuleFileNameW(nullptr,buffer,MAX_PATH);
        std::wstring path=length?std::wstring(buffer,length):std::wstring();
        const auto slash=path.find_last_of(L"\\/");
        return slash==std::wstring::npos?std::wstring(L"."):path.substr(0,slash);
    }

    // 模块源码在随程序分发的内核目录里，不再读系统 ProgramData。
    static std::wstring ModSourceFile(const std::string& id) {
        return InstallRoot()+L"\\engine\\Data\\ModsSource\\"+Wide(id)+L".wh.cpp";
    }

    // 从 `mod list` 里找一条记录。CLI 的 mod show / config / settings / localize
    // 对「源码在 ModsSource、但没有被 CLI 认作已安装」的模块一律返回 not installed，
    // 详情页只能退回到列表里的元数据。
    static nlohmann::json FindModInList(const std::string& id) {
        const auto data=CliData("--json mod list",60000);
        if(data.is_null())return nullptr;
        const auto mods=data.find("mods");
        if(mods==data.end()||!mods->is_array())return nullptr;
        std::string bare=id;
        if(bare.rfind("local@",0)==0)bare=bare.substr(6);
        for(const auto& item:*mods) {
            if(!item.is_object())continue;
            std::string cid=item.value("id",std::string());
            if(cid.rfind("local@",0)==0)cid=cid.substr(6);
            if(cid==bare)return item;
        }
        return nullptr;
    }

    // Scratch copy of a repository mod source, written before `mod install --file`.
    // 放在 Nova 自己的目录里，整个应用就是一个自包含的包，不往系统临时目录丢东西。
    static std::wstring ModCacheDir() {
        wchar_t buffer[MAX_PATH]{};
        const DWORD length=GetModuleFileNameW(nullptr,buffer,MAX_PATH);
        std::wstring path=length?std::wstring(buffer,length):std::wstring();
        const auto slash=path.find_last_of(L"\\/");
        path=slash==std::wstring::npos?std::wstring(L"."):path.substr(0,slash);
        const std::wstring cache=path+L"\\cache";
        const std::wstring mods=cache+L"\\mods";
        CreateDirectoryW(cache.c_str(),nullptr);
        CreateDirectoryW(mods.c_str(),nullptr);
        return mods;
    }

    static std::wstring ModTempFile(const std::string& id) {
        const std::wstring directory=ModCacheDir();
        return (directory.empty()?std::wstring(L".\\"):directory+L"\\")+Wide(id)+L".wh.cpp";
    }

    static std::string WindhawkReply(const char* kind,const char* status,const std::string& id,
        const nlohmann::json& payload) {
        nlohmann::json reply{{"version",1},{"type","windhawk-state"},{"kind",kind},{"status",status}};
        if(!id.empty())reply["id"]=id;
        if(!payload.is_null())reply["data"]=payload;
        return reply.dump(-1,' ',false,nlohmann::json::error_handler_t::replace);
    }

    void PostWindhawkJson(const char* kind,const char* status,const std::string& id,
        const nlohmann::json& payload) {
        Post(Wide(WindhawkReply(kind,status,id,payload)));
    }

    // Worker threads never touch WebView2 directly. They push the reply onto a
    // shared queue and poke the UI thread, which drains it on the next wake. The
    // queue is owned by a shared_ptr so a thread outliving the window is harmless.
    struct WindhawkSink {
        std::mutex lock;
        std::vector<std::string> queue;
    };
    std::shared_ptr<WindhawkSink> windhawkSink=std::make_shared<WindhawkSink>();

    static void QueueWindhawkReply(const std::shared_ptr<WindhawkSink>& sink,DWORD threadId,
        const std::string& reply) {
        if(!sink)return;
        {std::lock_guard<std::mutex> lock(sink->lock);sink->queue.push_back(reply);}
        if(threadId)PostThreadMessageW(threadId,lume::window_ids::ShellWakeMessage,0,0);
    }

    void PostWindhawkMods() {
        const auto data=CliData("--json mod list",60000);
        if(data.is_null()) {PostWindhawkJson("mods","unavailable","",nullptr);return;}
        PostWindhawkJson("mods","ready","",data);
    }

    // 仓库记录能给详情页补上 README 和作者声明的注入范围；本地自装的模块在仓库里
    // 没有条目，取不到就跳过，不影响其它字段。
    static nlohmann::json RepoRecord(const std::string& id) {
        std::string error;
        return CliDataEx("--json repo show "+id,60000,error);
    }

    // One round trip carries everything the detail page needs: metadata, README,
    // runtime settings, defaults, the mod's own config and its settings block.
    void PostWindhawkMod(const std::string& id) {
        std::string error;
        auto mod=CliDataEx("--json mod show "+id,60000,error);
        bool degraded=false;
        if(mod.is_null()) {
            // 引擎读不出这条记录时退到「已安装列表 + 仓库记录」组装一份概要，详情页
            // 照常有名字、版本、README。两种情况都会走到这里：已安装但 CLI 解析失败
            // （设置值不兼容、CLI 缺陷），以及**根本没安装的商城模块**（`mod show`
            // 直接返回 MOD_NOT_INSTALLED）。后者 `mod list` 里没有条目，只能靠仓库
            // 记录，否则会一直 unavailable、重试永远失败。
            std::string bare=id;
            if(bare.rfind("local@",0)==0)bare=bare.substr(6);
            const auto entry=FindModInList(id);
            const auto repo=RepoRecord(bare);
            if(entry.is_null()&&repo.is_null()) {
                PostWindhawkJson("show","unavailable",id,
                    error.empty()?nlohmann::json(nullptr):nlohmann::json{{"error",error}});
                return;
            }
            degraded=true;
            mod=nlohmann::json::object();
            nlohmann::json meta=nlohmann::json::object();
            if(!entry.is_null()) {
                for(const char* key:{"name","description","author","version"}) {
                    if(entry.contains(key)&&!entry[key].is_null())meta[key]=entry[key];
                }
            }
            if(!repo.is_null()) {
                if(const auto remote=repo.find("metadata");remote!=repo.end()&&remote->is_object()) {
                    for(auto item=remote->begin();item!=remote->end();++item)
                        if(!meta.contains(item.key()))meta[item.key()]=item.value();
                }
                if(const auto readme=repo.find("readme");readme!=repo.end()&&!readme->is_null())
                    mod["readme"]=*readme;
            }
            mod["metadata"]=meta;
            mod["id"]=id;
            // config：已安装沿用列表里的；未安装至少要给出仓库声明的注入范围 include。
            nlohmann::json config=!entry.is_null()&&entry.contains("config")&&entry["config"].is_object()
                ?entry["config"]:nlohmann::json::object();
            if(!repo.is_null()) {
                const auto remote=repo.find("metadata");
                if(remote!=repo.end()&&remote->is_object())
                    if(const auto inc=remote->find("include");inc!=remote->end()&&inc->is_array())
                        config["include"]=*inc;
            }
            if(!config.contains("include"))config["include"]=nlohmann::json::array();
            mod["config"]=config;
            // settings/defaults：仓库带 initialSettings 时按 key/value 铺平成对象，供
            // 未安装模块预览默认值。settingsBlock 没有就不放，前端 parse 空串得 []。
            if(!repo.is_null()) {
                if(const auto init=repo.find("initialSettings");init!=repo.end()&&init->is_array()) {
                    nlohmann::json settings=nlohmann::json::object();
                    for(const auto& item:*init) {
                        if(!item.is_object()||!item.contains("key")||!item["key"].is_string())continue;
                        settings[item["key"].get<std::string>()]=item.contains("value")?item["value"]:nlohmann::json();
                    }
                    if(!settings.empty()) {
                        mod["settings"]=settings;
                        mod["defaults"]=settings;
                    }
                }
            }
            mod["degraded"]=true;
            // 未安装的商城模块，「未安装」不是错误，不把 MOD_NOT_INSTALLED 当原因显示。
            if(!entry.is_null()&&!error.empty())mod["degradedReason"]=error;
        }
        nlohmann::json payload=mod;
        if(!degraded) {
            if(const auto config=CliData("--json mod config get "+id,45000);
                !config.is_null()&&config.contains("config"))payload["config"]=config["config"];
            if(const auto settings=CliData("--json mod settings get "+id,45000);
                !settings.is_null()&&settings.contains("settings"))payload["settings"]=settings["settings"];
            if(const auto defaults=CliData("--json mod settings defaults "+id,45000);
                !defaults.is_null()&&defaults.contains("settings"))payload["defaults"]=defaults["settings"];
            if(const auto localized=CliData("--json mod localize "+id,60000);!localized.is_null()) {
                if(const auto pending=localized.find("pending");pending!=localized.end()&&pending->is_array())
                    payload["pending"]=*pending;
            }
        }
        // The settings declaration lives in the source; ship only that block so a
        // 100 KB mod does not push its whole source through the message channel.
        std::string source;
        if(ReadWholeFile(ModSourceFile(id),source)) {
            const std::string begin="// ==WindhawkModSettings==";
            const std::string end="// ==/WindhawkModSettings==";
            const auto from=source.find(begin);
            const auto to=from==std::string::npos?std::string::npos:source.find(end,from);
            if(from!=std::string::npos&&to!=std::string::npos)
                payload["settingsBlock"]=source.substr(from,to+end.size()-from);
            int lines=0;
            for(const char c:source)if(c=='\n')lines++;
            payload["sourceLines"]=lines+1;
        }
        PostWindhawkJson("show","ready",id,payload);
    }

    void HandleWindhawkCommand(const WindhawkCommand& command) {
        using lume::platform::windows::RunWindhawkCli;
        using lume::platform::windows::RunWindhawkCliDetached;
        using lume::platform::windows::QuoteWindowsArgument;
        const std::string& id=command.id;

        if(command.action=="list") {PostWindhawkMods();return;}
        if(command.action=="show") {PostWindhawkMod(id);return;}
        if(command.action=="source") {
            std::string source;
            const bool ok=ReadWholeFile(ModSourceFile(id),source);
            PostWindhawkJson("source",ok?"ready":"unavailable",id,
                ok?nlohmann::json{{"text",source}}:nlohmann::json(nullptr));
            return;
        }
        if(command.action=="toggle") {
            const bool enabled=command.payload.value("enabled",false);
            RunWindhawkCli(std::string("mod ")+(enabled?"enable ":"disable ")+id,60000);
            PostWindhawkMods();
            return;
        }
        // `mod update <id>` still works against the repository, so a mod that
        // lives under its plain id is refreshed in place.
        if(command.action=="update"&&id.rfind("local@",0)!=0) {
            PostWindhawkJson("working","started",id,
                nlohmann::json{{"action","update"},{"phase","compile"}});
            const auto sink=windhawkSink;const DWORD target=thread;
            std::thread([sink,target,id](){
                const std::string output=RunWindhawkCli("mod update "+id+" --yes",600000);
                const bool failed=output.find("error:")!=std::string::npos||output.empty();
                if(failed)
                    QueueWindhawkReply(sink,target,WindhawkReply("installed","error",id,
                        nlohmann::json{{"message",output.empty()?"update-failed":output.substr(0,600)}}));
                else
                    QueueWindhawkReply(sink,target,WindhawkReply("installed","ready",id,nullptr));
            }).detach();
            return;
        }
        // The bundled CLI (2.0.0-beta.1) cannot install by id: `mod install <id>`
        // builds the internal id "external@<id>" and then its own validator
        // rejects the '@'. So we pull the .wh.cpp ourselves and hand it over
        // through `mod install --file`, which works and reports progress.
        if(command.action=="install"||command.action=="update") {
            const std::string verb=command.action;
            const std::string base=id.rfind("local@",0)==0?id.substr(6):id;
            PostWindhawkJson("working","started",id,nlohmann::json{{"action",verb},{"phase","download"}});
            const auto sink=windhawkSink;const DWORD target=thread;
            std::thread([sink,target,id,verb,base](){
                const std::wstring temp=ModTempFile(base);
                const std::wstring url=Wide(std::string("https://cdn.jsdelivr.net/gh/")
                    +"ramensoftware/windhawk-mods@main/mods/"+base+".wh.cpp");
                std::string error;
                // 下载进度只推给界面，不做节流也行，但 5% 一档更省消息。
                int lastPercent=-2;
                const auto report=[&](int percent){
                    if(percent==lastPercent)return;
                    if(percent>=0&&lastPercent>=0&&percent<100&&percent-lastPercent<5)return;
                    lastPercent=percent;
                    QueueWindhawkReply(sink,target,WindhawkReply("working","started",id,
                        nlohmann::json{{"action",verb},{"phase","download"},{"percent",percent}}));
                };
                if(!lume::platform::windows::HttpGetToFile(url,temp,60000,report))
                    error="download-failed";
                if(error.empty()) {
                    QueueWindhawkReply(sink,target,WindhawkReply("working","started",id,
                        nlohmann::json{{"action",verb},{"phase","compile"}}));
                    const std::string output=RunWindhawkCli(
                        std::string("mod install --file ")
                        +QuoteWindowsArgument(lume::text::Utf8(temp))+" --yes",600000);
                    // Compilation failures still exit 0 from the CLI, so the
                    // success marker in the output is what we trust.
                    if(output.find("Installed from file")==std::string::npos)
                        error=output.empty()?"install-failed":output.substr(0,600);
                }
                // 源码留作缓存，重装/离线重编译不用再下。
                if(error.empty())
                    QueueWindhawkReply(sink,target,WindhawkReply("installed","ready",id,nullptr));
                else
                    QueueWindhawkReply(sink,target,WindhawkReply("installed","error",id,
                        nlohmann::json{{"message",error}}));
            }).detach();
            return;
        }
        if(command.action=="remove") {            PostWindhawkJson("working","started",id,nlohmann::json{{"action","remove"}});
            const auto sink=windhawkSink;const DWORD target=thread;
            std::thread([sink,target,id](){
                RunWindhawkCli("mod remove "+id+" --yes",600000);
                QueueWindhawkReply(sink,target,WindhawkReply("removed","ready",id,nullptr));
            }).detach();
            return;
        }
        if(command.action=="versions") {
            const auto data=CliData("--json repo versions "+id,180000);
            PostWindhawkJson("versions",data.is_null()?"unavailable":"ready",id,data);
            return;
        }
        if(command.action=="settingsSave") {
            const auto settings=command.payload.value("settings",nlohmann::json::object());
            const std::wstring file=TemporaryJsonFile();
            WriteWholeFile(file,settings.dump());
            const std::string result=RunWindhawkCli("--json mod settings write "+id+" "+
                QuoteWindowsArgument(Utf8(file)),180000);
            const auto document=ParseCliOutput(result);
            const bool ok=!document.is_discarded()&&document.value("success",false);
            // Echo back what the store actually holds: booleans round-trip as 0/1
            // and the page must not keep its own idea of the shape.
            nlohmann::json stored=settings;
            if(ok) {
                const auto reread=CliData("--json mod settings get "+id,45000);
                if(!reread.is_null()&&reread.contains("settings"))stored=reread["settings"];
            }
            PostWindhawkJson("settingsSaved",ok?"ready":"failed",id,
                ok?nlohmann::json{{"settings",stored}}:nlohmann::json(nullptr));
            return;
        }
        if(command.action=="advancedSave") {
            std::string failure;
            const auto fields=command.payload.value("fields",nlohmann::json::object());
            for(const auto& [field,value]:fields.items()) {
                if(!SafeWindhawkId(field))continue;
                std::string arguments="--json mod config set "+id+" "+field;
                if(value.is_array()) {
                    for(const auto& item:value) {
                        if(!item.is_string())continue;
                        arguments+=" "+QuoteWindowsArgument(item.get<std::string>());
                    }
                } else if(value.is_boolean()) {
                    arguments+=value.get<bool>()?" true":" false";
                } else if(value.is_string()) {
                    arguments+=" "+QuoteWindowsArgument(value.get<std::string>());
                } else continue;
                if(CliData(arguments,60000).is_null()&&failure.empty())failure=field;
            }
            PostWindhawkJson("advancedSaved",failure.empty()?"ready":"failed",id,
                failure.empty()?nlohmann::json::object():nlohmann::json{{"field",failure}});
            return;
        }
        if(command.action=="localizeApply") {
            const auto translations=command.payload.value("translations",nlohmann::json::object());
            if(translations.empty()) {PostWindhawkJson("localized","failed",id,nullptr);return;}
            const std::string inlineJson=translations.dump();
            // The command line caps at 32K; longer payloads are dropped here so a
            // huge README never breaks the call.
            if(inlineJson.size()>24000) {PostWindhawkJson("localized","toolarge",id,nullptr);return;}
            const std::string result=RunWindhawkCli("--json mod localize "+id+" --translations "+
                QuoteWindowsArgument(inlineJson),600000);
            const auto document=ParseCliOutput(result);
            const bool ok=!document.is_discarded()&&document.value("success",false);
            PostWindhawkJson("localized",ok?"ready":"failed",id,nullptr);
            return;
        }
        if(command.action=="llmChat") {
            const auto payload=command.payload;
            const std::string base=payload.value("base",std::string());
            const std::string key=payload.value("key",std::string());
            const std::string model=payload.value("model",std::string());
            const auto messages=payload.value("messages",nlohmann::json::array());
            if(base.rfind("http",0)!=0||model.empty()||!messages.is_array()) {
                PostWindhawkJson("llm","failed","",nlohmann::json{{"error","CONFIG"}});
                return;
            }
            PostWindhawkJson("llm","working","",nullptr);
            const auto sink=windhawkSink;const DWORD target=thread;
            std::thread([sink,target,base,key,model,messages,payload](){
                std::string endpoint=base;
                while(!endpoint.empty()&&endpoint.back()=='/')endpoint.pop_back();
                if(endpoint.find("/chat/completions")==std::string::npos)endpoint+="/chat/completions";
                nlohmann::json body{{"model",model},{"messages",messages},{"stream",false}};
                if(payload.contains("temperature")&&payload["temperature"].is_number())
                    body["temperature"]=payload["temperature"];
                const auto raw=lume::platform::windows::PostJsonOverHttp(Wide(endpoint),body.dump(),
                    key.empty()?std::string():std::string("Bearer ")+key,120000);
                nlohmann::json reply;
                const auto document=ParseCliOutput(raw);
                if(document.is_null()||!document.is_object()) {
                    reply=nlohmann::json{{"error","TRANSPORT"},{"detail",raw.substr(0,400)}};
                } else if(const auto choice=document.find("choices");
                    choice!=document.end()&&choice->is_array()&&!choice->empty()) {
                    const auto& first=(*choice)[0];
                    const auto message=first.find("message");
                    reply=nlohmann::json{{"content",
                        message!=first.end()?message->value("content",std::string()):std::string()}};
                } else {
                    reply=nlohmann::json{{"error","RESPONSE"},
                        {"detail",document.dump().substr(0,400)}};
                }
                QueueWindhawkReply(sink,target,WindhawkReply("llm","ready","",reply));
            }).detach();
            return;
        }
        if(command.action=="copy") {
            const std::string text=command.payload.value("text",std::string());
            PostWindhawkJson("copied",CopyText(text)?"ready":"failed",id,nullptr);
            return;
        }
        // 模块能不能生效，取决于 Windhawk 服务在不在跑。它一旦挂了，所有模块
        // 都会静默失效（用户看起来就是"跟没装一样"），所以页面要能看见状态。
        if(command.action=="serviceState") {
            bool running=false;
            const SC_HANDLE manager=OpenSCManagerW(nullptr,nullptr,SC_MANAGER_CONNECT);
            if(manager) {
                const SC_HANDLE service=OpenServiceW(manager,L"Windhawk",SERVICE_QUERY_STATUS);
                if(service) {
                    SERVICE_STATUS_PROCESS status{};
                    DWORD needed=0;
                    if(QueryServiceStatusEx(service,SC_STATUS_PROCESS_INFO,
                            reinterpret_cast<LPBYTE>(&status),sizeof(status),&needed))
                        running=status.dwCurrentState==SERVICE_RUNNING;
                    CloseServiceHandle(service);
                }
                CloseServiceHandle(manager);
            }
            PostWindhawkJson("service","ready","",nlohmann::json{{"running",running}});
            return;
        }
        if(command.action=="mcpProbe") {
            PostWindhawkJson("mcp","probing","",nullptr);
            const auto sink=windhawkSink;const DWORD target=thread;
            std::thread([sink,target](){
                const std::string script=
                    "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"initialize\",\"params\":{\"protocolVersion\":\"2024-11-05\",\"capabilities\":{},\"clientInfo\":{\"name\":\"lume\",\"version\":\"1\"}}}\n"
                    "{\"jsonrpc\":\"2.0\",\"method\":\"notifications/initialized\"}\n"
                    "{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"tools/list\"}\n";
                const std::string output=lume::platform::windows::RunWindhawkMcp(script,25000);
                nlohmann::json tools=nlohmann::json::array();
                bool errored=false;
                // The server may answer inline or one JSON object per line, so scan
                // for balanced objects instead of splitting on newlines.
                size_t at=0;
                while(at<output.size()&&tools.empty()) {
                    const auto begin=output.find('{',at);
                    if(begin==std::string::npos)break;
                    int depth=0;
                    size_t end=begin;
                    for(;end<output.size();end++) {
                        if(output[end]=='{')depth++;
                        else if(output[end]=='}') {depth--;if(depth==0) {end++;break;}}
                    }
                    if(end>output.size())break;
                    const auto chunk=nlohmann::json::parse(output.substr(begin,end-begin),nullptr,false);
                    at=end;
                    if(chunk.is_discarded())continue;
                    if(chunk.contains("error"))errored=true;
                    const auto result=chunk.find("result");
                    if(result==chunk.end()||!result->is_object())continue;
                    const auto list=result->find("tools");
                    if(list==result->end()||!list->is_array())continue;
                    for(const auto& tool:*list) {
                        if(!tool.is_object())continue;
                        tools.push_back({{"name",tool.value("name",std::string())},
                            {"description",tool.value("description",std::string())}});
                    }
                }
                nlohmann::json payload{{"tools",tools},
                    {"cli",Utf8(lume::platform::windows::WindhawkCliPath())}};
                if(errored)payload["error"]="MCP_ERROR";
                if(tools.empty()&&!errored)payload["error"]="MCP_NO_TOOLS";
                QueueWindhawkReply(sink,target,WindhawkReply("mcp",tools.empty()?"unavailable":"ready","",payload));
            }).detach();
            return;
        }
        if(command.action=="repo") {
            const std::wstring cache=WindhawkRepoCache();
            std::string text;
            if(ReadWholeFile(cache,text)&&text.size()>64) {
                const auto document=nlohmann::json::parse(text,nullptr,false);
                if(!document.is_discarded()&&document.is_object())
                    {PostWindhawkJson("repo","ready","",document);return;}
            }
            static std::atomic<bool> downloading{false};
            if(!downloading.exchange(true)) {
                std::thread([cache](){
                    const std::string json=RunWindhawkCli("--json repo list",600000);
                    if(!json.empty())WriteWholeFile(cache,json);
                    downloading=false;
                }).detach();
            }
            PostWindhawkJson("repo","loading","",nullptr);
            return;
        }
    }
    static const char* JobAction(DiagnosticJob kind) {
        return kind==DiagnosticJob::Copy?"copy":kind==DiagnosticJob::Report?"create":"self-check";
    }
    static bool CopyText(const std::string& text) {
        const auto wide=Wide(text);
        if(wide.empty()||!OpenClipboard(nullptr))return false;
        bool copied=false;
        EmptyClipboard();
        if(const auto memory=GlobalAlloc(GMEM_MOVEABLE,(wide.size()+1)*sizeof(wchar_t))) {
            if(auto* target=static_cast<wchar_t*>(GlobalLock(memory))) {
                std::copy(wide.c_str(),wide.c_str()+wide.size()+1,target);GlobalUnlock(memory);
                copied=SetClipboardData(CF_UNICODETEXT,memory)!=nullptr;
            }
            if(!copied)GlobalFree(memory);
        }
        CloseClipboard();
        return copied;
    }
    void LogChecks(const std::vector<SelfCheck>& checks) {
        for(const auto& check:checks)
            lume::platform::windows::diag::Log("self-check",std::string(CheckStatusName(check.status))+" "+check.id+": "+check.detail);
    }
    // Startup: tell the user once about each new set of problems, not every boot.
    void NotifyChecks(const std::vector<SelfCheck>& checks) {
        const auto signature=SelfCheckSignature(checks);
        const auto folder=lume::platform::windows::diag::Directory();
        if(folder.empty())return;
        const auto file=folder/L"self-check-notified.txt";
        std::string previous;
        {std::ifstream in(file,std::ios::binary);previous.assign(std::istreambuf_iterator<char>(in),std::istreambuf_iterator<char>());}
        if(signature==previous)return;
        {std::ofstream out(file,std::ios::binary|std::ios::trunc);out<<signature;}
        if(signature.empty()||!diagnosticTray||options.verification||exiting)return;
        std::string titles;
        for(const auto& check:checks)if(check.status==CheckStatus::Problem)titles+=(titles.empty()?"":"、")+check.title;
        diagnosticTray->ShowNotice(L"Nova 自检发现问题",Wide("“"+titles+"”可能无法正常工作。点击查看原因和解决办法。"));
    }
    void DrainReport() {
        const auto result=diagnosticJobs.Drain();
        if(!result)return;
        switch(result->kind) {
        case DiagnosticJob::Report:
            if(!result->report.ok){PostReportState({{"status","failed"},{"action","create"},{"error",result->report.error}});return;}
            PostReportState({{"status","done"},{"action","create"},{"file",result->report.path.filename().u8string()}});
            // Show the zip selected in Explorer: the user only has to send it.
            if(PIDLIST_ABSOLUTE item=ILCreateFromPathW(result->report.path.c_str())){SHOpenFolderAndSelectItems(item,0,nullptr,0);ILFree(item);}
            return;
        case DiagnosticJob::Copy:
            if(CopyText(result->text))PostReportState({{"status","done"},{"action","copy"}});
            else PostReportState({{"status","failed"},{"action","copy"},{"error","DIAGNOSTIC_COPY_FAILED"}});
            return;
        case DiagnosticJob::Check:
            LogChecks(result->checks);
            PostReportState({{"status","done"},{"action","self-check"},{"checks",SelfChecksJson(result->checks)}});
            return;
        case DiagnosticJob::StartupCheck:
            LogChecks(result->checks);
            NotifyChecks(result->checks);
            return;
        }
    }
    void OpenLogFolder() {
        const auto folder=lume::platform::windows::diag::Directory();
        if(!folder.empty())ShellExecuteW(nullptr,L"open",folder.c_str(),nullptr,nullptr,SW_SHOWNORMAL);
    }
    void NotifyDiagnosticIssue() {
        if(!diagnostics::FeatureEnabled)return;
        if(options.verification||!diagnosticTray)return;
        const auto now=GetTickCount64();
        if(lastDiagnosticNotice&&now-lastDiagnosticNotice<300000)return;
        if(diagnosticTray->ShowDiagnosticNotice(applicationSettings.Preferences().language=="en"))
            lastDiagnosticNotice=now;
    }
    void PostDiagnosticsState() {
        if(!diagnostics::FeatureEnabled)return;
        if(exiting) return;
        auto state=diagnostics.Snapshot();
        state["version"]=1;
        state["type"]="diagnostics-state";
        state["generatedAt"]=static_cast<std::uint64_t>(
            std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::system_clock::now().time_since_epoch()).count());
        const auto text=state.dump(-1,' ',true,nlohmann::json::error_handler_t::replace);
        const auto wide=Wide(text);
        if(wide.empty())return;
        window.Post(wide);
        const auto observer=options.onMessage;
        if(options.verification&&observer)observer(wide);
    }
    void ObserveNativeEffects() {
        if(!diagnostics::FeatureEnabled)return;
        if(exiting)return;
        const auto before=diagnostics.Snapshot();
        const auto dockMessage=Utf8(dock.State());
        const auto taskbarMessage=Utf8(taskbar.State());
        if(!dockMessage.empty())RecordDiagnosticMessage(dockMessage);
        if(!taskbarMessage.empty())RecordDiagnosticMessage(taskbarMessage);
        if(!dockMessage.empty()) {
            const auto dockState=nlohmann::json::parse(dockMessage,nullptr,false);
            const bool settled=dockState.is_object()&&dockState.value("enabled",false)&&
                dockState.value("loadStatus",std::string{})=="loaded"&&
                dockState.value("error",std::string{}).empty();
            if(settled&&!dockState.value("running",false)) {
                if(!dockNotRunningSince)dockNotRunningSince=GetTickCount64();
                if(GetTickCount64()-dockNotRunningSince>=10000) {
                    diagnostics.RecordMessage(diagnostics::Json{{"version",1},{"type","dock-state"},
                        {"module","dock"},{"action","observe"},{"status","degraded"},
                        {"error","dock-not-running"},{"expected","running"},{"actual","stopped"}});
                }
            } else dockNotRunningSince=0;
        }
        const auto after=diagnostics.Snapshot();
        const bool newEvent=LatestEventIdentity(before)!=LatestEventIdentity(after);
        const bool mismatchChanged=before.value("mismatches",nlohmann::json::array())!=
            after.value("mismatches",nlohmann::json::array());
        if(ready&&visible&&!exiting&&(newEvent||mismatchChanged))PostDiagnosticsState();
        if(newEvent&&!visible&&!exiting)NotifyDiagnosticIssue();
    }
    void Navigate(){
        if(!ready||!navigation)return;
        const auto page=*navigation;navigation.reset();
        if(page==ManagerPage::Home)return;
        if(page==ManagerPage::DynamicIsland){
            const auto section=std::exchange(islandSettingsSection,{});
            if(section.empty())Post(L"{\"version\":1,\"type\":\"navigate\",\"page\":\"dynamicIsland\"}");
            else Post(std::wstring(L"{\"version\":1,\"type\":\"navigate\",\"page\":\"dynamicIsland\",\"section\":\"")+Wide(section)+L"\"}");
            return;
        }
        if(page==ManagerPage::Radial){
            Post(radialShortcutSettings?L"{\"version\":1,\"type\":\"navigate\",\"page\":\"radial\",\"section\":\"shortcut\"}":
                L"{\"version\":1,\"type\":\"navigate\",\"page\":\"radial\"}");
            radialShortcutSettings=false;return;
        }
        if(page==ManagerPage::MusicDesktop) {
            Post(L"{\"version\":1,\"type\":\"navigate\",\"page\":\"music\",\"section\":\"desktop\"}");return;
        }
        if(page==ManagerPage::ApplicationSettings||page==ManagerPage::Account||page==ManagerPage::About) {
            const auto section=page==ManagerPage::About?L"about":page==ManagerPage::Account?L"user":
                openDiagnosticsOnNext?(diagnostics::FeatureEnabled?L"diagnostics":L"support"):L"general";
            openDiagnosticsOnNext=false;
            Post(std::wstring(L"{\"version\":1,\"type\":\"navigate\",\"page\":\"applicationSettings\",\"section\":\"")+
                section+L"\"}");return;
        }
        const wchar_t* name=page==ManagerPage::TodayTodo?L"todayTodo":page==ManagerPage::Calendar?L"calendar":page==ManagerPage::Performance?L"performance":page==ManagerPage::Pomodoro?L"pomodoro":page==ManagerPage::Countdown?L"countdown":page==ManagerPage::Moments?L"moments":page==ManagerPage::Spectrum?L"spectrum":page==ManagerPage::Almanac?L"almanac":page==ManagerPage::Weather?L"weather":page==ManagerPage::Organizer?L"organizer":page==ManagerPage::Icons?L"icons":page==ManagerPage::Taskbar?L"taskbar":page==ManagerPage::MinimizeAnimation?L"minimize":page==ManagerPage::Music?L"music":page==ManagerPage::Dock?L"dock":L"clock";
        Post(std::wstring(L"{\"version\":1,\"type\":\"navigate\",\"page\":\"")+name+L"\"}");
    }
    void SetGamePreferences(const application_settings::Preferences& prefs) {
        gamePolicy.Configure(prefs.balancedMode,prefs.gamePrograms);
        window_layer::Refresh();
    }
    bool ObserveGame(const window_layer::Context& state) {
        if(exiting)return false;
        const bool idle=gamePolicy.Observe(state,GetTickCount64());
        wallpaper.SetGameIdle(idle);
        // Keep a manager visible on another screen usable. Only suspend a
        // covered manager, and wake it immediately on Alt+Tab.
        const HWND manager=window.Handle();
        RECT bounds{},front{};
        const bool covered=gamePolicy.InFront() && manager && IsWindowVisible(manager) &&
            GetWindowRect(manager,&bounds) && GetWindowRect(state.foreground,&front) && window_layer::Covers(front,bounds);
        if(desiredGameIdle!=idle || managerCovered!=covered) {
            desiredGameIdle=idle;managerCovered=covered;Wake();
        }
        return idle;
    }
    void DrainPendingWork(){
        if(windhawkSink) {
            std::vector<std::string> pending;
            {std::lock_guard<std::mutex> lock(windhawkSink->lock);pending.swap(windhawkSink->queue);}
            for(const auto& reply:pending)Post(Wide(reply));
        }
        if (!exiting && appliedGameIdle!=desiredGameIdle) {
            appliedGameIdle=desiredGameIdle;
            dock.SetGameIdle(appliedGameIdle);
        }
        if (!exiting) window.SetGameCovered(managerCovered);
        DrainMaterialCapturePermission();
        DrainReport();
        while(!musicCommands.empty()) {
            const auto command=musicCommands.front();musicCommands.pop_front();
            if(const auto state=music.HandlePage(command))Post(*state);
        }
        if(const auto state=music.DrainNotification())Post(*state);
        if(const auto state=musicAccounts.DrainNotification()){
            Post(*state);musicOnline.AccountsChanged();
        }
        if(const auto state=musicOnline.DrainNotification())Post(*state);
        musicLibraryCoordinator.Process(musicLibrary.Drain());
        const auto snapshot=music.Snapshot();
        if(!appliedGameIdle) {
            FeedMusicWidgets(snapshot);
            dynamicIsland.Update(islandMediaAdapter.Project(snapshot,dynamicIsland.Snapshot().enabled));
        }
        musicLibraryCoordinator.SaveQueue(snapshot);
        for(const auto& state:musicBackground.Drain())Post(state);
    }
    void PostCurrentState(){
        if(!ready||exiting)return;
        Post(clock.State());
        Post(calendar.State());
        Post(performance.State());
        Post(spectrum.State());
        Post(pomodoro.State());
        Post(countdown.State());
        Post(moments.State());
        Post(almanac.State());
        Post(todayTodo.State());
        Post(weather.State());
        Post(organizer.State());
        if(options.radialVisible)Post(radial.State());
        Post(dock.State());
        Post(dynamicIsland.State());
        Post(dynamicIsland.NotificationsState());
        Post(glassSettings.State());
        Post(desktopIcons.State());
        Post(taskbar.State());
        if(options.minimizeVisible)Post(minimize.State());
        const auto wallpaperState=wallpaper.State();
        if(!wallpaperState.empty())Post(wallpaperState);
        Post(musicBackground.State());
        Post(applicationSettings.State());
        Post(account.State());
        Post(account.WallpaperState());
        Post(music.State());
        Post(musicAccounts.State());
        Post(musicDesktop.State());
        if(options.notesVisible)Post(notes.State());
        if(!options.musicLibrary.root.empty())musicLibrary.Page();
        if(!options.musicPreferencesPath.empty())Post(musicPreferences.State());
        ReminderStatus();
        PostDiagnosticsState();
    }
    void Open(ManagerPage page){
        if(exiting||(!options.radialVisible&&page==ManagerPage::Radial)||(!options.minimizeVisible&&page==ManagerPage::MinimizeAnimation))return;
        navigation=page;
        if(visible){window.Present();Navigate();}
        else {opening=true;Wake();}
    }
    void CloseManager(){materialPermission.Cancel();radial.CancelCapture();calendar.ForEach([](CalendarSession& session){session.CancelEditor();});window.RequestClose();}
    // The tray window owns the foreground hotkey, so it survives closing the panel.
    // Bound once the tray exists; anything chosen before that waits for Reconcile.
    std::function<bool(unsigned)> panelShortcutHook;
    unsigned registeredPanelShortcut=0;
    bool ApplyPanelShortcut(unsigned code){
        if(!panelShortcutHook)return true;
        registeredPanelShortcut=code;
        return panelShortcutHook(code);
    }
    // The settings worker only stores the preference, so every settled snapshot is
    // a chance to make the registration match what is actually saved.
    void ReconcilePanelShortcut(){
        if(!panelShortcutHook)return;
        const auto code=applicationSettings.Preferences().panelShortcut;
        if(code==registeredPanelShortcut)return;
        registeredPanelShortcut=code;
        panelShortcutHook(code);
    }
    // 只呼出，不切换：关窗口在这个程序里等于退出，热键绝不能顺手把 Nova 关掉。
    void SummonManager(){
        if(exiting)return;
        Open(navigation.value_or(ManagerPage::Home));
    }
    void Exit(){
        if(exiting)return;
        exiting=true;materialPermission.Cancel();updateNotifications.Shutdown();applicationSettings.SetUpdateObserver({});reminders.Shutdown();calendar.ForEach([](CalendarSession& session){session.CancelEditor();});
        // WM_QUIT also unwinds a native editor, which reposts it to the page loop.
        if(window.Handle())window.RequestClose();else {awaitingQuit=true;PostQuitMessage(0);}
        Wake();
    }
    void Tray(TrayAction action){
        switch(action){case TrayAction::Exit:Exit();break;
        // The self-check notice (and the hidden legacy diagnostics notice).
        case TrayAction::OpenDiagnostics:openDiagnosticsOnNext=true;Open(ManagerPage::ApplicationSettings);break;
        case TrayAction::ExportDiagnostics:CreateReport({});break;
        case TrayAction::Open:Open(ManagerPage::Home);break;}
    }
    void Dispatch(ui::PageCommand command,bool permissionChecked=false,HWND source=nullptr){
        if(exiting)return;
        if(!permissionChecked&&materialPermission.Defer(command,source?source:window.Handle(),thread,options.verification,source))return;
        if(source&&(command==ui::PageCommand::TodayTodoLiquidGlass||command==ui::PageCommand::TodayTodoFrostedGlass||command==ui::PageCommand::TodayTodoSolid||command==ui::PageCommand::TodayTodoMaterialNone)){
            if(const auto message=todayTodo.HandleMaterialSelection(command,source)){Post(*message);Wake();}
            return;
        }
        if(command==ui::PageCommand::Ready){
            ready=true;dynamicIsland.SetToolsVisible(visible&&!exiting);PostCurrentState();
            if(!exiting)Navigate();
            if(!exiting)updateNotifications.RetryPresentation();
            return;
        }
        if(command==ui::PageCommand::PerformanceResourceSnapshot) {
            Post(resources::EncodeResourceSnapshot(resources::SampleProcessTree(GetCurrentProcessId())));
            return;
        }
        diagnosticOperations.Begin(command,[this]{return nlohmann::json::parse(taskbar.State()).value("revision",0ULL);});
        // The time widgets: the selected one answers the page, its pickers open over the manager.
        if(const auto clockMessage=clock.HandlePage(command,source)){Post(*clockMessage);Wake();}
        else if(command==ui::PageCommand::PerformanceColor){performance.Selected().EditColor(window.Handle());Post(performance.State());Wake();}
        else if(command==ui::PageCommand::SpectrumColor){spectrum.Selected().EditColor(window.Handle());Post(spectrum.State());Wake();}
        else if(command==ui::PageCommand::PomodoroColor){pomodoro.Selected().EditColor(window.Handle());Post(pomodoro.State());Wake();}
        else if(const auto pomodoroMessage=pomodoro.HandlePage(command,source)){Post(*pomodoroMessage);Wake();}
        else if(const auto countdownMessage=countdown.HandlePage(command,source)){Post(*countdownMessage);Wake();}
        else if(const auto momentsMessage=moments.HandlePage(command,source)){Post(*momentsMessage);Wake();}
        else if(command==ui::PageCommand::TodayTodoColor){Post(todayTodo.EditColor(window.Handle()));Wake();}
        else if(const auto message=calendar.HandlePage(command,source)){Post(*message);reminders.UpdateAppearance(Appearance());Wake();}
        else if(const auto performanceMessage=performance.HandlePage(command,source)){Post(*performanceMessage);Wake();}
        else if(const auto spectrumMessage=spectrum.HandlePage(command,source)){Post(*spectrumMessage);Wake();}
        else if(const auto todayMessage=todayTodo.HandlePage(command)){Post(*todayMessage);Wake();}
        else if(const auto almanacMessage=almanac.HandlePage(command,source)){Post(*almanacMessage);Wake();}
        else if(const auto weatherMessage=weather.HandlePage(command,source)){Post(*weatherMessage);dynamicIsland.RefreshWeather();RefreshCalendarWeather();Wake();}
        else if(const auto organizerMessage=organizer.HandlePage(command)){Post(*organizerMessage);Wake();}
        else if(const auto radialMessage=RadialReply(command)){Post(*radialMessage);Wake();}
        else if(const auto dockMessage=dock.HandlePage(command)){Post(*dockMessage);Wake();}
        else if(const auto islandMessage=dynamicIsland.HandlePage(command)){
            Post(*islandMessage);
            if(command==ui::PageCommand::IslandEnable||command==ui::PageCommand::IslandDisable)updateNotifications.Wake();
            Wake();
        }
        else if(const auto iconsMessage=desktopIcons.HandlePage(command)){Post(*iconsMessage);Wake();}
        else if(const auto next=ui::TaskbarPreferencesForPage(command,taskbar.Preferences())) {
            taskbar.Apply(*next);Post(taskbar.State());Wake();
        }
        else if(const auto minimizePreferences=options.minimizeVisible?ui::MinimizePreferencesForPage(command,minimize.Preferences()):std::nullopt) {
            minimize.Apply(*minimizePreferences);Wake();
        }
    }
    int Run(){
        if(ran)return 1;
        ran=true;thread=GetCurrentThreadId();MSG queue{};PeekMessageW(&queue,nullptr,WM_USER,WM_USER,PM_NOREMOVE);
        externalMusicOwner=this;
        const UINT_PTR externalMusicTimer=options.verification?0:SetTimer(nullptr,0,1000,&ExternalMusicTick);
        struct StopExternalMusic{UINT_PTR timer;~StopExternalMusic(){if(timer)KillTimer(nullptr,timer);externalMusicOwner=nullptr;}} stopExternalMusic{externalMusicTimer};
        const auto initialized=CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);if(FAILED(initialized))return 1;
        // Display permissions must be ready before any restored widget can show.
        lume::platform::windows::desktop_level::Watcher desktopLevel;
        if(!options.verification) {
            SetGamePreferences(applicationSettings.Preferences());
            window_layer::balancedPolicy=[this](const auto& context){return ObserveGame(context);};
            // Screen selection overlays can cover a full display. Keep visual
            // suppression disabled while resource balancing still runs.
            desktopLevel.Start(instance, false);
        }
        lume::platform::windows::window_layer::observer=[](HWND window, auto kind, bool hidden){
            DWORD pid=0;const auto& state=lume::platform::windows::window_layer::context;
            GetWindowThreadProcessId(state.foreground,&pid);
            lume::platform::windows::diag::Log("window-policy", "role="+std::to_string(static_cast<int>(kind))+
                (hidden?" suppressed":" restored")+" foregroundPid="+std::to_string(pid)+
                " protectedDisplays="+std::to_string(state.allDisplays?-1:static_cast<int>(state.fullscreen.size()))+
                " topmost="+std::to_string((GetWindowLongPtrW(window,GWL_EXSTYLE)&WS_EX_TOPMOST)!=0)+
                " visible="+std::to_string(IsWindowVisible(window)!=FALSE));
        };
        lifecycle.Restore();
        // Capture initial state only when the diagnostics feature is enabled.
        if constexpr(diagnostics::FeatureEnabled)for(const auto& snapshot:{clock.State(),calendar.State(),performance.State(),spectrum.State(),
            almanac.State(),todayTodo.State(),weather.State(),organizer.State(),dock.State(),desktopIcons.State(),
            taskbar.State(),minimize.State(),wallpaper.State(),applicationSettings.State()})
            RecordDiagnosticMessage(Utf8(snapshot));
        updateNotifications.SetLanguage(applicationSettings.Preferences().language=="en");updateNotifications.Start();
        reminders.UpdateAppearance(Appearance());remindersStarted=true;reminders.Start();
        // Restack desktop widgets when Explorer replaces the desktop host after
        // they were shown (late desktop at boot, wallpaper WorkerW, Explorer restart).
        ApplicationTray tray;
        const bool trayAvailable=tray.Create(instance,[this](TrayAction action){Tray(action);},
            [this](const std::wstring& callback){if(!exiting){account.HandleCallback(callback);Open(ManagerPage::Account);}},
            diagnostics::FeatureEnabled?std::function<void()>([this]{ObserveNativeEffects();}):std::function<void()>{},
            [this]{SummonManager();});
        diagnosticTray=trayAvailable?&tray:nullptr;
        if(trayAvailable){
            panelShortcutHook=[&tray](unsigned code){return tray.SetShortcut(code);};
            ReconcilePanelShortcut();
        }
        // The tray window lives on this UI thread: it answers the hang probe.
        if(trayAvailable&&!options.verification)lume::platform::windows::diag::StartHangWatch(tray.Window());
        if(trayAvailable&&!options.verification)StartDiagnosticJob(DiagnosticJob::StartupCheck,{});
        if(!options.initialLoginCallback.empty()) {
            account.HandleCallback(options.initialLoginCallback);
            options.initialLoginCallback.clear();Open(ManagerPage::Account);
        }
        int result=0;
        bool showManager=!options.startHidden||opening;
        do {
            if(showManager) {
                opening=false;visible=true;ready=false;dock.Refresh();
                window.SetInterfaceScale(applicationSettings.Preferences().interfaceScale);
                result=window.Run(instance,[this](ui::PageCommand command){Dispatch(command);return std::wstring{};},options.verification,options.readyScript);
                ui::MusicPageCommand closeMusic;
                closeMusic.action=ui::MusicAction::Close;
                music.HandlePage(closeMusic);
                musicAccounts.CancelActive();
                musicOnline.Cancel();
                musicLibrary.SetVisible(false);
                musicFonts.Cancel();musicBackground.CancelActive();musicBackground.SetVisible(false);
                visible=false;ready=false;dynamicIsland.SetToolsVisible(false);dynamicIsland.ReleasePreview();radial.CancelCapture();calendar.ForEach([](CalendarSession& session){session.CancelEditor();});dock.Refresh();
                ui::WallpaperPageCommand releasePreview;releasePreview.action=ui::WallpaperAction::EndPreview;
                wallpaper.HandlePage(releasePreview);
                account.HandleWallpaper({ui::WallpaperAction::EndStats});
                // 关窗口就是关软件：不再退到托盘后台里继续跑。内核注入服务跟着这个
                // 进程走，所以模块也会一起停；想留着桌面效果就用最小化，别关窗口。
                if(!exiting&&!options.startHidden&&!options.verification)exiting=true;
            }
            // WebView Run consumes its own WM_QUIT and releases all COM ownership.
            // Retain this same native composition until its final widget closes.
            // Exit must let GetMessage consume the quit, including a native
            // editor's repost. PostQuitMessage is synthesized only after pending
            // messages, so a filtered PeekMessage is not a reliable drain.
            // Opening and drag summaries share the bounded diagnostic frame log.
            if(const auto directory=lume::platform::windows::diag::Directory();!directory.empty())
                lume::platform::windows::ui_stall::SetLogPath((directory/L"launchpad-frames.log").wstring());
            while((!exiting||awaitingQuit)&&!opening&&(options.startHidden||lifecycle.HasWork())&&trayAvailable){
                MSG message{};const int got=GetMessageW(&message,nullptr,0,0);
                if(got<=0){exiting=true;awaitingQuit=false;break;}
                if(message.message==lume::window_ids::ShellWakeMessage){DrainPendingWork();continue;}
                TranslateMessage(&message);lume::platform::windows::ui_stall::Run(message);
            }
            showManager=opening;
        }while(!exiting&&opening);
        window_layer::balancedPolicy={};
        todos->SetChanged({});
        if(!lifecycle.Shutdown())result=1;
        diagnosticTray=nullptr;panelShortcutHook={};thread=0;CoUninitialize();return result;
    }
    HINSTANCE instance;
    DesktopApplicationOptions options;
    // Before every session: their windows attach with these settings.
    GlassSettingsSession glassSettings{options.glassSettingsPath};
    LocalSettingsFileStore files;
    diagnostics::Collector diagnostics;
    DiagnosticOperations diagnosticOperations{diagnostics};
    settings::JsonSettingsCodec codec;
    settings::SettingsStore store{files,codec};
    settings::SettingsSnapshot preferences;
    WidgetInstances<ClockSession> clock;
    std::shared_ptr<TodoSession> todos;
    WidgetInstances<CalendarSession> calendar;
    TodayTodoSession todayTodo;
    WidgetInstances<PerformanceSession> performance;
    WidgetInstances<PomodoroSession> pomodoro;
    WidgetInstances<CountdownSession> countdown;
    WidgetInstances<MomentsSession> moments;
    WidgetInstances<SpectrumSession> spectrum;
    WidgetInstances<AlmanacSession> almanac;
    WidgetInstances<WeatherSession> weather;
    OrganizerSession organizer;
    RadialSession radial;
    DockSession dock;
    platform::windows::SystemMediaSession systemMedia;
    ExternalLyrics externalLyrics;
    std::string dockCoverKey;
    std::shared_ptr<const platform::windows::WidgetBitmap> dockCover;
    DynamicIslandSession dynamicIsland;
    lume::platform::windows::MusicCoverResolver islandCovers{[this]{Wake();}};
    IslandMediaAdapter islandMediaAdapter{
        [this](const music::Track& track){return islandCovers.Resolve(track);},
        [this]{return music.CurrentLyrics();},LyricCuesOf};
    lume::platform::windows::TodoSheetWindow islandEditor;
    IslandTodoAdapter islandTodos{todos};
    // One protocol for every page that shows the shared to-do board.
    TodoBoard todoBoard{todos.get(),[this](const std::string& id,calendar::Date day){OpenIslandTodoEditor(id,day);}};
    DesktopIconsSession desktopIcons;
    TaskbarSession taskbar;
    MinimizeAnimationSession minimize;
    ApplicationSettingsSession applicationSettings;
    WallpaperSession wallpaper;
    MusicBackgroundSession musicBackground;
    AccountSession account;
    MusicSession music;
    MusicProviderAccountSession musicAccounts;
    MusicOnlineSession musicOnline;
    MusicLibraryWorker musicLibrary;
    HINSTANCE appInstance;
    MusicDesktopSession musicDesktop;
    std::array<std::unique_ptr<MusicDesktopSession>,15> musicDesktopExtras;
    NotesSession notes;
    MusicLibraryCoordinator musicLibraryCoordinator{
        !options.musicLibrary.root.empty(),
        {
            [this](bool visible){musicLibrary.SetVisible(visible);},
            [this](std::size_t offset,std::size_t limit){return musicLibrary.Page(offset,limit);},
            [this](std::string id){return musicLibrary.Remove(std::move(id));},
            [this](std::string id,MusicLibraryPlaybackAction action){return musicLibrary.Play(std::move(id),action);},
            [this](const music::MusicSnapshot& snapshot){return musicLibrary.SaveQueue(snapshot);}
        },
        {
            [this]{return music.Snapshot().session;},
            [this](const music::MusicSnapshot& snapshot){music.RestoreQueue(snapshot,true);},
            [this](std::vector<music::Track> tracks,std::string id){music.PlayTracks(std::move(tracks),std::move(id),true);},
            [this](std::vector<music::Track> tracks,bool insertNext){music.EnqueueTracks(std::move(tracks),insertNext,true);}
        },[this](const std::wstring& state){Post(state);}};
    MusicPreferencesSession musicPreferences;
    MusicFontAssetSession musicFonts;
    UpdateNotificationSession updateNotifications;
    std::deque<ui::MusicPageCommand> musicCommands;
    LocalReminderRuntime reminders;
    WebViewPageWindow window;
    std::optional<ManagerPage> navigation;
    ApplicationTray* diagnosticTray=nullptr;
    ULONGLONG lastDiagnosticNotice=0;
    bool openDiagnosticsOnNext=false;
    ULONGLONG dockNotRunningSince=0;
    bool radialShortcutSettings=false;
    std::string islandSettingsSection;
    DWORD thread=0;
    MaterialCapturePermissionSession materialPermission;
    BalancedGamePolicy gamePolicy;
    bool desiredGameIdle=false,appliedGameIdle=false,managerCovered=false;
    bool visible=false,ready=false,opening=false,exiting=false,ran=false,awaitingQuit=false,remindersStarted=false;
    bool islandWeatherConsumer=false,calendarWeatherConsumer=false;
    std::map<std::string,std::string> tracedStates;
    DiagnosticJobSession diagnosticJobs;
    DesktopServiceLifecycle lifecycle;
};
DesktopApplication::DesktopApplication(HINSTANCE instance,DesktopApplicationOptions options):state_(std::make_unique<State>(instance,std::move(options))){}
DesktopApplication::~DesktopApplication()=default;
int DesktopApplication::Run(){return state_->Run();}
void DesktopApplication::Dispatch(ui::PageCommand command){state_->Dispatch(command);}
void DesktopApplication::Open(ManagerPage page){state_->Open(page);}
void DesktopApplication::CloseManager(){state_->CloseManager();}
void DesktopApplication::Exit(){state_->Exit();}
void DesktopApplication::OnTray(TrayAction action){state_->Tray(action);}
bool DesktopApplication::ClockRunning()const{return state_->clock->Running();}
bool DesktopApplication::CalendarRunning()const{return state_->calendar->Running();}
HWND DesktopApplication::CalendarHandle()const{return state_->calendar.Handle();}
HWND DesktopApplication::ManagerHandle()const{return state_->window.Handle();}
bool DesktopApplication::ManagerReady()const{return state_->ready&&state_->window.Handle();}
}
int RunDesktopApplication(HINSTANCE instance){
    // 崩溃时本进程的收尾代码不会执行，注入服务会残留；看门狗子进程在这里接管。
    // 只有带 --engine-watchdog 的调用会返回非负值，普通启动继续往下走。
    {const int watchdog=lume::platform::windows::RunEngineWatchdogIfRequested();if(watchdog>=0)return watchdog;}
    // "以管理员身份运行"会让 WebView2 起不来渲染进程，窗口整片全黑；检测到提权就
    // 交回资源管理器以普通权限重启，失败则照常继续。
    {const int unelevated=lume::platform::windows::RelaunchIfElevated();if(unelevated>=0)return unelevated;}
    // 便携包没有安装程序：首次在一个新目录里启动时，把注入服务建起来或重指到
    // 本目录的引擎（提权分支装完即退出，主进程始终保持未提权）。
    {const int service=lume::platform::windows::EnsureEngineServiceReady();if(service>=0)return service;}
    const auto launch=lume::platform::windows::CurrentShellLaunch();
    if(launch.kind==lume::platform::windows::ShellLaunchKind::Invalid)return 2;
    HANDLE singleton=CreateMutexW(nullptr,TRUE,L"Local\\LumeNativeShell1021");
    if(!singleton)return 1;
    if(GetLastError()==ERROR_ALREADY_EXISTS){
        HWND existing=FindWindowW(lume::window_ids::TrayClass,nullptr);
        if(launch.kind==lume::platform::windows::ShellLaunchKind::LoginCallback) {
            const auto deadline=GetTickCount64()+2000;
            while(!existing&&GetTickCount64()<deadline){Sleep(40);existing=FindWindowW(lume::window_ids::TrayClass,nullptr);}
            const bool forwarded=lume::platform::windows::ForwardLoginActivation(existing,launch.callback);
            CloseHandle(singleton);return forwarded?0:2;
        }
        if(existing&&launch.kind!=lume::platform::windows::ShellLaunchKind::TrayOnly)PostMessageW(existing,lume::window_ids::TrayOpenMessage,0,0);
        CloseHandle(singleton);return 0;
    }
    lume::shell::DesktopApplicationOptions options;
    // Before anything resolves a data path: honour a folder chosen in Settings.
    std::string dataMoveError;
    lume::platform::windows::ApplyPendingDataMove(dataMoveError);
    if(const auto dataRoot=lume::platform::windows::GetUserDataRootPath();!dataRoot.empty())
        lume::platform::windows::diag::Initialize(std::filesystem::u8path(dataRoot)/L"Diagnostics");
    lume::platform::windows::diag::InstallCrashHandler();
    // 尽早拉起看门狗：本进程一旦崩溃（含启动期、停服期的崩溃），收尾代码都跑不到，
    // 注入服务和工具进程会残留。看门狗等本进程句柄，本进程消失后补做停服 + 扫进程。
    // 复用同一个 exe、无窗口，不占单例、不改部署清单。
    lume::platform::windows::StartEngineWatchdog();
    lume::platform::windows::diag::Log("app",std::string("Nova ")+lume::application_settings::CurrentVersion+" started"+
        (launch.kind==lume::platform::windows::ShellLaunchKind::TrayOnly?" at sign-in (tray only)":"")+", pid "+std::to_string(GetCurrentProcessId()));
    // The environment once per run, off the startup path.
    std::thread([]{
        try {
            const auto system=lume::shell::DescribeSystem();
            lume::platform::windows::diag::Log("app","environment "+nlohmann::json{{"windows",system["windows"]},{"gpus",system["hardware"]["gpus"]},
                {"displays",system["displays"]},{"appearance",system["appearance"]},{"shell",system["shell"]}}.dump(-1,' ',false,nlohmann::json::error_handler_t::replace));
        } catch(...) {}
    }).detach();
    options.startHidden=launch.kind==lume::platform::windows::ShellLaunchKind::TrayOnly;
    // Temporary product visibility only; saved radial and notes files remain
    // untouched so both features can be restored for the next iteration.
    options.radialVisible=false;
    options.notesVisible=false;
    // The macOS minimize animation is likewise set aside for now: no entry, not
    // started, its preferences kept.
    options.minimizeVisible=false;
    options.initialLoginCallback=launch.callback;
    options.applicationSettings.preferencesPath=lume::platform::windows::GetApplicationSettingsPath();
    // The settings page only displays these; resolved here so the session stays
    // free of platform dependencies.
    options.applicationSettings.dataDirectory=lume::platform::windows::GetUserDataRootPath();
    options.applicationSettings.setDataDirectory=[](const std::string& chosen){
        return lume::platform::windows::SetDataDirectoryChoice(chosen);
    };
    options.applicationSettings.wallpaperDirectory=[](const std::string& preferred){
        return lume::platform::windows::GetWallpaperRootPath(preferred);
    };
    options.diagnosticsPath=lume::platform::windows::GetDiagnosticsPath();
    if(!options.applicationSettings.preferencesPath.empty())
        options.glassSettingsPath=(std::filesystem::u8path(options.applicationSettings.preferencesPath).parent_path()/L"glass-settings.json").u8string();
    if(!options.applicationSettings.preferencesPath.empty())
        options.updateNotification.statePath=(std::filesystem::u8path(options.applicationSettings.preferencesPath).parent_path()/L"update-notification.json").u8string();
    options.accountOptions.storageDirectory=lume::platform::windows::GetAccountRootPath();
    options.clockPreferencesPath=lume::platform::windows::GetUiPreferencesPath();
    options.calendarPreferencesPath=lume::platform::windows::GetCalendarPreferencesPath();
    options.performancePreferencesPath=lume::platform::windows::GetPerformancePreferencesPath();
    options.pomodoroPreferencesPath=lume::platform::windows::GetPomodoroPreferencesPath();
    options.countdownPreferencesPath=lume::platform::windows::GetCountdownPreferencesPath();
    options.momentsPreferencesPath=lume::platform::windows::GetMomentsPreferencesPath();
    options.spectrumPreferencesPath=lume::platform::windows::GetSpectrumPreferencesPath();
    options.almanacPreferencesPath=lume::platform::windows::GetAlmanacPreferencesPath();
    options.todayTodoPreferencesPath=lume::platform::windows::GetTodayTodoPreferencesPath();
    options.weatherPreferencesPath=lume::platform::windows::GetWeatherPreferencesPath();
    options.organizerPreferencesPath=lume::platform::windows::GetOrganizerPreferencesPath();
    options.radial.preferencesPath=lume::platform::windows::GetRadialPreferencesPath();
    options.dock.preferencesPath=lume::platform::windows::GetDockPreferencesPath();
    options.dynamicIslandPreferencesPath=lume::platform::windows::GetDynamicIslandPreferencesPath();
    options.desktopIconsPreferencesPath=lume::platform::windows::GetDesktopIconsPreferencesPath();
    options.taskbarPaths.stateFile=lume::platform::windows::GetTaskbarPreferencesPath();
    if(!options.taskbarPaths.stateFile.empty())
        options.taskbarPaths.cacheRoot=std::filesystem::u8path(options.taskbarPaths.stateFile).parent_path()/L"native-taskbar-runtime";
    std::wstring executable(32768,L'\0');
    const auto executableLength=GetModuleFileNameW(nullptr,executable.data(),static_cast<DWORD>(executable.size()));
    if(executableLength&&executableLength<executable.size()) {
        executable.resize(executableLength);
        options.taskbarPaths.payloadRoot=std::filesystem::path(executable).parent_path()/L"taskbar-runtime";
        options.wallpaperOptions.executable=(std::filesystem::path(executable).parent_path()/L"wallpaper-runtime"/L"mpv.exe").wstring();
        options.music.executable=(std::filesystem::path(executable).parent_path()/L"LumeMusicHost.exe").wstring();
    }
    // 音符律动 melody analysis: whole-song decode and analysis on the session worker.
    options.music.analyzeScore=[](const std::string& source,const std::function<bool()>& cancelled){
        const auto audio=lume::music::DecodeScoreAudio(source,cancelled);
        return audio.mono.empty()?lume::music::MelodyAnalysis{}:lume::music::AnalyzeMelody(audio.mono,audio.rate,cancelled);
    };
    options.taskbarPaths.allowSystemEffects=true;
    options.minimizePreferencesPath=lume::platform::windows::GetMinimizePreferencesPath();
    options.musicPreferencesPath=lume::platform::windows::GetMusicPreferencesPath();
    if(!options.musicPreferencesPath.empty()) {
        const auto directory=std::filesystem::u8path(options.musicPreferencesPath).parent_path();
        options.musicLibrary.root=directory/L"music-library";
        options.musicDesktop.path=(directory/L"music-widget.json").u8string();
        options.notesPath=(directory/L"notes.json").u8string();
        options.notesWidgetPath=(directory/L"notes-widget.json").u8string();
    }
    if(!options.musicPreferencesPath.empty())
        options.musicAccounts.root=std::filesystem::u8path(options.musicPreferencesPath).parent_path()/L"music-accounts";
    // Folia-style login self-check: name the broken link (DNS/IPv6/TLS/timeout/proxy).
    options.musicAccounts.diagnoseHost=[](const std::string& host){
        return lume::platform::windows::LoginVerdictToken(lume::platform::windows::DiagnoseLoginHost(host));
    };
    if(!options.musicPreferencesPath.empty())
        options.musicFonts.root=std::filesystem::u8path(options.musicPreferencesPath).parent_path()/L"music-fonts";
    options.musicBackground.root=lume::platform::windows::GetMusicBackgroundRootPath();
    options.musicBackground.statePath=lume::platform::windows::GetMusicBackgroundPreferencesPath();
    // The wallpaper folder is resolved once, before any window exists: an
    // explicit choice from Settings wins, otherwise it follows the program.
    std::string wallpaperDirectory;
    if(!options.applicationSettings.preferencesPath.empty()){
        lume::platform::windows::LocalSettingsFileStore settingsFile;
        std::string bytes;
        if(settingsFile.Read(options.applicationSettings.preferencesPath,bytes)){
            const auto decoded=lume::application_settings::DecodePreferences(bytes);
            if(decoded.error.empty())wallpaperDirectory=decoded.preferences.wallpaperDirectory;
        }
    }
    options.wallpaperOptions.root=lume::platform::windows::GetWallpaperRootPath(wallpaperDirectory);
    // 内核跟着这个进程活：进来时把注入服务拉起来，退出时停掉。服务设成手动启动，
    // 开机不会自己跑，所以「关掉软件 = 模块全停」这一点靠这里保证。
    // 内核会把 windhawk.dll 注入每一个新进程，包括 Nova 自己；模块进了 shell 进程
    // 会在启动阶段直接崩掉（日志一行都留不下）。拉起服务之前先把本进程排除掉。
    // 上一回没退干净的话，工具型 mod 会先占着托盘和桌面效果。
    // 崩溃残留的服务必须先停，否则 Nova 在写排除表之前就已经暴露在注入面下。
    lume::platform::windows::SetWindhawkEngineRunning(false);
    lume::platform::windows::StopEngineProcesses();
    // 全局排除在服务停机时也能读写。先确认落盘，再启动服务，避免 Nova 和
    // WebView2 在引擎初始化/设置 backend 尚未就绪时被注入。
    const bool globalExcluded=lume::platform::windows::EnsureGlobalEngineExclusion();
    lume::platform::windows::diag::Log("app",globalExcluded?"global injection exclusion ready":"global injection exclusion FAILED");
    const int excluded=lume::platform::windows::EnsureShellExcludedFromInjection();
    lume::platform::windows::diag::Log("app","injection excluded for "+std::to_string(excluded)+" mods (per-mod)");
    const bool engineUp=lume::platform::windows::SetWindhawkEngineRunning(true);
    lume::platform::windows::diag::Log("app",engineUp?"engine service started":"engine service could not be started");
    if(engineUp)lume::platform::windows::SuppressEngineInUseDialog();
    int result=1;
    {lume::shell::DesktopApplication app(instance,std::move(options));result=app.Run();}
    // 停服务会连带卸掉已注入到各进程的模块、结束引擎辅助进程，所以放在最后一步。
    const bool engineDown=lume::platform::windows::SetWindhawkEngineRunning(false);
    // 服务停了以后，-tool-mod 拉起的 windhawk.exe / windhawk-mod.exe 还会独立活着，
    // 必须再扫一遍我们的引擎目录收尾，否则关闭软件后模块仍在跑。
    lume::platform::windows::StopEngineProcesses();
    lume::platform::windows::diag::Log("app",engineDown?"engine service stopped":"engine service could not be stopped");
    lume::platform::windows::diag::Log("app","exited, code "+std::to_string(result));
    ReleaseMutex(singleton);CloseHandle(singleton);return result;
}
