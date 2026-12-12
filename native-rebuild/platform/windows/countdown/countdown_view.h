#pragma once
#include "core/countdown/countdown_event.h"
#include "platform/windows/widget_ui/widget_canvas.h"
namespace lume::platform::windows {
// Three styles, flat: text in `color`; the third draws its number in
// `accent`. Both are white by default.
//   1 (320x152 strip) centred: the title and what is counted, the number, the date
//   2 (152x152 square) the same, centred on a square
//   3 (152x152 square) set to the left, the number in the accent colour
struct CountdownLook { int style=1; int color=0xffffff; int alpha=255; int accent=0xffffff; int accentAlpha=255; };
inline constexpr int kCountdownStyles=3;
inline constexpr int kCountdownSquare=152;
constexpr bool CountdownIsSquare(int style){return style!=1;}
void DrawCountdown(WidgetCanvas&,float width,float height,const countdown::Reading&,const CountdownLook&);
// "还有", "已过去" or "就是今天" for a reading.
std::wstring CountdownLead(const countdown::Reading&);
std::wstring CountdownDate(calendar::Date);
}
