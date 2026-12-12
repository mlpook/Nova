#pragma once
#include "core/settings/file_store.h"
#include "core/spectrum/spectrum.h"
#include "core/ui/page_bridge.h"
#include "apps/shell/material_selection_request.h"
#include <windows.h>
#include <functional>
#include <memory>
#include <optional>
namespace lume::shell {
class SpectrumSession final {
public:
    using Notify=std::function<void(const std::wstring&,bool)>;
    SpectrumSession(HINSTANCE,std::string path,Notify,std::function<void()> settings,
                    settings::IFileStore* files=nullptr);
    ~SpectrumSession();
    bool Restore();
    std::optional<std::wstring> HandlePage(ui::PageCommand);
    // 新建频谱 in the right-click menu; the entry is shown once this is set.
    void SetCreateHandler(std::function<void()>);
    // The spectrum has no material; kept so that it fits WidgetInstances.
    void SetMaterialSelectionHandler(MaterialSelectionHandler) {}
    void SetGlassScope(uint32_t) {}
    // The settings page's 组件颜色 (样式二): a colour picker over owner.
    std::wstring EditColor(HWND owner);
    std::wstring State()const;
    void Shutdown();
    bool Running()const;
    HWND Handle()const;
    const spectrum::Preferences& Snapshot()const;
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}
