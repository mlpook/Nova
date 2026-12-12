#pragma once
#include "apps/shell/material_selection_request.h"
#include "core/settings/file_store.h"
#include "core/ui/page_bridge.h"
#include "core/widget/widget_preferences.h"
#include "core/performance/performance_metrics.h"
#include <windows.h>
#include <functional>
#include <memory>
#include <optional>
namespace lume::shell {
class PerformanceSession final {
public:
    using Notify=std::function<void(const std::wstring&,bool)>;
    PerformanceSession(HINSTANCE,std::string path,Notify,std::function<void()> settings,
                       settings::IFileStore* files=nullptr);
    ~PerformanceSession();
    bool Restore();
    void SetMaterialSelectionHandler(MaterialSelectionHandler);
    // 新建性能 in the right-click menu; the entry is shown once this is set.
    void SetCreateHandler(std::function<void()>);
    // Whose glass settings and corner radius this widget uses (glass_scope.h).
    void SetGlassScope(uint32_t scope);
    std::optional<std::wstring> HandlePage(ui::PageCommand);
    // The settings page's 组件颜色: a colour picker over owner. The new state,
    // or the unchanged one when the picker was cancelled.
    std::wstring EditColor(HWND owner);
    std::wstring State()const;
    void Shutdown();
    bool Running()const;
    HWND Handle()const;
    const widget::Preferences& Snapshot()const;
    std::optional<performance::Snapshot> Sample()const;
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}
