#pragma once
#include "core/pomodoro/pomodoro_timer.h"
#include "platform/windows/widget_ui/widget_canvas.h"
#include <vector>
namespace lume::platform::windows {
// Two styles:
//   1 (320x152 strip) the time as large as the strip allows, two small buttons under it
//   2 (152x152 square) a title, the time, and a row of start, rounds and reset
// Everything is drawn in the one colour of the look, white by default.
struct PomodoroLook { int style=1; int color=0xffffff; int alpha=255; };
inline constexpr int kPomodoroStyles=2;
inline constexpr int kPomodoroSquare=152;
constexpr bool PomodoroIsSquare(int style){return style==2;}
enum class PomodoroControl { None,Toggle,Skip,Reset };
struct PomodoroButton { PomodoroControl control=PomodoroControl::None; WidgetRect rect{}; };
// Where the buttons are for this style and size (DIP), for drawing and hits.
std::vector<PomodoroButton> PomodoroButtons(float width,float height,int style);
// hover and pressed: the button under the pointer and the one held down.
void DrawPomodoro(WidgetCanvas&,float width,float height,const pomodoro::Snapshot&,const PomodoroLook&,
                  PomodoroControl hover=PomodoroControl::None,PomodoroControl pressed=PomodoroControl::None);
std::wstring PomodoroTime(std::int64_t milliseconds);
const wchar_t* PomodoroPhaseName(pomodoro::Phase);
}
