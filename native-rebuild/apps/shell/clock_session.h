#pragma once
#include "apps/shell/material_selection_request.h"
#include "apps/shell/picker_graphics.h"
#include "core/clock/clock_controller.h"
#include "core/ui/clock_page_state.h"
#include "core/ui/page_bridge.h"
#include "platform/windows/clock_runtime.h"
#include "platform/windows/widget_ui/LumeWidgetPositionEditor.h"
#include <functional>
#include <optional>
#include <string>
#include <utility>

namespace lume::shell {
// One time widget: its window, its controller and where its settings are
// kept. The first one saves into the application's settings file; those
// added with 新建时间 each save into a file of their own (the caller's Save).
// Shaped like the other widget sessions so that WidgetInstances can hold it.
class ClockSession final {
public:
    using Notify = std::function<void(const std::wstring&, bool)>;
    ClockSession(HINSTANCE instance, settings::ClockSettings initial, clock::ClockController::Save save,
                 Notify notify, std::function<void()> openSettings)
        : notify_(std::move(notify)), openSettings_(std::move(openSettings)),
          runtime_(instance, [this](clock::Action action) { Native(action); }),
          controller_(std::move(initial), runtime_, std::move(save)) {}
    ClockSession(const ClockSession&) = delete;
    ClockSession& operator=(const ClockSession&) = delete;

    bool Restore() { return controller_.Restore(); }
    void Shutdown() { stopped_ = true; controller_.Shutdown(); }
    bool Running() const { return controller_.Running(); }
    HWND Handle() const { return runtime_.Handle(); }
    const settings::ClockSettings& Snapshot() const { return controller_.Snapshot(); }
    std::wstring State() const { return ui::ClockPageState(controller_); }
    // The time widget has no material permission step; kept for the group.
    void SetMaterialSelectionHandler(MaterialSelectionHandler) {}
    // 新建时间 in the right-click menu.
    void SetCreateHandler(std::function<void()> handler) { create_ = std::move(handler); }
    // Whose glass settings and corner radius this time widget uses (glass_scope.h).
    void SetGlassScope(uint32_t scope) { runtime_.SetGlassScope(scope); }

    // owner: the window the colour and position pickers open over.
    std::optional<std::wstring> HandlePage(ui::PageCommand command, HWND owner) {
        if (stopped_) return {};
        if (command == ui::PageCommand::ClockColor || command == ui::PageCommand::ClockPosition) {
            Edit(command, owner);
            return State();
        }
        const auto action = ui::ClockActionForPage(command);
        if (!action) return {};
        controller_.Handle(*action);
        return State();
    }

private:
    // What the widget's own window asks for: its menu, a drag, a resize.
    void Native(clock::Action action) {
        if (stopped_) return;
        if (action.type == clock::ActionType::OpenSettings) { if (const auto open = openSettings_) open(); return; }
        if (action.type == clock::ActionType::Create) { if (const auto another = create_) another(); return; }
        const bool ok = controller_.Handle(action);
        if (notify_) notify_(State(), !ok);
    }
    void Edit(ui::PageCommand command, HWND owner) {
        if (!owner || !IsWindow(owner)) return;
        PickerGraphics graphics;
        if (!graphics.Ready()) return;
        const auto p = controller_.Snapshot().Active();
        if (command == ui::PageCommand::ClockColor) {
            LumeWidgetColor color{static_cast<BYTE>((p.color >> 16) & 255), static_cast<BYTE>((p.color >> 8) & 255),
                                  static_cast<BYTE>(p.color & 255), static_cast<BYTE>(p.alpha)};
            if (LumeWidgetColorPicker::Show(owner, color, RGB(255, 255, 255)) && !stopped_)
                controller_.Handle({clock::ActionType::Color, (color.red << 16) | (color.green << 8) | color.blue, color.alpha});
        } else {
            int x = p.x, y = p.y;
            if (LumeWidgetPositionEditor::Show(owner, x, y) && !stopped_) controller_.Handle({clock::ActionType::Position, x, y});
        }
    }

    Notify notify_;
    std::function<void()> openSettings_, create_;
    platform::windows::NativeClockRuntime runtime_;
    clock::ClockController controller_;
    bool stopped_ = false;
};
}  // namespace lume::shell
