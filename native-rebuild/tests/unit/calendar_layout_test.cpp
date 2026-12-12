#include "platform/windows/calendar/calendar_layout.h"
#include "platform/windows/calendar/calendar_snap.h"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>

using namespace lume::platform::windows;
using lume::calendar::Theme;
namespace {
void Check(bool condition, const char* message) { if (!condition) throw std::runtime_error(message); }
bool Near(float a, float b) { return std::abs(a-b)<0.002f; }
void Rect(CalendarRect r,float x,float y,float w,float h) {
    Check(Near(r.x,x)&&Near(r.y,y)&&Near(r.width,w)&&Near(r.height,h),"reference rectangle");
}
void Inside(CalendarRect r,float w,float h) {
    Check(r.x>=0 && r.y>=0 && r.width>=0 && r.height>=0 && r.Right()<=w+0.01f && r.Bottom()<=h+0.01f,"bounded geometry");
}
}
int main() {
 try {
    auto a=CalculateCalendarLayout(Theme::Spacious,820,500);
    Rect(a.content,29,25,762,454); Rect(a.header,29,25,762,52);
    Rect(a.weekdays,29,87,762,24); Rect(a.days,29,121,762,358);
    Check(Near(a.cornerRadius,30.5555556f),"original responsive radius");
    Rect(a.picker,29,85,304,231);
    Rect(a.title,73,25,123.015625f,52);
    auto b=CalculateCalendarLayout(Theme::Split,820,500);
    Rect(b.content,27,25,766,454); Rect(b.header,27,25,766,48);
    Rect(b.summary,27,81,316.595745f,398);
    Rect(b.weekdays,365.595745f,81,427.404255f,24);
    Rect(b.days,365.595745f,113,427.404255f,366);
    Rect(b.picker,27,81,304,231);
    Rect(b.title,71,29,105.203125f,40);
    // The smallest window is the other end of the scale; sizes in between are
    // interpolated, so nothing jumps while the widget is being resized.
    Rect(CalculateCalendarLayout(Theme::Spacious,320,240).title,39,13,123.015625f*18/34,30);
    Rect(CalculateCalendarLayout(Theme::Split,320,240).title,39,15,105.203125f*15/22,26);
    for(auto theme:{Theme::Spacious,Theme::Split}) {
        auto previous=CalculateCalendarLayout(theme,320,240);
        for(int step=1;step<=560;++step) {
            const auto l=CalculateCalendarLayout(theme,320+step*2.0f,240+step*.86f);
            for(const auto pair:{std::pair<float,float>{previous.monthFont,l.monthFont},{previous.dayFont,l.dayFont},
                    {previous.numberDiameter,l.numberDiameter},{previous.lunarFont,l.lunarFont},{previous.badge,l.badge},
                    {previous.weekdayFont,l.weekdayFont},{previous.summaryFont,l.summaryFont},{previous.previous.width,l.previous.width},
                    {previous.header.height,l.header.height},{previous.content.x,l.content.x}})
                Check(pair.second>=pair.first-.001f&&pair.second-pair.first<1.5f,"metrics grow smoothly with the window");
            previous=l;
        }
        // Themes that hide other months divide the grid into the month's weeks.
        for(int rows:{4,5,6}) {
            const auto l=CalculateCalendarLayout(theme,820,500,0,false,lume::calendar::BoardView::All,rows);
            const int visible=theme==Theme::Split?rows:6;
            Check(Near(l.cells[0].height*static_cast<float>(visible),l.days.height),"rows fill the grid");
            Check(Near(l.cells[static_cast<std::size_t>(visible*7-1)].Bottom(),l.days.Bottom()),"last row ends at the grid bottom");
            for(int i=visible*7;i<42;++i) Check(l.cells[static_cast<std::size_t>(i)].width==0&&l.HitTest(l.days.x+1,l.days.y+1).day==0,"rows past the month are empty");
            Check(l.dayFont==CalculateCalendarLayout(theme,820,500).dayFont,"day size does not change with the month's rows");
        }
    }
    for(auto theme:{Theme::Spacious,Theme::Split}) for(int w:{320,360,380,480,600,680,820,1440})
      for(int h:{240,280,320,360,390,400,420,460,500,720}) {
        auto l=CalculateCalendarLayout(theme,static_cast<float>(w),static_cast<float>(h));
        for(auto r:{l.content,l.header,l.weekdays,l.days,l.summary,l.previous,l.title,l.next,l.create,l.list,l.picker}) Inside(r,static_cast<float>(w),static_cast<float>(h));
        for(auto r:l.cells) { Inside(r,static_cast<float>(w),static_cast<float>(h)); Check(r.width>0&&r.height>0,"all six rows remain visible"); }
        Check(l.previous.width==l.previous.height&&l.previous.height<=l.header.height&&l.title.Bottom()<=l.header.Bottom()+.01f,"header controls stay inside the header");
        Check(l.monthFont<=l.header.height&&l.weekdayFont<=l.weekdays.height,"header text fits its row");
        Check(l.create.width==0&&l.create.height==0&&l.list.width==0&&l.list.height==0,
              "classic and spacious omit create and agenda header actions");
        Check(l.HitTest(l.content.Right()-12,l.header.y+l.header.height/2).kind==CalendarHitKind::Blank,
              "former header action area is no longer an invisible button");
        if(w<=360||h<=360) Check(Near(l.picker.height,std::min(203.0f,h-l.picker.y-1)),"compact picker stays within short window");
        Check(l.cells[0].height+.01f>=l.numberDiameter+l.dayGap+l.lunarHeight,"every row fits the date and its lunar caption");
        Check(l.numberDiameter<=l.cells[0].width&&l.dayFont<=l.numberDiameter&&l.lunarFont<=l.lunarHeight&&l.badge<=l.cells[0].width*.3f+.01f,
              "cell details are sized from the cell");
        if(theme==Theme::Split) Check(l.summaryFont*.9f+l.summaryGap+(l.summaryLunarFont+l.summaryRemainingFont)*1.3f+l.summaryLineGap<=l.summary.height,
              "split summary fits its column");
        auto center=l.cells[17]; Check(l.HitTest(center.x+center.width/2,center.y+center.height/2).day==17,"cell hit test");
        auto hi=l.Highlight(17); Check(hi.width<=l.highlightSize&&hi.height<=l.highlightSize&&hi.x>=center.x&&hi.Right()<=center.Right()+.01f,"highlight stays inside its cell");
      }
    // The Todo board has a different header and body geometry from the two
    // original calendar themes. Keep its four views bounded independently so
    // a narrow window cannot move controls or month cells outside the widget.
    for(auto view:{lume::calendar::BoardView::All,lume::calendar::BoardView::Day,
                   lume::calendar::BoardView::Week,lume::calendar::BoardView::Month})
      for(int w:{320,380,440,480,600,820,1440}) for(int h:{240,280,320,360,390,420,500,720}) {
        const auto l=CalculateCalendarLayout(Theme::Todo,static_cast<float>(w),static_cast<float>(h),0,false,view);
        for(auto r:{l.content,l.boardHeading,l.boardToday,l.boardNext,l.boardDay,l.boardUpcoming,
                    l.boardBody,l.create,l.picker,l.weekdays,l.days})
            Inside(r,static_cast<float>(w),static_cast<float>(h));
        for(const auto& r:l.boardViews) { Inside(r,static_cast<float>(w),static_cast<float>(h)); Check(r.width>0&&r.height>0,"todo view switcher remains usable"); }
        for(const auto& r:l.cells) if(r.width>0&&r.height>0) Inside(r,static_cast<float>(w),static_cast<float>(h));
        Check(l.boardToday.width==52&&l.create.width==28,"todo action controls keep stable dimensions");
        Check(l.HitTest(l.boardToday.x+1,l.boardToday.y+1).kind==CalendarHitKind::Today,"todo today hit test");
        Check(l.HitTest(l.boardViews[static_cast<std::size_t>(view)].x+1,
                        l.boardViews[static_cast<std::size_t>(view)].y+1).kind==CalendarHitKind::View,
              "todo view switcher hit test");
        if(view==lume::calendar::BoardView::Month) {
            Check(l.weekdays.width>0&&l.days.height>0,"todo month grid remains visible");
            Check(l.HitTest(l.cells[17].x+l.cells[17].width/2,l.cells[17].y+l.cells[17].height/2).kind==CalendarHitKind::Day,
                  "todo month cell hit test");
        } else if(view!=lume::calendar::BoardView::All) {
            Check(l.boardBody.width>0&&l.boardBody.height>0,"todo time view body remains visible");
        } else {
            Check(l.boardNext.width>0&&l.boardDay.width>0,"todo all view schedule panes remain visible");
        }
      }
    for(const auto size:{std::pair<int,int>{320,240},{480,260},{820,500}}) {
        const auto l=CalculateCalendarLayout(Theme::Island,static_cast<float>(size.first),static_cast<float>(size.second));
        for(const auto r:{l.content,l.summary,l.header,l.title,l.previous,l.next,l.weekdays,l.days,l.picker,l.islandToday})
            Inside(r,static_cast<float>(size.first),static_cast<float>(size.second));
        Check(l.summary.Right()<l.header.x&&l.title.Right()<l.previous.x,"island date and month controls do not overlap");
        Check(l.create.width==0&&l.list.width==0,"island calendar has no todo header actions");
        for(const auto r:l.cells){Inside(r,static_cast<float>(size.first),static_cast<float>(size.second));Check(r.width>0&&r.height>0,"island grid remains legible");}
        Check(l.picker.height==(l.compactPicker?203.f:231.f),"island month picker has enough space for all controls");
        Check(l.HitTest(l.summary.x+1,l.summary.y+1).kind==CalendarHitKind::Blank,"island left summary remains a drag area");
        Check(l.HitTest(l.islandToday.x+1,l.islandToday.y+1).kind==CalendarHitKind::Today,"island has a dedicated return-to-today target");
    }
    // Snap calculations deliberately use physical pixels, independent of DPI.
    CalendarSnapState snap;
    std::vector<CalendarRect> targets{{500,100,200,200}};
    auto move=ResolveCalendarMove({193,100,300,200},targets,{0,0,1920,1080},snap);
    Check(move.x==192 && snap.horizontal.active,"8px adjacency snap");
    move=ResolveCalendarMove({203,100,300,200},targets,{0,0,1920,1080},snap);
    Check(move.x==192,"sticky match held through 12 physical px");
    move=ResolveCalendarMove({205,100,300,200},targets,{0,0,1920,1080},snap);
    Check(move.x==205,"sticky match releases beyond 12px");
    snap={}; move=ResolveCalendarMove({5,800,300,200},{},{0,0,1920,1080},snap);
    Check(move.x==0,"work area move snapping");
    auto alignment=DetectCalendarResize({191,100,300,200},CalendarEdgeRight,targets);
    Check(alignment.horizontal.active,"resize highlights alignment within 2px");
    alignment=DetectCalendarResize({189,100,300,200},CalendarEdgeRight,targets);
    Check(!alignment.horizontal.active,"resize has no 8px move threshold");
    alignment=DetectCalendarResize({0,0,300,200},CalendarEdgeLeft,{});
    Check(!alignment.horizontal.active,"resize never snaps work area");
    snap={}; move=ResolveCalendarMove({193,311,300,200},targets,{-500,-500,2500,2000},snap);
    Check(move.x==193,"nonadjacent widgets excluded beyond perpendicular gap 10");
    std::cout<<"Calendar layout scaling and physical snapping passed\n";
 } catch(const std::exception& e) { std::cerr<<e.what()<<'\n'; return 1; }
}
