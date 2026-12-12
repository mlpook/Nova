#include "platform/windows/pomodoro/pomodoro_view.h"
#include <algorithm>
#include <cmath>
namespace lume::platform::windows {
namespace {
constexpr float kPi=3.14159265358979323846f;
constexpr auto kBold=static_cast<WidgetTextWeight>(700),kSemi=static_cast<WidgetTextWeight>(600);
// The layout box: the style's design size, scaled to the window and centred.
struct Frame {
    float k,left,top;
    float X(float x)const{return left+x*k;}
    float Y(float y)const{return top+y*k;}
    WidgetRect At(float x,float y,float w,float h)const{return {left+x*k,top+y*k,w*k,h*k};}
};
Frame Fit(float width,float height,int style){
    const float w=PomodoroIsSquare(style)?152.f:320.f;
    const float k=std::clamp(std::min(width/w,height/152),.45f,4.f);
    return {k,(width-w*k)/2,(height-152*k)/2};
}
float Fitted(WidgetCanvas& c,const std::wstring& text,float size,float width,WidgetTextWeight weight){
    const float measured=c.MeasureText(text,size,weight);
    return measured>width&&measured>0?size*width/measured:size;
}
// Play, pause, skip and reset glyphs, centred in a button.
void Glyph(WidgetCanvas& c,PomodoroControl control,bool running,WidgetRect r,std::uint32_t rgb,float alpha){
    const float cx=r.x+r.width/2,cy=r.y+r.height/2,u=std::min(r.width,r.height)/24;
    if(control==PomodoroControl::Toggle){
        if(running){c.Rounded({cx-4.4f*u,cy-5*u,3.2f*u,10*u},1*u,rgb,alpha);c.Rounded({cx+1.2f*u,cy-5*u,3.2f*u,10*u},1*u,rgb,alpha);}
        else c.Polygon({cx-3.2f*u,cy-5.2f*u,cx+5.2f*u,cy,cx-3.2f*u,cy+5.2f*u},rgb,alpha,1.4f*u);
    }else if(control==PomodoroControl::Skip){
        c.Polygon({cx-4.8f*u,cy-4.4f*u,cx+1.8f*u,cy,cx-4.8f*u,cy+4.4f*u},rgb,alpha,1.2f*u);
        c.Rounded({cx+3.2f*u,cy-4.6f*u,2.2f*u,9.2f*u},1*u,rgb,alpha);
    }else if(control==PomodoroControl::Reset){
        c.AnnularSector(cx,cy,3.9f*u,5.5f*u,45,285,rgb,alpha);
        const float angle=45*kPi/180,ax=cx+std::sin(angle)*4.7f*u,ay=cy-std::cos(angle)*4.7f*u;
        c.Polygon({ax-3.6f*u,ay-2.8f*u,ax+2.4f*u,ay-1*u,ax-1.4f*u,ay+3.2f*u},rgb,alpha,.8f*u);
    }
}
bool Fresh(const pomodoro::Snapshot& s){return !s.running&&s.remaining>=s.length;}
// What pressing the main button does now.
const wchar_t* ToggleWord(const pomodoro::Snapshot& s){return s.running?L"暂停":Fresh(s)?L"开始":L"继续";}
}
std::wstring PomodoroTime(std::int64_t milliseconds){
    // Rounded up, so a phase starts on its full length and ends on 00:00.
    const auto seconds=std::max<std::int64_t>(0,(milliseconds+999)/1000);
    wchar_t text[16]{};swprintf_s(text,L"%02lld:%02lld",static_cast<long long>(seconds/60),static_cast<long long>(seconds%60));
    return text;
}
const wchar_t* PomodoroPhaseName(pomodoro::Phase phase){
    return phase==pomodoro::Phase::Focus?L"专注":phase==pomodoro::Phase::ShortBreak?L"短休息":L"长休息";
}
std::vector<PomodoroButton> PomodoroButtons(float width,float height,int style){
    const auto f=Fit(width,height,style);
    using C=PomodoroControl;
    switch(style){
        case 1:return {{C::Toggle,f.At(92,116,64,24)},{C::Reset,f.At(164,116,64,24)}};
        default:return {{C::Toggle,f.At(12,112,28,28)},{C::Reset,f.At(112,112,28,28)}};
    }
}
void DrawPomodoro(WidgetCanvas& c,float width,float height,const pomodoro::Snapshot& s,const PomodoroLook& look,
                  PomodoroControl hover,PomodoroControl pressed){
    const int style=std::clamp(look.style,1,kPomodoroStyles);
    const auto f=Fit(width,height,style);const float k=f.k;
    const auto rgb=static_cast<std::uint32_t>(look.color);
    const float a=static_cast<float>(look.alpha)/255;
    const bool focus=s.phase==pomodoro::Phase::Focus;
    const auto time=PomodoroTime(s.remaining);
    const std::wstring phase=PomodoroPhaseName(s.phase);
    const auto buttons=PomodoroButtons(width,height,style);
    const auto state=[&](PomodoroControl control){return pressed==control?2:hover==control?1:0;};
    switch(style){
    case 1:{
        // The time as large as the strip allows, two small buttons under it.
        c.Text(phase+L" · 第 "+std::to_wstring(s.round)+L" / "+std::to_wstring(s.rounds)+L" 轮",f.At(20,8,280,16),10.5f*k,rgb,.6f*a,kSemi,WidgetTextAlign::Center);
        c.Text(time,f.At(10,14,300,104),Fitted(c,time,84*k,292*k,kBold),rgb,a,kBold,WidgetTextAlign::Center);
        for(const auto& button:buttons){
            const bool primary=button.control==PomodoroControl::Toggle;
            c.Rounded(button.rect,button.rect.height/2,rgb,((primary?.22f:.1f)+state(button.control)*.08f)*a);
            c.Text(primary?ToggleWord(s):L"重置",{button.rect.x,button.rect.y+3*k,button.rect.width,button.rect.height-6*k},11*k,rgb,
                (primary?1.f:.8f)*a,kSemi,WidgetTextAlign::Center);
        }
        return;}
    default:{
        // The small square: what to do, the time, and a row of start, the
        // rounds and reset.
        const std::wstring title=s.running?phase+L"中":Fresh(s)?std::wstring(L"开始")+(focus?L"专注":L"休息"):L"已暂停";
        c.Text(title,f.At(8,18,136,18),12*k,rgb,.92f*a,WidgetTextWeight::Normal,WidgetTextAlign::Center);
        c.Text(time,f.At(8,38,136,60),Fitted(c,time,40*k,126*k,kBold),rgb,a,kBold,WidgetTextAlign::Center);
        // A circle per round: filled once its focus session is done.
        const float size=7*k,gap=4.5f*k,total=s.rounds*size+(s.rounds-1)*gap;
        for(int i=0;i<s.rounds;++i){
            const float cx=f.X(76)-total/2+i*(size+gap)+size/2,cy=f.Y(126);
            const bool done=i<s.round-1||(!focus&&i<s.round);
            if(done)c.Ellipse({cx-size/2,cy-size/2,size,size},rgb,.9f*a);
            else c.AnnularSector(cx,cy,size/2-1.1f*k,size/2,0,360,rgb,(i==s.round-1?.95f:.6f)*a);
        }
        break;}
    }
    for(const auto& button:buttons){
        if(state(button.control))c.Ellipse(button.rect,rgb,(state(button.control)==2?.24f:.13f)*a);
        Glyph(c,button.control,s.running,button.rect,rgb,(button.control==PomodoroControl::Toggle?.95f:.75f)*a);
    }
}
}
