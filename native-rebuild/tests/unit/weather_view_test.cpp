#include "platform/windows/weather/weather_view.h"
#include "weather_fixtures.h"
#include <windows.h>
#include <objbase.h>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>
#include <iostream>
#include <filesystem>
#include <fstream>
#include <wincodec.h>
#include <algorithm>
#include <cmath>
using namespace lume::platform::windows;
void Expect(bool ok,const char* why){if(!ok){std::cerr<<why<<'\n';std::exit(1);}}
namespace {
template<class T> struct ScopedCom {
    T* value=nullptr;
    ~ScopedCom(){if(value)value->Release();}
    T** Put(){return &value;}
    T* operator->()const{return value;}
};
WidgetBitmap OriginalCloud(){
    const auto module=GetModuleHandleW(nullptr);
    const auto resource=FindResourceW(module,MAKEINTRESOURCEW(6204),RT_RCDATA);
    const auto data=LoadResource(module,resource);const auto size=SizeofResource(module,resource);
    Expect(resource&&data&&size,"original cloud fixture resource");
    ScopedCom<IWICImagingFactory> factory;ScopedCom<IWICStream> stream;ScopedCom<IWICBitmapDecoder> decoder;
    ScopedCom<IWICBitmapFrameDecode> frame;ScopedCom<IWICFormatConverter> converter;
    Expect(SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(factory.Put())))&&
        SUCCEEDED(factory->CreateStream(stream.Put()))&&SUCCEEDED(stream->InitializeFromMemory(static_cast<BYTE*>(LockResource(data)),size))&&
        SUCCEEDED(factory->CreateDecoderFromStream(stream.value,nullptr,WICDecodeMetadataCacheOnLoad,decoder.Put()))&&
        SUCCEEDED(decoder->GetFrame(0,frame.Put()))&&SUCCEEDED(factory->CreateFormatConverter(converter.Put()))&&
        SUCCEEDED(converter->Initialize(frame.value,GUID_WICPixelFormat32bppPBGRA,WICBitmapDitherTypeNone,nullptr,0,WICBitmapPaletteTypeCustom)),
        "decode independent full-resolution cloud fixture");
    WidgetBitmap result;Expect(SUCCEEDED(frame->GetSize(&result.width,&result.height)),"cloud fixture size");
    result.pixels.resize(static_cast<std::size_t>(result.width)*result.height);
    Expect(SUCCEEDED(converter->CopyPixels(nullptr,result.width*4,static_cast<UINT>(result.pixels.size()*4),
        reinterpret_cast<BYTE*>(result.pixels.data()))),"cloud fixture pixels");
    return result;
}
double AreaAlpha(const WidgetBitmap& source,unsigned x,unsigned y,unsigned width,unsigned height){
    const double sx=static_cast<double>(source.width)/width,sy=static_cast<double>(source.height)/height;
    const double left=x*sx,right=(x+1)*sx,top=y*sy,bottom=(y+1)*sy;double total=0;
    for(unsigned iy=static_cast<unsigned>(std::floor(top));iy<std::min(source.height,static_cast<unsigned>(std::ceil(bottom)));++iy)
        for(unsigned ix=static_cast<unsigned>(std::floor(left));ix<std::min(source.width,static_cast<unsigned>(std::ceil(right)));++ix){
            const double coverage=(std::min(right,static_cast<double>(ix+1))-std::max(left,static_cast<double>(ix)))*
                (std::min(bottom,static_cast<double>(iy+1))-std::max(top,static_cast<double>(iy)));
            total+=(source.pixels[static_cast<std::size_t>(iy)*source.width+ix]>>24)*coverage;
        }
    return total/(sx*sy);
}
void CheckCloudMinification(){
    const auto source=OriginalCloud();WidgetCanvas canvas;WidgetBitmap frame;
    for(const unsigned dpi:{96u,120u,144u,192u}){
        Expect(canvas.Begin(64,64,dpi)&&canvas.ImageResource(6204,{0,0,32,32})&&canvas.Finish(frame),
            "small cloud renders at actual DPI");
        const unsigned edge=32*dpi/96;double error=0;unsigned samples=0;
        for(unsigned y=0;y<edge;++y)for(unsigned x=0;x<edge;++x){
            const double expected=AreaAlpha(source,x,y,edge,edge);
            if(expected<=2||expected>=253)continue;
            error+=std::abs(expected-static_cast<double>(frame.pixels[static_cast<std::size_t>(y)*frame.width+x]>>24));
            ++samples;
        }
        const double average=samples?error/samples:255;
        std::cout<<"cloud "<<dpi<<" DPI edge alpha error "<<average<<" across "<<samples<<" pixels\n";
        Expect(samples>20&&average<2,"cloud minification preserves pixel-area edge coverage instead of undersampling");
        for(auto pixel:frame.pixels)Expect((pixel&255)<=(pixel>>24)&&((pixel>>8)&255)<=(pixel>>24)&&
            ((pixel>>16)&255)<=(pixel>>24),"scaled cloud remains premultiplied");
    }
    Expect(canvas.Begin(160,160,120),"size-cache churn begins");
    const auto generation=canvas.SurfaceGeneration();
    for(unsigned size=12;size<100;++size){
        Expect(canvas.ImageResource(6204,{0,0,static_cast<float>(size),static_cast<float>(size)}),"resized resource draws");
        Expect(canvas.CachedImages()==1&&canvas.CachedImageVariants()<=2,"at most two physical-size variants per PNG");
    }
    Expect(canvas.Finish(frame)&&canvas.SurfaceGeneration()==generation,"resource sizes reuse the canvas surface");
}
void CheckLongLocation(){
    WidgetCanvas canvas;WidgetBitmap first,extended;
    WeatherReading reading;
    reading.snapshot=lume::weather::ParseMet(weather_fixture::MetBody().dump(),weather_fixture::Shanghai,
        "auto",weather_fixture::Now,weather_fixture::Now,weather_fixture::Local);
    Expect(reading.snapshot.has_value(),"long location fixture parsed");
    const std::string location=u8"黄区 (堪萨斯州里诺县)";
    const auto wide=WeatherText(location);
    for(const unsigned dpi:{96u,120u,144u,192u}){
        Expect(canvas.Begin(320,152,dpi),"long location uses original default size");
        const auto fitted=FitWeatherLabel(canvas,wide,96);
        Expect(!fitted.empty()&&fitted.back()==L'\u2026'&&fitted.substr(0,2)==wide.substr(0,2)&&
            canvas.MeasureText(fitted,10)<=96,"long location keeps its beginning and a full fitting ellipsis");
        Expect(FitWeatherLabel(canvas,L"上海市",96)==L"上海市","short location stays unchanged");
        reading.snapshot->cityName=location;
        DrawWeather(canvas,320,152,reading,"auto");Expect(canvas.Finish(first),"long location paints");
        const auto text=reading.snapshot->cityName;
        reading.snapshot->cityName=location+u8" · 更长的地区说明用于确认尾部不会覆盖边界";
        Expect(canvas.Begin(320,152,dpi),"longer location begins");
        DrawWeather(canvas,320,152,reading,"auto");Expect(canvas.Finish(extended),"longer location paints");
        Expect(first.pixels==extended.pixels,"longer hidden suffix cannot replace the displayed prefix or overlap weather controls");
        Expect(text==location&&reading.snapshot->cityName!=location,"display clipping never rewrites source location data");
        const std::wstring surrogate=L"黄区 \U0001f30f 超长地点名称";
        Expect(canvas.Begin(320,152,dpi),"unicode location begins");
        for(float width:{18.f,24.f,31.f,47.f}){
            const auto label=FitWeatherLabel(canvas,surrogate,width);
            Expect(label.empty()||label.size()<2||label[label.size()-2]<0xd800||label[label.size()-2]>0xdbff,
                "location ellipsis does not leave half of a UTF-16 character");
        }
        Expect(canvas.Finish(extended),"unicode location finishes");
    }
}
void CheckDomesticIcons(){
    const auto now=*lume::weather::ParseUtc("2026-09-21T18:35:00Z");
    for(const auto code:{"501","502","503","511","900","999"}){
        auto page=weather_fixture::PublicPage();
        const auto at=page.find("151.png");
        Expect(at!=std::string::npos,"domestic icon fixture exists");
        page.replace(at,3,code);
        WeatherReading reading;
        reading.snapshot=lume::weather::ParseQweather(page,weather_fixture::Shanghai,"auto",now,now);
        Expect(reading.snapshot.has_value(),"domestic observation parses without inventing a weather code");
        for(const unsigned dpi:{96u,120u,144u,192u}){
            WidgetCanvas canvas;WidgetBitmap frame;
            Expect(canvas.Begin(320,152,dpi),"domestic icon frame begins");
            DrawWeather(canvas,320,152,reading,"auto");
            Expect(canvas.Finish(frame),"domestic icon frame finishes");
            unsigned visible=0;
            // Only the upper-left icon area, excluding the temperature.
            for(unsigned y=11*dpi/96;y<55*dpi/96;++y)
                for(unsigned x=13*dpi/96;x<57*dpi/96;++x)
                    if((frame.pixels[static_cast<std::size_t>(y)*frame.width+x]>>24)>20)++visible;
            Expect(visible>100,"every domestic condition keeps a visible current icon");
            WidgetBitmap changed;
            const double temperature=reading.snapshot->temperature;
            reading.snapshot->temperature=39;
            Expect(canvas.Begin(320,152,dpi),"changed temperature begins");
            DrawWeather(canvas,320,152,reading,"auto");
            Expect(canvas.Finish(changed),"changed temperature finishes");
            reading.snapshot->temperature=temperature;
            for(unsigned y=11*dpi/96;y<55*dpi/96;++y)
                for(unsigned x=13*dpi/96;x<57*dpi/96;++x)
                    Expect(frame.pixels[static_cast<std::size_t>(y)*frame.width+x]==
                        changed.pixels[static_cast<std::size_t>(y)*changed.width+x],
                        "temperature never shifts into the reserved current icon area");
            if(std::string(code)=="501"){
                const unsigned gapY=38*dpi/96;
                unsigned transparent=0;
                for(unsigned x=14*dpi/96;x<56*dpi/96;++x)
                    if((frame.pixels[static_cast<std::size_t>(gapY)*frame.width+x]>>24)==0)++transparent;
                Expect(transparent>30*dpi/96,"fog has separated mist bands instead of an opaque tile");
            }
            unsigned headerPixels=0;
            for(unsigned y=2*dpi/96;y<18*dpi/96;++y)
                for(unsigned x=271*dpi/96;x<291*dpi/96;++x)
                    if(frame.pixels[static_cast<std::size_t>(y)*frame.width+x]>>24)++headerPixels;
            Expect(headerPixels==0,"weather view never draws a header refresh glyph");
        }
    }
}
// Every style draws something inside the widget at each size, with and without data.
void CheckStyles(){
    WidgetCanvas canvas;WidgetBitmap bitmap;
    WeatherReading empty,full;full.snapshot.emplace();
    full.snapshot->cityName=u8"北京";full.snapshot->condition=u8"晴";full.snapshot->temperature=23;full.snapshot->weatherCode=0;
    full.snapshot->forecast.push_back({"2026-11-29",23,12,0,u8"晴"});
    for(int i=0;i<6;++i)full.snapshot->hourly.push_back({"2026-11-29T1"+std::to_string(i)+":00",20.0+i,0,u8"晴",true});
    for(int style=1;style<=4;++style){
        Expect(WeatherStyleValid(style),"style in range");
        for(const auto* reading:{&empty,&full})for(const auto size:{std::pair{320.f,152.f},std::pair{720.f,720.f},std::pair{720.f,152.f}}){
            Expect(canvas.Begin(size.first,size.second,96),"style begins");
            DrawWeather(canvas,size.first,size.second,*reading,"auto",style);
            Expect(canvas.Finish(bitmap),"style rendered");
            std::size_t drawn=0;
            for(const auto pixel:bitmap.pixels)if(pixel>>24)++drawn;
            Expect(drawn>200&&bitmap.pixels[0]==0,"style draws a transparent foreground");
        }
        const auto rects=WeatherTipRects(320,152,style);
        for(const auto& rect:rects)Expect(rect.x>=0&&rect.y>=0&&rect.x+rect.width<=320&&rect.y+rect.height<=152,"tooltip areas stay inside the widget");
    }
    Expect(!WeatherStyleValid(0)&&!WeatherStyleValid(5),"style bounds");
}
// "--styles <directory>": one sheet per style, eight kinds of weather each,
// drawn over a wallpaper-like gradient and a plain glass card.
struct StyleSample { const char* condition;int code;bool day;double temperature,high,low;std::uint32_t top,bottom; };
void WriteStyleSheets(const std::filesystem::path& directory,unsigned width,unsigned height){
    static const StyleSample samples[]={
        {u8"晴",0,true,23,23,12,0x2f7fe0,0x7fb9f2},{u8"晴",0,false,14,21,11,0x0c1638,0x33457c},
        {u8"多云",2,true,19,22,13,0x4a86c8,0x9fc0de},{u8"阴",3,true,16,18,12,0x66727f,0xa3acb5},
        {u8"雾",45,true,9,12,6,0x8a939b,0xc3c8cc},{u8"中雨",63,true,17,19,15,0x3d4f66,0x71849b},
        {u8"中雪",73,true,-3,0,-7,0x7c93b3,0xc9d6e6},{u8"雷阵雨",95,true,24,28,21,0x2b2f4f,0x5d5f86}};
    // The width must be a multiple of 8 so that the rows need no BMP padding.
    const unsigned dpi=144,cellW=width*3/2,cellH=height*3/2,pad=32,columns=2,rows=4;
    const unsigned sheetW=columns*cellW+(columns+1)*pad,sheetH=rows*cellH+(rows+1)*pad;
    std::filesystem::create_directories(directory);
    WidgetCanvas canvas;WidgetBitmap bitmap;
    for(int style=1;style<=4;++style){
        std::vector<std::uint8_t> sheet(static_cast<std::size_t>(sheetW)*sheetH*3);
        for(unsigned index=0;index<8;++index){
            const auto& sample=samples[index];
            WeatherReading reading;reading.snapshot.emplace();auto& data=*reading.snapshot;
            data.cityId=index%2?"beijing":"auto";data.cityName=u8"北京";data.condition=sample.condition;
            data.temperature=sample.temperature;data.humidity=46+index*5;data.apparentTemperature=sample.temperature-1;
            data.weatherCode=sample.code;data.isDay=sample.day;
            static const double drift[]={0,1,2,1,-1,-3};
            static const int nextCode[]={-1,-1,2,-1,3,-1};
            for(int hour=0;hour<6;++hour){
                const int clock=((sample.day?13:21)+hour)%24;
                char time[20];std::snprintf(time,sizeof time,"2026-11-29T%02d:00",clock);
                const int code=nextCode[hour]>=0&&sample.code<3?nextCode[hour]:sample.code;
                data.hourly.push_back({time,sample.temperature+(sample.day?drift[hour]:-drift[hour]*.6),code,sample.condition,clock>=6&&clock<18});
            }
            data.forecast.push_back({"2026-11-29",sample.high,sample.low,sample.code,sample.condition});
            data.forecast.push_back({"2026-11-30",sample.high+2,sample.low+1,2,u8"多云"});
            data.forecast.push_back({"2026-12-01",sample.high-2,sample.low-2,sample.code>=51?3:61,u8"小雨"});
            Expect(canvas.Begin(static_cast<float>(width),static_cast<float>(height),dpi),"style sheet begins");
            DrawWeather(canvas,static_cast<float>(width),static_cast<float>(height),reading,data.cityId,style);
            Expect(canvas.Finish(bitmap)&&bitmap.width==cellW&&bitmap.height==cellH,"style sheet cell rendered");
            const unsigned left=pad+(index%columns)*(cellW+pad),top=pad+(index/columns)*(cellH+pad);
            const float radius=33;
            for(unsigned y=top-pad/2;y<top+cellH+pad/2;++y)for(unsigned x=left-pad/2;x<left+cellW+pad/2;++x){
                const float t=static_cast<float>(y-(top-pad/2))/(cellH+pad);
                float colour[3];
                for(int c=0;c<3;++c)colour[c]=((sample.top>>(c*8))&255)*(1-t)+((sample.bottom>>(c*8))&255)*t;  // B, G, R
                const float dx=std::max(0.f,std::abs(x+.5f-(left+cellW/2.f))-(cellW/2.f-radius));
                const float dy=std::max(0.f,std::abs(y+.5f-(top+cellH/2.f))-(cellH/2.f-radius));
                const float distance=std::sqrt(dx*dx+dy*dy)-radius;  // Negative inside the card.
                const float inside=std::clamp(.5f-distance,0.f,1.f);
                const float rim=inside*std::clamp(distance+2.2f,0.f,1.f);
                const float glass=inside*.17f+rim*.3f;
                for(float& value:colour)value+=(255-value)*glass;
                if(inside>0&&x>=left&&x<left+cellW&&y>=top&&y<top+cellH){
                    const auto pixel=bitmap.pixels[static_cast<std::size_t>(y-top)*cellW+(x-left)];
                    const float keep=1-(pixel>>24)/255.f;
                    for(int c=0;c<3;++c)colour[c]=std::min(255.f,((pixel>>(c*8))&255)+colour[c]*keep);
                }
                auto* out=&sheet[(static_cast<std::size_t>(sheetH-1-y)*sheetW+x)*3];
                for(int c=0;c<3;++c)out[c]=static_cast<std::uint8_t>(colour[c]+.5f);
            }
        }
        BITMAPFILEHEADER file{};BITMAPINFOHEADER info{};
        file.bfType=0x4d42;file.bfOffBits=sizeof file+sizeof info;file.bfSize=file.bfOffBits+static_cast<DWORD>(sheet.size());
        info.biSize=sizeof info;info.biWidth=static_cast<LONG>(sheetW);info.biHeight=static_cast<LONG>(sheetH);info.biPlanes=1;info.biBitCount=24;
        std::ofstream output(directory/("style-"+std::to_string(style)+".bmp"),std::ios::binary);
        output.write(reinterpret_cast<const char*>(&file),sizeof file);output.write(reinterpret_cast<const char*>(&info),sizeof info);
        output.write(reinterpret_cast<const char*>(sheet.data()),static_cast<std::streamsize>(sheet.size()));
        Expect(output.good(),"style sheet saved");
    }
}
}
int main(int argc,char** argv){
    {
        const auto base=WeatherTipRects(320,152,1),wide=WeatherTipRects(720,152,1),large=WeatherTipRects(640,304,1);
        Expect(base[2].x==16&&base[2].y==82&&base[2].width==48&&base[2].height==56,"reference hour grid");
        Expect(wide[2].x==120&&wide[2].width==80&&wide[2].y==82,"a wide window centres the content instead of stretching it");
        Expect(large[2].x==32&&large[2].y==164&&large[2].width==96,"the layout scales with the window");
    }
    Expect(WeatherIconResource(0,true)==6201&&WeatherIconResource(0,false)==6202,"day and night icons");
    Expect(WeatherIconResource(2,true)==6203&&WeatherIconResource(2,false)==kWeatherIconCloudyNight&&WeatherIconResource(3,false)==6204,"night partly cloud has its own icon");
    Expect(WeatherIconResource(999,true)==0,"unknown data never shows invented sunshine");
    Expect(WeatherTemperature(-1.5)==L"-1"&&WeatherTemperature(1.5)==L"2","original JS rounding including below zero");
    Expect(WeatherHourLabel("2026-09-26T06:00")==L"6"&&WeatherHourLabel("2026-09-26T06:30")==L"06:30","original hour labels");
    Expect(WeatherText(u8"拉薩市")==L"拉萨市","external text simplified at display boundary");
    WeatherReading reading;reading.error=lume::weather::ProviderError::Unavailable;
    Expect(WeatherStatus(reading)==L"定位或天气不可用，可在设置中选择城市","no data error");
    reading.snapshot.emplace();reading.snapshot->cityName=u8"蘇州市";reading.snapshot->condition=u8"多雲";
    reading.snapshot->temperature=22;reading.snapshot->weatherCode=0;
    reading.snapshot->forecast.push_back({"2026-09-26",25,18,0,u8"晴"});
    for(int i=0;i<6;++i)reading.snapshot->hourly.push_back({"2026-09-26T06:00",20.0+i,i*20,u8"多云",true});
    Expect(WeatherStatus(reading)==L"更新失败 · 显示上次天气","stale data error stays honest");
    Expect(SUCCEEDED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)),"COM");
    CheckDomesticIcons();
    CheckCloudMinification();
    CheckLongLocation();
    if((argc==3||argc==5)&&std::string(argv[1])=="--styles"){
        WriteStyleSheets(std::filesystem::u8path(argv[2]),argc==5?std::stoul(argv[3]):320,argc==5?std::stoul(argv[4]):152);
        return 0;
    }
    CheckStyles();
    {
        WidgetCanvas canvas;WidgetBitmap bitmap;
        for(const unsigned dpi:{96u,144u}){
            Expect(canvas.Begin(320,152,dpi),"original size");
            DrawWeather(canvas,320,152,reading,"auto");
            Expect(canvas.Finish(bitmap),"weather rendered");
            Expect(bitmap.width==320*dpi/96&&bitmap.pixels[0]==0,"DPI and transparent material boundary");
            Expect(canvas.CachedImages()==0,"icons are drawn as shapes, not decoded images");
            Expect(canvas.Begin(320,152,dpi),"asset validation");
            for(unsigned id=6201;id<=6208;++id)Expect(canvas.ImageResource(id,{20,20,47,43}),"each original PNG resource decodes");
            Expect(!canvas.ImageResource(60000,{20,20,47,43}),"missing resource explicit");
            Expect(canvas.Finish(bitmap)&&canvas.CachedImages()==8,"all assets bounded");
        }
        if(argc==3&&std::string(argv[1])=="--capture"){
            const auto directory=std::filesystem::u8path(argv[2]);
            std::filesystem::create_directories(directory);
            WeatherReading sample;
            sample.snapshot=lume::weather::ParseMet(weather_fixture::MetBody().dump(),weather_fixture::Shanghai,
                "shanghai",weather_fixture::Now,weather_fixture::Now,weather_fixture::Local);
            Expect(sample.snapshot.has_value(),"visual fixture parsed through production codec");
            const auto encoded=lume::weather::EncodeCache(*sample.snapshot);
            Expect(encoded.has_value(),"visual fixture is valid");
            std::ofstream(directory/"snapshot.json")<<*encoded;
            for(const auto dimensions:{std::pair{320,152},std::pair{480,220},std::pair{720,360}}){
                Expect(canvas.Begin(static_cast<float>(dimensions.first),static_cast<float>(dimensions.second),96),"visual capture begins");
                DrawWeather(canvas,static_cast<float>(dimensions.first),static_cast<float>(dimensions.second),sample,"shanghai");
                Expect(canvas.Finish(bitmap),"visual capture finishes");
                std::ofstream output(directory/(std::to_string(dimensions.first)+".bgra"),std::ios::binary);
                output.write(reinterpret_cast<const char*>(bitmap.pixels.data()),static_cast<std::streamsize>(bitmap.pixels.size()*4));
                Expect(output.good(),"visual pixels saved");
            }
            sample.snapshot->cityName=u8"黄区 (堪萨斯州里诺县)";
            for(const auto dpi:{96u,120u,144u,192u}){
                Expect(canvas.Begin(320,152,dpi),"long location capture begins");
                DrawWeather(canvas,320,152,sample,"auto");
                Expect(canvas.Finish(bitmap),"long location capture finishes");
                std::ofstream output(directory/("long-location-"+std::to_string(dpi)+".bgra"),std::ios::binary);
                output.write(reinterpret_cast<const char*>(bitmap.pixels.data()),static_cast<std::streamsize>(bitmap.pixels.size()*4));
                Expect(output.good(),"long location pixels saved");
            }
            const auto observed=*lume::weather::ParseUtc("2026-09-21T18:35:00Z");
            for(const auto code:{"501","502","503","999"}){
                auto page=weather_fixture::PublicPage();
                page.replace(page.find("151.png"),3,code);
                sample.snapshot=lume::weather::ParseQweather(page,weather_fixture::Shanghai,"auto",observed,observed);
                Expect(sample.snapshot.has_value(),"domestic capture parses through production codec");
                sample.snapshot->condition=std::string(code)=="501"?u8"雾":
                    std::string(code)=="502"?u8"霾":std::string(code)=="503"?u8"扬沙":u8"未知";
                for(const auto dpi:{96u,120u,144u,192u}){
                    Expect(canvas.Begin(320,152,dpi),"domestic capture begins");
                    DrawWeather(canvas,320,152,sample,"auto");
                    Expect(canvas.Finish(bitmap),"domestic capture finishes");
                    std::ofstream output(directory/("domestic-"+std::string(code)+"-"+std::to_string(dpi)+".bgra"),std::ios::binary);
                    output.write(reinterpret_cast<const char*>(bitmap.pixels.data()),static_cast<std::streamsize>(bitmap.pixels.size()*4));
                    Expect(output.good(),"domestic pixels saved");
                }
            }
        }
    }
    CoUninitialize();std::cout<<"weather original assets, layout and labels passed\n";
}
