#pragma once
#include <array>
#include "platform/windows/weather/weather_worker.h"
#include "platform/windows/widget_ui/widget_canvas.h"
namespace lume::platform::windows {
// The kinds of icon. 6201 to 6208 keep the numbers of the retired PNG artwork;
// the icons themselves are drawn as shapes.
inline constexpr unsigned kWeatherIconCloudyNight=6220;
unsigned WeatherIconResource(int code,bool day);
std::wstring WeatherTemperature(double value);
std::wstring WeatherHourLabel(std::string_view);
std::wstring WeatherStatus(const WeatherReading&);
std::wstring WeatherText(std::string_view);
// Fit only the displayed label; callers retain the full source for tooltips.
std::wstring FitWeatherLabel(WidgetCanvas&,const std::wstring&,float width);
// style: 1 to 4 (样式一 to 样式四); anything else draws 样式一.
void DrawWeather(WidgetCanvas&,float width,float height,const WeatherReading&,std::string_view city,int style=1);
bool WeatherStyleValid(int style);
// The four styles (weather_styles.cpp).
void DrawWeatherStyle(WidgetCanvas&,float width,float height,const WeatherReading&,std::string_view city,int style);
void DrawWeatherIcon(WidgetCanvas&,unsigned resource,WidgetRect);
// Tooltip areas of a style: 0 overview, 2 to 7 the six hours, 8 the status line.
std::array<WidgetRect,9> WeatherTipRects(float width,float height,int style);
}
