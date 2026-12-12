#include "platform/windows/countdown/countdown_view.h"
#include <windows.h>
#include <algorithm>
#include <cmath>
#include <string>
namespace lume::platform::windows {
namespace {
constexpr auto kBold=static_cast<WidgetTextWeight>(700),kSemi=static_cast<WidgetTextWeight>(600);
const wchar_t* const kWeekdays[]={L"星期日",L"星期一",L"星期二",L"星期三",L"星期四",L"星期五",L"星期六"};
std::wstring Wide(const std::string& text){
    if(text.empty())return {};
    const int size=MultiByteToWideChar(CP_UTF8,0,text.data(),static_cast<int>(text.size()),nullptr,0);
    std::wstring wide(static_cast<std::size_t>(std::max(0,size)),L'\0');
    if(size>0)MultiByteToWideChar(CP_UTF8,0,text.data(),static_cast<int>(text.size()),wide.data(),size);
    return wide;
}
struct Frame {
    float k,left,top;
    float X(float x)const{return left+x*k;}
    float Y(float y)const{return top+y*k;}
    WidgetRect At(float x,float y,float w,float h)const{return {left+x*k,top+y*k,w*k,h*k};}
};
// The largest size up to `size` at which `text` fits `width`.
float Fitted(WidgetCanvas& c,const std::wstring& text,float size,float width,WidgetTextWeight weight){
    const float measured=c.MeasureText(text,size,weight);
    return measured>width&&measured>0?size*width/measured:size;
}
}
std::wstring CountdownLead(const countdown::Reading& r){
    return !r.set?L"未设置":r.days>0?L"还有":r.days<0?L"已过去":r.countUp?L"第一天":L"就是今天";
}
std::wstring CountdownDate(calendar::Date date){
    const int weekday=calendar::Weekday(date);
    return std::to_wstring(date.year)+L"年"+std::to_wstring(date.month)+L"月"+std::to_wstring(date.day)+L"日"+
        (weekday>=0?std::wstring(L" ")+kWeekdays[weekday]:std::wstring{});
}
void DrawCountdown(WidgetCanvas& c,float width,float height,const countdown::Reading& r,const CountdownLook& look){
    const int style=std::clamp(look.style,1,kCountdownStyles);
    const float design=CountdownIsSquare(style)?152.f:320.f;
    const float k=std::clamp(std::min(width/design,height/152),.45f,4.f);
    const Frame f{k,(width-design*k)/2,(height-152*k)/2};
    const auto rgb=static_cast<std::uint32_t>(look.color),accent=static_cast<std::uint32_t>(look.accent);
    const float a=static_cast<float>(look.alpha)/255,aa=static_cast<float>(look.accentAlpha)/255;
    const auto title=Wide(r.title),lead=CountdownLead(r);
    const bool today=r.set&&r.days==0&&!r.countUp;
    const std::wstring days=!r.set?L"--":today?L"0":std::to_wstring(std::abs(r.days));
    const std::wstring date=r.set?CountdownDate(r.target):L"在设置中选择日期";
    // The title in bold with what is being counted after it, as one centred line.
    const auto heading=[&](float y,float size,float maximum){
        const float gap=size*.36f;
        float titleSize=size,leadWidth=c.MeasureText(lead,size,WidgetTextWeight::Normal);
        float titleWidth=c.MeasureText(title,titleSize,kBold);
        if(titleWidth+gap+leadWidth>maximum&&titleWidth>0){
            // A long title is set smaller rather than cut.
            const float scale=std::max(.6f,(maximum-gap-leadWidth)/titleWidth);
            titleSize*=scale;titleWidth=c.MeasureText(title,titleSize,kBold);
        }
        const float x=(width-(titleWidth+gap+leadWidth))/2,rowHeight=size*1.5f;
        c.Text(title,{x,y,titleWidth+2,rowHeight},titleSize,rgb,a,kBold);
        c.Text(lead,{x+titleWidth+gap,y,leadWidth+2,rowHeight},size,rgb,.92f*a,WidgetTextWeight::Normal);
    };
    switch(style){
    case 1:{
        // Centred on the strip: the heading, the number, the date.
        heading(f.Y(15),15.5f*k,280*k);
        c.Text(days,f.At(20,36,280,78),Fitted(c,days,62*k,270*k,kBold),rgb,a,kBold,WidgetTextAlign::Center);
        c.Text(date,f.At(20,116,280,20),Fitted(c,date,13*k,280*k,WidgetTextWeight::Normal),rgb,.9f*a,WidgetTextWeight::Normal,WidgetTextAlign::Center);
        break;}
    case 2:{
        // The same, on the square.
        heading(f.Y(17),12.5f*k,132*k);
        c.Text(days,f.At(8,38,136,72),Fitted(c,days,54*k,130*k,kBold),rgb,a,kBold,WidgetTextAlign::Center);
        c.Text(date,f.At(8,116,136,18),Fitted(c,date,10.5f*k,136*k,WidgetTextWeight::Normal),rgb,.9f*a,WidgetTextWeight::Normal,WidgetTextAlign::Center);
        break;}
    default:{
        // Set to the left: the title, the number in the accent colour, what it
        // counts and the date beneath.
        c.Rounded({f.X(16),f.Y(20),6*k,6*k},3*k,accent,aa);
        c.Text(title,f.At(28,13,110,20),Fitted(c,title,12.5f*k,108*k,kBold),rgb,a,kBold);
        const float size=Fitted(c,days,46*k,104*k,kSemi),numberWidth=c.MeasureText(days,size,kSemi);
        c.Text(days,f.At(14,40,124,60),size,accent,aa,kSemi);
        c.Text(L"天",{f.X(14)+numberWidth+5*k,f.Y(72),20*k,18*k},11*k,accent,aa,kSemi);
        c.Text(lead,f.At(16,102,120,14),10*k,accent,.92f*aa,kSemi);
        const std::wstring shortDate=r.set?std::to_wstring(r.target.year)+L"/"+std::to_wstring(r.target.month)+L"/"+std::to_wstring(r.target.day):date;
        c.Text(shortDate,f.At(16,120,124,14),Fitted(c,shortDate,10*k,122*k,WidgetTextWeight::Normal),rgb,.6f*a,WidgetTextWeight::Normal);
        break;}
    }
}
}
