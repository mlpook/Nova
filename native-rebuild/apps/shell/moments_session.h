#pragma once
#include "apps/shell/material_selection_request.h"
#include "core/settings/file_store.h"
#include "core/ui/page_bridge.h"
#include "core/widget/widget_preferences.h"
#include <windows.h>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>
namespace lume::shell {
// 时光: photos and videos of the user's own on the desktop. One is shown at
// a time, filling the widget; with several, they follow one another. The
// files stay where they are: only their paths are kept, beside the window
// preferences in "<path>.media".
class MomentsSession final {
public:
    using Notify=std::function<void(const std::wstring&,bool)>;
    static constexpr std::size_t Limit=60;  // Files in one widget.
    MomentsSession(HINSTANCE,std::string path,Notify,std::function<void()> settings,settings::IFileStore* files=nullptr);
    ~MomentsSession();
    bool Restore();
    void SetMaterialSelectionHandler(MaterialSelectionHandler);
    void SetCreateHandler(std::function<void()>);
    void SetGlassScope(uint32_t scope);
    // owner: the window the file chooser opens over.
    std::optional<std::wstring> HandlePage(ui::PageCommand,HWND owner);
    std::wstring State()const;
    void Shutdown();
    bool Running()const;
    HWND Handle()const;
    const widget::Preferences& Snapshot()const;
    // Adds the files that can be shown and are not there yet; false when
    // nothing was added. Also what dropping files on the widget does.
    bool Add(const std::vector<std::wstring>& paths);
    const std::vector<std::wstring>& Items()const;
    // The file on show, as an index into Items().
    std::size_t Current()const;
    // Verification: what the window's timer does once a second, `seconds` later.
    void TickForTest(unsigned seconds);
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}
