// The four styles of the weather widget. They share one frame, one type scale
// and one icon set; all are laid out for 320x152 and grow with the window.
#include "platform/windows/weather/weather_view.h"
#include "core/weather/weather_places.h"
#include <algorithm>
#include <cmath>
#include <string>
#include <vector>
namespace lume::platform::windows {
namespace {
// s is the scale; floor is the lower edge of the content block.
struct Frame { float s,left,right,top,bottom,floor; };
Frame FrameFor(float w,float h,bool status){
    const float s=std::clamp(std::min(w/320,h/152),1.f,2.4f);
    // Past the reference proportions the content stays a centred block: a very
    // wide or very tall window gets wider margins, never stretched columns.
    const float block=std::min(h,152*s*1.3f),span=std::min(w,320*s*1.6f);
    return {s,(w-span)/2+16*s,(w+span)/2-16*s,(h-block)/2+14*s,(h+block)/2-14*s-(status?9*s:0),(h+block)/2};
}
// Type scale, in points at 320x152.
constexpr float kCity=13,kNote=11,kHourLabel=10.5f,kHourValue=12.5f,kHourIcon=22,kHours=56;
constexpr float kNoteAlpha=.8f,kLabelAlpha=.76f;
constexpr auto Light=WidgetTextWeight::Light,Medium=WidgetTextWeight::Medium,Semibold=WidgetTextWeight::Semibold,
    Normal=WidgetTextWeight::Normal;
struct Facts {
    const weather::Snapshot* data=nullptr;
    std::wstring city,temp,condition,high,low;
    unsigned icon=0;
    bool located=false;
};
Facts FactsFor(const WeatherReading& reading,std::string_view city){
    Facts f;f.data=reading.snapshot?&*reading.snapshot:nullptr;
    f.city=f.data?WeatherText(f.data->cityName):L"当前位置";
    if(!f.data)for(const auto& item:weather::Cities())if(city==item.id)f.city=WeatherText(item.name);
    f.located=f.data?f.data->cityId=="auto":city=="auto";
    f.temp=(f.data?WeatherTemperature(f.data->temperature):L"--")+L"°";
    f.condition=f.data?WeatherText(f.data->condition):reading.error==weather::ProviderError::None?L"正在获取":L"暂不可用";
    f.icon=f.data?WeatherIconResource(f.data->weatherCode,f.data->isDay):0;
    const auto* day=f.data&&!f.data->forecast.empty()?&f.data->forecast[0]:nullptr;
    f.high=(day?WeatherTemperature(day->high):L"--")+L"°";
    f.low=(day?WeatherTemperature(day->low):L"--")+L"°";
    return f;
}
std::wstring Fit(WidgetCanvas& canvas,const std::wstring& text,float size,WidgetTextWeight weight,float width){
    if(canvas.MeasureText(text,size,weight)<=width)return text;
    for(std::size_t count=text.size();count>1;--count){
        if(text[count-1]>=0xdc00&&text[count-1]<=0xdfff)continue;  // Never split a surrogate pair.
        auto cut=text.substr(0,count-1)+L"…";
        if(canvas.MeasureText(cut,size,weight)<=width)return cut;
    }
    return {};
}
// The city name with the small "located" arrow. It starts at x, or ends there
// when right is set.
void City(WidgetCanvas& canvas,const Facts& f,float x,float y,float size,float limit,float alpha,WidgetTextWeight weight,bool right=false){
    const float arrow=f.located?size*.95f:0;
    const auto name=Fit(canvas,f.city,size,weight,limit-arrow);
    const float width=canvas.MeasureText(name,size,weight)+1;
    if(right)x-=width+arrow;
    canvas.Text(name,{x,y,width,size*1.4f},size,0xffffff,alpha,weight);
    if(f.located){
        const float a=size*.62f,ax=x+width+size*.22f,ay=y+size*.42f;
        canvas.Polygon({ax+a,ay,ax,ay+a*.42f,ax+a*.5f,ay+a*.5f,ax+a*.58f,ay+a},0xffffff,alpha);
    }
}
std::wstring HourText(std::size_t index,const weather::ForecastHour& hour){
    if(index==0)return L"现在";
    auto label=WeatherHourLabel(hour.time);
    return label.find(L':')==std::wstring::npos&&label!=L"--"?label+L"时":label;
}
unsigned HourIcon(const weather::ForecastHour& hour){
    const bool day=hour.isDay.value_or(hour.time.size()>=13&&hour.time.substr(11,2)>="06"&&hour.time.substr(11,2)<"18");
    return WeatherIconResource(hour.weatherCode,day);
}
// Six hours along the lower edge of the frame: time, icon, temperature.
void Hours(WidgetCanvas& canvas,const Facts& f,const Frame& m){
    const float s=m.s,column=(m.right-m.left)/6,top=m.bottom-kHours*s;
    for(std::size_t i=0;i<6;++i){
        const auto* hour=f.data&&i<f.data->hourly.size()?&f.data->hourly[i]:nullptr;
        const float x=m.left+column*static_cast<float>(i);
        canvas.Text(hour?HourText(i,*hour):L"--",{x,top,column,14*s},kHourLabel*s,0xffffff,kLabelAlpha,Normal,WidgetTextAlign::Center);
        if(hour)DrawWeatherIcon(canvas,HourIcon(*hour),{x+(column-kHourIcon*s)/2,top+15.5f*s,kHourIcon*s,kHourIcon*s});
        canvas.Text(hour?WeatherTemperature(hour->temperature)+L"°":L"--",{x,top+39.5f*s,column,16.5f*s},kHourValue*s,0xffffff,1,Medium,WidgetTextAlign::Center);
    }
}
void Status(WidgetCanvas& canvas,const WeatherReading& reading,const Frame& m){
    canvas.Text(WeatherStatus(reading),{m.left,m.floor-13*m.s,m.right-m.left,11*m.s},8*m.s,0xffd5ae,1,false,WidgetTextAlign::Center);
}

// 样式一: the icon leads a bold temperature with today's range beside it, the
// place and condition sit on the right, six hours along the bottom.
void StyleOne(WidgetCanvas& canvas,const Facts& f,const Frame& m){
    const float s=m.s;
    DrawWeatherIcon(canvas,f.icon,{m.left-3*s,m.top-3*s,44*s,44*s});
    float x=m.left+46*s;
    const float tempWidth=canvas.MeasureText(f.temp,38*s,Semibold)+1;
    canvas.Text(f.temp,{x,m.top-8*s,tempWidth,52*s},38*s,0xffffff,1,Semibold);
    x+=tempWidth+7*s;
    const auto high=L"最高 "+f.high,low=L"最低 "+f.low;
    const float range=std::max(canvas.MeasureText(high,kNote*s,Normal),canvas.MeasureText(low,kNote*s,Normal))+1;
    canvas.Text(high,{x,m.top+3*s,range,15*s},kNote*s,0xffffff,kNoteAlpha,Normal);
    canvas.Text(low,{x,m.top+19*s,range,15*s},kNote*s,0xffffff,kNoteAlpha,Normal);
    const float limit=std::max(0.f,m.right-(x+range+10*s));
    City(canvas,f,m.right,m.top+1*s,kCity*s,limit,1,Semibold,true);
    canvas.Text(Fit(canvas,f.condition,kNote*s,Normal,limit),{m.right-limit,m.top+19*s,limit,15*s},kNote*s,0xffffff,kNoteAlpha,Normal,WidgetTextAlign::Right);
    Hours(canvas,f,m);
}
// 样式二: city and a large thin temperature on the left, today's summary on
// the right, six hours along the bottom.
void StyleTwo(WidgetCanvas& canvas,const Facts& f,const Frame& m){
    const float s=m.s,width=m.right-m.left;
    City(canvas,f,m.left,m.top-2*s,kCity*s,width*.55f,1,Semibold);
    canvas.Text(f.temp,{m.left-2*s,m.top+5*s,width*.6f,58*s},43*s,0xffffff,1,Light);
    DrawWeatherIcon(canvas,f.icon,{m.right-26*s,m.top-4*s,26*s,26*s});
    canvas.Text(Fit(canvas,f.condition,12*s,Medium,width*.42f),{m.right-width*.42f,m.top+25*s,width*.42f,16*s},12*s,0xffffff,1,Medium,WidgetTextAlign::Right);
    canvas.Text(L"最高 "+f.high+L"  最低 "+f.low,{m.right-width*.5f,m.top+41*s,width*.5f,15*s},kNote*s,0xffffff,kNoteAlpha,Normal,WidgetTextAlign::Right);
    Hours(canvas,f,m);
}
// 样式三: now on the left, the coming days with their temperature ranges on
// the right.
void StyleThree(WidgetCanvas& canvas,const Facts& f,const Frame& m){
    const float s=m.s,split=m.left+122*s;
    City(canvas,f,m.left,m.top-2*s,kCity*s,split-m.left-10*s,1,Semibold);
    canvas.Text(f.temp,{m.left-2*s,m.top+6*s,split-m.left,52*s},38*s,0xffffff,1,Light);
    DrawWeatherIcon(canvas,f.icon,{m.left-1*s,m.top+57*s,22*s,22*s});
    canvas.Text(Fit(canvas,f.condition,12*s,Medium,split-m.left-36*s),{m.left+26*s,m.top+60*s,split-m.left-36*s,16*s},12*s,0xffffff,1,Medium);
    if(f.data){
        std::wstring detail=L"湿度 "+WeatherTemperature(f.data->humidity)+L"%";
        if(f.data->apparentTemperature)detail=L"体感 "+WeatherTemperature(*f.data->apparentTemperature)+L"°  "+detail;
        canvas.Text(detail,{m.left,m.bottom-15*s,split-m.left-6*s,14*s},kHourLabel*s,0xffffff,kLabelAlpha);
    }
    canvas.Rounded({split-1*s,m.top+2*s,1*s,m.bottom-m.top-4*s},.5f*s,0xffffff,.16f);
    const float x=split+11*s,row=(m.bottom-m.top)/3;
    const std::size_t days=f.data?std::min<std::size_t>(3,f.data->forecast.size()):0;
    double low=1000,high=-1000;
    for(std::size_t i=0;i<days;++i){low=std::min(low,f.data->forecast[i].low);high=std::max(high,f.data->forecast[i].high);}
    if(days&&f.data->temperature>=low-30&&f.data->temperature<=high+30){
        low=std::min(low,f.data->temperature);high=std::max(high,f.data->temperature);
    }
    const double span=std::max(1.0,high-low);
    static const wchar_t* const names[]={L"今天",L"明天",L"后天"};
    for(std::size_t i=0;i<3;++i){
        const auto* day=i<days?&f.data->forecast[i]:nullptr;
        const float y=m.top+row*static_cast<float>(i),middle=y+row/2;
        canvas.Text(names[i],{x,middle-8*s,30*s,16*s},12*s,0xffffff,i?.82f:1,i?Normal:Medium);
        if(day)DrawWeatherIcon(canvas,WeatherIconResource(day->weatherCode,true),{x+31*s,middle-11*s,kHourIcon*s,kHourIcon*s});
        canvas.Text(day?WeatherTemperature(day->low)+L"°":L"--",{x+54*s,middle-8*s,27*s,16*s},12*s,0xffffff,.72f,Normal,WidgetTextAlign::Right);
        const float barLeft=x+87*s,barRight=m.right-31*s,bar=barRight-barLeft;
        canvas.Rounded({barLeft,middle-2.5f*s,bar,5*s},2.5f*s,0xffffff,.2f);
        if(day&&bar>0){
            const float from=static_cast<float>((day->low-low)/span),to=static_cast<float>((day->high-low)/span);
            canvas.Rounded({barLeft+bar*from,middle-2.5f*s,std::max(5*s,bar*(to-from)),5*s},2.5f*s,0xffc83c,1);
            if(i==0){
                const float at=barLeft+bar*static_cast<float>(std::clamp((f.data->temperature-low)/span,0.0,1.0));
                canvas.Ellipse({at-4*s,middle-4*s,8*s,8*s},0x20304a,.55f);
                canvas.Ellipse({at-2.6f*s,middle-2.6f*s,5.2f*s,5.2f*s},0xffffff,1);
            }
        }
        canvas.Text(day?WeatherTemperature(day->high)+L"°":L"--",{m.right-28*s,middle-8.5f*s,28*s,17*s},kHourValue*s,0xffffff,1,Medium,WidgetTextAlign::Right);
    }
}
// 样式四: a compact header and the next six hours as a temperature curve.
void StyleFour(WidgetCanvas& canvas,const Facts& f,const Frame& m){
    const float s=m.s,width=m.right-m.left;
    const float tempWidth=canvas.MeasureText(f.temp,40*s,Light)+1;
    canvas.Text(f.temp,{m.left-2*s,m.top-13*s,tempWidth,54*s},40*s,0xffffff,1,Light);
    const float textLeft=m.left+tempWidth+6*s,textWidth=std::max(0.f,m.right-96*s-textLeft);
    canvas.Text(Fit(canvas,f.condition,kCity*s,Semibold,textWidth),{textLeft,m.top,textWidth,17*s},kCity*s,0xffffff,1,Semibold);
    City(canvas,f,textLeft,m.top+18*s,kNote*s,textWidth,kNoteAlpha,Normal);
    DrawWeatherIcon(canvas,f.icon,{m.right-28*s,m.top-4*s,28*s,28*s});
    canvas.Text(f.high+L" / "+f.low,{m.right-90*s,m.top+27*s,90*s,14*s},kHourLabel*s,0xffffff,kNoteAlpha,Normal,WidgetTextAlign::Right);
    const std::size_t count=f.data?std::min<std::size_t>(6,f.data->hourly.size()):0;
    const float column=width/6,labelTop=m.bottom-13*s,plotTop=m.top+62*s,plotBottom=labelTop-7*s;
    if(count<2){
        canvas.Text(f.data?L"暂无逐小时预报":f.condition,{m.left,(plotTop+plotBottom)/2-8*s,width,16*s},kNote*s,0xffffff,.7f,Normal,WidgetTextAlign::Center);
        return;
    }
    double low=1000,high=-1000;
    for(std::size_t i=0;i<count;++i){low=std::min(low,f.data->hourly[i].temperature);high=std::max(high,f.data->hourly[i].temperature);}
    const double span=std::max(2.0,high-low),middle=(high+low)/2;
    const auto px=[&](float index){return m.left+column*(index+.5f);};
    const auto py=[&](double value){
        return (plotTop+plotBottom)/2-static_cast<float>((value-middle)/span)*(plotBottom-plotTop);
    };
    // A Catmull-Rom curve through the six points, drawn as short segments.
    const auto value=[&](int index){return f.data->hourly[static_cast<std::size_t>(std::clamp(index,0,static_cast<int>(count)-1))].temperature;};
    std::vector<float> curve;
    const int steps=10;
    for(int i=0;i+1<static_cast<int>(count);++i)
        for(int step=0;step<=(i+2==static_cast<int>(count)?steps:steps-1);++step){
            const double t=static_cast<double>(step)/steps,a=value(i-1),b=value(i),c=value(i+1),d=value(i+2);
            const double v=.5*((2*b)+(-a+c)*t+(2*a-5*b+4*c-d)*t*t+(-a+3*b-3*c+d)*t*t*t);
            curve.push_back(px(static_cast<float>(i+t)));
            curve.push_back(py(std::clamp(v,low-span*.15,high+span*.15)));
        }
    std::vector<float> area=curve;
    area.insert(area.end(),{px(static_cast<float>(count-1)),labelTop-1*s,px(0),labelTop-1*s});
    canvas.Polygon(area,0xffffff,.1f);
    for(std::size_t i=0;i+3<curve.size();i+=2)canvas.Line(curve[i],curve[i+1],curve[i+2],curve[i+3],0xffffff,.92f,1.8f*s);
    for(std::size_t i=0;i<count;++i){
        const auto& hour=f.data->hourly[i];
        const float x=px(static_cast<float>(i)),y=py(hour.temperature),dot=i?2.6f*s:3.6f*s;
        if(!i)canvas.Ellipse({x-dot-2*s,y-dot-2*s,2*dot+4*s,2*dot+4*s},0xffffff,.28f);
        canvas.Ellipse({x-dot,y-dot,2*dot,2*dot},0xffffff,1);
        canvas.Text(WeatherTemperature(hour.temperature)+L"°",{x-column/2,y-19*s,column,14*s},kHourLabel*s,0xffffff,1,Medium,WidgetTextAlign::Center);
        canvas.Text(HourText(i,hour),{x-column/2,labelTop,column,13*s},10*s,0xffffff,kLabelAlpha,Normal,WidgetTextAlign::Center);
    }
}
}
bool WeatherStyleValid(int style){return style>=1&&style<=4;}
void DrawWeatherStyle(WidgetCanvas& canvas,float w,float h,const WeatherReading& reading,std::string_view city,int style){
    const auto status=WeatherStatus(reading);
    const auto frame=FrameFor(w,h,!status.empty());
    const auto facts=FactsFor(reading,city);
    if(style==2)StyleTwo(canvas,facts,frame);
    else if(style==3)StyleThree(canvas,facts,frame);
    else if(style==4)StyleFour(canvas,facts,frame);
    else StyleOne(canvas,facts,frame);
    if(!status.empty())Status(canvas,reading,frame);
}
std::array<WidgetRect,9> WeatherTipRects(float w,float h,int style){
    std::array<WidgetRect,9> rects{};
    const auto m=FrameFor(w,h,false);
    const float s=m.s,width=m.right-m.left,column=width/6;
    rects[8]={m.left,m.floor-13*s,width,11*s};
    // The overview area starts below the close control in the top corner.
    const float head=std::max(24.0f,m.top);
    if(style==3){rects[0]={m.left,head,118*s,m.bottom-head};return rects;}
    const float top=style==4?m.top+50*s:m.bottom-kHours*s;
    rects[0]={m.left,head,width,std::max(0.0f,top-head-4*s)};
    for(std::size_t i=0;i<6;++i)rects[i+2]={m.left+column*static_cast<float>(i),top,column,m.bottom-top};
    return rects;
}
}
